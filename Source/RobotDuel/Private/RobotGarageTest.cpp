#include "RobotGarage.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "RobotCampaign.h"
#include "RobotCosmetics.h"
#include "RobotDuelData.h"
#include "RobotProfile.h"
#include "RobotWar.h"
#include "JsonObjectConverter.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"

namespace
{
	/** A store that owns no add-on: only earned items can be worn. */
	struct FNoStore : IRobotEntitlements
	{
		virtual bool OwnsApp(int32) const override { return false; }
	};

	const FCosmeticItem* FirstItem(const FRobotDuelData& D, const FRobotProfile& P, const TCHAR* Kind, const FString& Target, bool bOwned, const IRobotEntitlements& Store)
	{
		for (const FCosmeticItem& Item : D.Cosmetics.Items)
			if (FRobotCosmetics::Fits(D, Item, Kind, Target) && FRobotCosmetics::Owned(D, P, Item, Target, Store) == bOwned) return &Item;
		return nullptr;
	}

	FString Step(FRobotBuildStep::EKind Kind, const FString& Slot, const FString& Id, const FString& A = FString(), const FString& B = FString())
	{
		FRobotBuildStep S;
		S.Kind = Kind; S.Slot = Slot; S.Id = Id; S.A = A; S.B = B;
		return FRobotGarage::StepToken(S);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotGarageTest, "RobotDuel.Profile.Garage", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotGarageTest::RunTest(const FString&)
{
	FString Json;
	FRobotDuelData D;
	if (!TestTrue(TEXT("data file reads"), FFileHelper::LoadFileToString(Json, *(FPaths::ProjectContentDir() / TEXT("Data/RobotDuelData.json"))) && FJsonObjectConverter::JsonObjectStringToUStruct(Json, &D, 0, 0))) return false;
	URobotDuelDataSubsystem::LoadCosmeticPacks(D, FPaths::ProjectContentDir() / TEXT("Data/Cosmetics"));
	if (!TestTrue(TEXT("at least two presets"), D.Presets.Num() >= 2)) return false;
	const FNoStore Store;
	const FGarageRules& Rules = D.Garage;
	TestTrue(TEXT("garage rules are sane"), Rules.Slots >= 1 && Rules.NameLength >= 4 && Rules.KillsPerMark >= 1 && Rules.MaxMarks >= 1 && Rules.BuildSteps >= 1);
	const FRobotLoadout& Lo0 = D.Presets[0].Loadout;
	const FRobotLoadout& Lo1 = D.Presets[1].Loadout;

	// ---- create, name, change, delete ----
	FRobotProfile P;
	const FCosmeticItem* FreePaint = FirstItem(D, P, TEXT("paint"), Lo0.Chassis, true, Store);
	const FCosmeticItem* FreeBanner = FirstItem(D, P, TEXT("banner"), FString(), true, Store);
	if (!TestTrue(TEXT("a free paint and a free banner exist"), FreePaint && FreeBanner)) return false;
	P.Cosmetics.Add(FRobotCosmetics::SlotKey(TEXT("paint"), Lo0.Chassis), FreePaint->Id);
	P.Cosmetics.Add(TEXT("banner"), FreeBanner->Id);

	const FString First = FRobotGarage::Create(D, P, 0, TEXT("  \x0413\x0440\x043E\x043C\t 1\x200B "));
	TestEqual(TEXT("ids start at r1"), First, FString(TEXT("r1")));
	if (!TestEqual(TEXT("one robot"), P.Garage.Num(), 1)) return false;
	TestEqual(TEXT("a typed name keeps its letters (Cyrillic too); spaces fold, invisible characters go"), P.Garage[0].Name, FString(TEXT("\x0413\x0440\x043E\x043C 1")));
	TestEqual(TEXT("built on the preset"), FRobotGarage::PresetIndex(D, P.Garage[0].Preset, P.Garage[0].Frame, P.Garage[0].Legs), 0);
	TestTrue(TEXT("frame and legs noted"), P.Garage[0].Frame == Lo0.Chassis && P.Garage[0].Legs == Lo0.Legs);
	TestEqual(TEXT("a new robot starts in the pilot's paint for its frame"), P.Garage[0].Look.FindRef(FRobotCosmetics::SlotKey(TEXT("paint"), Lo0.Chassis)), FreePaint->Id);
	TestFalse(TEXT("the banner stays the pilot's"), P.Garage[0].Look.Contains(TEXT("banner")));

	const FString Second = FRobotGarage::Create(D, P, 1, FString());
	TestEqual(TEXT("second id"), Second, FString(TEXT("r2")));
	TestFalse(TEXT("an empty name gets one"), P.Garage.Num() < 2 || P.Garage[1].Name.IsEmpty());
	FString Why;
	TestFalse(TEXT("a blank name is refused"), FRobotGarage::Rename(D, P, First, TEXT(" \t "), &Why));
	TestTrue(TEXT("rename"), FRobotGarage::Rename(D, P, First, TEXT("Thunder")) && P.Garage[0].Name == TEXT("Thunder"));
	TestEqual(TEXT("a long name is cut to garage.nameLength"), FRobotGarage::CleanName(FString::ChrN(200, TEXT('x')), FRobotGarage::NameLength(D)).Len(), FRobotGarage::NameLength(D));
	TestTrue(TEXT("rebase"), FRobotGarage::Rebase(D, P, First, 1) && P.Garage[0].Frame == Lo1.Chassis);
	TestEqual(TEXT("rebase keeps the name"), P.Garage[0].Name, FString(TEXT("Thunder")));
	TestTrue(TEXT("and back"), FRobotGarage::Rebase(D, P, First, 0) && P.Garage[0].Frame == Lo0.Chassis);
	TestFalse(TEXT("an unknown preset is refused"), FRobotGarage::Rebase(D, P, First, D.Presets.Num()));
	TestTrue(TEXT("an unknown preset cannot start a robot"), FRobotGarage::Create(D, P, -1, TEXT("x")).IsEmpty());
	while (P.Garage.Num() < FRobotGarage::Slots(D)) if (FRobotGarage::Create(D, P, 0, FString()).IsEmpty()) break;
	TestEqual(TEXT("the garage fills to garage.slots"), P.Garage.Num(), FRobotGarage::Slots(D));
	TestTrue(TEXT("and no further"), FRobotGarage::Create(D, P, 0, TEXT("one too many"), &Why).IsEmpty() && !Why.IsEmpty());
	TestTrue(TEXT("delete"), FRobotGarage::Remove(P, Second) && FRobotGarage::Find(P, Second) == INDEX_NONE);
	const FString After = FRobotGarage::Create(D, P, 0, TEXT("Spare"));
	TestTrue(TEXT("a deleted robot's id is never given again"), !After.IsEmpty() && After != Second);

	// ---- the menu's choices: garage robots, Random, presets ----
	{
		const TArray<FRobotGaragePick> Picks = FRobotGarage::Picks(D, P);
		TestEqual(TEXT("every robot is offered"), Picks.Num(), P.Garage.Num());
		const int32 N = D.Presets.Num(), Count = FRobotGarage::ChoiceCount(Picks, N);
		TestEqual(TEXT("choices"), Count, Picks.Num() + 1 + N);
		bool bRound = true;
		for (int32 I = 0; I < Count; ++I)
		{
			int32 Preset = 0; FString Garage;
			FRobotGarage::ChoiceAt(Picks, N, I, Preset, Garage);
			bRound &= FRobotGarage::ChoiceIndex(Picks, N, Garage, Preset) == I && Preset >= -1 && Preset < N;
		}
		TestTrue(TEXT("every choice steps there and back"), bRound);
		int32 Preset = 0; FString Garage;
		FRobotGarage::ChoiceAt(Picks, N, Count, Preset, Garage);
		TestTrue(TEXT("stepping wraps round to the first garage robot"), Garage == Picks[0].Id && Preset == Picks[0].Preset);
		TestEqual(TEXT("a garage id on the wrong preset is that preset"), FRobotGarage::ChoiceIndex(Picks, N, Picks[0].Id, (Picks[0].Preset + 1) % N), Picks.Num() + 1 + (Picks[0].Preset + 1) % N);
	}

	// ---- look: the robot's own paint, finish and gun skins; the pilot's banner and title ----
	{
		const FString Paint = FRobotCosmetics::SlotKey(TEXT("paint"), Lo0.Chassis);
		const FCosmeticItem* Earned = FirstItem(D, P, TEXT("paint"), Lo0.Chassis, false, Store);
		TestTrue(TEXT("clear the robot's paint"), FRobotGarage::Equip(D, P, First, Paint, FString(), Store));
		TMap<FString, FString> Worn = FRobotGarage::Worn(D, P, First, Store);
		TestFalse(TEXT("the pilot's paint does not dress a garage robot"), Worn.Contains(Paint));
		TestEqual(TEXT("the pilot's banner does"), Worn.FindRef(TEXT("banner")), FreeBanner->Id);
		TestEqual(TEXT("a preset robot still wears the pilot's paint"), FRobotGarage::Worn(D, P, FString(), Store).FindRef(Paint), FreePaint->Id);
		TestTrue(TEXT("wear a free paint"), FRobotGarage::Equip(D, P, First, Paint, FreePaint->Id, Store));
		TestEqual(TEXT("worn"), FRobotGarage::Worn(D, P, First, Store).FindRef(Paint), FreePaint->Id);
		if (Earned) TestFalse(TEXT("an item not earned yet is refused"), FRobotGarage::Equip(D, P, First, Paint, Earned->Id, Store, &Why));
		TestFalse(TEXT("the banner is not the robot's slot"), FRobotGarage::Equip(D, P, First, TEXT("banner"), FreeBanner->Id, Store));
		TestFalse(TEXT("a banner does not fit a paint slot"), FRobotGarage::Equip(D, P, First, Paint, FreeBanner->Id, Store));
		const FCosmeticItem* Paid = D.Cosmetics.Items.FindByPredicate([](const FCosmeticItem& I) { return !I.Pack.IsEmpty() || I.Unlock.Type == TEXT("pack"); });
		if (Paid && Paid->Kind == TEXT("paint") && FRobotCosmetics::Fits(D, *Paid, TEXT("paint"), Lo0.Chassis))
			TestFalse(TEXT("a pack item nobody bought is refused"), FRobotGarage::Equip(D, P, First, Paint, Paid->Id, Store));
		P.Garage[FRobotGarage::Find(P, First)].Look.Add(Paint, TEXT("no.such.item"));
		TestFalse(TEXT("an unknown item in the file is not worn"), FRobotGarage::Worn(D, P, First, Store).Contains(Paint));
		P.Garage[FRobotGarage::Find(P, First)].Look.Add(Paint, FreePaint->Id);
	}

	// ---- record: real matches only ----
	{
		FRobotGarageMatch M;
		M.Robot = First; M.bWon = true; M.Kills = Rules.KillsPerMark * 2 + 1; M.Parts = 4; M.Damage = 1234.4f;
		for (int32 Case = 0; Case < 5; ++Case)
		{
			FRobotGarageMatch Not = M;
			if (Case == 0) Not.bWatch = true;
			if (Case == 1) Not.bTraining = true;
			if (Case == 2) Not.bTestDuel = true;
			if (Case == 3) Not.bScripted = true;
			if (Case == 4) Not.Robot.Reset();
			TestFalse(*FString::Printf(TEXT("watch, training, test duels, scripted runs and presets add nothing (%d)"), Case), FRobotGarage::Counts(Not) || FRobotGarage::Record(P, Not));
		}
		const FRobotGarageRecord& Rec = P.Garage[FRobotGarage::Find(P, First)].Record;
		TestEqual(TEXT("nothing was added"), Rec.Matches, 0);
		TestTrue(TEXT("a real match counts"), FRobotGarage::Record(P, M));
		M.bWon = false; M.Kills = 0;
		TestTrue(TEXT("a lost one too"), FRobotGarage::Record(P, M));
		TestTrue(TEXT("matches, wins, kills, parts, damage"), Rec.Matches == 2 && Rec.Wins == 1 && Rec.Kills == Rules.KillsPerMark * 2 + 1 && Rec.Parts == 8 && Rec.Damage == 2468);
		TestEqual(TEXT("one mark per garage.killsPerMark kills"), FRobotGarage::Marks(Rules, Rec), 2);
		FRobotGarageRecord Veteran; Veteran.Kills = 1000000;
		TestEqual(TEXT("marks stop at garage.maxMarks"), FRobotGarage::Marks(Rules, Veteran), Rules.MaxMarks);
		FRobotGarageMatch Other = M; Other.Robot = TEXT("r999");
		TestFalse(TEXT("an unknown robot records nothing"), FRobotGarage::Record(P, Other));
	}

	// ---- saved build: tokens, purchases, next step ----
	TArray<FString> Guns, Modules;
	D.War.Prices.Weapons.GetKeys(Guns);
	D.War.Prices.Modules.GetKeys(Modules);
	const FFusionRecipe* Recipe = D.Fusions.Num() ? &D.Fusions[0] : nullptr;
	if (!TestTrue(TEXT("the shop sells guns and modules, and a recipe exists"), Guns.Num() >= 2 && Modules.Num() >= 1 && Recipe)) return false;
	const FString Gun = Guns[0], Gun2 = Guns[1], Module = Modules[0];
	{
		const FString Tokens[] = { Step(FRobotBuildStep::EKind::Gun, TEXT("armL"), Gun), Step(FRobotBuildStep::EKind::Module, FString(), Module),
			Step(FRobotBuildStep::EKind::Mk, FString(), Module), Step(FRobotBuildStep::EKind::Fuse, TEXT("armR"), Recipe->Result, Recipe->A, Recipe->B) };
		for (const FString& Token : Tokens)
		{
			FRobotBuildStep S;
			TestTrue(*(TEXT("token reads back: ") + Token), FRobotGarage::ParseStep(Token, S) && FRobotGarage::StepToken(S) == Token);
			TestFalse(*(TEXT("described: ") + Token), FRobotGarage::Describe(D, S).IsEmpty());
		}
		const TCHAR* Bad[] = { TEXT(""), TEXT("gun:armL"), TEXT("gun::mg"), TEXT("mod:"), TEXT("fuse:armL:a=b"), TEXT("buy:mg"), TEXT("mk:a b") };
		for (const TCHAR* Token : Bad) { FRobotBuildStep S; TestFalse(*FString::Printf(TEXT("bad token refused: '%s'"), Token), FRobotGarage::ParseStep(Token, S)); }
	}
	FWarSide Start;
	Start.Lo = Lo0;
	Start.Lo.Weapons.Reset();
	Start.Lo.Weapons.Add(TEXT("armL"), Gun2);
	Start.Lo.Modules.Reset();
	Start.Credits = 300.f;
	{
		FWarSide Bought = Start;
		Bought.Lo.Weapons.Add(TEXT("armL"), Gun);
		Bought.Lo.Modules.Add(Module);
		Bought.Mk.Add(Module, 3);
		const TArray<FString> Steps = FRobotGarage::Purchases(D, Start, Bought);
		TestTrue(TEXT("purchases: the gun, the module and two MK levels"), Steps.Num() == 4 && Steps[0] == Step(FRobotBuildStep::EKind::Gun, TEXT("armL"), Gun)
			&& Steps[1] == Step(FRobotBuildStep::EKind::Module, FString(), Module) && Steps[2] == Step(FRobotBuildStep::EKind::Mk, FString(), Module) && Steps[3] == Steps[2]);
		TestEqual(TEXT("nothing changed, nothing bought"), FRobotGarage::Purchases(D, Bought, Bought).Num(), 0);
		FWarSide Before = Start, Fused = Start;
		Before.Lo.Weapons.Add(TEXT("armL"), Recipe->A);
		Fused.Lo.Weapons.Add(TEXT("armL"), Recipe->Result);
		const TArray<FString> Fusion = FRobotGarage::Purchases(D, Before, Fused);
		FRobotBuildStep S;
		TestTrue(TEXT("a fusion is noted with its recipe"), Fusion.Num() == 1 && FRobotGarage::ParseStep(Fusion[0], S) && S.Kind == FRobotBuildStep::EKind::Fuse && S.Id == Recipe->Result && (S.A == Recipe->A || S.B == Recipe->A));

		TArray<FString> Long;
		for (int32 I = 0; I < 200; ++I) Long.Add(I % 2 ? FString(TEXT("not a step")) : Steps[0]);
		TestTrue(TEXT("save a build"), FRobotGarage::SaveBuild(D, P, First, Long));
		const TArray<FString>& Saved = P.Garage[FRobotGarage::Find(P, First)].Build;
		TestTrue(TEXT("bad steps dropped, cut to garage.buildSteps"), Saved.Num() == FRobotGarage::BuildSteps(D) && !Saved.Contains(TEXT("not a step")));
		TestTrue(TEXT("save the purchases"), FRobotGarage::SaveBuild(D, P, First, Steps));
	}
	{
		const TArray<FString> Build = { Step(FRobotBuildStep::EKind::Gun, TEXT("armL"), Gun), Step(FRobotBuildStep::EKind::Module, FString(), Module),
			Step(FRobotBuildStep::EKind::Mk, FString(), Module), Step(FRobotBuildStep::EKind::Mk, FString(), Module) };
		// the shop's prices as the test sets them; NextStep may only ask
		int32 Asked = 0;
		bool bShort = false, bRefuse = false;
		auto Quote = [&](const FWarItem& Item)
		{
			++Asked;
			FWarQuote Q;
			Q.Cost = 100;
			Q.bOk = !bShort && !(bRefuse && Item.T == EWarItem::Weapon);
			Q.bShort = bShort;
			if (bRefuse && Item.T == EWarItem::Weapon) { Q.bShort = false; Q.Why = TEXT("No such mount"); }
			return Q;
		};
		const FRobotDuelData Untouched = D;
		FWarSide Side = Start;
		const FWarSide Was = Side;
		FWarItem Item;
		FWarQuote Q;
		TestEqual(TEXT("the first step first"), FRobotGarage::NextStep(D, Build, Side, Quote, &Item, &Q), 0);
		TestTrue(TEXT("it is the gun on its mount"), Item.T == EWarItem::Weapon && Item.Slot == TEXT("armL") && Item.Id == Gun && Q.bOk);
		bShort = true;
		TestEqual(TEXT("a step the robot cannot pay for yet is still the next one"), FRobotGarage::NextStep(D, Build, Side, Quote, &Item, &Q), 0);
		TestTrue(TEXT("and says so"), Q.bShort && !Q.bOk);
		bShort = false; bRefuse = true;
		TestEqual(TEXT("a step the shop refuses is passed over"), FRobotGarage::NextStep(D, Build, Side, Quote), 1);
		bRefuse = false;
		TestTrue(TEXT("pointing changes no credits and no loadout"), Side.Credits == Was.Credits && Side.Lo.Weapons.OrderIndependentCompareEqual(Was.Lo.Weapons) && Side.Lo.Modules == Was.Lo.Modules && Side.Mk.OrderIndependentCompareEqual(Was.Mk));
		TestTrue(TEXT("and no price or starting credits"), D.War.Prices.Weapons.OrderIndependentCompareEqual(Untouched.War.Prices.Weapons) && D.War.Prices.Modules.OrderIndependentCompareEqual(Untouched.War.Prices.Modules)
			&& D.War.Prices.Mk == Untouched.War.Prices.Mk && D.War.StartCredits == Untouched.War.StartCredits);
		TestTrue(TEXT("the shop was asked"), Asked > 0);
		Side.Lo.Weapons.Add(TEXT("armL"), Gun);
		TestEqual(TEXT("bought: the module is next"), FRobotGarage::NextStep(D, Build, Side, Quote), 1);
		Side.Lo.Modules.Add(Module);
		Side.Mk.Add(Module, 1);
		TestEqual(TEXT("then its MK2"), FRobotGarage::NextStep(D, Build, Side, Quote, &Item), 2);
		TestTrue(TEXT("an MK step asks for an MK"), Item.T == EWarItem::Mk && Item.Id == Module);
		Side.Mk.Add(Module, 2);
		TestEqual(TEXT("then its MK3"), FRobotGarage::NextStep(D, Build, Side, Quote), 3);
		Side.Mk.Add(Module, 3);
		TestEqual(TEXT("a finished build points nowhere"), FRobotGarage::NextStep(D, Build, Side, Quote), int32(INDEX_NONE));
		TestEqual(TEXT("an empty build points nowhere"), FRobotGarage::NextStep(D, TArray<FString>(), Start, Quote), int32(INDEX_NONE));
	}

	// ---- the garage survives a restart ----
	IFileManager& FM = IFileManager::Get();
	const FString Base = FPaths::ProjectIntermediateDir() / TEXT("GarageTest-") + FGuid::NewGuid().ToString();
	{
		const FString Dir = Base / TEXT("roundtrip");
		const FRobotGarageRobot& Was = P.Garage[FRobotGarage::Find(P, First)];
		TestTrue(TEXT("save"), FRobotProfileStore::Save(Dir, P));
		FRobotProfile L;
		TestTrue(TEXT("load"), FRobotProfileStore::Load(Dir, L) == ERobotProfileLoad::Loaded);
		TestEqual(TEXT("every robot"), L.Garage.Num(), P.Garage.Num());
		TestEqual(TEXT("the next id"), L.GarageNext, P.GarageNext);
		const int32 I = FRobotGarage::Find(L, First);
		if (TestTrue(TEXT("the first robot"), I != INDEX_NONE))
		{
			const FRobotGarageRobot& R = L.Garage[I];
			TestTrue(TEXT("name, preset, frame, legs"), R.Name == Was.Name && R.Preset == Was.Preset && R.Frame == Was.Frame && R.Legs == Was.Legs);
			TestTrue(TEXT("look"), R.Look.OrderIndependentCompareEqual(Was.Look));
			TestTrue(TEXT("record"), R.Record.Matches == Was.Record.Matches && R.Record.Wins == Was.Record.Wins && R.Record.Kills == Was.Record.Kills && R.Record.Parts == Was.Record.Parts && R.Record.Damage == Was.Record.Damage);
			TestTrue(TEXT("build"), R.Build == Was.Build);
			TestFalse(TEXT("created"), R.Created.IsEmpty());
		}
		FRobotProfile Cyrillic;
		FRobotGarage::Create(D, Cyrillic, 0, TEXT("\x0421\x0442\x0430\x043B\x044C\x043D\x043E\x0439"));
		TestTrue(TEXT("save a Cyrillic name"), FRobotProfileStore::Save(Base / TEXT("cyrillic"), Cyrillic));
		FRobotProfile C;
		TestTrue(TEXT("a Cyrillic name reads back as typed"), FRobotProfileStore::Load(Base / TEXT("cyrillic"), C) == ERobotProfileLoad::Loaded && C.Garage.Num() == 1 && C.Garage[0].Name == TEXT("\x0421\x0442\x0430\x043B\x044C\x043D\x043E\x0439"));
	}
	{
		// a hand-edited garage: what can be repaired is, unknown fields are kept, a counter that lags is caught up
		FRobotProfile E;
		bool bMigrated = true;
		const FString Edited = FString::Printf(TEXT("{\"version\":%d,\"garageNext\":1,\"garage\":[{\"id\":\"r7\",\"name\":\"Ace\",\"preset\":\"%s\",\"record\":{\"matches\":2,\"wins\":9,\"kills\":-1},\"build\":[\"mod:x\",5],\"decal\":\"skull\"},")
			TEXT("{\"id\":\"r7\",\"preset\":\"dup\"},{\"name\":\"no id\",\"preset\":\"p\"},7]}"), FRobotProfile::CurrentVersion, *FRobotGarage::PresetKey(D, 1));
		TestTrue(TEXT("readable"), FRobotProfile::FromJson(Edited, E, &bMigrated));
		TestFalse(TEXT("current version"), bMigrated);
		TestEqual(TEXT("robots without an id, and a second r7, are dropped"), E.Garage.Num(), 1);
		if (E.Garage.Num() == 1)
		{
			TestTrue(TEXT("wins never above matches, no negative kills"), E.Garage[0].Record.Wins == 2 && E.Garage[0].Record.Kills == 0);
			TestTrue(TEXT("steps of the wrong type dropped"), E.Garage[0].Build.Num() == 1);
			TestTrue(TEXT("unknown robot fields are kept"), E.ToJson().Contains(TEXT("\"decal\"")));
			TestEqual(TEXT("found by its preset"), FRobotGarage::PresetIndex(D, E.Garage[0].Preset, E.Garage[0].Frame, E.Garage[0].Legs), 1);
		}
		TestEqual(TEXT("ids in use are never handed out again"), E.GarageNext, 8);
	}

	// ---- garage and bot campaign share one profile without replacing each other's state ----
	{
		const FString Dir = Base / TEXT("campaign-and-garage");
		FRobotProfile Both;
		const FString Id = FRobotGarage::Create(D, Both, 0, TEXT("Together"));
		TestFalse(TEXT("a garage robot exists beside the campaign"), Id.IsEmpty());
		TestTrue(TEXT("a campaign starts beside the garage"), FRobotCampaign::StartRun(D, Both, 0, TEXT("Duelist"), TEXT("2026-12-04T12:00:00.000Z")));
		const TMap<FString, int32> Records = Both.Campaigns;
		TestTrue(TEXT("save the garage and campaign together"), FRobotProfileStore::Save(Dir, Both));
		FRobotProfile Loaded;
		TestTrue(TEXT("the combined profile loads without another migration"), FRobotProfileStore::Load(Dir, Loaded) == ERobotProfileLoad::Loaded);
		FRobotCampaignRun Run;
		TestTrue(TEXT("the campaign run survives the garage save"), FRobotCampaign::Read(D, Loaded, Run) && Run.Preset == TEXT("Duelist") && Run.Won == 0);
		TestTrue(TEXT("campaign records survive the garage save"), Loaded.Campaigns.OrderIndependentCompareEqual(Records));
		TestTrue(TEXT("the garage and its next id survive the campaign save"), Loaded.Garage.Num() == 1 && Loaded.Garage[0].Id == Id && Loaded.Garage[0].Name == TEXT("Together") && Loaded.GarageNext == Both.GarageNext);
		TestTrue(TEXT("a garage rename still works during a campaign"), FRobotGarage::Rename(D, Loaded, Id, TEXT("Renamed")));
		TestTrue(TEXT("abandoning the campaign succeeds"), FRobotCampaign::Abandon(D, Loaded, false));
		TestTrue(TEXT("save after the campaign ends"), FRobotProfileStore::Save(Dir, Loaded));
		FRobotProfile Ended;
		TestTrue(TEXT("reload after the campaign ends"), FRobotProfileStore::Load(Dir, Ended) == ERobotProfileLoad::Loaded);
		TestFalse(TEXT("the abandoned run is gone"), Ended.CampaignRun.IsValid());
		TestTrue(TEXT("the renamed garage robot remains after the run ends"), Ended.Garage.Num() == 1 && Ended.Garage[0].Id == Id && Ended.Garage[0].Name == TEXT("Renamed"));
	}

	// ---- a version 1 profile migrates and keeps every cosmetic it wore ----
	{
		const FString Dir = Base / TEXT("v1");
		const FString Paint = FRobotCosmetics::SlotKey(TEXT("paint"), Lo0.Chassis);
		const FString Old = FString::Printf(TEXT("{\"version\":1,\"experience\":1200,\"cosmetics\":{\"%s\":\"%s\",\"banner\":\"%s\",\"decal\":\"skull\"},\"unlocked\":[\"x\"]}"), *Paint, *FreePaint->Id, *FreeBanner->Id);
		TestTrue(TEXT("write a version 1 file"), FFileHelper::SaveStringToFile(Old, *(Dir / TEXT("profile.json")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM));
		FRobotProfile M;
		TestTrue(TEXT("version 1 migrates"), FRobotProfileStore::Load(Dir, M) == ERobotProfileLoad::Migrated);
		TestEqual(TEXT("to the current version"), M.Version, FRobotProfile::CurrentVersion);
		TestTrue(TEXT("every cosmetic slot kept, unknown ones too"), M.Cosmetics.Num() == 3 && M.Cosmetics.FindRef(Paint) == FreePaint->Id && M.Cosmetics.FindRef(TEXT("banner")) == FreeBanner->Id && M.Cosmetics.FindRef(TEXT("decal")) == TEXT("skull"));
		TestTrue(TEXT("and still worn by a preset robot"), FRobotGarage::Worn(D, M, FString(), Store).FindRef(Paint) == FreePaint->Id);
		TestTrue(TEXT("an empty garage"), M.Garage.Num() == 0 && M.GarageNext == 1);
		TestEqual(TEXT("experience kept"), M.Experience, 1200LL);
		const FString NewRobot = FRobotGarage::Create(D, M, 0, TEXT("First"));
		TestEqual(TEXT("the first garage robot wears what the pilot wore on its frame"), M.Garage.Num() == 1 ? M.Garage[0].Look.FindRef(Paint) : FString(), FreePaint->Id);
		TestTrue(TEXT("rewritten as the current version"), FRobotProfileStore::Save(Dir, M));
		FRobotProfile Again;
		TestTrue(TEXT("and read again as it is"), FRobotProfileStore::Load(Dir, Again) == ERobotProfileLoad::Loaded && Again.Cosmetics.Num() == 3 && FRobotGarage::Find(Again, NewRobot) != INDEX_NONE);
	}
	FM.DeleteDirectory(*Base, false, true);

	// ---- the boundary (#130): code that decides a fight never reads the garage or the profile ----
	{
		const FString Src = FPaths::GameSourceDir() / TEXT("RobotDuel");
		const TCHAR* Combat[] = { TEXT("Private/RobotCombat.cpp"), TEXT("Private/RobotDamage.cpp"), TEXT("Private/RobotWar.cpp"), TEXT("Private/RobotWarAI.cpp"),
			TEXT("Private/RobotAIController.cpp"), TEXT("Private/RobotProjectile.cpp"), TEXT("Private/RobotPawn.cpp"), TEXT("Private/RobotBallistics.cpp"),
			TEXT("Private/RobotWeaponThermal.cpp"), TEXT("Private/RobotModules.cpp"), TEXT("Private/RobotPerks.cpp"), TEXT("Private/RobotSimulation.cpp"),
			TEXT("Private/RobotOpeningLoadout.cpp"), TEXT("Private/RobotTeamBrain.cpp"), TEXT("Private/RobotSuperActors.cpp") };
		const TCHAR* Forbidden[] = { TEXT("RobotProfile.h"), TEXT("URobotProfileSubsystem"), TEXT("FRobotGarage::"), TEXT("GaragePicks"), TEXT("PlayerGarage") };
		int32 Read = 0;
		for (const TCHAR* File : Combat)
		{
			FString Text;
			if (!FFileHelper::LoadFileToString(Text, *(Src / File))) continue;
			++Read;
			for (const TCHAR* Word : Forbidden)
				TestFalse(*FString::Printf(TEXT("%s does not reach %s"), File, Word), Text.Contains(Word));
		}
		if (Read == 0) AddWarning(TEXT("source files not found next to the project: boundary not checked"));
	}
	return true;
}
#endif
