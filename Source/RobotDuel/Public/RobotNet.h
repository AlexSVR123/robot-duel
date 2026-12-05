// Online play: a server-authoritative listen server (the host plays on the server, friends join as clients).
//
//   Robots     the server runs every robot, the AI, all damage and the match rules. Each robot replicates a small
//              spawn record (loadout, team, item grades; the client builds the same model from it), a compact
//              movement state (about 20 bytes, 45 times a second) and a packed health record that only changes
//              when the robot is hit (one byte per part and plate).
//   Your robot is predicted: the client moves it at once from your keys and mouse, sends the inputs 60 times a
//              second (with the last few repeated, so a lost packet costs nothing), and replays the inputs the
//              server has not confirmed yet whenever a correction comes back. Small corrections are smoothed away.
//              Your guns flash, sound and fire their tracers at once on your screen; the server decides the hits.
//   Others     are drawn 100 ms in the past from a snapshot buffer, so they move smoothly through packet jitter.
//   Hits       hitscan shots from a friend are lag compensated: the server rewinds the other robots to where that
//              friend saw them when they pulled the trigger (up to 300 ms), traces, then puts them back.
//              Projectiles from a friend start a little further along their path to make up for half the ping.
//   Effects    are never replicated as particles or physics. The server sends short effect events (a blast here,
//              sparks there, this gun fired) packed into a few bytes each, batched 30 times a second, culled by
//              distance and capped per packet with the important ones first. Each client then runs the same effect
//              recipes locally. Debris, smoke trails, gait and damaged-part smoke are made locally from the
//              replicated state, so destruction costs almost no bandwidth.
//   Props      crates and barrels are simulated on the server only and sent as a position when they move.
//              Concrete breaking and house collapse are sent once as reliable events.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Engine/NetSerialization.h"
#include "RobotNet.generated.h"

class ARobotPawn;
class ARobotProjectile;
class ARobotPlayerController;
struct FWeaponDef;
struct FRobotBlastHit;

/** Kinds of effect event the server sends. */
UENUM()
enum class ERobotNetEv : uint8
{
	None,
	// FRobotFx recipes
	WorldImpact, Muzzle, Sparks, ImpactDebris, Beam, Aerosol, Blast, BlastAt, Flash, Fire, Smoke, Scorch, ShockRing,
	// FRobotWeaponFx (fusion guns)
	GunMuzzle, GunHitscan, GunImpact, GunBlast,
	// FRobotSound
	SndPlay, SndFire, SndImpact, SndExplosion, SndPart, SndRobot,
	// combat log and floating numbers
	Log, Float,
	// a mark or a joint kick on a robot
	RobotMark, RobotKick,
	// a travelling round to draw (client side it is cosmetic only) / a round stopped early (point defence, shield)
	Proj, ProjEnd,
	// a smoke screen went up
	SmokeScreen,
	// map changes (sent reliably)
	Break, House,
	// a tree caught fire (sent reliably): every machine then burns its own copy
	TreeFire,
	// a plasma bolt landed: its splash, drops and cooling print (RobotPlasmaFx)
	PlasmaSplat,
	// a held beam's sound (FRobotSound::Beam): every machine keeps the loops running for itself
	SndBeam,
	// an energy shield soaked a hit: its cells light up where it was struck (URobotModuleComponent::ShieldFlash);
	// F0 below 0: the robot's own round went out through it and the window opened there (ShieldWindow)
	ShieldHit,
	Count
};

/** One effect event. NetSerialize writes only the fields its kind uses. */
USTRUCT()
struct ROBOTDUEL_API FRobotNetEvent
{
	GENERATED_BODY()

	ERobotNetEv Type = ERobotNetEv::None;
	/** bit 0: fired by a gun of robot Src (the owner draws its own shots and skips these); bits 1..4: kind flags */
	uint8 Flags = 0;
	/** robot net ids (0 = none) */
	uint8 Src = 0, Src2 = 0;
	/** generic integer (projectile id, map piece index, stage, surface, level) */
	uint16 U = 0;
	uint8 U2 = 0;
	FVector A = FVector::ZeroVector, B = FVector::ZeroVector, N = FVector::ZeroVector;
	float F[4] = { 0.f, 0.f, 0.f, 0.f };
	FLinearColor Col = FLinearColor::White;
	/** weapon id, sound name, text */
	FString Str;
	/** used fields (set by the builders below) */
	uint16 Mask = 0;

	enum : uint16 { MA = 1, MB = 2, MN = 4, MF0 = 8, MF1 = 16, MF2 = 32, MF3 = 64, MCol = 128, MStr = 256, MU = 512, MSrc = 1024, MU2 = 2048 };
	enum : uint8 { FFire = 1, FB1 = 2, FB2 = 4, FB3 = 8, FB4 = 16 };

	FRobotNetEvent() {}
	explicit FRobotNetEvent(ERobotNetEv InType) : Type(InType) {}
	FRobotNetEvent& SetA(const FVector& V) { A = V; Mask |= MA; return *this; }
	FRobotNetEvent& SetB(const FVector& V) { B = V; Mask |= MB; return *this; }
	FRobotNetEvent& SetN(const FVector& V) { N = V.GetSafeNormal(); Mask |= MN; return *this; }
	FRobotNetEvent& SetF(int32 I, float V) { F[I] = V; Mask |= (MF0 << I); return *this; }
	FRobotNetEvent& SetCol(const FLinearColor& C) { Col = C; Mask |= MCol; return *this; }
	FRobotNetEvent& SetStr(const FString& S) { Str = S; Mask |= MStr; return *this; }
	FRobotNetEvent& SetU(uint16 V) { U = V; Mask |= MU; return *this; }
	FRobotNetEvent& SetU2(uint8 V) { U2 = V; Mask |= MU2; return *this; }
	FRobotNetEvent& SetSrc(uint8 S, uint8 S2 = 0) { Src = S; Src2 = S2; Mask |= MSrc; return *this; }
	FRobotNetEvent& SetFlag(uint8 Bit, bool bOn) { if (bOn) Flags |= Bit; else Flags &= ~Bit; return *this; }
	bool Flag(uint8 Bit) const { return (Flags & Bit) != 0; }

	/** 0 = must arrive (log, rounds, blasts), 1 = shots and hits, 2 = small debris and puffs (dropped first) */
	int32 Priority() const;
	/** beyond this (cm) from a client's robot the event is not sent to it; 0 = always */
	float CullCm() const;
	/** rough size on the wire, for the per-packet budget */
	int32 WireBytes() const;

	bool NetSerialize(FArchive& Ar, class UPackageMap* Map, bool& bOutSuccess);
};
template<> struct TStructOpsTypeTraits<FRobotNetEvent> : public TStructOpsTypeTraitsBase2<FRobotNetEvent> { enum { WithNetSerializer = true }; };

/** One frame of a human pilot's input, sent client -> server. */
USTRUCT()
struct ROBOTDUEL_API FRobotNetInput
{
	GENERATED_BODY()
	uint16 Seq = 0;
	/** frame time in seconds (sent in 0.1 ms steps) */
	float Dt = 0.f;
	/** -127..127 */
	int8 Throttle = 0, Turn = 0, Strafe = 0;
	/** bit 0 has aim, 1 fire L, 2 fire R, 3 fire S, 4 super, 5 aim target set, 6 visible assisted aim */
	uint8 Buttons = 0;
	FVector Aim = FVector::ZeroVector;
	/** the server time the client was looking at (for lag compensation) */
	float ViewTime = 0.f;
	/** guided weapons: the enemy robot and part under the crosshair */
	uint8 TargetId = 0;
	uint8 TargetPart = 0;
	/** Visible observed motion, m/s. Only present on the wire with bit 6; bounded to 100 m/s. */
	FVector PartLockVelocity = FVector::ZeroVector;
	static FVector BoundedPartLockVelocity(const FVector& Velocity);

	bool NetSerialize(FArchive& Ar, class UPackageMap* Map, bool& bOutSuccess);
	bool SameControls(const FRobotNetInput& O) const { return Throttle == O.Throttle && Turn == O.Turn && Strafe == O.Strafe && Buttons == O.Buttons && Aim.Equals(O.Aim, 1.f) && TargetId == O.TargetId && TargetPart == O.TargetPart && PartLockVelocity.Equals(O.PartLockVelocity, .01f); }
};
template<> struct TStructOpsTypeTraits<FRobotNetInput> : public TStructOpsTypeTraitsBase2<FRobotNetInput> { enum { WithNetSerializer = true }; };

/** Authoritative mount-local presentation, quantized to 0.01 degree. */
USTRUCT()
struct ROBOTDUEL_API FRobotNetGunPose
{
	GENERATED_BODY()
	UPROPERTY() int16 Pitch=0;
	UPROPERTY() int16 Yaw=0;
	static constexpr int32 MaxGuns=16;
	static FRobotNetGunPose FromRotation(const FRotator& R)
	{
		FRobotNetGunPose P;P.Pitch=int16(FMath::RoundToInt(FRotator::NormalizeAxis(R.Pitch)*100.f));P.Yaw=int16(FMath::RoundToInt(FRotator::NormalizeAxis(R.Yaw)*100.f));return P;
	}
	FRotator Rotation()const{return FRotator(Pitch*.01f,Yaw*.01f,0);}
	bool operator==(const FRobotNetGunPose& O)const{return Pitch==O.Pitch && Yaw==O.Yaw;}
};

/** Where a robot is (server -> everyone). */
USTRUCT()
struct ROBOTDUEL_API FRobotNetMove
{
	GENERATED_BODY()
	// NetSerialize controls the wire format; reflection still controls change
	// detection and snapshot copying. Without reflected members every movement
	// state compared equal, so clients never received positions or input ACKs.
	UPROPERTY() FVector Loc = FVector::ZeroVector;
	/** m/s */
	UPROPERTY() FVector Vel = FVector::ZeroVector;
	UPROPERTY() float HullYaw = 0.f;
	UPROPERTY() float TorsoYaw = 0.f;
	UPROPERTY() float Pitch = 0.f;
	/** server time of this state */
	UPROPERTY() float Time = 0.f;
	/** last input of the owning client the server has applied */
	UPROPERTY() uint16 Ack = 0;
	/** a movement super (dash, pounce) is running: the owner follows the server instead of predicting */
	UPROPERTY() bool bForced = false;
	/** Same stable weapon order as NetSpawn; four bytes per fitted gun plus a 5-bit count. */
	UPROPERTY() TArray<FRobotNetGunPose> Guns;

	bool NetSerialize(FArchive& Ar, class UPackageMap* Map, bool& bOutSuccess);
};
template<> struct TStructOpsTypeTraits<FRobotNetMove> : public TStructOpsTypeTraitsBase2<FRobotNetMove> { enum { WithNetSerializer = true }; };

USTRUCT()
struct ROBOTDUEL_API FRobotNetItem
{
	GENERATED_BODY()
	UPROPERTY() FString Cat;
	UPROPERTY() FString Id;
	UPROPERTY() uint8 Grade = 0;
	UPROPERTY() uint8 Level = 0;
	UPROPERTY() uint8 Mk = 1;
};

/** The cosmetics a robot wears (RobotCosmetics.h): item ids, empty = the plain look. Colours and surface values
 *  only, so it adds no meshes and no draw calls. Bots wear nothing. */
USTRUCT()
struct ROBOTDUEL_API FRobotNetLook
{
	GENERATED_BODY()
	UPROPERTY() FString Paint;
	UPROPERTY() FString Finish;
	UPROPERTY() FString Banner;
	UPROPERTY() FString Title;
	/** gun skin per weapon, in the order of FRobotNetSpawn::Slots */
	UPROPERTY() TArray<FString> Guns;
	/** The pilot's own name for this robot (a garage robot, RobotGarage.h), shown on its name plate; empty for a
	 *  preset. Marks: one per garage.killsPerMark kills in its record. Looks only, like everything here. */
	UPROPERTY() FString Robot;
	UPROPERTY() uint8 Marks = 0;

	bool operator==(const FRobotNetLook& O) const { return Paint == O.Paint && Finish == O.Finish && Banner == O.Banner && Title == O.Title && Guns == O.Guns && Robot == O.Robot && Marks == O.Marks; }
	bool IsPlain() const
	{
		for (const FString& G : Guns) if (!G.IsEmpty()) return false;
		return Paint.IsEmpty() && Finish.IsEmpty() && Banner.IsEmpty() && Title.IsEmpty() && Robot.IsEmpty() && Marks == 0;
	}
};

/** Damage and kills with one gun or one frame this match ("gun:<id>" / "frame:<id>"), sent only to the pilot for
 *  their own mastery (RobotMastery.h). */
USTRUCT()
struct ROBOTDUEL_API FRobotNetTally
{
	GENERATED_BODY()
	UPROPERTY() FString Key;
	UPROPERTY() int32 Dmg = 0;
	UPROPERTY() uint16 Kills = 0;
	bool operator==(const FRobotNetTally& O) const { return Key == O.Key && Dmg == O.Dmg && Kills == O.Kills; }
};

/** Everything a client needs to build the same robot (sent once). */
USTRUCT()
struct ROBOTDUEL_API FRobotNetSpawn
{
	GENERATED_BODY()
	UPROPERTY() uint8 NetId = 0;
	UPROPERTY() int8 Team = 0;
	UPROPERTY() FString Name;
	UPROPERTY() FString Chassis;
	UPROPERTY() FString Legs;
	UPROPERTY() FString Reactor;
	UPROPERTY() FString Armor;
	UPROPERTY() TArray<FString> Slots;
	UPROPERTY() TArray<FString> Guns;
	UPROPERTY() TArray<FString> Modules;
	/** grade / level / MK of every item, as the server's item-state function returned them */
	UPROPERTY() TArray<FRobotNetItem> Items;
	/** perks taken after spawning (module id, MK) */
	UPROPERTY() TArray<FString> PerkIds;
	UPROPERTY() TArray<uint8> PerkMks;
	/** the human pilot's name, if a person flies it */
	UPROPERTY() FString Pilot;
	/** the pilot's cosmetics; can change after the robot is built (a person takes the seat) */
	UPROPERTY() FRobotNetLook Look;
};

/** Damage state, packed (server -> everyone, only sent when it changes). */
USTRUCT()
struct ROBOTDUEL_API FRobotNetHealth
{
	GENERATED_BODY()
	/** per part, in the sorted part key order: health 0..255 of max */
	UPROPERTY() TArray<uint8> PartHp;
	/** per part: bit 0 destroyed, bit 1 detached, bit 2 burning */
	UPROPERTY() TArray<uint8> PartFlags;
	UPROPERTY() TArray<uint8> TileHp;
	/** per plate: bit 0 alive, bit 1 reactive armour used, bit 2 burning */
	UPROPERTY() TArray<uint8> TileFlags;
	/** per gun: own heat 0..255, bit 7 of GunFlags = locked */
	UPROPERTY() TArray<uint8> GunHeat;
	UPROPERTY() TArray<uint8> GunFlags;
	UPROPERTY() float PilotHp = 0.f;
	UPROPERTY() float PilotMax = 1.f;
	UPROPERTY() uint8 Heat = 0;
	/** bit 0 dead, 1 KO, 2 overheated, 3 safe, 4 overdrive, 5 dash, 6 fortress, 7 camo, 8 jammed, 9 pounce, 10 repair, 11 shield up, 12 shield broken,
	 *  13 spotted, 14 marked, 15 slowed by a ground slam */
	UPROPERTY() uint16 Bits = 0;
	/** superpower cooldown in tenths of a second */
	UPROPERTY() uint16 SuperCd = 0;
	UPROPERTY() uint16 SuperBusy = 0;
	/** stored uses of a power with several charges */
	UPROPERTY() uint8 SuperCharges = 0;
	UPROPERTY() float ShieldHp = 0.f;
	UPROPERTY() float FxTurn = 1.f;
	UPROPERTY() int32 TallyDmg = 0;
	UPROPERTY() int32 TallyShots = 0;
	UPROPERTY() int32 TallyHits = 0;
	UPROPERTY() uint16 TallyParts = 0;
	UPROPERTY() uint16 TallyPlates = 0;
	UPROPERTY() uint16 TallyRics = 0;
	UPROPERTY() uint16 TallyDrones = 0;
	UPROPERTY() uint16 Kills = 0;
	UPROPERTY() uint16 Deaths = 0;
	UPROPERTY() uint16 Captures = 0;
	// the results table (RobotMatchScore.h): whole seconds; Feats bit 0 the first kill
	UPROPERTY() uint16 Assists = 0;
	UPROPERTY() uint16 PointSec = 0;
	UPROPERTY() uint16 ContestSec = 0;
	UPROPERTY() uint16 AliveSec = 0;
	UPROPERTY() uint16 CombatSec = 0;
	UPROPERTY() uint8 BestStreak = 0;
	UPROPERTY() uint8 BestChain = 0;
	UPROPERTY() uint8 LastStanding = 0;
	UPROPERTY() uint8 HeldLine = 0;
	UPROPERTY() uint8 Feats = 0;
	UPROPERTY() uint16 DistanceM = 0;
	UPROPERTY() uint16 PursuitSec = 0;
	UPROPERTY() uint16 NearPointSec = 0;
	UPROPERTY() uint16 PressureSec = 0;
	UPROPERTY() uint16 Loot = 0;

	bool operator==(const FRobotNetHealth& O) const
	{
		return PartHp == O.PartHp && PartFlags == O.PartFlags && TileHp == O.TileHp && TileFlags == O.TileFlags && GunHeat == O.GunHeat && GunFlags == O.GunFlags
			&& PilotHp == O.PilotHp && PilotMax == O.PilotMax && Heat == O.Heat && Bits == O.Bits && SuperCd == O.SuperCd && SuperBusy == O.SuperBusy && SuperCharges == O.SuperCharges
			&& ShieldHp == O.ShieldHp && FxTurn == O.FxTurn && TallyDmg == O.TallyDmg && TallyShots == O.TallyShots && TallyHits == O.TallyHits
			&& TallyParts == O.TallyParts && TallyPlates == O.TallyPlates && TallyRics == O.TallyRics && TallyDrones == O.TallyDrones && Kills == O.Kills && Deaths == O.Deaths && Captures == O.Captures
			&& Assists == O.Assists && PointSec == O.PointSec && ContestSec == O.ContestSec && AliveSec == O.AliveSec && CombatSec == O.CombatSec
			&& BestStreak == O.BestStreak && BestChain == O.BestChain && LastStanding == O.LastStanding && HeldLine == O.HeldLine && Feats == O.Feats
			&& DistanceM == O.DistanceM && PursuitSec == O.PursuitSec && NearPointSec == O.NearPointSec && PressureSec == O.PressureSec && Loot == O.Loot;
	}
};

/** A moving crate or barrel (server -> clients). */
USTRUCT()
struct ROBOTDUEL_API FRobotNetProp
{
	GENERATED_BODY()
	UPROPERTY() uint16 Idx = 0;
	UPROPERTY() bool bGone = false;
	UPROPERTY() FVector_NetQuantize Loc;
	UPROPERTY() FRotator Rot = FRotator::ZeroRotator;
};

/** Helpers used all over the game code. */
struct ROBOTDUEL_API FRobotNet
{
	/** This world is a client of an online match (it draws, the server decides). */
	static bool IsClient(const UObject* W);
	/** This world is a server with at least one remote player connected (effects must be sent). */
	static bool HasRemotes(const UObject* W);
	/** An online match (listen server or client). */
	static bool IsOnline(const UObject* W);

	/** Record an effect event for the clients if this call is the outermost effect call and nothing mutes it.
	 *  Use through FRobotNetFxScope so nested recipe calls are not sent twice. */
	static bool ShouldRecord(const UObject* W);
	static void Record(const UObject* W, FRobotNetEvent&& E, bool bReliable = false);

	/** Robot net id (0 = none). */
	static uint8 IdOf(const ARobotPawn* R);
	static ARobotPawn* RobotById(const UObject* W, uint8 Id);

	/** A weapon as a few bytes for the effect events: its id when the catalogue has it, otherwise its look. */
	static void PackWeapon(const UObject* W, const FWeaponDef& D, FRobotNetEvent& E);
	static FWeaponDef UnpackWeapon(const UObject* W, const FRobotNetEvent& E);

	/** Rebuild a hit result for a replayed effect (finds the struck component with a short trace). */
	static FHitResult MakeHit(const UObject* W, const FVector& Point, const FVector& Normal);

	/** Nesting depth of recorded effect calls / mute depth (thread: game thread only). */
	static int32 Depth;
	static int32 Mute;
	/** Robot whose gun is firing right now (shot events get the Fire flag and its id). */
	static TWeakObjectPtr<ARobotPawn> FireSource;
	/** Seconds to advance projectiles spawned now (half a friend's ping). */
	static float ForwardTime;
	/** Applying a server event on a client: game code must not send or simulate anything from it. */
	static bool bReplaying;
};

/** Records one effect event at the outermost effect call (see FRobotNet::Record). */
struct ROBOTDUEL_API FRobotNetFxScope
{
	template<typename FBuild>
	FRobotNetFxScope(const UObject* W, FBuild&& Build, bool bReliable = false)
	{
		if (FRobotNet::ShouldRecord(W)) { FRobotNet::Record(W, Build(), bReliable); bOn = true; ++FRobotNet::Depth; }
	}
	~FRobotNetFxScope() { if (bOn) --FRobotNet::Depth; }
	bool bOn = false;
};

/** Nothing inside is sent (the clients make it themselves). */
struct ROBOTDUEL_API FRobotNetMute
{
	FRobotNetMute() { ++FRobotNet::Mute; }
	~FRobotNetMute() { --FRobotNet::Mute; }
};
/** Undo an outer mute (a gun firing inside the muted weapon update). */
struct ROBOTDUEL_API FRobotNetUnmute
{
	FRobotNetUnmute() : Saved(FRobotNet::Mute) { FRobotNet::Mute = 0; }
	~FRobotNetUnmute() { FRobotNet::Mute = Saved; }
	int32 Saved;
};

/** Lag compensation: where one robot was at a recent server time. */
struct FRobotPoseSample
{
	float Time = 0.f;
	FVector Loc = FVector::ZeroVector;
	float HullYaw = 0.f, TorsoYaw = 0.f;
};

/** The network side of the game: effect batching, lag compensation history, prop sync, the client clock. */
UCLASS()
class ROBOTDUEL_API URobotNetSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()
public:
	static URobotNetSubsystem* Get(const UObject* WorldContext);
	virtual void Tick(float Dt) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(URobotNetSubsystem, STATGROUP_Tickables); }
	virtual bool IsTickableWhenPaused() const override { return true; }

	// ---- server ----
	void Add(FRobotNetEvent&& E, bool bReliable);
	/** Give a robot its net id (server). */
	uint8 AssignId(ARobotPawn* R);
	void Register(ARobotPawn* R, uint8 Id);
	void Unregister(ARobotPawn* R);
	ARobotPawn* Robot(uint8 Id) const;
	/** Record poses for lag compensation (server, every frame). */
	void RecordPoses();
	/** Move every robot but Shooter back to where it was at Time; Restore() puts them back. */
	void Rewind(const ARobotPawn* Shooter, float Time);
	void Restore();
	uint16 NextProjId() { if (++ProjSeq == 0) ProjSeq = 1; return ProjSeq; }

	// ---- client ----
	/** Apply events from the server. */
	void Replay(const TArray<FRobotNetEvent>& Events);
	void ApplyProps(const TArray<FRobotNetProp>& Props);
	/** Server clock estimate: fed by every movement update. */
	void NoteServerTime(float ServerTime);
	float ServerNow() const;
	/** The time remote robots are drawn at (ServerNow - interpolation delay). */
	float ViewTime() const { return ServerNow() - InterpDelay; }
	float InterpDelay = 0.1f;
	TMap<uint16, TWeakObjectPtr<ARobotProjectile>> ClientProjectiles;
	/** Smoothed round trip estimate (seconds) from acknowledged inputs. */
	float Rtt = 0.1f;

	/** Clear per-match state (a new match or the menu). */
	void ResetMatch();

private:
	struct FPending { FRobotNetEvent E; bool bReliable = false; };
	TArray<FPending> Pending;
	float FlushT = 0.f, PropT = 0.f;
	void Flush();
	void SyncProps();
	TMap<uint8, TWeakObjectPtr<ARobotPawn>> Ids;
	uint8 NextId = 0;
	uint16 ProjSeq = 0;
	TMap<TWeakObjectPtr<ARobotPawn>, TArray<FRobotPoseSample>> Poses;
	struct FSaved { TWeakObjectPtr<ARobotPawn> R; FVector Loc; float HullYaw, TorsoYaw; };
	TArray<FSaved> Rewound;
	/** last prop state sent */
	TArray<FRobotNetProp> SentProps;
	double ClockOffset = 0.;
	bool bClockSet = false;
	/** client: props we follow */
	struct FPropFollow { FVector Loc; FQuat Rot; bool bHas = false; };
	TArray<FPropFollow> PropTargets;
	void ReplayOne(const FRobotNetEvent& E);
};
