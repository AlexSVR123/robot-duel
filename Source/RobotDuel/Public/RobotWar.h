// Salvage war: the rules of the prototype's big-map mode, ported to Unreal.
//   - Both sides start with a Salvage MG on their frame and earn credits: a trickle anywhere, more in the
//     three rings round the centre (Core 16/s, Inner 9/s, Outer 5/s), plus a share of the damage dealt.
//   - Two shops under blue domes: buy guns for any slot, passive modules and their MK upgrades, fuse the two
//     hand guns, full repair. Nobody can shoot or be hurt inside a dome, and there is no income there.
//   - Supply drops parachute down near the centre: first robot over the crate takes the credits.
//   - Salvage: guns and limbs that fall off robots, and scrap piles round the outer ring, can be picked up by
//     a robot with the same part. Every 3 raise that part or gun one MK (the "1/3" progress), up to MK6.
//   - Home base repairs for free. The base hangar hires extra AI robots (opens at first blood or 2:30),
//     at most 2 per side, each hire dearer than the last.
//   - A kill scores a point and pays a bounty that grows with what the loser's robot was worth; the loser
//     respawns at its base. First to the kill target wins, or the most kills when time runs out.
//   - The AI farms the centre, shops along a plan (aiming for a fusion pair), grabs drops and salvage, goes
//     home to repair when it is losing a fight, hires robots when behind, and hired robots fight as a squad
//     (rush / gather / push, focus fire, escort the player).
//   - A perk round every perkEvery seconds (MK1, then MK2, then MK3): 1 of 3 modules kept for the rest of the war,
//     no socket needed. The fight goes on while you pick (1 / 2 / 3); skipping pays credits.
//   - The shop sells every module: passive ones, drones, the energy shield, smoke launcher and point defence.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "RobotDuelTypes.h"
#include "RobotDuelData.h"
#include "RobotWar.generated.h"

class ARobotPawn;
class ARobotWarAI;
class ARobotDuelGameMode;
class UStaticMeshComponent;
class UMaterialInterface;
class ARobotNetGameState;

enum class EWarItem : uint8 { Weapon, Module, Mk, Fuse, Fix };

/** Something the shop sells. */
struct FWarItem
{
	EWarItem T = EWarItem::Fix;
	FString Slot;
	FString Id;
	static FWarItem Gun(const FString& Slot, const FString& Id) { FWarItem I; I.T = EWarItem::Weapon; I.Slot = Slot; I.Id = Id; return I; }
	static FWarItem Mod(const FString& Id) { FWarItem I; I.T = EWarItem::Module; I.Id = Id; return I; }
	static FWarItem MkUp(const FString& Id) { FWarItem I; I.T = EWarItem::Mk; I.Id = Id; return I; }
	static FWarItem Fuse() { FWarItem I; I.T = EWarItem::Fuse; return I; }
	/** Shop assembly in one hand; Id carries a validated recipe index over the existing shop RPC. */
	static FWarItem Assemble(const FString& Hand, int32 Recipe) { FWarItem I; I.T=EWarItem::Fuse; I.Slot=Hand; I.Id=TEXT("f:")+FString::FromInt(Recipe); return I; }
	static FWarItem Fix() { FWarItem I; I.T = EWarItem::Fix; return I; }
};

/** What buying an item would do. */
struct FWarQuote
{
	bool bOk = false;
	/** Not enough credits (but otherwise possible). */
	bool bShort = false;
	int32 Cost = 0;
	FString Why;
	FRobotLoadout Lo;
	TMap<FString, int32> Mk;
	bool bFix = false;
	/** A fusion sets the merged gun's MK: weapon id and level (MK - 1), or -1. */
	FString LevelId;
	int32 Level = -1;
	/** Single-hand assembly bill; no weapon in another hand is consumed. */
	bool bAssembly = false;
	int32 PartsCost = 0, RecipesCost = 0;
	FString ReusedIngredient;
};

struct FWarPurchaseNotice
{
	FString Text;
	FString IconId;
	bool bModule = false;
	double AtReal = 0.;
	/** Hold long enough to read, then fade using real time even in slow motion. */
	float Opacity(double Now) const { return FMath::Clamp(float((7. - (Now - AtReal)) / 3.), 0.f, 1.f); }
};

/** One robot's persistent economy, independent of its teammates. */
struct FWarSide
{
	FRobotLoadout Lo;
	/** module MK bought here */
	TMap<FString, int32> Mk;
	float Credits = 0.f, Earned = 0.f, LastDmg = 0.f, Rate = 0.f;
	int32 Kills = 0, Hired = 0;
	TArray<FWarItem> Plan;
	bool bPlanMade = false;
	/** Authority-only: a non-human original pilot gets one bounded preparation shop visit. */
	bool bOpeningBought = false;
	float ShopCd = 0.f;
	/** salvage pieces collected toward the next MK, by key ("w:mg", "arm:brawler", "leg:walker") */
	TMap<FString, int32> Salv;
	/** gun level from salvage */
	TMap<FString, int32> Wl;
	/** arm / leg MK from salvage */
	TMap<FString, int32> Pmk;
	float RespawnAt = -1.f;
	/** War simulation time; persists through purchases but is refreshed only by spawning. */
	float SpawnBoostUntil=-1.f,SpawnGraceUntil=-1.f;
	FString Skill = TEXT("normal");
	/** perk modules taken in perk rounds (id, MK): kept through respawns */
	TArray<TPair<FString, int32>> Perks;
	int32 LastDrones = 0;
	TArray<FWarPurchaseNotice> Purchases;
	/** A gear step this economy's items never fall below (grade, gun level, module MK). Only the bots' side of a bot
	 *  campaign fight has one (RobotCampaign.h); every other war leaves it at Common +0 MK1, which changes nothing. */
	FItemState Gear;
};

struct FWarOffer
{
	FString Name, Tier;
	FRobotLoadout Lo;
	int32 Price = 0;
	float Power = -1.f;
	float Dps = 0.f, Core = 0.f;
};

/** A glowing marker (salvage, scrap, drop): components owned by the war actor. */
struct FWarMarker
{
	TArray<TWeakObjectPtr<UStaticMeshComponent>> Comps;
	/** offset of each piece from the marker's base point (cm) */
	TArray<FVector> Off;
	/** glowing pieces get their brightness through Custom Primitive Data */
	TArray<bool> bGlow;
	FLinearColor Color = FLinearColor::White;
};

struct FWarLoot
{
	TArray<FString> Keys;
	/** world cm, on the ground */
	FVector Pos = FVector::ZeroVector;
	float T = 0.f;
	bool bField = false;
	bool bAlive = true;
	FWarMarker M;
};

struct FWarDropCrate
{
	FVector2D P = FVector2D::ZeroVector;
	float T = 0.f;
	bool bLanded = false;
	float Value = 0.f;
	FWarMarker M;
};

enum class ESquadState : uint8 { Rush, Gather, Push, Escort };

struct FWarSquad
{
	ESquadState State = ESquadState::Rush;
	float T0 = 0.f;
	int32 N = 0;
	TArray<TWeakObjectPtr<ARobotPawn>> Mem;
	TWeakObjectPtr<ARobotPawn> Lead;
	FVector2D C = FVector2D::ZeroVector, Rally = FVector2D::ZeroVector;
	TWeakObjectPtr<ARobotPawn> Target;
	/** m */
	float Td = 1e9f;
	float Tp = 0.f;
};

/** Where a squad member should go and whom it should shoot. */
struct FSquadOrder
{
	TOptional<FVector2D> Goal;
	TWeakObjectPtr<ARobotPawn> T;
	float Wave = 0.f;
};

UCLASS()
class ROBOTDUEL_API ARobotWar : public AActor
{
	GENERATED_BODY()
public:
	ARobotWar();
	virtual void Tick(float Dt) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	static ARobotWar* Find(const UObject* WorldContext);

	/** Set before Begin, offline and only by a bot campaign fight (RobotCampaign.h): the economy the local player's robot
	 *  starts with instead of a fresh participant (what the last fight of the run left it), and the gear step every
	 *  robot a side starts the war with gets (the bots' side only). Unset in every other war. */
	TOptional<FWarSide> CarriedStart;
	FItemState StartGear[2];
	/** Set up both sides. Robots are spawned by Begin (they replace GM->Robots). */
	void Begin(ARobotDuelGameMode* InGM, bool bInWatch, const FRobotLoadout& FrameA, const FRobotLoadout& FrameB, const FString& SkillA, const FString& SkillB, const FString& NameA, const FString& NameB, const TArray<FRobotLoadout>* IndividualFrames = nullptr);
	/** A robot is down (from the combat subsystem). */
	void OnRobotOut(ARobotPawn* R, const FString& Reason);

	// ---- state ----
	FWarSide Sides[2];
	/** Each wing owns its credits, purchases and salvage, including hired robots in other War modes (up to four wings a side in 5 vs 5). */
	FWarSide WingSides[8];
	/** Economy slots in use: 2 commanders + wings (6 in 3 vs 3, 10 in 5 vs 5). */
	static constexpr int32 MaxEconomies = 10;
	bool HasFixedTeams() const;
	int32 EconomyIndex(const ARobotPawn* R) const;
	/** The local human's stable economy slot; -1 when spectating. */
	int32 LocalEconomyIndex() const;
	void InitClientView(ARobotDuelGameMode* InGM);
	void ApplyClientState(const ARobotNetGameState* GS);
	void SetOnlinePilot(int32 Idx, APlayerController* PC, const FString& Name);
	void TakeOverWithAI(ARobotPawn* R);
	float SpawnProtectionRemaining(const ARobotPawn* R) const;
	float SpawnDamageTaken(const ARobotPawn* R) const;
	static float SpawnWeaponMultiplier(const ARobotPawn* R);
	FWarSide& Economy(int32 Idx) { check(Idx >= 0 && Idx < MaxEconomies); return Idx < 2 ? Sides[Idx] : WingSides[Idx - 2]; }
	const FWarSide& Economy(int32 Idx) const { check(Idx >= 0 && Idx < MaxEconomies); return Idx < 2 ? Sides[Idx] : WingSides[Idx - 2]; }
	/** Where a wing stands at its base (offset from Bases[Team], cm): alternating lanes 10 m apart. */
	FVector2D WingOffset(int32 Idx, int32 Team) const;

	// ---- control points (maps whose zones have bCapture) ----
	/** Index into ZoneList() of each control point. */
	TArray<int32> PointZones;
	/** Match-local objective layout, independent of each map's income zones. */
	TArray<FWarZone> SectorZones;
	static constexpr float StartingReserves=400.f;
	float Reserves[2]={StartingReserves,StartingReserves};
	bool bSectorOvertime=false;
	bool IsSectorControl() const;
	float DrainRate(int32 Team) const;
	/** Sector Control: how much faster than normal this side captures and neutralises (1, or UnderdogCapture while it holds fewer beacons than the enemy). */
	float CaptureBoost(int32 Team) const;
	static constexpr float UnderdogCapture=1.5f;
	float BattleProgress() const;
	FVector2D ControlGoal(const ARobotPawn* R) const;
	int32 PointAt(const ARobotPawn* R) const;
	FString PointLetter(int32 P) const { return FString::Chr(TCHAR('A'+P)); }
	bool PointContested(int32 P) const { return PointCount.IsValidIndex(P) && PointCount[P].X>0 && PointCount[P].Y>0; }
	int32 PointCapturer(int32 P) const;
	float CaptureFraction(int32 P) const;
	/** Client draws the same beacon state; it never simulates capture or victory. */
	void RefreshPointVisuals(float Dt);
#if !UE_BUILD_SHIPPING
	friend struct FRobotSectorReview;
#endif
	/** -1 = held by blue ... +1 = held by red; the owner changes at the ends, it is lost when the bar crosses 0. */
	TArray<float> PointProg;
	/** INDEX_NONE (neutral), 0 or 1. */
	TArray<int32> PointOwner;
	/** Robots of each team on the point this frame (for the HUD: both > 0 = contested). */
	TArray<FIntPoint> PointCount;
	/** credits per second every robot of a team earns for each point its team holds */
	static constexpr float PointBonus = 2.5f;
	int32 PointsHeld(int32 Team) const { int32 N = 0; for (int32 O : PointOwner) N += O == Team; return N; }
	bool bWatch = false;
	bool bOver = false;
	float T = 0.f;
	TArray<FWarOffer> Offers;
	TArray<FWarLoot> Loot;
	TArray<FWarDropCrate> Drops;
	/** cm, yaw radians */
	FVector2D Bases[2];
	float BaseYaw[2] = { 0.f, PI };
	TArray<FVector2D> Shops;
	UPROPERTY() TArray<TObjectPtr<ARobotPawn>> Mercs;
	UPROPERTY() TArray<TObjectPtr<ARobotWarAI>> Pilots;
	/** knocked-out robots left on the field for a while */
	UPROPERTY() TArray<TObjectPtr<ARobotPawn>> Wrecks;
	FWarSquad Squads[2];
	bool bHasSquad[2] = { false, false };

	// ---- queries ----
	ARobotPawn* Commander(int32 Idx) const;
	const FWarZone* ZoneAt(const FVector& P) const;
	/** The earning zones of the map in play (the city's road strips, or the war's rings). */
	const TArray<FWarZone>& ZoneList() const;
	/** A random point to farm (cm): a few metres from the centre, or along the best paying strip on the city map. */
	FVector2D FarmPoint(float MinM, float MaxM, int32 Team = INDEX_NONE) const;
	float RateOf(const ARobotPawn* R) const;
	/** nearest shop centre and distance (m) */
	FVector2D NearestShop(const ARobotPawn* R, float& OutDistM) const;
	/** Village service courts belong to their own team; other maps retain neutral circular shops. */
	bool UsesTeamCourtyards() const;
	/** Unreal XY cm. INDEX_NONE checks either court (for loot placement); PadM expands the footprint. */
	bool ShopContains(const FVector2D& PosCm, int32 Team = INDEX_NONE, float PadM = 0.f) const;
	bool IsShopProtected(const ARobotPawn* R) const;
	bool AtBase(const ARobotPawn* R) const;
	/** Only the original countdown, never a respawn or later refit. */
	bool OpeningPurchasePhase() const;
	bool CanUseArmory(const ARobotPawn* R) const;
	bool HangarOpen() const;
	/** Kills to win and the time limit, from the menu's rounds selector. */
	int32 KillTarget() const;
	float TimeLimit() const;
	int32 MercsOut(int32 Team) const;
	int32 RepairCost(const ARobotPawn* R) const;
	FWarQuote Quote(int32 Idx, const FWarItem& Item) const;
	FString ItemName(const FWarItem& Item, int32 Idx = 0) const;
	FWarQuote MercQuote(int32 Team, int32 OfferIdx) const;
	int32 Value(const FWarSide& P) const;
	int32 Bounty(float V) const;
	ARobotPawn* NearestHostile(const ARobotPawn* R, float MaxDM) const;
	float RobotPower(const ARobotPawn* X) const;
	float OwnPower(const ARobotPawn* R) const;
	float OfferPower(FWarOffer& O) const;
	bool Behind(int32 Team) const;
	TOptional<int32> MercGoal(int32 Team) const;
	TOptional<int32> PartnerGoal(int32 Team, bool bAny);
	TOptional<int32> HireNowCost(int32 Team) const;
	bool LootFits(const ARobotPawn* R, const FWarLoot& Q) const;
	bool SalvageFits(const ARobotPawn* R, const FString& Key) const;
	FString LootLabel(const FString& Key) const;
	int32 SalvageLevel(const FWarSide& P, const FString& Key) const;
	/** Pieces toward the next MK for a robot's part / gun key, e.g. 2 of 3. */
	int32 SalvageCount(int32 Team, const FString& Key) const;
	FSquadOrder SquadOrder(const ARobotPawn* R) const;
	float WaveRange(const ARobotPawn* R) const;
	/** The AI side's next shop item (null = nothing left). */
	const FWarItem* NextBuy(int32 Idx, int32* OutCost = nullptr);
	bool IsMerc(const ARobotPawn* R) const { for (const TObjectPtr<ARobotPawn>& M : Mercs) if (M.Get() == R) return true; return false; }

	// ---- actions ----
	FWarQuote Buy(int32 Idx, const FWarItem& Item);
	FWarQuote Hire(int32 Team, int32 OfferIdx);
	/** The AI buys what it can afford at a shop. */
	int32 AiShop(int32 Idx);
	/** Rebuild the commander after a purchase / salvage MK / respawn. */
	ARobotPawn* SwapRobot(int32 Idx, bool bRespawn, bool bFresh = false);

	// ---- the player's shop ----
	bool bShopOpen = false;
	bool bHangar = false;
	/** Toggle with B: the shop inside a dome, the hangar at base or while down. Returns a hint to show when it cannot open. */
	FString ToggleShop();
	void CloseShop() { bShopOpen = false; }
	/** Filled by the HUD each frame: the items behind the shop's buttons. */
	TArray<FWarItem> ShopItems;
	/** The message line under the score (shop hints, respawn timer). */
	FString PlayerHint() const;

	// ---- perk rounds ----
	int32 PerkRound = 0;
	float NextPerk = -1.f;
	void BeginWarPerk();
	void OnPerkPicked(int32 Idx, const FString& Id, int32 Mk);
	void OnPerkSkipped(int32 Idx);

	/** Item state for a side: bought guns common + salvage level, modules at the MK bought here, never below the
	 *  economy's Gear. */
	FItemStateFn StateFn(int32 Idx, const TMap<FString, int32>* MkOver = nullptr) const;

private:
	UPROPERTY() TObjectPtr<ARobotDuelGameMode> GM;
	void Give(int32 Team, float N);
	ARobotPawn* SpawnWing(int32 Idx);
	void PurchaseNotice(int32 Idx, const FString& Text, const FString& IconId = FString(), bool bModule = false);
	ARobotPawn* SpawnPawn(int32 Team, const FRobotLoadout& Lo, const FItemStateFn& Fn, const FString& Name, const FVector2D& XY, float Yaw);
	void ApplySalvage(ARobotPawn* R);
	void Retire(ARobotPawn* Old, bool bWreck);
	void GenOffers();
	/** Same shop rules, evaluated against a projected loadout while planning an entire fusion chain. */
	FWarQuote QuoteFor(int32 Idx, const FWarItem& Item, const FWarSide& Buyer) const;
	void MakePlan(int32 Idx);
	void TickIncome(float Dt);
	void BuildSectorZones();
	void TickSector(float Dt);
	void FinishSector(int32 Team,const FString& Reason);
	void InitPoints();
	void TickPoints(float Dt);
	TArray<FWarMarker> PointMarks;
	void TickDrops(float Dt);
	void SpawnDrop();
	void TickLoot(float Dt);
	void WatchDetached();
	void AddLoot(const TArray<FString>& Keys, const FVector& Pos, bool bField);
	void SpawnScrap();
	FString ScrapKey() const;
	void PickLoot(ARobotPawn* R, FWarLoot& Q);
	void BaseRepair(float Dt);
	void SquadTick();
	void AiHire(int32 Team);
	void Down(ARobotPawn* Loser, const FString& Reason);
	void MercDown(ARobotPawn* M, const FString& Reason);
	void TimeUp();
	FWarMarker MakeLootMarker(const FVector& Pos, const FLinearColor& Col, bool bScrap);
	FWarMarker MakeDropMarker(const FVector& Pos);
	void AddToMarker(FWarMarker& M, class UStaticMesh* Mesh, const FVector& Base, const FVector& Off, const FVector& ScaleM, const FRotator& Rot, bool bGlow, const FLinearColor& Col, float Bright = 1.f);
	void MoveMarker(FWarMarker& M, const FVector& Base, float Spin = 0.f);
	void GlowMarker(FWarMarker& M, float Bright, float Alpha);
	void FreeMarker(FWarMarker& M);
	class ARobotWarAI* MakePilot(ARobotPawn* R, ARobotPawn* T, const FString& Level, int32 Team, bool bMerc);
	class ARobotWarAI* PilotOf(const ARobotPawn* R) const;
	bool Blocked(const FVector2D& P, float PadCm) const;

	/** detached parts already turned into salvage */
	TMap<TWeakObjectPtr<ARobotPawn>, TSet<FName>> SeenDetached;
	float DropT = 0.f, ScrapT = 0.f, SqT = 0.f, HireT = 0.f, RepairFxT = 0.f;
	bool bScrapInit = false;
	TMap<TWeakObjectPtr<ARobotPawn>, int32> MercPrice;
	UPROPERTY() TObjectPtr<USceneComponent> Root;
};
