// Included inside BuildTropical so the structures share the arena's collision,
// destructible cover, instancing and minimap footprints.
UStaticMesh* TCStoneMesh=MasonryMesh();
UMaterialInterface* TCStoneMat=Art(TEXT("MI_TC_Limestone"),TEXT("tclimestone"),FRobotSurface(Color(TEXT("#aaa58a")),0.f,.88f).Detail(TEXT("Grain"),7.f,.6f));
UMaterialInterface* TCMossMat=Art(TEXT("MI_TC_MossStone"),TEXT("tcmossstone"),FRobotSurface(Color(TEXT("#69715a")),0.f,.92f).Detail(TEXT("Grain"),5.f,.6f));
UMaterialInterface* TCMetal=Mat(TEXT("tcnavysteel"),FRobotSurface(Color(TEXT("#23434a")),.65f,.46f).Detail(TEXT("Grain"),5.f,.4f));
UMaterialInterface* TCBronze=Mat(TEXT("tcbronze"),FRobotSurface(Color(TEXT("#9b7948")),.7f,.45f).Detail(TEXT("Grain"),7.f,.45f));
UMaterialInterface* TCWarm=Mat(TEXT("tcnightlens"),FRobotSurface(Color(TEXT("#e0a356")),.15f,.35f).Glow(Color(TEXT("#ffbb6f")),.12f));
int32 TCCovers=0,TCLights=0,TCGrass=0;
auto TCStone=[&](float X,float Z,float Up,FVector Size,float Yaw=0.f,bool SolidCover=false,bool Destructible=false,float Roll=0.f)->UStaticMeshComponent*
{
 const FVector Loc=Ground(X,Z,Up);const FVector Scale(Size.Y,Size.X,Size.Z);
 auto* C=Piece(TCStoneMesh,nullptr,Loc,FRotator(0,Yaw,Roll),Scale,TCStoneMat,SolidCover);
 C->ComponentTags.Add(TEXT("CoralArchitecture"));FRobotFx::TagSurface(C,TEXT("stone masonry concrete"));
 if(!SolidCover){C->SetCollisionEnabled(ECollisionEnabled::QueryOnly);C->SetCollisionResponseToAllChannels(ECR_Ignore);C->SetCollisionResponseToChannel(ECC_Visibility,ECR_Block);}
 if(SolidCover)
 {
  FArenaBlock B;B.C=FVector2D(Loc);B.Half=FVector2D(Scale)*50.f;B.Yaw=FMath::DegreesToRadians(Yaw);const int32 BI=Blocks.Add(B);Pillars.Add(B.C);++TCCovers;
  if(Destructible){const int32 I=Breakable(C,740.f);if(I!=INDEX_NONE){Breakables[I].BlockIdx=BI;Breakables[I].BlockC=B.C;}}
 }
 return C;
};
auto TCBeam=[&](FVector A,FVector B,float Width,UMaterialInterface* Material,FName Batch)
{const FVector D=B-A;Inst(Batch,Cyl,Material,(A+B)*.5f,FRotationMatrix::MakeFromZ(D.GetSafeNormal()).Rotator(),FVector(Width,Width,D.Size()*.01f));if(auto* Ptr=Isms.Find(Batch)){auto* C=Ptr->Get();C->SetCollisionEnabled(ECollisionEnabled::QueryOnly);C->SetCollisionResponseToAllChannels(ECR_Ignore);C->SetCollisionResponseToChannel(ECC_Visibility,ECR_Block);FRobotFx::TagSurface(C,TEXT("metal steel"));}};
auto TCLamp=[&](float X,float Z,float Height,float Range,float Power)
{
 const FVector P=Ground(X,Z,Height);
 Inst(TEXT("tcpracticalpole"),Cyl,TCMetal,P-FVector(0,0,Height*50.f),FRotator::ZeroRotator,FVector(.13f,.13f,Height));
 auto* Lens=Piece(Cube,nullptr,P,FRotator::ZeroRotator,FVector(.25f,.38f,.24f),TCWarm,false,false);Lens->ComponentTags.Add(TEXT("TropicalNightLens"));
 Inst(TEXT("tclampshade"),Cube,TCMetal,P+FVector(0,0,18),FRotator::ZeroRotator,FVector(.5f,.55f,.08f));
 auto* L=NewObject<UPointLightComponent>(this);L->SetupAttachment(RootComponent);L->SetMobility(EComponentMobility::Movable);L->SetRelativeLocation(P);
 L->SetLightColor(FLinearColor(1.f,.65f,.32f));L->SetIntensity(Power);L->SetAttenuationRadius(Range*100.f);L->SetSourceRadius(18);L->SetCastShadows(false);
 L->ComponentTags.Add(TEXT("TropicalNightLamp"));L->RegisterComponent();++TCLights;
};

// SUN TEMPLE: an open colonnaded courtyard with two 9 m archways. Broken
// masonry makes strong lateral cover without sealing either team's approach.
for(float S:{-1.f,1.f})
{
 for(float X:{LookoutX-5.8f,LookoutX+5.8f})
 {
  TCStone(X,S*9.5f,.3f,{2.5f,2.6f,.6f});
  TCStone(X,S*9.5f,2.55f,{1.8f,1.9f,4.5f},0,true);
  TCStone(X,S*9.5f,4.8f,{2.3f,2.4f,.4f});
  for(float H:{1.2f,3.6f})TCStone(X,S*9.5f,H,{1.92f,2.02f,.14f});
 }
 for(int I=0;I<11;++I)
 {
  const float A=(I+.5f)*PI/11.f;
  TCStone(LookoutX+5.8f*FMath::Cos(A),S*9.5f,4.7f+4.6f*FMath::Sin(A),{1.7f,2.1f,1.25f},0,false,false,FMath::RadiansToDegrees(A)-90.f);
 }
 for(float Z:{-4.f,4.f})
 {
  const float X=LookoutX+S*12.5f;
  TCStone(X,Z,.3f,{2.6f,2.6f,.6f});
  TCStone(X,Z,2.6f,{1.45f,1.45f,4.8f},0,true);
  TCStone(X,Z,5.1f,{2.2f,2.2f,.5f});
  TCStone(X,Z,5.65f,{2.7f,2.7f,.6f});
 }
 // Waist-high ruins can be chipped away. Leave wide gaps on the east/west flank.
 for(float Z:{-7.f,0.f,7.f})if(Z!=0.f || S<0)
  TCStone(LookoutX+S*14.f,Z,.95f,{1.6f,4.2f,1.9f},0,true,true);
 TCLamp(LookoutX+S*9.f,S*4.f,2.5f,10.f,1100.f);
}
for(int I=0;I<60;++I)
{
 const float A=R.FRandRange(0,2*PI),D=R.FRandRange(15,23);
 const float X=LookoutX+FMath::Cos(A)*D,Z=FMath::Sin(A)*D;
 if(LaneDistance(X,Z)<5.2f)continue;
 Inst(TEXT("tcruinrubble"),TCStoneMesh,I%3?TCStoneMat:TCMossMat,Ground(X,Z,.12f),FRotator(R.FRandRange(-20,20),R.FRandRange(0,360),R.FRandRange(-14,14)),FVector(R.FRandRange(.35f,.9f),R.FRandRange(.5f,1.6f),R.FRandRange(.2f,.6f)),false);
}
// Inlaid sun compass is flush with the actual height field, so no invisible step.
for(int I=0;I<24;++I)
{
 const float A=I*2*PI/24;const float X=LookoutX+FMath::Cos(A)*6.f,Z=FMath::Sin(A)*6.f;
 Inst(TEXT("tctempleinlay"),TCStoneMesh,TCBronze,Ground(X,Z,.035f),FRotator(0,FMath::RadiansToDegrees(A),0),FVector(.14f,.7f,.045f),false,false);
}

// RELAY MARKET: repairable fishing hamlet repurposed as a communications post.
// The skeletal mast reads from across the map; ground-level walls protect legs.
const float TCRelayX=5.f,TCRelayZ=4.f;
for(float S:{-1.f,1.f})
{
 TCStone(TCRelayX+S*2.1f,TCRelayZ,.35f,{1.4f,2.8f,.7f});
 TCBeam(Ground(TCRelayX+S*2.1f,TCRelayZ,.6f),Ground(TCRelayX,TCRelayZ,12.f),.28f,TCMetal,TEXT("tcrelaytruss"));
 for(int I=0;I<4;++I)TCBeam(Ground(TCRelayX+S*(1.8f-I*.35f),TCRelayZ,2.f+I*2.2f),Ground(TCRelayX-S*(1.5f-I*.35f),TCRelayZ,4.f+I*2.2f),.1f,TCMetal,TEXT("tcrelaybraces"));
 TCStone(S*9.f,S*6.f,1.05f,{1.1f,5.f,2.1f},S*18.f,true,true);
 TCLamp(S*18.f,S*6.f,3.5f,13.f,1600.f);
}
// Parabolic receiving dish, not a squashed sphere. Open two-sided metal skin.
{
 FHullMesh Dish;const FVector C=Ground(TCRelayX,TCRelayZ,11.4f);const FQuat Q=FRotator(-18.f,45.f,0.f).Quaternion();
 auto DP=[&](float DishRadius,float Angle){return C+Q.RotateVector(FVector(.32f*DishRadius*DishRadius,FMath::Cos(Angle)*DishRadius,FMath::Sin(Angle)*DishRadius)*100.f);};
 for(int J=0;J<6;++J)for(int I=0;I<32;++I)
 {const float R0=.03f+J*.31f,R1=R0+.31f,A0=I*2*PI/32,A1=(I+1)*2*PI/32;Dish.Quad(DP(R0,A0),DP(R1,A0),DP(R1,A1),DP(R0,A1),Q.RotateVector(FVector(-1,0,0)));}
 auto* D=NewObject<UProceduralMeshComponent>(this);D->SetupAttachment(RootComponent);D->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
 D->CreateMeshSection_LinearColor(0,Dish.V,Dish.T,Dish.N,Dish.UV,Dish.C,Dish.Tan,false);D->SetMaterial(0,TCMetal);D->RegisterComponent();D->ComponentTags.Add(TEXT("CoralArchitecture"));
 for(int I=0;I<3;++I){const float A=I*2*PI/3;TCBeam(DP(1.8f,A),C+Q.RotateVector(FVector(-125,0,0)),.055f,TCBronze,TEXT("tcdishfeed"));}
}

// TIDAL BATTERY: staggered sea walls shelter the capture zone. Inland passages
// stay open, while the exposed waterline is a fast but vulnerable flank.
for(float S:{-1.f,1.f})
{
 for(int I=0;I<4;++I)
 {
  TCStone(48.f+I*5.f,S*12.f,1.25f,{4.6f,1.7f,2.5f},0,true,I==1||I==2);
  TCStone(48.f+I*5.f,S*12.f,2.6f,{4.9f,2.f,.3f});
 }
 TCStone(69.f,S*9.f,1.8f,{3.4f,3.4f,3.6f},0,true);
 TCStone(69.f,S*9.f,3.65f,{4.f,4.f,.3f});
 TCLamp(52.f,S*8.f,3.4f,14.f,1600.f);
 for(int I=0;I<6;++I)Inst(TEXT("tcbatteryrebar"),Cyl,TCBronze,Ground(49.f+I*3.6f,S*12.f,2.95f),FRotator(0,0,S*9.f),FVector(.045f,.045f,.7f),false,false);
}
// Weathered lighthouse anchors the seaward silhouette and becomes a night landmark.
{
 const float X=99.f;const float G=FRobotGround::Z(At(X,0,0))*.01f;
 Inst(TEXT("tclighthousefoundation"),Cyl,TCMossMat,At(X,0,-2.f),FRotator::ZeroRotator,FVector(6.f,6.f,5.f));
 for(int I=0;I<5;++I)
 {
  const float Diameter=4.3f-I*.38f;
  Inst(TEXT("tclighthouse"),Cyl,I==2?TCMetal:TCStoneMat,At(X,0,.5f+I*2.7f),FRotator::ZeroRotator,FVector(Diameter,Diameter,2.75f));
  Inst(TEXT("tclighthousebands"),Cyl,TCBronze,At(X,0,1.85f+I*2.7f),FRotator::ZeroRotator,FVector(Diameter+.1f,Diameter+.1f,.12f));
 }
 auto* Lantern=Piece(Cyl,nullptr,At(X,0,13.7f),FRotator::ZeroRotator,FVector(2.8f,2.8f,1.7f),TCWarm,false,false);Lantern->ComponentTags.Add(TEXT("TropicalNightLens"));
 for(int I=0;I<8;++I){const float A=I*2*PI/8;TCBeam(At(X+FMath::Sin(A)*1.35f,FMath::Cos(A)*1.35f,12.8f),At(X+FMath::Sin(A)*1.35f,FMath::Cos(A)*1.35f,14.6f),.09f,TCMetal,TEXT("tclighthouseribs"));}
 Inst(TEXT("tclighthouseroof"),FRobotShapes::Cone(),TCMetal,At(X,0,15.05f),FRotator::ZeroRotator,FVector(4.f,4.f,1.1f));
 TCLamp(X,0,13.7f-G,22.f,2800.f);
}

// MANGROVE SLUICES: mirrored secondary objectives beside shallow spring pools.
for(float S:{-1.f,1.f})
{
 const float Z=S*66.f;
 for(float K:{-1.f,1.f})
 {
  TCStone(-35.f,Z+K*6.5f,1.2f,{2.2f,2.2f,2.4f},0,true);
  TCStone(-26.f,Z+K*8.f,.8f,{7.f,1.2f,1.6f},S*K*12.f,true,true);
 }
 TCBeam(Ground(-35.f,Z-6.5f,2.6f),Ground(-35.f,Z+6.5f,2.6f),.22f,TCMetal,TEXT("tcsluicegantry"));
 for(float K:{-1.f,1.f})TCBeam(Ground(-35.f,Z+K*4.5f,.3f),Ground(-35.f,Z+K*4.5f,2.9f),.13f,TCBronze,TEXT("tcsluicegate"));
 TCLamp(-25.f,Z,3.5f,12.f,1400.f);
 for(int I=0;I<10;++I)
 {
  const float A=I*2*PI/10;Place(FRobotTropicalArt::Mesh(TEXT("root_cluster_01")),-40.f+FMath::Cos(A)*10.f,Z+FMath::Sin(A)*11.f,2.3f,R.FRandRange(0,360),.12f,false,false);
 }
}

// Dense low grass is instanced: detailed jungle floor without thousands of actors.
if(UMaterialInterface* Grass=FRobotTropicalArt::Material(TEXT("M_TC_Meadow")))
{
 UStaticMesh* Tuft=MeadowMesh();
 for(int I=0;I<12000;++I)
 {
  const float X=R.FRandRange(-144.f,38.f),Z=R.FRandRange(-162.f,162.f);
  if(X*X+Z*Z>FMath::Square(153.f)||LaneDistance(X,Z)<5.5f||Inland(X,Z)<18.f)continue;
  if(FVector2D::Distance({X,Z},{LookoutX,0})<15.f||(FMath::Abs(X)<24.f&&FMath::Abs(Z)<28.f)||FMath::Abs(FMath::Abs(Z)-Spawn)<18.f&&FMath::Abs(X)<22.f)continue;
  if(Height(X,Z)<.2f)continue;
  if(X>-32.f && R.FRand()>.22f)continue;
  UStaticMesh* G=Tuft;if(!G)continue;
  const FBox B=G->GetBoundingBox();const float Scale=FMath::Min(R.FRandRange(.8f,1.8f)*50.f/FMath::Max(1.f,FMath::Max(B.GetExtent().X,B.GetExtent().Y)),R.FRandRange(.35f,.7f)*100.f/FMath::Max(1.f,B.GetSize().Z));
  FVector P=Ground(X,Z,-.025f);P.Z-=B.Min.Z*Scale;
  Inst(FName(*FString::Printf(TEXT("tcgrass%d"),I%4)),G,Grass,P,FRotator(0,R.FRandRange(0,360),0),FVector(Scale),false,false);++TCGrass;
 }
 for(int I=0;I<4;++I)if(auto* C=Isms.Find(FName(*FString::Printf(TEXT("tcgrass%d"),I))))(*C)->SetCullDistances(6500,10500);
}
UE_LOG(LogTemp,Display,TEXT("CORAL_REWORK architecture_covers=%d practical_lights=%d instanced_grass=%d objectives=%d"),TCCovers,TCLights,TCGrass,Map.Zones.Num());
