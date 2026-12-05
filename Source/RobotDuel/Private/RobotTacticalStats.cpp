// The tactical stand's data and judgement (RobotTacticalLab.h): loading and checking Content/Data/Tactics/TacticalStand.json,
// the bootstrap over blocks, the verdict, the data knobs that sweeps and overrides turn for one run, and the launch values
// (set=, vary=) that turn them from the command line.
#include "RobotTacticalLab.h"
#include "RobotArenaLayout.h"
#include "RobotTacticalPolicy.h"
#include "RobotTacticalSight.h"
#include "Dom/JsonObject.h"
#include "HAL/IConsoleManager.h"
#include "JsonObjectConverter.h"
#include "Math/RandomStream.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/UnrealType.h"

namespace
{
	/** Every key of the stand's JSON must be a field of the struct it fills: a misspelt key would otherwise be dropped
	 *  without a word and the run would use the default. */
	void CheckKeys(const FJsonObject& Obj, const UStruct* Type, const FString& Where, TArray<FString>& Out);

	void CheckValue(const FProperty* P, const TSharedPtr<FJsonValue>& V, const FString& Where, TArray<FString>& Out)
	{
		if (!P || !V.IsValid()) return;
		if (const FStructProperty* S = CastField<FStructProperty>(P))
		{
			const TSharedPtr<FJsonObject>* O = nullptr;
			if (V->TryGetObject(O) && O && O->IsValid()) CheckKeys(**O, S->Struct, Where + TEXT("."), Out);
		}
		else if (const FArrayProperty* A = CastField<FArrayProperty>(P))
		{
			const TArray<TSharedPtr<FJsonValue>>* Items = nullptr;
			if (V->TryGetArray(Items) && Items)
				for (int32 I = 0; I < Items->Num(); ++I) CheckValue(A->Inner, (*Items)[I], FString::Printf(TEXT("%s[%d]"), *Where, I), Out);
		}
		else if (const FMapProperty* M = CastField<FMapProperty>(P))
		{
			const TSharedPtr<FJsonObject>* O = nullptr;
			if (V->TryGetObject(O) && O && O->IsValid())
				for (const TPair<FString, TSharedPtr<FJsonValue>>& Item : (*O)->Values) CheckValue(M->ValueProp, Item.Value, Where + TEXT(".") + Item.Key, Out);
		}
	}

	void CheckKeys(const FJsonObject& Obj, const UStruct* Type, const FString& Where, TArray<FString>& Out)
	{
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Item : Obj.Values)
		{
			const FProperty* P = Type ? Type->FindPropertyByName(FName(*Item.Key)) : nullptr; // FName ignores case, as the loader does
			if (!P) { Out.Add(FString::Printf(TEXT("%s%s: unknown key"), *Where, *Item.Key)); continue; }
			CheckValue(P, Item.Value, Where + Item.Key, Out);
		}
	}

	bool InArena(const FMapDef& M, const TArray<FRobotArenaLayout::FBlock>& Solids, const FTacticalStandPoint& P, bool bMirror, float Pad = 1.5f)
	{
		const FVector2D At(P.X, bMirror ? -P.Z : P.Z);
		return At.Size() < M.Radius - 3.f && !FRobotArenaLayout::NearBlock(Solids, At, Pad);
	}

	/** Given: parameters the runner fills in itself (an assault hands each robot its own place as x and z). */
	void CheckPolicy(const FTacticalStandPolicy& P, const FString& Where, TArray<FString>& Out, const TArray<FString>& Given = {})
	{
		if (!RobotTacticalPolicies::Exists(P.Policy)) return; // NOT_IMPLEMENTED at run time, not a data error
		const TArray<FString> Known = RobotTacticalPolicies::ParamNames(P.Policy);
		for (const TPair<FString, float>& Param : P.Params)
		{
			if (!Known.Contains(Param.Key)) Out.Add(FString::Printf(TEXT("%s: policy %s has no parameter %s"), *Where, *P.Policy, *Param.Key));
			else if (Given.Contains(Param.Key)) Out.Add(FString::Printf(TEXT("%s: %s is set by the stand for each robot; leave it out"), *Where, *Param.Key));
		}
		for (const FString& Need : RobotTacticalPolicies::RequiredParams(P.Policy))
			if (!P.Params.Contains(Need) && !Given.Contains(Need)) Out.Add(FString::Printf(TEXT("%s: policy %s needs %s"), *Where, *P.Policy, *Need));
	}

	/** What an assault's policies may be: the defenders hold their posts, the attackers go for the objective or fight
	 *  as the plain AI does. Each gets its own place (a post, the objective) as x and z from the runner. */
	bool AssaultDefence(const FString& Id) { return Id == TEXT("anchor") || Id == TEXT("ai"); }
	bool AssaultAttack(const FString& Id) { return Id == TEXT("assault") || Id == TEXT("ai"); }

	/** An assault scenario's own checks: kind-specific fields, each team size's places on its layout, both sides. */
	void CheckAssault(const FTacticalStandScenario& S, const FMapDef& Map, const TArray<FRobotArenaLayout::FBlock>& Solids, const FString& W, TArray<FString>& E)
	{
		if (S.Metric != TEXT("defence")) E.Add(FString::Printf(TEXT("%s: an assault's metric is defence"), *W));
		if (!S.B.Policy.IsEmpty()) E.Add(FString::Printf(TEXT("%s: an assault plays a (the defence) in every episode; leave b out"), *W));
		if (!S.Level.IsEmpty() || !S.EnemyLevel.IsEmpty()) E.Add(FString::Printf(TEXT("%s: both teams of an assault fly the same level (level=); leave level and enemyLevel out"), *W));
		if (!(S.Floor >= 0.f && S.Floor < 1.f)) E.Add(FString::Printf(TEXT("%s: floor must be in [0, 1)"), *W));
		if (!(S.Ceiling > S.Floor && S.Ceiling <= 1.f)) E.Add(FString::Printf(TEXT("%s: ceiling must be above floor and at most 1"), *W));
		if (!(S.Capture > 0.f && S.Capture < S.Window)) E.Add(FString::Printf(TEXT("%s: capture must be in (0, window) s"), *W));
		if (!AssaultDefence(S.A.Policy)) E.Add(FString::Printf(TEXT("%s: the defence plays anchor or ai, not %s"), *W, *S.A.Policy));
		CheckPolicy(S.A, W + TEXT(".a"), E, { TEXT("x"), TEXT("z") });
		if (S.Situations.IsEmpty()) E.Add(FString::Printf(TEXT("%s: an assault needs at least one team size"), *W));
		TSet<int32> Sizes;
		for (const FTacticalStandSituation& X : S.Situations)
		{
			const FString Sw = W + TEXT(".") + (X.Name.IsEmpty() ? X.Role : X.Name);
			if (!X.Role.Equals(TEXT("assault"), ESearchCase::IgnoreCase)) E.Add(FString::Printf(TEXT("%s: an assault's situations are all assault, not %s"), *Sw, *X.Role));
			if (X.Size != 1 && X.Size != 3 && X.Size != 5) E.Add(FString::Printf(TEXT("%s: size must be 1, 3 or 5 (the game's duel and team battles)"), *Sw));
			bool bDup = false;
			Sizes.Add(X.Size, &bDup);
			if (bDup) E.Add(FString::Printf(TEXT("%s: two situations of the same size"), *Sw));
			if (X.Posts.Num() != X.Size || X.Starts.Num() != X.Size) E.Add(FString::Printf(TEXT("%s: one post and one start per robot (%d each)"), *Sw, X.Size));
			if (!AssaultAttack(X.EnemyPolicy.Policy)) E.Add(FString::Printf(TEXT("%s: the attack plays assault or ai, not %s"), *Sw, *X.EnemyPolicy.Policy));
			CheckPolicy(X.EnemyPolicy, Sw + TEXT(".enemyPolicy"), E, { TEXT("x"), TEXT("z"), TEXT("r") });
			if (X.Zone.R < 2.f) E.Add(FString::Printf(TEXT("%s: the objective needs a radius of 2 m or more"), *Sw));
			for (const bool bMirror : { false, true })
			{
				const TCHAR* Side = bMirror ? TEXT(" (mirrored)") : TEXT("");
				// a post is held, so it keeps clear of the AI's wall nudge (1.9 + 1.2 m from a block's face)
				for (const FTacticalStandPoint& P : X.Posts)
					if (!InArena(Map, Solids, P, bMirror, 3.05f)) E.Add(FString::Printf(TEXT("%s: post (%g, %g) is outside the ring or within 3.1 m of a block%s"), *Sw, P.X, P.Z, Side));
				for (const FTacticalStandPoint& P : X.Starts)
					if (!InArena(Map, Solids, P, bMirror)) E.Add(FString::Printf(TEXT("%s: start (%g, %g) is outside the ring or within 1.5 m of a block%s"), *Sw, P.X, P.Z, Side));
				const FVector2D Zc(X.Zone.X, bMirror ? -X.Zone.Z : X.Zone.Z);
				if (Zc.Size() + X.Zone.R > Map.Radius - 2.f) E.Add(FString::Printf(TEXT("%s: the objective reaches the ring%s"), *Sw, Side));
			}
			for (const FTacticalStandPoint& P : X.Posts)
			{
				if (FVector2D::Distance(FVector2D(P.X, P.Z), FVector2D(X.Zone.X, X.Zone.Z)) <= X.Zone.R)
					E.Add(FString::Printf(TEXT("%s: post (%g, %g) is inside the objective, so the attack could never take it while that defender lives"), *Sw, P.X, P.Z));
				for (const FTacticalStandPoint& Q : X.Starts)
					if (FVector2D::Distance(FVector2D(P.X, P.Z), FVector2D(Q.X, Q.Z)) < 25.f)
						E.Add(FString::Printf(TEXT("%s: start (%g, %g) is less than 25 m from post (%g, %g)"), *Sw, Q.X, Q.Z, P.X, P.Z));
			}
		}
	}

	/** Follows a JSON path through the data: struct fields, then map entries by key. The leaf is a number or a bool. */
	bool ResolveKnob(FRobotDuelData& Data, const FString& Path, FProperty*& OutLeaf, void*& OutPtr, FString& Error)
	{
		TArray<FString> Parts;
		Path.ParseIntoArray(Parts, TEXT("."), true);
		if (Parts.IsEmpty()) { Error = TEXT("empty knob"); return false; }
		const UStruct* Type = FRobotDuelData::StaticStruct();
		void* Obj = &Data;
		OutLeaf = nullptr; OutPtr = nullptr;
		for (int32 I = 0; I < Parts.Num(); ++I)
		{
			if (!Type) { Error = FString::Printf(TEXT("%s: %s is a value, not a group"), *Path, *Parts[I - 1]); return false; }
			FProperty* P = Type->FindPropertyByName(FName(*Parts[I]));
			if (!P) { Error = FString::Printf(TEXT("%s: no field %s"), *Path, *Parts[I]); return false; }
			void* V = P->ContainerPtrToValuePtr<void>(Obj);
			while (const FMapProperty* M = CastField<FMapProperty>(P))
			{
				if (!CastField<FStrProperty>(M->KeyProp)) { Error = FString::Printf(TEXT("%s: %s is not keyed by text"), *Path, *Parts[I]); return false; }
				if (++I >= Parts.Num()) { Error = FString::Printf(TEXT("%s: %s needs a key"), *Path, *Parts[I - 1]); return false; }
				FScriptMapHelper Map(M, V);
				FString Key = Parts[I];
				uint8* Found = Map.FindValueFromHash(&Key);
				if (!Found) { Error = FString::Printf(TEXT("%s: no %s in %s"), *Path, *Key, *Parts[I - 1]); return false; }
				P = M->ValueProp;
				V = Found;
			}
			if (const FStructProperty* S = CastField<FStructProperty>(P)) { Type = S->Struct; Obj = V; continue; }
			if (I != Parts.Num() - 1) { Error = FString::Printf(TEXT("%s: %s is a value, not a group"), *Path, *Parts[I]); return false; }
			const FNumericProperty* Num = CastField<FNumericProperty>(P);
			if (!CastField<FBoolProperty>(P) && (!Num || Num->IsEnum())) { Error = FString::Printf(TEXT("%s: not a number"), *Path); return false; }
			OutLeaf = P; OutPtr = V;
			return true;
		}
		Error = FString::Printf(TEXT("%s: a group, not a number"), *Path);
		return false;
	}

	/** A console variable the game has (cvar.<name>). */
	bool HasCVar(const FString& Name)
	{
		return !Name.IsEmpty() && IConsoleManager::Get().FindConsoleVariable(*Name) != nullptr;
	}

	/** A knob that a sweep, an override or a launch value may set, other than a policy knob: a data path or cvar.<name>. */
	bool CheckDataKnob(FRobotDuelData& Data, const FString& Knob, FString& Why)
	{
		FString Name;
		if (FRobotTacticalLab::SplitCVarKnob(Knob, Name))
		{
			if (HasCVar(Name)) return true;
			Why = FString::Printf(TEXT("%s: the game has no console variable %s"), *Knob, *Name);
			return false;
		}
		FProperty* Leaf = nullptr; void* Ptr = nullptr;
		return ResolveKnob(Data, Knob, Leaf, Ptr, Why);
	}

	/** Every number or yes/no below Obj, by its path. */
	void CollectPaths(const FJsonObject& Obj, const FString& Prefix, TArray<FString>& Out)
	{
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Item : Obj.Values)
		{
			if (!Item.Value.IsValid()) continue;
			const FString Path = Prefix.IsEmpty() ? Item.Key : Prefix + TEXT(".") + Item.Key;
			if (Item.Value->Type == EJson::Object)
			{
				const TSharedPtr<FJsonObject> Inner = Item.Value->AsObject();
				if (Inner.IsValid()) CollectPaths(*Inner, Path, Out);
			}
			else if (Item.Value->Type == EJson::Number || Item.Value->Type == EJson::Boolean) Out.Add(Path);
		}
	}

	/** "1.5", "-2": a number, nothing else around it. */
	bool ParseNumber(const FString& Text, double& Out)
	{
		const FString T = Text.TrimStartAndEnd();
		if (T.IsEmpty() || !T.IsNumeric()) return false;
		Out = FCString::Atod(*T);
		return FMath::IsFinite(Out);
	}

	/** "1.5" or "x1.2" (a factor). */
	bool ParseLaunchValue(const FString& Text, FRobotTacticalSet& Out)
	{
		const FString T = Text.TrimStartAndEnd();
		Out.bScale = T.StartsWith(TEXT("x"), ESearchCase::IgnoreCase);
		return ParseNumber(Out.bScale ? T.Mid(1) : T, Out.Value);
	}

	/** "knob:rest" -> knob and rest. */
	bool SplitLaunchItem(const FString& Item, FString& Knob, FString& Rest, FString& Error)
	{
		if (!Item.Split(TEXT(":"), &Knob, &Rest) || Knob.TrimStartAndEnd().IsEmpty() || Rest.TrimStartAndEnd().IsEmpty())
		{
			Error = FString::Printf(TEXT("%s: expected knob:value"), *Item);
			return false;
		}
		Knob.TrimStartAndEndInline();
		return true;
	}

	/** The mean of Values and its percentile bootstrap interval: a value (one block) is the unit that is resampled. */
	void Bootstrap(const TArray<float>& Values, const FTacticalStandVerdict& Rule, uint32 Seed, float& Mean, float& Lo, float& Hi)
	{
		Mean = Lo = Hi = 0.f;
		if (Values.IsEmpty()) return;
		double Sum = 0.;
		for (const float V : Values) Sum += V;
		Mean = float(Sum / Values.Num());
		const int32 R = FMath::Max(200, Rule.Resamples), N = Values.Num();
		FRandomStream Stream(static_cast<int32>(Seed));
		TArray<float> Means;
		Means.SetNumUninitialized(R);
		for (int32 K = 0; K < R; ++K)
		{
			double S = 0.;
			for (int32 J = 0; J < N; ++J) S += Values[Stream.RandRange(0, N - 1)];
			Means[K] = float(S / N);
		}
		Means.Sort();
		const float Tail = (1.f - FMath::Clamp(Rule.Interval, 0.5f, 0.999f)) * 0.5f;
		Lo = Means[FMath::Clamp(FMath::FloorToInt(Tail * R), 0, R - 1)];
		Hi = Means[FMath::Clamp(FMath::CeilToInt((1.f - Tail) * R) - 1, 0, R - 1)];
	}
}

float FRobotTacticalBlock::Diff() const
{
	if (RunsA <= 0 || RunsB <= 0) return 0.f;
	return float(WinsA) / RunsA - float(WinsB) / RunsB;
}

FString FRobotTacticalLab::DataPath()
{
	return FPaths::ProjectContentDir() / TEXT("Data/Tactics/TacticalStand.json");
}

bool FRobotTacticalLab::Parse(const FString& Json, FTacticalStandDef& Out, FString& Error)
{
	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid()) { Error = TEXT("not valid JSON"); return false; }
	TArray<FString> Unknown;
	CheckKeys(*Root, FTacticalStandDef::StaticStruct(), FString(), Unknown);
	if (!Unknown.IsEmpty()) { Error = FString::Join(Unknown, TEXT("; ")); return false; }
	Out = FTacticalStandDef();
	if (!FJsonObjectConverter::JsonObjectToUStruct(Root.ToSharedRef(), &Out, 0, 0)) { Error = TEXT("does not fit the stand's format"); return false; }
	return true;
}

bool FRobotTacticalLab::Load(const FString& Path, FTacticalStandDef& Out, FString& Error)
{
	FString Json;
	if (!FFileHelper::LoadFileToString(Json, *Path)) { Error = FString::Printf(TEXT("cannot read %s"), *Path); return false; }
	return Parse(Json, Out, Error);
}

const FTacticalStandScenario* FRobotTacticalLab::FindScenario(const FTacticalStandDef& Def, const FString& Id)
{
	return Def.Scenarios.FindByPredicate([&](const FTacticalStandScenario& S) { return S.Id.Equals(Id, ESearchCase::IgnoreCase); });
}

const FTacticalStandSituation* FRobotTacticalLab::FindSituation(const FTacticalStandScenario& S, const TCHAR* Role)
{
	return S.Situations.FindByPredicate([&](const FTacticalStandSituation& X) { return X.Role.Equals(Role, ESearchCase::IgnoreCase); });
}

bool FRobotTacticalLab::Implemented(const FTacticalStandScenario& S, FString& Missing)
{
	TArray<FString> Ids = { S.A.Policy };
	if (!IsLadder(S) && !IsAssault(S)) Ids.Add(S.B.Policy); // a ladder and an assault play A in every episode
	for (const FTacticalStandSituation& X : S.Situations) Ids.Add(X.EnemyPolicy.Policy);
	for (const FString& Id : Ids)
		if (!RobotTacticalPolicies::Exists(Id)) { Missing = Id.IsEmpty() ? FString(TEXT("(none)")) : Id; return false; }
	return true;
}

TArray<FString> FRobotTacticalLab::Validate(const FTacticalStandDef& Def, const FRobotDuelData& Data)
{
	TArray<FString> E;
	FRobotDuelData& Mutable = const_cast<FRobotDuelData&>(Data); // only read: ResolveKnob walks a mutable path
	if (Def.Version <= 0) E.Add(TEXT("version must be 1 or more"));
	if (FRobotArenaLayout::IsClassic(Def.Layout) || !FRobotArenaLayout::Has(Data, Def.Layout)) E.Add(FString::Printf(TEXT("layout %s is not in DATA.arenaLayouts"), *Def.Layout));
	for (const TPair<FString, FString>& L : Def.Levels)
		if (!Data.Ai.Contains(L.Value)) E.Add(FString::Printf(TEXT("level %s: DATA.ai has no %s"), *L.Key, *L.Value));
	for (const TCHAR* Need : { TEXT("rookie"), TEXT("veteran"), TEXT("ace") })
		if (!Def.Levels.Contains(Need)) E.Add(FString::Printf(TEXT("levels: %s is missing"), Need));
	if (!Def.Levels.Contains(Def.DecideLevel)) E.Add(FString::Printf(TEXT("decideLevel %s is not a level"), *Def.DecideLevel));
	if (!Def.EnemyLevel.IsEmpty() && !Def.Levels.Contains(Def.EnemyLevel)) E.Add(FString::Printf(TEXT("enemyLevel %s is not a level"), *Def.EnemyLevel));
	for (const TCHAR* Need : { TEXT("smoke"), TEXT("decide") })
	{
		const FTacticalStandSuite* S = Def.Suites.Find(Need);
		if (!S) E.Add(FString::Printf(TEXT("suites: %s is missing"), Need));
		else if (S->Blocks < 1) E.Add(FString::Printf(TEXT("suites.%s: blocks must be 1 or more"), Need));
	}
	const FTacticalStandVerdict& V = Def.Verdict;
	if (V.Margin <= 0.f || V.Margin > 1.f) E.Add(TEXT("verdict.margin must be in (0, 1]"));
	if (V.Interval <= 0.5f || V.Interval >= 1.f) E.Add(TEXT("verdict.interval must be in (0.5, 1)"));
	if (V.Resamples < 200) E.Add(TEXT("verdict.resamples must be 200 or more"));
	if (V.MinBlocks < 2) E.Add(TEXT("verdict.minBlocks must be 2 or more"));
	if (V.EqualTolerance < 0.f || V.EqualTolerance >= V.Margin) E.Add(TEXT("verdict.equalTolerance must be in [0, margin)"));
	if (Def.Speed < 1.f || Def.Speed > 16.f) E.Add(TEXT("speed must be in [1, 16]"));
	if (Def.TickRate != 0 && (Def.TickRate < 20 || Def.TickRate > 240)) E.Add(TEXT("tickRate must be 0 or in [20, 240]"));
	for (const TPair<FString, float>& O : Def.Overrides)
	{
		FString Why;
		if (!CheckDataKnob(Mutable, O.Key, Why)) E.Add(FString::Printf(TEXT("overrides: %s"), *Why));
	}
	if (Def.Scenarios.IsEmpty()) E.Add(TEXT("no scenarios"));

	TSet<FString> Ids;
	for (const FTacticalStandScenario& S : Def.Scenarios)
	{
		const FString W = S.Id.IsEmpty() ? FString(TEXT("(scenario without id)")) : S.Id;
		// the places are on the scenario's own layout, where it has one
		if (!S.Layout.IsEmpty() && (FRobotArenaLayout::IsClassic(S.Layout) || !FRobotArenaLayout::Has(Data, S.Layout))) E.Add(FString::Printf(TEXT("%s: layout %s is not in DATA.arenaLayouts"), *W, *S.Layout));
		const FMapDef& Map = FRobotArenaLayout::Find(Data, LayoutOf(Def, S));
		const TArray<FRobotArenaLayout::FBlock> Solids = FRobotArenaLayout::Blocks(Map);
		bool bDup = false;
		Ids.Add(S.Id.ToUpper(), &bDup);
		if (S.Id.IsEmpty() || bDup) E.Add(FString::Printf(TEXT("%s: every scenario needs its own id"), *W));
		if (S.Version < 1) E.Add(FString::Printf(TEXT("%s: version must be 1 or more"), *W));
		if (!IsAssault(S) && S.Metric != TEXT("alive_core") && S.Metric != TEXT("trade") && S.Metric != TEXT("won_alive")) E.Add(FString::Printf(TEXT("%s: metric must be alive_core, trade or won_alive"), *W));
		if (S.Window <= 0.f || S.Window > 300.f) E.Add(FString::Printf(TEXT("%s: window must be in (0, 300] s"), *W));
		if ((S.Metric == TEXT("alive_core") || S.Metric == TEXT("trade")) && (S.CoreShare <= 0.f || S.CoreShare > 1.f)) E.Add(FString::Printf(TEXT("%s: coreShare must be in (0, 1]"), *W));
		if (S.Observe.IsEmpty()) E.Add(FString::Printf(TEXT("%s: observe needs panel and/or cues"), *W));
		for (const FString& O : S.Observe) { ERobotObserve Mode; if (!RobotTacticalSight::ParseObserve(O, Mode)) E.Add(FString::Printf(TEXT("%s: observe %s is not panel or cues"), *W, *O)); }
		if (!S.Kind.IsEmpty() && S.Kind != TEXT("ab") && S.Kind != TEXT("ladder") && S.Kind != TEXT("assault")) E.Add(FString::Printf(TEXT("%s: kind must be ab, ladder or assault"), *W));
		if (IsAssault(S)) CheckAssault(S, Map, Solids, W, E); // its own policies, levels, verdict and places
		else if (IsLadder(S))
		{
			CheckPolicy(S.A, W + TEXT(".a"), E);
			CheckPolicy(S.B, W + TEXT(".b"), E);
			// a level against a higher one: the subject is the lower level, and every situation is one of its duels
			const int32 Low = LadderRank(S.Level), High = LadderRank(S.EnemyLevel);
			if (Low == INDEX_NONE || !Def.Levels.Contains(S.Level)) E.Add(FString::Printf(TEXT("%s: level %s is not a level (rookie, veteran, ace)"), *W, *S.Level));
			if (High == INDEX_NONE || !Def.Levels.Contains(S.EnemyLevel)) E.Add(FString::Printf(TEXT("%s: enemyLevel %s is not a level (rookie, veteran, ace)"), *W, *S.EnemyLevel));
			if (Low != INDEX_NONE && High != INDEX_NONE && High <= Low) E.Add(FString::Printf(TEXT("%s: a ladder's enemyLevel must be above its level"), *W));
			if (!(S.Ceiling > 0.f && S.Ceiling < 1.f)) E.Add(FString::Printf(TEXT("%s: ceiling must be in (0, 1)"), *W));
			if (!S.B.Policy.IsEmpty()) E.Add(FString::Printf(TEXT("%s: a ladder plays a in every episode; leave b out"), *W));
			if (S.Situations.IsEmpty()) E.Add(FString::Printf(TEXT("%s: a ladder needs at least one duel situation"), *W));
			for (const FTacticalStandSituation& X : S.Situations)
				if (!X.Role.Equals(TEXT("duel"), ESearchCase::IgnoreCase)) E.Add(FString::Printf(TEXT("%s: a ladder's situations are all duel, not %s"), *W, *X.Role));
		}
		else
		{
			CheckPolicy(S.A, W + TEXT(".a"), E);
			CheckPolicy(S.B, W + TEXT(".b"), E);
			if (!S.Level.IsEmpty() || !S.EnemyLevel.IsEmpty()) E.Add(FString::Printf(TEXT("%s: level and enemyLevel are for a ladder; an A/B scenario runs at level="), *W));
			for (const TCHAR* Role : { TEXT("own"), TEXT("opposing") })
				if (S.Situations.FilterByPredicate([&](const FTacticalStandSituation& X) { return X.Role.Equals(Role, ESearchCase::IgnoreCase); }).Num() != 1)
					E.Add(FString::Printf(TEXT("%s: needs exactly one %s situation"), *W, Role));
		}
		for (const FTacticalStandSituation& X : S.Situations)
		{
			const FString Sw = W + TEXT(".") + X.Role;
			if (FRobotArenaLayout::KitIndex(Data, X.SubjectKit) == INDEX_NONE) E.Add(FString::Printf(TEXT("%s: no kit robot %s"), *Sw, *X.SubjectKit));
			if (FRobotArenaLayout::KitIndex(Data, X.EnemyKit) == INDEX_NONE) E.Add(FString::Printf(TEXT("%s: no kit robot %s"), *Sw, *X.EnemyKit));
			if (X.EnemyCore <= 0.f || X.EnemyCore > 1.f) E.Add(FString::Printf(TEXT("%s: enemyCore must be in (0, 1]"), *Sw));
			if (X.SubjectCore <= 0.f || X.SubjectCore > 1.f) E.Add(FString::Printf(TEXT("%s: subjectCore must be in (0, 1]"), *Sw));
			if (IsAssault(S)) continue; // its places are checked above
			if (X.Size != 0 || X.Posts.Num() || X.Starts.Num() || X.Zone.R > 0.f) E.Add(FString::Printf(TEXT("%s: size, posts, starts and zone are for an assault"), *Sw));
			// both sides: the subject plays blue in half of the episodes and red (everything mirrored) in the other half
			for (const bool bMirror : { false, true })
				if (!InArena(Map, Solids, X.Subject, bMirror) || !InArena(Map, Solids, X.Enemy, bMirror))
					E.Add(FString::Printf(TEXT("%s: a start is outside the ring or within 1.5 m of a block%s"), *Sw, bMirror ? TEXT(" (mirrored)") : TEXT("")));
			if (FVector2D::Distance(FVector2D(X.Subject.X, X.Subject.Z), FVector2D(X.Enemy.X, X.Enemy.Z)) < 8.f)
				E.Add(FString::Printf(TEXT("%s: the robots start less than 8 m apart"), *Sw));
			CheckPolicy(X.EnemyPolicy, Sw + TEXT(".enemyPolicy"), E);
		}
		for (const FTacticalStandSweep& Sw : S.Sweeps)
		{
			const FString Where = W + TEXT(".sweeps.") + Sw.Name;
			if (Sw.Name.IsEmpty()) E.Add(FString::Printf(TEXT("%s: a sweep needs a name"), *W));
			if (Sw.Values.IsEmpty()) E.Add(FString::Printf(TEXT("%s: no values"), *Where));
			if (Sw.Blocks < 1) E.Add(FString::Printf(TEXT("%s: blocks must be 1 or more"), *Where));
			if (!Def.Levels.Contains(Sw.Level)) E.Add(FString::Printf(TEXT("%s: level %s is not a level"), *Where, *Sw.Level));
			FString Who, Param;
			if (SplitPolicyKnob(Sw.Knob, Who, Param))
			{
				if (IsAssault(S) && (Who == TEXT("b") || Param == TEXT("x") || Param == TEXT("z") || Param == TEXT("r"))) E.Add(FString::Printf(TEXT("%s: an assault has no b, and its places are swept by editing them"), *Where));
				TArray<const FTacticalStandPolicy*> Targets;
				if (Who == TEXT("a")) Targets.Add(&S.A);
				else if (Who == TEXT("b")) Targets.Add(&S.B);
				else for (const FTacticalStandSituation& X : S.Situations) Targets.Add(&X.EnemyPolicy);
				for (const FTacticalStandPolicy* T : Targets)
					if (RobotTacticalPolicies::Exists(T->Policy) && !RobotTacticalPolicies::ParamNames(T->Policy).Contains(Param))
						E.Add(FString::Printf(TEXT("%s: policy %s has no parameter %s"), *Where, *T->Policy, *Param));
			}
			else
			{
				FString Why;
				if (!CheckDataKnob(Mutable, Sw.Knob, Why)) E.Add(FString::Printf(TEXT("%s: %s"), *Where, *Why));
			}
		}
	}
	return E;
}

FRobotTacticalCompare FRobotTacticalLab::Compare(const TArray<FRobotTacticalBlock>& Blocks, const FTacticalStandVerdict& Rule, uint32 Seed)
{
	FRobotTacticalCompare C;
	int32 WinsA = 0, WinsB = 0;
	TArray<float> Diffs;
	for (const FRobotTacticalBlock& B : Blocks)
	{
		WinsA += B.WinsA; WinsB += B.WinsB; C.RunsA += B.RunsA; C.RunsB += B.RunsB;
		if (B.RunsA > 0 && B.RunsB > 0) Diffs.Add(B.Diff());
	}
	C.Blocks = Diffs.Num();
	C.RateA = C.RunsA ? float(WinsA) / C.RunsA : 0.f;
	C.RateB = C.RunsB ? float(WinsB) / C.RunsB : 0.f;
	// percentile bootstrap over blocks: a block (one seed, A and B from both sides) is the unit that is resampled
	Bootstrap(Diffs, Rule, Seed, C.Diff, C.Lo, C.Hi);
	return C;
}

bool FRobotTacticalLab::IsLadder(const FTacticalStandScenario& S)
{
	return S.Kind.Equals(TEXT("ladder"), ESearchCase::IgnoreCase);
}

bool FRobotTacticalLab::IsAssault(const FTacticalStandScenario& S)
{
	return S.Kind.Equals(TEXT("assault"), ESearchCase::IgnoreCase);
}

FRobotTacticalJudgement FRobotTacticalLab::JudgeBand(const FRobotTacticalCompare& R, float Floor, float Ceiling, const FTacticalStandVerdict& Rule)
{
	FRobotTacticalJudgement J;
	const FString Nums = FString::Printf(TEXT("the defence won %.0f%% of %d episodes, block mean %.2f [%.2f, %.2f]; floor %.2f, ceiling %.2f"), R.RateA * 100.f, R.RunsA, R.Diff, R.Lo, R.Hi, Floor, Ceiling);
	if (R.Blocks < Rule.MinBlocks)
	{
		J.Verdict = ERobotTacticalVerdict::Inconclusive;
		J.Cause = FString::Printf(TEXT("only %d blocks, %d needed (%s)"), R.Blocks, Rule.MinBlocks, *Nums);
	}
	else if (R.Lo > Floor && R.Hi < Ceiling)
	{
		J.Verdict = ERobotTacticalVerdict::Pass;
		J.Cause = FString::Printf(TEXT("the defence has the edge and is not too strong: the whole interval is above the floor and under the ceiling (%s)"), *Nums);
	}
	else if (R.Hi <= Floor)
	{
		J.Verdict = ERobotTacticalVerdict::Fail;
		J.Cause = FString::Printf(TEXT("the defence has no edge: even the top of the interval is at or under the floor (%s)"), *Nums);
	}
	else if (R.Lo >= Ceiling)
	{
		J.Verdict = ERobotTacticalVerdict::Fail;
		J.Cause = FString::Printf(TEXT("the defence is too strong: even the bottom of the interval reaches the ceiling (%s)"), *Nums);
	}
	else
	{
		J.Verdict = ERobotTacticalVerdict::Inconclusive;
		J.Cause = FString::Printf(TEXT("%s: more blocks would settle it (%s)"),
			R.Lo <= Floor && R.Hi >= Ceiling ? TEXT("the interval holds both the floor and the ceiling")
			: R.Lo <= Floor ? TEXT("the interval holds the floor, so the edge is not sure") : TEXT("the interval holds the ceiling, so it may be too strong"), *Nums);
	}
	return J;
}

int32 FRobotTacticalLab::LadderRank(const FString& Level)
{
	const TCHAR* Order[] = { TEXT("rookie"), TEXT("veteran"), TEXT("ace") };
	for (int32 I = 0; I < int32(UE_ARRAY_COUNT(Order)); ++I) if (Level.Equals(Order[I], ESearchCase::IgnoreCase)) return I;
	return INDEX_NONE;
}

FRobotTacticalCompare FRobotTacticalLab::Rate(const TArray<FRobotTacticalBlock>& Blocks, const FTacticalStandVerdict& Rule, uint32 Seed)
{
	FRobotTacticalCompare C;
	int32 Wins = 0;
	TArray<float> Rates;
	for (const FRobotTacticalBlock& B : Blocks)
	{
		const int32 Runs = B.RunsA + B.RunsB;
		if (Runs <= 0) continue;
		Wins += B.WinsA + B.WinsB; C.RunsA += Runs;
		Rates.Add(float(B.WinsA + B.WinsB) / Runs);
	}
	C.Blocks = Rates.Num();
	C.RateA = C.RunsA ? float(Wins) / C.RunsA : 0.f;
	Bootstrap(Rates, Rule, Seed, C.Diff, C.Lo, C.Hi);
	return C;
}

FRobotTacticalJudgement FRobotTacticalLab::JudgeCeiling(const FRobotTacticalCompare& R, float Ceiling, const FTacticalStandVerdict& Rule)
{
	FRobotTacticalJudgement J;
	const FString Nums = FString::Printf(TEXT("the lower level won %.0f%% of %d episodes, block mean %.2f [%.2f, %.2f]; ceiling %.2f"), R.RateA * 100.f, R.RunsA, R.Diff, R.Lo, R.Hi, Ceiling);
	if (R.Blocks < Rule.MinBlocks)
	{
		J.Verdict = ERobotTacticalVerdict::Inconclusive;
		J.Cause = FString::Printf(TEXT("only %d blocks, %d needed (%s)"), R.Blocks, Rule.MinBlocks, *Nums);
	}
	else if (R.Hi <= Ceiling)
	{
		J.Verdict = ERobotTacticalVerdict::Pass;
		J.Cause = FString::Printf(TEXT("the higher level wins: even the top of the interval is at or under the ceiling (%s)"), *Nums);
	}
	else if (R.Lo > Ceiling)
	{
		J.Verdict = ERobotTacticalVerdict::Fail;
		J.Cause = FString::Printf(TEXT("the lower level wins too often: even the bottom of the interval is above the ceiling (%s)"), *Nums);
	}
	else
	{
		J.Verdict = ERobotTacticalVerdict::Inconclusive;
		J.Cause = FString::Printf(TEXT("the interval holds the ceiling: more blocks would settle it (%s)"), *Nums);
	}
	return J;
}

FRobotTacticalJudgement FRobotTacticalLab::Judge(const FRobotTacticalCompare& Own, const FRobotTacticalCompare& Opp, const FTacticalStandVerdict& Rule)
{
	FRobotTacticalJudgement J;
	const float M = Rule.Margin, Tol = Rule.EqualTolerance;
	const FString Nums = FString::Printf(TEXT("own: A %.0f%% vs B %.0f%%, diff %+.2f [%+.2f, %+.2f]; opposing: A %.0f%% vs B %.0f%%, diff %+.2f [%+.2f, %+.2f]"),
		Own.RateA * 100.f, Own.RateB * 100.f, Own.Diff, Own.Lo, Own.Hi, Opp.RateA * 100.f, Opp.RateB * 100.f, Opp.Diff, Opp.Lo, Opp.Hi);
	if (Own.Blocks < Rule.MinBlocks || Opp.Blocks < Rule.MinBlocks)
	{
		J.Verdict = ERobotTacticalVerdict::Inconclusive;
		J.Cause = FString::Printf(TEXT("only %d / %d blocks, %d needed (%s)"), Own.Blocks, Opp.Blocks, Rule.MinBlocks, *Nums);
		return J;
	}
	const bool bOwn = Own.Diff >= M && Own.Lo > 0.f;
	const bool bOpp = Opp.Diff <= Tol && Opp.Hi < M;
	if (bOwn && bOpp)
	{
		J.Verdict = ERobotTacticalVerdict::Pass;
		J.Cause = FString::Printf(TEXT("A is %.0f points ahead where it should be and B holds where it should (%s)"), Own.Diff * 100.f, *Nums);
		return J;
	}
	TArray<FString> Why;
	if (Own.Hi < M) Why.Add(FString::Printf(TEXT("A is not %.0f points ahead in its own situation: even the top of the interval is %+.2f"), M * 100.f, Own.Hi));
	if (Opp.Lo > Tol) Why.Add(FString::Printf(TEXT("A is better in the opposing situation too, where B should be as good: interval from %+.2f"), Opp.Lo));
	if (!Why.IsEmpty())
	{
		J.Verdict = ERobotTacticalVerdict::Fail;
		J.Cause = FString::Join(Why, TEXT("; ")) + TEXT(" (") + Nums + TEXT(")");
		return J;
	}
	if (!bOwn) Why.Add(Own.Diff < M ? FString::Printf(TEXT("A is %+.0f points ahead, %.0f needed"), Own.Diff * 100.f, M * 100.f) : FString(TEXT("the interval in A's situation reaches zero")));
	if (!bOpp) Why.Add(Opp.Diff > Tol ? FString::Printf(TEXT("in the opposing situation A is %+.0f points ahead, at most %.0f allowed"), Opp.Diff * 100.f, Tol * 100.f) : FString(TEXT("the interval in the opposing situation does not rule out A being far ahead")));
	J.Verdict = ERobotTacticalVerdict::Inconclusive;
	J.Cause = FString::Join(Why, TEXT("; ")) + TEXT(" (") + Nums + TEXT(")");
	return J;
}

const TCHAR* FRobotTacticalLab::VerdictName(ERobotTacticalVerdict Verdict)
{
	switch (Verdict)
	{
	case ERobotTacticalVerdict::Pass: return TEXT("PASS");
	case ERobotTacticalVerdict::Fail: return TEXT("FAIL");
	case ERobotTacticalVerdict::NotImplemented: return TEXT("NOT_IMPLEMENTED");
	default: return TEXT("INCONCLUSIVE");
	}
}

bool FRobotTacticalLab::SplitPolicyKnob(const FString& Knob, FString& Who, FString& Param)
{
	FString Head, Tail;
	if (!Knob.Split(TEXT("."), &Head, &Tail) || Tail.IsEmpty() || Tail.Contains(TEXT("."))) return false;
	Head.ToLowerInline();
	if (Head != TEXT("a") && Head != TEXT("b") && Head != TEXT("enemy")) return false;
	Who = Head; Param = Tail;
	return true;
}

bool FRobotTacticalLab::SplitCVarKnob(const FString& Knob, FString& Name)
{
	if (!Knob.StartsWith(TEXT("cvar."), ESearchCase::IgnoreCase) || Knob.Len() <= 5) return false;
	Name = Knob.Mid(5);
	return true;
}

bool FRobotTacticalLab::GetKnob(const FRobotDuelData& Data, const FString& Path, double& Out, FString& Error)
{
	FProperty* Leaf = nullptr; void* Ptr = nullptr;
	if (!ResolveKnob(const_cast<FRobotDuelData&>(Data), Path, Leaf, Ptr, Error)) return false;
	if (const FBoolProperty* B = CastField<FBoolProperty>(Leaf)) { Out = B->GetPropertyValue(Ptr) ? 1. : 0.; return true; }
	const FNumericProperty* N = CastField<FNumericProperty>(Leaf);
	Out = N->IsFloatingPoint() ? N->GetFloatingPointPropertyValue(Ptr) : double(N->GetSignedIntPropertyValue(Ptr));
	return true;
}

bool FRobotTacticalLab::SetKnob(FRobotDuelData& Data, const FString& Path, double Value, FString& Error)
{
	FProperty* Leaf = nullptr; void* Ptr = nullptr;
	if (!ResolveKnob(Data, Path, Leaf, Ptr, Error)) return false;
	if (const FBoolProperty* B = CastField<FBoolProperty>(Leaf)) { B->SetPropertyValue(Ptr, Value > 0.5); return true; }
	const FNumericProperty* N = CastField<FNumericProperty>(Leaf);
	if (N->IsFloatingPoint()) N->SetFloatingPointPropertyValue(Ptr, Value);
	else N->SetIntPropertyValue(Ptr, int64(FMath::RoundToDouble(Value)));
	return true;
}

void FRobotTacticalLab::ListKnobs(const FRobotDuelData& Data, TArray<TPair<FString, double>>& Out)
{
	Out.Reset();
	// the data as its JSON (the loader's own names), then every number in it that a knob reaches
	const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	if (!FJsonObjectConverter::UStructToJsonObject(FRobotDuelData::StaticStruct(), &Data, Root, 0, int64(CPF_Transient)))
		UE_LOG(LogTemp, Warning, TEXT("TACTICAL_LAB knobs: part of the data could not be written as JSON; the list stops there"));
	TArray<FString> Paths;
	CollectPaths(*Root, FString(), Paths);
	for (const FString& Path : Paths)
	{
		double V = 0.;
		FString Error;
		if (GetKnob(Data, Path, V, Error)) Out.Emplace(Path, V);
	}
}

FString FRobotTacticalSet::ValueText() const
{
	return (bScale ? TEXT("x") : TEXT("")) + FString::SanitizeFloat(Value);
}

bool FRobotTacticalLab::ParseSets(const FString& Spec, TArray<FRobotTacticalSet>& Out, FString& Error)
{
	Out.Reset();
	TArray<FString> Items;
	Spec.ParseIntoArray(Items, TEXT("+"), true);
	if (Items.IsEmpty()) { Error = TEXT("set= needs knob:value"); return false; }
	for (const FString& Item : Items)
	{
		FRobotTacticalSet S;
		FString Text;
		if (!SplitLaunchItem(Item, S.Knob, Text, Error)) return false;
		if (!ParseLaunchValue(Text, S)) { Error = FString::Printf(TEXT("%s: %s is neither a number nor a factor such as x1.2"), *Item, *Text); return false; }
		if (Out.ContainsByPredicate([&](const FRobotTacticalSet& O) { return O.Knob.Equals(S.Knob, ESearchCase::IgnoreCase); }))
		{
			Error = FString::Printf(TEXT("%s is given twice"), *S.Knob);
			return false;
		}
		Out.Add(S);
	}
	return true;
}

bool FRobotTacticalLab::ParseGrid(const FString& Spec, TArray<TArray<FRobotTacticalSet>>& Axes, FString& Error)
{
	Axes.Reset();
	TArray<FString> Items;
	Spec.ParseIntoArray(Items, TEXT("+"), true);
	if (Items.IsEmpty()) { Error = TEXT("vary= needs knob:v1/v2"); return false; }
	int64 Points = 1;
	for (const FString& Item : Items)
	{
		FString Knob, Text;
		if (!SplitLaunchItem(Item, Knob, Text, Error)) return false;
		if (Axes.ContainsByPredicate([&](const TArray<FRobotTacticalSet>& A) { return A.Num() > 0 && A[0].Knob.Equals(Knob, ESearchCase::IgnoreCase); }))
		{
			Error = FString::Printf(TEXT("%s is given twice"), *Knob);
			return false;
		}
		TArray<FString> Values;
		Text.ParseIntoArray(Values, TEXT("/"), true);
		TArray<FRobotTacticalSet> Axis;
		for (const FString& V : Values)
		{
			FString Lo, Hi, Top, Count;
			if (V.Split(TEXT(".."), &Lo, &Hi))
			{
				// lo..hi@n: n values from lo to hi, both ends included
				FRobotTacticalSet A, B;
				double N = 0.;
				if (!Hi.Split(TEXT("@"), &Top, &Count) || !ParseLaunchValue(Lo, A) || !ParseLaunchValue(Top, B) || A.bScale != B.bScale
					|| !ParseNumber(Count, N) || N < 2. || N > 64. || N != FMath::RoundToDouble(N))
				{
					Error = FString::Printf(TEXT("%s: %s is not a range lo..hi@n (n from 2 to 64, both ends numbers or both factors)"), *Knob, *V);
					return false;
				}
				const int32 Steps = int32(N);
				for (int32 K = 0; K < Steps; ++K)
				{
					FRobotTacticalSet S = A;
					S.Knob = Knob;
					S.Value = K == Steps - 1 ? B.Value : A.Value + (B.Value - A.Value) * double(K) / double(Steps - 1);
					Axis.Add(S);
				}
			}
			else
			{
				FRobotTacticalSet S;
				S.Knob = Knob;
				if (!ParseLaunchValue(V, S)) { Error = FString::Printf(TEXT("%s: %s is neither a number nor a factor such as x1.2"), *Knob, *V); return false; }
				Axis.Add(S);
			}
		}
		if (Axis.IsEmpty()) { Error = FString::Printf(TEXT("%s: no values"), *Knob); return false; }
		Points *= Axis.Num();
		if (Points > MaxGridPoints) { Error = FString::Printf(TEXT("vary= makes more than %d points"), int32(MaxGridPoints)); return false; }
		Axes.Add(MoveTemp(Axis));
	}
	return true;
}

TArray<TArray<FRobotTacticalSet>> FRobotTacticalLab::GridPoints(const TArray<TArray<FRobotTacticalSet>>& Axes)
{
	TArray<TArray<FRobotTacticalSet>> Out;
	if (Axes.IsEmpty()) return Out;
	Out.AddDefaulted();
	for (const TArray<FRobotTacticalSet>& Axis : Axes)
	{
		TArray<TArray<FRobotTacticalSet>> Next;
		for (const TArray<FRobotTacticalSet>& Point : Out)
			for (const FRobotTacticalSet& V : Axis)
			{
				TArray<FRobotTacticalSet> More = Point;
				More.Add(V);
				Next.Add(MoveTemp(More));
			}
		Out = MoveTemp(Next);
	}
	return Out;
}

TArray<FString> FRobotTacticalLab::CheckSets(const FTacticalStandDef& Def, const TArray<int32>& Scenarios, const TArray<FRobotTacticalSet>& Sets, const FRobotDuelData& Data)
{
	TArray<FString> E;
	FRobotDuelData& Mutable = const_cast<FRobotDuelData&>(Data); // only read: ResolveKnob walks a mutable path
	for (const FRobotTacticalSet& S : Sets)
	{
		FString Who, Param;
		if (!SplitPolicyKnob(S.Knob, Who, Param))
		{
			FString Why;
			if (!CheckDataKnob(Mutable, S.Knob, Why)) E.AddUnique(Why);
			continue;
		}
		if (S.bScale) { E.AddUnique(FString::Printf(TEXT("%s: a factor (x) is for data knobs and console variables; give a policy knob its value"), *S.Knob)); continue; }
		for (const int32 I : Scenarios)
		{
			if (!Def.Scenarios.IsValidIndex(I)) continue;
			const FTacticalStandScenario& Sc = Def.Scenarios[I];
			// the stand gives every robot of an assault its post or the objective as x, z (and r): a value set for them would be
			// overwritten without a word
			if (IsAssault(Sc) && Who != TEXT("b") && (Param == TEXT("x") || Param == TEXT("z") || Param == TEXT("r")))
			{
				E.AddUnique(FString::Printf(TEXT("%s: %s is an assault, which sets the posts and the objective itself"), *S.Knob, *Sc.Id));
				continue;
			}
			TArray<const FTacticalStandPolicy*> Targets;
			if (Who == TEXT("a")) Targets.Add(&Sc.A);
			else if (Who == TEXT("b"))
			{
				if (IsLadder(Sc) || IsAssault(Sc)) { E.AddUnique(FString::Printf(TEXT("%s: %s plays a in every episode and has no b policy"), *S.Knob, *Sc.Id)); continue; }
				Targets.Add(&Sc.B);
			}
			else for (const FTacticalStandSituation& X : Sc.Situations) Targets.Add(&X.EnemyPolicy);
			for (const FTacticalStandPolicy* T : Targets)
				if (RobotTacticalPolicies::Exists(T->Policy) && !RobotTacticalPolicies::ParamNames(T->Policy).Contains(Param))
					E.AddUnique(FString::Printf(TEXT("%s: in %s, policy %s has no parameter %s"), *S.Knob, *Sc.Id, *T->Policy, *Param));
		}
	}
	return E;
}
