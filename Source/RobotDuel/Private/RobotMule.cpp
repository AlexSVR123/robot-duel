#include "RobotMule.h"
#include "RobotMuleArt.h"
#include "RobotCombat.h"
#include "RobotDuelData.h"
#include "RobotAIController.h"
#include "RobotProjectile.h"
#include "RobotFx.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/Material.h"
#include "Engine/World.h"

ARobotMule::ARobotMule()
{
	// This first isolated laboratory deliberately does not enter the main game's replication/spawn records.
	bReplicates=false;bAlwaysRelevant=false;
	// Base TorsoPos's unknown-chassis fallback is two metres tall; offset it to this article's 1.65 m core.
	HalfHeightM=1.1f;HipM=.25f;Body->SetBoxExtent(FVector(35,52,110));
	Body->SetCollisionResponseToChannel(ECC_Pawn,ECR_Ignore);
	Visual->SetRelativeLocation(FVector(0,0,-110));
	TorsoPivot=CreateDefaultSubobject<USceneComponent>(TEXT("MuleTorso"));TorsoPivot->SetupAttachment(Visual);TorsoPivot->SetRelativeLocation(FVector(0,0,130));
	GunPivot=CreateDefaultSubobject<USceneComponent>(TEXT("MuleGun"));GunPivot->SetupAttachment(TorsoPivot);GunPivot->SetRelativeLocation(FVector(12,22,12));
}

UStaticMeshComponent* ARobotMule::PartMesh(const FString& Name,USceneComponent* Parent)
{
	auto* C=NewObject<UStaticMeshComponent>(this);C->SetupAttachment(Parent);C->SetStaticMesh(RobotMuleArt::Mesh(Name,Team));
	C->SetCollisionEnabled(ECollisionEnabled::QueryOnly);C->SetCollisionObjectType(ECC_WorldDynamic);C->SetCollisionResponseToAllChannels(ECR_Ignore);C->SetCollisionResponseToChannel(ECC_Visibility,ECR_Block);C->SetGenerateOverlapEvents(false);C->SetCanEverAffectNavigation(false);C->RegisterComponent();
	C->SetMaterial(0,Skin);C->ComponentTags.Add(TEXT("MuleArt"));
	HitZones.Add(C,FHitZoneRef{TEXT("torso"),INDEX_NONE});Parts.FindChecked(TEXT("torso")).Meshes.Add(C);BaseColors.Add(C,FLinearColor::White);return C;
}

void ARobotMule::BuildMule(int32 InTeam,bool bTrainingTarget)
{
	Team=InTeam;TeamColor=Team?FLinearColor(.7f,.12f,.06f):FLinearColor(.05f,.35f,.7f);RobotName=TEXT("MULE-01");bDummy=bTrainingTarget;
	Loadout.Chassis=TEXT("mule01");Loadout.Legs=TEXT("biped");
	AppliedMovementPacePercent=URobotDuelDataSubsystem::D(this).MovementPacePercent;
	const float Pace=AppliedMovementPacePercent/100.f;
	Stats.Mass=1.6f;Stats.Speed=3.5f*Pace;Stats.Accel=5.f*Pace;Stats.HeatCap=100.f;Stats.Cooling=20.f;Stats.PilotHp=100;Stats.Hp.Torso=bDummy?1200.f:160.f;
	// The reused combat proxy has a pilot field. An autonomous soldier must be defeated by its core, never by a human-pilot critical.
	PilotHp=PilotMax=1.e9f;
	FRobotPart P;P.Key=TEXT("torso");P.Kind=ERobotPartKind::Torso;P.Label=TEXT("Infantry core");P.Hp=P.MaxHp=Stats.Hp.Torso;P.Armor=0.f;P.Ric=0.f;P.Aim=TorsoPivot;Parts.Add(P.Key,P);
	FRobotPart Gun=P;Gun.Key=TEXT("w_armR");Gun.Kind=ERobotPartKind::Weapon;Gun.Hp=Gun.MaxHp=80;Parts.Add(Gun.Key,Gun);
	auto* Mat=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/FactoryAssault/Art/M_MuleSurface.M_MuleSurface"));
	Skin=UMaterialInstanceDynamic::Create(Mat?Mat:UMaterial::GetDefaultMaterial(MD_Surface),this);Skin->SetVectorParameterValue(TEXT("Color"),FLinearColor::White);
	PelvisMesh=PartMesh(TEXT("pelvis"),Visual);ChestMesh=PartMesh(TEXT("chest"),TorsoPivot);HeadMesh=PartMesh(TEXT("head"),TorsoPivot);HeadMesh->SetRelativeLocation(FVector(0,0,73));
	auto* Stencil=NewObject<UTextRenderComponent>(this);Stencil->SetupAttachment(TorsoPivot);Stencil->SetRelativeLocation(FVector(26,-1,31));Stencil->SetWorldSize(5.5f);Stencil->SetHorizontalAlignment(EHTA_Center);Stencil->SetText(FText::FromString(TEXT("M-01")));Stencil->SetTextRenderColor(FColor(210,213,201));Stencil->RegisterComponent();
	GunMesh=PartMesh(TEXT("gun"),GunPivot);
	for(int I=0;I<2;++I){Thighs.Add(PartMesh(TEXT("thigh"),Visual));Shins.Add(PartMesh(TEXT("shin"),Visual));Feet.Add(PartMesh(TEXT("foot"),Visual));UpperArms.Add(PartMesh(TEXT("upperarm"),Visual));Forearms.Add(PartMesh(TEXT("forearm"),Visual));Hands.Add(PartMesh(TEXT("hand"),Visual));}
	auto* M=NewObject<USceneComponent>(this);M->SetupAttachment(GunMesh);M->SetRelativeLocation(FVector(92,0,4.5));M->RegisterComponent();
	FRobotWeapon W;W.Group='R';W.PartKey=TEXT("w_armR");W.Muzzle=M;W.Fit.Id=TEXT("muleMg");W.Fit.Slot=TEXT("armR");W.Fit.Def=URobotDuelDataSubsystem::D(this).Weapons.FindChecked(TEXT("mg"));
	W.Fit.Def.Name=TEXT("Mule light machine gun");W.Fit.Def.Damage=3.f;W.Fit.Def.FireRate=8;W.Fit.Def.Speed=400;W.Fit.Def.Spread=.55f;W.Fit.Def.Pen=8;W.Fit.Def.Impulse=.2f;W.Fit.Def.Heat=.3f;W.Fit.Def.Drop=.15f;W.Fit.Damage=3;W.Fit.Pen=8;W.Fit.Hp=80;Weapons.Add(W);
	if(auto* C=URobotCombatSubsystem::Get(this))C->RegisterRobot(this);
	Origin=LastActor=GetActorLocation();Animate(0);
}

void ARobotMule::SetMarch(bool bOn){bMarch=bOn;}
void ARobotMule::ConfigureLane(const TArray<FVector>& Route,ARobotPawn* Headquarters,float LateralCm)
{
	bLaneMode=true;bLaneStopped=false;LaneRoute=Route;EnemyHQ=Headquarters;LaneOffset=LateralCm;RouteIndex=0;ThinkAt=Age;bMarch=true;if(Route.Num())MoveDirection=(Route[0]-GetActorLocation()).GetSafeNormal2D();
}
void ARobotMule::StopLane(){bLaneStopped=true;bMarch=false;bWantsFire=false;FireTarget.Reset();}
FString ARobotMule::LaneState()const{return IsOut()?TEXT("OUT"):bLaneStopped?TEXT("STOPPED"):bWantsFire?(FireTarget==EnemyHQ?TEXT("HQ ASSAULT"):TEXT("ENGAGING")):BlockedSeconds>1.f?TEXT("REPOSITION"):TEXT("ADVANCING");}

void ARobotMule::ThinkLane()
{
	if(bLaneStopped || bLaneCeasefire){bWantsFire=false;FireTarget.Reset();return;}
	auto* C=URobotCombatSubsystem::Get(this);if(!C)return;
	// Only direct line of sight is knowledge. Do not chase a target more than 15 m off the route.
	const FVector Here=GetActorLocation();
	auto Visible=[&](ARobotPawn* T)
	{
		if(!T || T->IsOut() || T->Team==Team || FVector::Dist2D(Here,T->GetActorLocation())>3500.f)return false;
		FHitResult H;FCollisionQueryParams Q;Q.AddIgnoredActor(this);
		return !GetWorld()->LineTraceSingleByChannel(H,MuzzlePoint(),T->PartPos(TEXT("torso"))+FVector(0,0,22),ECC_Visibility,Q) || H.GetActor()==T;
	};
	auto NearRoute=[&](const FVector& P)
	{
		float Best=MAX_flt;for(int32 I=1;I<LaneRoute.Num();++I)Best=FMath::Min(Best,float(FVector::Dist2D(P,FMath::ClosestPointOnSegment(P,LaneRoute[I-1],LaneRoute[I]))));return Best<1500.f;
	};
	ARobotPawn* Best=nullptr;float Score=MAX_flt;
	for(auto* R:C->AllRobots())if(auto* M=Cast<ARobotMule>(R);M && M!=this && M->InLaneMode() && NearRoute(M->GetActorLocation()) && Visible(M))
	{
		const float D=FVector::DistSquared2D(Here,M->GetActorLocation())*(M==FireTarget.Get()?.75f:1.f);if(D<Score){Score=D;Best=M;}
	}
	if(!Best && Visible(EnemyHQ.Get()))Best=EnemyHQ.Get();
	if(FireTarget.Get()!=Best){FireTarget=Best;ReactionUntil=Age+.35f;}
	bWantsFire=Best && Age>=ReactionUntil;
}

FVector ARobotMule::LaneSteering(float Dt)
{
	if(LaneRoute.IsEmpty())return GetActorForwardVector();
	FVector Goal=LaneRoute[FMath::Min(RouteIndex,LaneRoute.Num()-1)];
	if(RouteIndex+1<LaneRoute.Num())
	{
		FVector Forward=(LaneRoute[RouteIndex+1]-Goal).GetSafeNormal2D();Goal+=FVector(-Forward.Y,Forward.X,0)*LaneOffset;
	}
	if(FVector::Dist2D(GetActorLocation(),Goal)<230.f && RouteIndex+1<LaneRoute.Num())++RouteIndex;
	FVector Direction=(Goal-GetActorLocation()).GetSafeNormal2D();
	// Soft separation keeps three files and following waves from becoming solid traffic jams.
	if(auto* C=URobotCombatSubsystem::Get(this))for(auto* R:C->AllRobots())if(R!=this && !R->IsOut() && Cast<ARobotMule>(R))
	{
		FVector Apart=GetActorLocation()-R->GetActorLocation();Apart.Z=0;const float D=Apart.Size();
		if(D<175.f && D>1.f)Direction+=Apart/D*((175.f-D)/90.f);
	}
	Direction.Normalize();
	FCollisionQueryParams Q;Q.AddIgnoredActor(this);FHitResult H;
	if(GetWorld()->SweepSingleByObjectType(H,GetActorLocation(),GetActorLocation()+Direction*240,FQuat::Identity,FCollisionObjectQueryParams(ECC_WorldStatic),FCollisionShape::MakeBox(FVector(42,58,75)),Q))
	{
		FVector Side=FVector::CrossProduct(H.Normal,FVector::UpVector).GetSafeNormal2D();if(FVector::DotProduct(Side,Direction)<0)Side*=-1;Direction=(Direction+Side*1.5f+H.Normal*.4f).GetSafeNormal2D();
	}
	return Direction;
}
FVector ARobotMule::MuzzlePoint()const{return Weapons.Num()?Weapons[0].Muzzle->GetComponentLocation():TorsoPivot->GetComponentLocation();}

void ARobotMule::TwoBone(const FVector& Root,const FVector& Tip,float Upper,float Lower,const FVector& Hint,FVector& Knee)const
{
	const FVector Dir=(Tip-Root).GetSafeNormal();const float D=FMath::Clamp(float(FVector::Distance(Root,Tip)),1.f,Upper+Lower-.05f);
	const float Along=(Upper*Upper-Lower*Lower+D*D)/(2*D);const float Bend=FMath::Sqrt(FMath::Max(0.f,Upper*Upper-Along*Along));
	const FVector Out=(Hint-Dir*FVector::DotProduct(Hint,Dir)).GetSafeNormal();Knee=Root+Dir*Along+Out*Bend;
}

void ARobotMule::Segment(UStaticMeshComponent* C,const FVector& A,const FVector& B,float Length)
{
	C->SetWorldLocation(A);C->SetWorldRotation((B-A).Rotation());C->SetWorldScale3D(FVector(FVector::Distance(A,B)/Length,1,1));
}

void ARobotMule::Animate(float Dt,bool bApplyPose)
{
	if(!ChestMesh)return;
	const float Dead=FMath::SmoothStep(0.f,1.f,FMath::Clamp(DeathAge/1.0f,0.f,1.f));
	const float Bob=bWasDead?0.f:WalkSpeed>1.f?1.4f*FMath::Sin(Gait*4*PI):.3f*FMath::Sin(Age*2.1f);
	if(bApplyPose)
	{
		TorsoPivot->SetRelativeLocation(FVector(-Dead*13,0,130+Bob-Dead*53));
		TorsoPivot->SetRelativeRotation(FRotator(-Dead*42,0,bWasDead?Dead*13:WalkSpeed*1.3f*FMath::Sin(Gait*2*PI)));
		PelvisMesh->SetRelativeLocation(FVector(0,0,95+Bob*.5f-Dead*40));
	}
	const FTransform Frame=Visual->GetComponentTransform();
	if(!bFeetReady){for(int I=0;I<2;++I){Planted[I]=Frame.TransformPosition(FVector(0,I?21:-21,0));SwingStart[I]=SwingEnd[I]=LastRenderedFoot[I]=Planted[I];}bFeetReady=true;}
	for(int I=0;I<2;++I)
	{
		const float Phase=FMath::Fmod(Gait+I*.5f,1.f);FVector Foot=Planted[I];
		if(WalkSpeed>.15f && !bWasDead)
		{
			if(PreviousPhase[I]<.6f && Phase>=.6f){SwingStart[I]=Planted[I];SwingEnd[I]=Frame.TransformPosition(FVector(27+WalkSpeed*100*.4f*.9f/FMath::Max(.2f,WalkSpeed),I?21:-21,0));}
			if(Phase<PreviousPhase[I])Planted[I]=SwingEnd[I];
			if(Phase>=.6f){const float U=(Phase-.6f)/.4f;Foot=FMath::Lerp(SwingStart[I],SwingEnd[I],FMath::SmoothStep(0.f,1.f,U));Foot.Z+=FMath::Sin(U*PI)*15;}
			else{Foot=Planted[I];if(bLastStance[I] && Phase>=PreviousPhase[I])MaxFootSlideCm=FMath::Max(MaxFootSlideCm,float(FVector::Dist2D(LastRenderedFoot[I],Foot)));}
		}
		else if(!bWasDead){const FVector Rest=Frame.TransformPosition(FVector(0,I?21:-21,0));Planted[I]=Foot=FMath::VInterpTo(Planted[I],Rest,Dt,7.f);SwingEnd[I]=Foot;}
		PreviousPhase[I]=Phase;
		bLastStance[I]=WalkSpeed>.15f && Phase<.6f && !bWasDead;LastRenderedFoot[I]=Foot;
		if(!bApplyPose)continue; // Maintain contact state per simulation step; write the 16 visible meshes once per rendered frame.
		FVector Hip=Frame.TransformPosition(FVector(0,I?21:-21,95+Bob*.5f-Dead*40));
		FVector Ankle=Foot+FVector(0,0,13),Knee;TwoBone(Hip,Ankle,51,48,GetActorForwardVector(),Knee);
		Segment(Thighs[I],Hip,Knee,51);Segment(Shins[I],Knee,Ankle,48);Feet[I]->SetWorldLocation(Foot);Feet[I]->SetWorldRotation(FRotator(0,GetActorRotation().Yaw,0));
		const float Side=I?1.f:-1.f;const FVector Shoulder=TorsoPivot->GetComponentTransform().TransformPosition(FVector(0,Side*37,36));
		const FVector Grip=GunPivot->GetComponentTransform().TransformPosition(I?FVector(9,1,-8):FVector(28,-9,-5));FVector Elbow;
		TwoBone(Shoulder,Grip,33,38,GetActorRightVector()*Side+FVector(0,0,-.8),Elbow);
		Segment(UpperArms[I],Shoulder,Elbow,33);Segment(Forearms[I],Elbow,Grip,38);Hands[I]->SetWorldLocation(Grip);Hands[I]->SetWorldRotation(GunPivot->GetComponentRotation());
	}
}

void ARobotMule::ProbeShot(ARobotMule* Victim,float Damage)
{
	if(!Victim || !Weapons.Num() || IsOut())return;
	if(auto* C=URobotCombatSubsystem::Get(this))
	{
		FRobotShot S;S.Def=Weapons[0].Fit.Def;S.Def.Spread=0;S.Def.Pen=100;S.Def.Impulse=.8f;S.Damage=Damage;S.Pen=100;S.WeaponKey=TEXT("w_armR");
		const FVector O=Victim->TorsoPivot->GetComponentLocation()+FVector(500,0,15);const FVector Aim=Victim->ChestMesh->GetComponentLocation()+FVector(0,0,24);
		C->SpawnProjectile(this,S,O,(Aim-O).GetSafeNormal());
	}
}

void ARobotMule::Tick(float Dt)
{
	APawn::Tick(Dt);if(!Parts.Num())return;
	const float Before=AppliedMovementPacePercent;RefreshMovementPace();WalkSpeed*=AppliedMovementPacePercent/Before;
	// Frame-rate independent walking, with short IK/collision steps after a slow rendered frame.
	const float Elapsed=FMath::Clamp(Dt,0.f,.5f);const int32 Steps=FMath::Max(1,FMath::CeilToInt(Elapsed/.033333f));
	if(bLaneMode && !IsOut())MoveDirection=LaneSteering(Elapsed);
	for(int32 I=0;I<Steps;++I)Simulate(Elapsed/Steps,I==Steps-1);
}
void ARobotMule::Simulate(float Dt,bool bApplyPose)
{
	Age+=Dt;
	if(IsOut())
	{
		if(!bWasDead){bWasDead=true;++DeathTransitions;DeadShotCount=Tally.Shots;for(UStaticMeshComponent* M:Parts.FindChecked(TEXT("torso")).Meshes)if(M)M->SetCollisionEnabled(ECollisionEnabled::NoCollision);if(bLaneMode)SetLifeSpan(9.f);}
		ShotsAfterDeath=FMath::Max(ShotsAfterDeath,Tally.Shots-DeadShotCount);DeathAge+=Dt;if(Skin && bApplyPose)Skin->SetScalarParameterValue(TEXT("Power"),FMath::Exp(-DeathAge*10));bWantsFire=false;WalkSpeed=0;Animate(Dt,bApplyPose);return;
	}
	if(bLaneMode && Age>=ThinkAt){ThinkAt=Age+.2f;ThinkLane();}
	if(!bLaneMode && FMath::Abs(GetActorLocation().X-(Origin.X+WalkDirection*450))<15)WalkDirection*=-1;
	const bool Shooting=bWantsFire && FireTarget.IsValid() && !FireTarget->IsOut();
	const float WantYaw=Shooting?(FireTarget->GetActorLocation()-GetActorLocation()).Rotation().Yaw:bLaneMode?MoveDirection.Rotation().Yaw:(WalkDirection>0?0.f:180.f);const float Yaw=FMath::FixedTurn(GetActorRotation().Yaw,WantYaw,180.f*Dt);
	if(bMarch || Shooting)SetActorRotation(FRotator(0,Yaw,0));
	const bool Facing=FMath::Abs(FMath::FindDeltaAngleDegrees(Yaw,WantYaw))<10;
	const float Desired=bMarch && !bDummy && Facing && !Shooting && !bLaneStopped?Stats.Speed*(bLaneMode?1.f:1.6f/3.5f):0.f;WalkSpeed=FMath::FInterpTo(WalkSpeed,Desired,Dt,3.f);
	if(WalkSpeed>.01f)
	{
		AddActorWorldOffset(GetActorForwardVector()*WalkSpeed*100*Dt,true);Gait+=WalkSpeed*Dt/.90f;
	}
	WalkDistanceM+=FVector::Dist2D(GetActorLocation(),LastActor)/100.f;Vel=(GetActorLocation()-LastActor)/(FMath::Max(Dt,.001f)*100);LastActor=GetActorLocation();HullYaw=TorsoYaw=FMath::DegreesToRadians(GetActorRotation().Yaw);
	if(bLaneMode && Desired>1.f){BlockedSeconds=Vel.Size2D()<.2f?BlockedSeconds+Dt:0.f;if(BlockedSeconds>3.f && Age>StuckAt){StuckAt=Age+4.f;++BlockedRecoveries;LaneOffset=FMath::Clamp(-LaneOffset+(Team?90.f:-90.f),-320.f,320.f);UE_LOG(LogTemp,Warning,TEXT("FACTORY_LANE_STUCK unit=%s waypoint=%d at=%s"),*GetName(),RouteIndex,*GetActorLocation().ToCompactString());}}
	Recoil=FMath::FInterpTo(Recoil,0.f,Dt,15);GunMesh->SetRelativeLocation(FVector(-Recoil,0,0));
	Animate(Dt,bApplyPose);
	if(auto* T=FireTarget.Get();T && !T->IsOut() && bWantsFire)
	{
		Input.bHasAim=true;Input.Aim=T->PartPos(TEXT("torso"))+FVector(0,0,22);
		FVector Solved;float Flight=0;if(ARobotAIController::SolveIntercept(MuzzlePoint(),Input.Aim,FVector::ZeroVector,Weapons[0].Fit.Def,0,Solved,Flight))Input.Aim=Solved;
		const FRotator Want=(Input.Aim-GunPivot->GetComponentLocation()).Rotation();GunPivot->SetWorldRotation(FMath::RInterpTo(GunPivot->GetComponentRotation(),Want,Dt,7.f));
		const float Err=FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(float(FVector::DotProduct(GunPivot->GetForwardVector(),(Input.Aim-MuzzlePoint()).GetSafeNormal())),-1.f,1.f)));
		WeaponClock+=Dt;ShotCd-=Dt;
		if(bWantsFire && Err<1.5f && FMath::Fmod(WeaponClock,2.4f)<1.6f && ShotCd<=0)
		{
			FHitResult H;FCollisionQueryParams Q;Q.AddIgnoredActor(this);const bool Blocked=GetWorld()->LineTraceSingleByChannel(H,MuzzlePoint(),T->PartPos(TEXT("torso")),ECC_Visibility,Q) && H.GetActor()!=T;
			if(!Blocked){Fire(Weapons[0]);MaxAimErrorDeg=FMath::Max(MaxAimErrorDeg,Err);ShotCd=1.f/8;Recoil=2.f;}
		}
	}
	else GunPivot->SetRelativeRotation(FMath::RInterpTo(GunPivot->GetRelativeRotation(),FRotator::ZeroRotator,Dt,5.f));
	Weapons[0].CoolWeapon(Dt);TickBurns(Dt);
}
