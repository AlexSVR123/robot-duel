#include "RobotDuelData.h"
#include "RobotCampaign.h"
#include "RobotContracts.h"
#include "RobotOnline.h"

#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "JsonObjectConverter.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

DEFINE_LOG_CATEGORY_STATIC(LogRobotData, Log, All);

float URobotDuelDataSubsystem::WeaponDps(const FWeaponDef& W)
{
	return W.Damage * FMath::Max(1, W.Pellets) * FMath::Max(1, W.Salvo) * W.FireRate;
}

// Balance (docs/BALANCE.md): each fusion keeps only part of the direct damage gain the fusion tree gives it over its stronger
// input, so a fused gun is a step up rather than a doubling. ReloadData runs this once, so the shop, codex, AI and combat all
// see the same numbers. Guns go tier by tier, so a tier II gun is compared with its already scaled tier I inputs.
void URobotDuelDataSubsystem::CompressFusionGains(FRobotDuelData& D)
{
	const FFusionRules& F = D.FusionRules;
	if (F.GainKeep >= 1.f && F.GainKeepHeavy >= 1.f) return;
	TMap<FString, float> Old;
	TArray<FString> Order;
	for (TPair<FString, FWeaponDef>& P : D.Weapons)
	{
		Old.Add(P.Key, WeaponDps(P.Value));
		// the MK rate stays decided by the authored damage, not by the compressed one
		P.Value.AuthoredLowDps = Old[P.Key] <= D.Upgrades.LowDps ? 1 : 0;
		if (P.Value.FuseTier > 0) Order.Add(P.Key);
	}
	Order.Sort([&D](const FString& A, const FString& B)
	{
		const int32 TA = D.Weapons[A].FuseTier, TB = D.Weapons[B].FuseTier;
		return TA != TB ? TA < TB : A < B;
	});
	int32 Scaled = 0;
	for (const FString& Id : Order)
	{
		FWeaponDef& W = D.Weapons[Id];
		const float Keep = FMath::Clamp(F.HeavyKinds.Contains(W.Kind) ? F.GainKeepHeavy : F.GainKeep, 0.f, 1.f);
		float Want = 0.f;
		for (const FFusionRecipe& R : D.Fusions)
		{
			const FWeaponDef* A = R.Result == Id ? D.Weapons.Find(R.A) : nullptr;
			const FWeaponDef* B = A ? D.Weapons.Find(R.B) : nullptr;
			if (!B) continue;
			if (A->FuseTier >= W.FuseTier || B->FuseTier >= W.FuseTier)
			{
				UE_LOG(LogRobotData, Warning, TEXT("Fusion %s + %s -> %s: an input is not of a lower tier; left out of the compression"), *R.A, *R.B, *Id);
				continue;
			}
			const float OldIn = FMath::Max(Old[R.A], Old[R.B]), NewIn = FMath::Max(WeaponDps(*A), WeaponDps(*B));
			if (OldIn <= 0.f) continue;
			Want = FMath::Max(Want, NewIn * FMath::Max(F.MinGain, 1.f + (Old[Id] / OldIn - 1.f) * Keep));
			// a fused gun starts one MK below its inputs (FusedLevel) and may grow more slowly per MK than a low-DPS input:
			// at every level it must still match the stronger input
			for (int32 Level = 1; Level <= D.Upgrades.MaxLevel; ++Level)
			{
				FItemState In, Out;
				In.Level = Level;
				Out.Level = FusedLevel(D, Level, Level);
				const float InAtLevel = FMath::Max(WeaponDps(*A) * WeaponDamageMult(D, *A, In), WeaponDps(*B) * WeaponDamageMult(D, *B, In));
				Want = FMath::Max(Want, InAtLevel / FMath::Max(.01f, WeaponDamageMult(D, W, Out)));
			}
		}
		if (Want <= 0.f || Old[Id] <= 0.f) continue;
		// usually below 1; above 1 only where the authored gun misses the MinGain floor, which keeps the promise
		const float S = Want / Old[Id];
		if (S > 1.f) UE_LOG(LogRobotData, Log, TEXT("Fusion %s raised x%.2f to stay %.0f%% above its inputs"), *Id, S, (F.MinGain - 1.f) * 100.f);
		W.Damage *= S; W.Burn.Dps *= S; W.Incend.Dps *= S; W.Cluster.Damage *= S;
		W.Heat *= FMath::Pow(S, F.HeatFollow);
		++Scaled;
	}
	UE_LOG(LogRobotData, Log, TEXT("Fusion gains compressed for %d guns (keep %.2f, heavy %.2f, floor %.2f)"), Scaled, F.GainKeep, F.GainKeepHeavy, F.MinGain);
}
void URobotDuelDataSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	ReloadData();
}

bool URobotDuelDataSubsystem::ReloadData()
{
	const FString Path = FPaths::ProjectContentDir() / TEXT("Data/RobotDuelData.json");
	FString Json;
	if (!FFileHelper::LoadFileToString(Json, *Path))
	{
		UE_LOG(LogRobotData, Error, TEXT("Could not read %s"), *Path);
		bLoaded = false;
		return false;
	}
	FRobotDuelData Fresh;
	if (!FJsonObjectConverter::JsonObjectStringToUStruct(Json, &Fresh, 0, 0))
	{
		UE_LOG(LogRobotData, Error, TEXT("Could not parse %s"), *Path);
		bLoaded = false;
		return false;
	}
	Data = MoveTemp(Fresh);
	MovementBaseline.Capture(Data);
	FRobotMovementPace::Load();
	MovementBaseline.Apply(Data, FRobotMovementPace::ForWorld(GetWorld()));
	CompressFusionGains(Data);
	LoadCosmeticPacks(Data, FPaths::ProjectContentDir() / TEXT("Data/Cosmetics"));
	Data.CityMap = MakeCityMap(Data);
	Data.VillageMap = MakeVillageMap(Data);
	Data.WinterMap = MakeWinterMap(Data);
	Data.DesertMap = MakeDesertMap(Data);
	Data.TropicalMap = MakeTropicalMap(Data);
	Data.MarsMap = MakeMarsMap(Data);
	bLoaded = true;
	if (FString Why; !FRobotContracts::Validate(Data, &Why)) UE_LOG(LogRobotData, Warning, TEXT("Contracts data: %s"), *Why);
	if (FString Why; !FRobotCampaign::Validate(Data, &Why)) UE_LOG(LogRobotData, Warning, TEXT("Campaign data: %s"), *Why);
	UE_LOG(LogRobotData, Log, TEXT("Robot Duel data v%d: %d frames, %d legs, %d weapons, %d modules, %d fusions"),
		Data.Version, Data.Chassis.Num(), Data.Legs.Num(), Data.Weapons.Num(), Data.Modules.Num(), Data.Fusions.Num());
	return true;
}

int32 URobotDuelDataSubsystem::LoadCosmeticPacks(FRobotDuelData& Data, const FString& Folder)
{
	// One file per pack, so a new pack is a new file and no code. A pack's items can only be worn when Steam reports
	// its add-on as owned (RobotCosmetics.h), whatever the file says about how they unlock.
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *(Folder / TEXT("*.json")), true, false);
	Files.Sort();
	int32 Loaded = 0;
	for (const FString& File : Files)
	{
		FString Json;
		FCosmeticPack Pack;
		if (!FFileHelper::LoadFileToString(Json, *(Folder / File)) || !FJsonObjectConverter::JsonObjectStringToUStruct(Json, &Pack, 0, 0) || Pack.Id.IsEmpty())
		{
			UE_LOG(LogRobotData, Warning, TEXT("Cosmetic pack %s could not be read"), *File);
			continue;
		}
		if (Data.Cosmetics.Packs.ContainsByPredicate([&](const FCosmeticPack& P) { return P.Id == Pack.Id; }))
		{
			UE_LOG(LogRobotData, Warning, TEXT("Cosmetic pack %s repeats the pack id %s"), *File, *Pack.Id);
			continue;
		}
		for (FCosmeticItem& Item : Pack.Items)
		{
			Item.Pack = Pack.Id;
			Item.Unlock = FCosmeticUnlock();
			Item.Unlock.Type = TEXT("pack");
			Item.Unlock.Key = Pack.Id;
			if (Item.Id.IsEmpty() || Data.Cosmetics.Items.ContainsByPredicate([&](const FCosmeticItem& I) { return I.Id == Item.Id; }))
			{
				UE_LOG(LogRobotData, Warning, TEXT("Cosmetic pack %s: item id '%s' is empty or already used"), *File, *Item.Id);
				continue;
			}
			Data.Cosmetics.Items.Add(Item);
		}
		Data.Cosmetics.Packs.Add(MoveTemp(Pack));
		++Loaded;
	}
	return Loaded;
}

URobotDuelDataSubsystem* URobotDuelDataSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	const UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	auto* Subsystem = GI ? GI->GetSubsystem<URobotDuelDataSubsystem>() : nullptr;
	if (Subsystem && Subsystem->bLoaded) Subsystem->RefreshMovementPace(World);
	return Subsystem;
}

void URobotDuelDataSubsystem::RefreshMovementPace(const UWorld* World)
{
	const float Percent = FRobotMovementPace::ForWorld(World);
	if (Data.MovementPacePercent != Percent) MovementBaseline.Apply(Data, Percent);
	if (World && World->GetNetMode() != NM_Client) if (auto* GS = ARobotNetGameState::Get(World); GS && GS->MovementPacePercent != Percent)
	{
		GS->MovementPacePercent = Percent;
		GS->ForceNetUpdate();
	}
}

const FRobotDuelData& URobotDuelDataSubsystem::D(const UObject* WorldContext)
{
	URobotDuelDataSubsystem* S = Get(WorldContext);
	check(S);
	return S->Data;
}

float URobotDuelDataSubsystem::ItemMult(const FRobotDuelData& Data, const FItemState& S)
{
	const int32 G = FMath::Clamp(S.Grade, 0, FMath::Max(0, Data.Grades.Num() - 1));
	const float GM = Data.Grades.IsValidIndex(G) ? Data.Grades[G].StatMult : 1.f;
	return GM * (1.f + Data.Upgrades.StatPerLevel * S.Level);
}

bool URobotDuelDataSubsystem::IsLowDps(const FRobotDuelData& Data, const FWeaponDef& Def)
{
	if (Def.AuthoredLowDps >= 0) return Def.AuthoredLowDps > 0; // set at load when the fusion compression is on
	return WeaponDps(Def) <= Data.Upgrades.LowDps;
}

float URobotDuelDataSubsystem::WeaponDamageMult(const FRobotDuelData& Data, const FWeaponDef& Def, const FItemState& S)
{
	if (!IsLowDps(Data, Def)) return ItemMult(Data, S);
	const int32 G = FMath::Clamp(S.Grade, 0, FMath::Max(0, Data.Grades.Num() - 1));
	const float GM = Data.Grades.IsValidIndex(G) ? Data.Grades[G].StatMult : 1.f;
	return GM * (1.f + Data.Upgrades.LowDpsPerLevel * S.Level);
}

float URobotDuelDataSubsystem::ItemWeightMult(const FRobotDuelData& Data, const FItemState& S)
{
	const int32 G = FMath::Clamp(S.Grade, 0, FMath::Max(0, Data.Grades.Num() - 1));
	return Data.Grades.IsValidIndex(G) ? Data.Grades[G].WeightMult : 1.f;
}

int32 URobotDuelDataSubsystem::TileCount(const FRobotDuelData& Data, const FRobotLoadout& Lo)
{
	const FArmorKitDef* Ar = Data.Armor.Find(Lo.Armor);
	const FChassisDef* Ch = Data.Chassis.Find(Lo.Chassis);
	if (!Ar || !Ch || !Ar->bHasTile) return 0;
	// core: front grid + 8 flank + 4 back + 2 roof + 2 pelvis; 2 cockpit cheeks; 4 per arm; legs: 5 per leg (4 per hover pod, 2 per strider leg, 4 per feline side)
	const int32 LegTiles = Lo.Legs == TEXT("hover") ? 8 : Lo.Legs == TEXT("strider") ? 4 : Lo.Legs == TEXT("paws") ? 8 : 10;
	return Ch->PlateCols * Ch->PlateRows + 16 + 2 + 8 + LegTiles;
}

FArmorResult URobotDuelDataSubsystem::ResolveArmor(const FRulesDef& R, float Raw, float Pen, float Armor, float Cos)
{
	const float A = Cos >= 0.f ? Armor / FMath::Max(Cos, R.SlopeMinCos) : Armor;
	const float Eff = FMath::Max(0.f, A - Pen);
	FArmorResult Res;
	Res.Dmg = Raw * R.ArmorK / (R.ArmorK + Eff);
	return Res;
}

float URobotDuelDataSubsystem::RicochetChance(const FRulesDef& R, float Surf, float Round, float Cos, float Pen, float Armor)
{
	const FRicochetRules& Q = R.Ricochet;
	const float Th = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(Cos, 0.f, 1.f)));
	if (Surf <= 0.f || Round <= 0.f || Th <= Q.MinAngle) return 0.f;
	const float Af = FMath::Pow((Th - Q.MinAngle) / (90.f - Q.MinAngle), Q.Curve);
	const float Pf = FMath::Clamp(1.2f - Pen / (Armor + 15.f), 0.15f, 1.f);
	return FMath::Min(Q.MaxChance, Surf * Round * Af * Pf);
}

static float HalfBonus(float M) { return 1.f + (M - 1.f) * 0.5f; } // locomotion and reactor power gain half of the grade bonus

FRobotStats URobotDuelDataSubsystem::ComputeStats(const FRobotDuelData& Data, const FRobotLoadout& Lo, const FItemStateFn& GetState)
{
	FRobotStats St;
	const FChassisDef* Ch = Data.Chassis.Find(Lo.Chassis);
	const FLegsDef* Lg = Data.Legs.Find(Lo.Legs);
	const FReactorDef* Rc = Data.Reactors.Find(Lo.Reactor);
	const FArmorKitDef* Ar = Data.Armor.Find(Lo.Armor);
	if (!Ch || !Lg || !Rc || !Ar)
	{
		UE_LOG(LogRobotData, Warning, TEXT("Bad loadout %s/%s/%s/%s"), *Lo.Chassis, *Lo.Legs, *Lo.Reactor, *Lo.Armor);
		return St;
	}
	const FRulesDef& R = Data.Rules;
	const FItemState SC = GetState(TEXT("chassis"), Lo.Chassis), SL = GetState(TEXT("legs"), Lo.Legs);
	const FItemState SR = GetState(TEXT("reactors"), Lo.Reactor), SA = GetState(TEXT("armor"), Lo.Armor);
	const float MC = ItemMult(Data, SC), ML = ItemMult(Data, SL), MR = ItemMult(Data, SR), MA = ItemMult(Data, SA);

	// modules: one per socket, each at its MK level
	float ModuleWeight = 0.f;
	for (int32 i = 0; i < Lo.Modules.Num() && i < Ch->Sockets; ++i)
	{
		const FString& Id = Lo.Modules[i];
		const FModuleDef* M = Data.Modules.Find(Id);
		if (!M || M->Mk.Num() == 0 || St.Mod(*Id)) continue;
		FFittedModule F;
		F.Id = Id;
		F.Mk = FMath::Clamp(GetState(TEXT("modules"), Id).Mk, 1, FMath::Min(Data.Upgrades.MaxMk, M->Mk.Num()));
		F.Weight = M->Weight;
		F.S = M->Mk[F.Mk - 1];
		ModuleWeight += F.Weight;
		St.Modules.Add(F);
	}
	const FFittedModule* AP = St.Mod(TEXT("apRounds"));
	const FFittedModule* Coolant = St.Mod(TEXT("coolant"));
	const FFittedModule* Deflector = St.Mod(TEXT("deflector"));

	float WeaponWeight = 0.f;
	for (const FString& Slot : Ch->Slots)
	{
		const FString* Id = Lo.Weapons.Find(Slot);
		const FWeaponDef* Def = Id ? Data.Weapons.Find(*Id) : nullptr;
		if (!Def) continue;
		const FItemState S = GetState(TEXT("weapons"), *Id);
		const float M = ItemMult(Data, S);
		FFittedWeapon W;
		W.Slot = Slot; W.Id = *Id; W.Def = *Def; W.Mult = M;
		W.Weight = Def->Weight * ItemWeightMult(Data, S);
		W.Damage = Def->Damage * WeaponDamageMult(Data, *Def, S); // low-DPS guns gain +10% per MK instead of +4%
		W.Hp = Def->Hp * M;
		W.Pen = Def->Pen + ((AP && (Def->Kind == TEXT("bullet") || Def->IsSplashy())) ? AP->S.Pen : 0.f);
		W.Grade = S.Grade; W.Level = S.Level;
		WeaponWeight += W.Weight;
		St.Weapons.Add(W);
	}

	const float Payload = Rc->Weight * ItemWeightMult(Data, SR) + Ar->Weight * ItemWeightMult(Data, SA) + WeaponWeight + ModuleWeight;
	const float Capacity = Ch->Payload * MC + Lg->PayloadBonus;
	const float Frame = Ch->Weight * ItemWeightMult(Data, SC) + Lg->Weight * ItemWeightMult(Data, SL);
	const float Load = Payload / FMath::Max(1.f, Capacity), L = FMath::Min(Load, 1.2f);
	const FLoadPenalty& P = R.LoadPenalty;
	const float Power = Rc->Power * HalfBonus(MR);
	const float ArmorAdd = Ar->Armor * MA;
	const float Defl = Deflector ? Deflector->S.Ric : 0.f;

	St.Mass = Frame + Payload; St.PayloadUsed = Payload; St.Capacity = Capacity; St.Load = Load; St.bOverloaded = Load > 1.0001f;
	St.Speed = Lg->Speed * HalfBonus(ML) * Ch->SpeedMult * Power * (1.f - P.Speed * L);
	St.Accel = Lg->Accel * HalfBonus(ML) * Ch->Maneuver * Power * (1.f - P.Accel * L);
	St.Turn = Lg->Turn * HalfBonus(ML) * Ch->Maneuver * (1.f - P.Turn * L);
	St.TwistRate = Ch->TwistRate; St.TwistLimit = Ch->TwistLimit;
	St.Hp.Cockpit = Ch->Hp.Cockpit * MC; St.Hp.Torso = Ch->Hp.Torso * MC; St.Hp.Arm = Ch->Hp.Arm * MC;
	St.Hp.Leg = Ch->Hp.Leg * MC * Lg->HpMult * HalfBonus(ML);
	St.Armor.Cockpit = Ch->Armor.Cockpit * MC + ArmorAdd; St.Armor.Torso = Ch->Armor.Torso * MC + ArmorAdd;
	St.Armor.Arm = Ch->Armor.Arm * MC + ArmorAdd; St.Armor.Leg = FMath::Max(0.f, Ch->Armor.Leg * MC + ArmorAdd + Lg->ArmorBonus);
	St.WeaponArmor = St.Armor.Arm * R.WeaponArmorShare;
	St.HeatCap = Rc->HeatCap * MR;
	St.Cooling = Rc->Cooling * MR * (Coolant ? Coolant->S.Cooling : 1.f);
	St.PilotHp = Data.Pilot.Hp;
	St.Tiles = TileCount(Data, Lo);
	if (Ar->bHasTile)
	{
		St.bHasTile = true;
		St.TileHp = Ar->Tile.Hp * MA;
		St.TileArmor = Ar->Tile.Armor * MA;
		St.TileRic = FMath::Min(0.95f, Ar->Tile.Ricochet * MA + Defl);
		St.TileHpTotal = St.TileHp * (St.Tiles + Ch->PlateCols * Ch->PlateRows * (R.FrontPlate.Hp - 1.f));
	}
	St.RicPart = FMath::Min(0.95f, Ch->Ricochet * MC + Defl);

	float RangeSum = 0.f;
	for (const FFittedWeapon& W : St.Weapons)
	{
		St.Dps += W.Damage * W.Def.Pellets * W.Def.Salvo * W.Def.FireRate;
		St.HeatRate += W.Def.Heat * W.Def.FireRate;
		RangeSum += W.Def.Range;
	}
	St.Range = St.Weapons.Num() ? RangeSum / St.Weapons.Num() : 30.f;
	return St;
}

FRobotStats URobotDuelDataSubsystem::ComputeBaseStats(const FRobotLoadout& Lo) const
{
	return ComputeStats(Data, Lo, [](const FString&, const FString&) { return FItemState(); });
}

const FFusionRecipe* URobotDuelDataSubsystem::RecipeFor(const FRobotDuelData& Data, const FString& A, const FString& B)
{
	if (A.IsEmpty() || B.IsEmpty()) return nullptr;
	for (const FFusionRecipe& F : Data.Fusions)
	{
		if ((F.A == A && F.B == B) || (F.A == B && F.B == A)) return &F;
	}
	return nullptr;
}

namespace
{
	int32 GunWorth(const FRobotDuelData& Data, const FString& Id, int32 Depth);

	int32 RecipeCost(const FRobotDuelData& Data, const FFusionRecipe& F, int32 Depth)
	{
		const FWeaponDef* R = Data.Weapons.Find(F.Result);
		const TArray<float>& Rate = Data.FusionRules.CostRate;
		const int32 Tier = R ? FMath::Max(1, R->FuseTier) : 1;
		const float Share = Rate.Num() ? Rate[FMath::Clamp(Tier - 1, 0, Rate.Num() - 1)] : 0.4f;
		const float Worth = GunWorth(Data, F.A, Depth + 1) + GunWorth(Data, F.B, Depth + 1);
		return FMath::Max(50, FMath::RoundToInt(Worth * Share / 50.f) * 50);
	}

	int32 GunWorth(const FRobotDuelData& Data, const FString& Id, int32 Depth)
	{
		const TMap<FString, int32>& P = Data.War.Prices.Weapons;
		if (const int32* V = P.Find(Id)) return *V;
		if (Depth > 6) return 400; // guards a recipe loop in the data
		for (const FFusionRecipe& F : Data.Fusions)
			if (F.Result == Id) return GunWorth(Data, F.A, Depth + 1) + GunWorth(Data, F.B, Depth + 1) + RecipeCost(Data, F, Depth);
		return Id.IsEmpty() ? 0 : 400;
	}
}

int32 URobotDuelDataSubsystem::FusionCost(const FRobotDuelData& Data, const FFusionRecipe& F)
{
	return RecipeCost(Data, F, 0);
}

int32 URobotDuelDataSubsystem::FusedLevel(const FRobotDuelData& Data, int32 LevelA, int32 LevelB)
{
	// in MK terms: floor((MKa + MKb) / 2) - drop, never below MK1
	const int32 Mk = (LevelA + 1 + LevelB + 1) / 2 - Data.FusionRules.MkDrop;
	return FMath::Clamp(Mk - 1, 0, Data.Upgrades.MaxLevel);
}

FString URobotDuelDataSubsystem::TierLabel(int32 Tier)
{
	return Tier == 1 ? TEXT(" I") : Tier == 2 ? TEXT(" II") : Tier >= 3 ? TEXT(" III") : TEXT("");
}

int32 URobotDuelDataSubsystem::WeaponPrice(const FRobotDuelData& Data, const FString& Id)
{
	const TMap<FString, int32>& P = Data.War.Prices.Weapons;
	if (const int32* V = P.Find(Id)) return *V;
	for (const FFusionRecipe& F : Data.Fusions) if (F.Result == Id) return GunWorth(Data, Id, 0);
	return 0;
}

FLinearColor URobotDuelDataSubsystem::HexColor(const FString& Hex, const FLinearColor& Fallback)
{
	if (Hex.Len() < 4) return Fallback;
	FString H = Hex;
	H.RemoveFromStart(TEXT("#"));
	if (H.Len() == 3) H = FString::Printf(TEXT("%c%c%c%c%c%c"), H[0], H[0], H[1], H[1], H[2], H[2]);
	return FLinearColor(FColor::FromHex(H));
}
