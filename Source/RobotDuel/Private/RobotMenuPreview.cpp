#include "RobotMenuPreview.h"
#include "RobotPawn.h"
#include "RobotArena.h"
#include "RobotVillageScenery.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "ProceduralMeshComponent.h"
#include "Engine/World.h"
#include "Engine/OverlapResult.h"
#include "EngineUtils.h"

namespace
{
FCollisionQueryParams Query(const ARobotPawn* R)
{
    FCollisionQueryParams Q(SCENE_QUERY_STAT(MenuPreview),true);
    for(TActorIterator<ARobotPawn> It(R->GetWorld());It;++It)Q.AddIgnoredActor(*It);
    if(const auto* S=ARobotVillageScenery::Get();S && S->GetWorld()==R->GetWorld())
        for(const auto& C:S->Chunks)if(C)Q.AddIgnoredComponent(C.Get());
    return Q;
}
bool Occupied(const ARobotPawn* R,const FVector& Centre,const FVector& Half,FString* Why=nullptr)
{
    TArray<FOverlapResult> Hits;
    R->GetWorld()->OverlapMultiByChannel(Hits,Centre,FQuat::Identity,ECC_Visibility,FCollisionShape::MakeBox(Half),Query(R));
    for(const auto& H:Hits)if(H.bBlockingHit && H.GetComponent() && H.GetActor() && !H.GetActor()->IsActorBeingDestroyed())
    {if(Why)*Why=TEXT("geometry ")+H.GetActor()->GetName()+TEXT("/")+H.GetComponent()->GetName();return true;}
    return false;
}
bool Fail(FString* Why,const TCHAR* Text){if(Why)*Why=Text;return false;}
}

FBox RobotMenuPreview::Bounds(const ARobotPawn* R)
{
    FBox Result=R->Body->Bounds.GetBox();
    // Actor bounds include invisible camera/frustum helpers and expanding shield
    // effects. Neither is part of the solid body we are trying to place.
    TInlineComponentArray<UStaticMeshComponent*> Meshes(R);
    for(const auto* C:Meshes)if(C->IsVisible() && !C->bHiddenInGame && !C->ComponentHasTag(TEXT("RobotFx")))Result+=C->Bounds.GetBox();
    return Result;
}

bool RobotMenuPreview::Clear(const ARobotPawn* R,const ARobotPawn* Other,const FMapDef& Map,FString* Why)
{
    if(!R || !R->Body)return Fail(Why,TEXT("missing robot"));
    const FVector P=R->GetActorLocation();const float Ground=FRobotGround::Z(P);
    const FBox Bounds=RobotMenuPreview::Bounds(R);
    const FVector Extent=Bounds.GetExtent();
    if(FVector2D(P).Size()+FMath::Max(Extent.X,Extent.Y)+150.f>Map.Radius*100.f)return Fail(Why,TEXT("map boundary"));
    const FVector Foot=R->Body->GetScaledBoxExtent();
    // A centre height alone can put one foot over a cliff or inside a ridge.
    for(int32 X=-1;X<=1;++X)for(int32 Y=-1;Y<=1;++Y)
    {
        const FVector Offset=R->GetActorQuat().RotateVector(FVector(X*Foot.X,Y*Foot.Y,0));
        if(FMath::Abs(FRobotGround::Z(P.X+Offset.X,P.Y+Offset.Y)-Ground)>20.f)return Fail(Why,TEXT("uneven support"));
    }
    if(Other)
    {
        const FBox O=RobotMenuPreview::Bounds(Other);
        if(Bounds.ExpandBy(FVector(150,150,0)).Intersect(O))return Fail(Why,TEXT("other preview robot"));
    }
    // Blocks also cover solid scenery whose render mesh has no collision.
    if(const auto* Arena=ARobotArena::Find(R))for(const auto& Block:Arena->Blocks)
    {
        // Flat-map floors are also Solid() entries, without a vertical extent.
        // Their real collision is tested below, above the supporting surface.
        if(Block.bRingWall || Block.C.SizeSquared()>1.e12f || FMath::Max(Block.Half.X,Block.Half.Y)>Map.Radius*80.f)continue;
        const float C=FMath::Cos(Block.Yaw),S=FMath::Sin(Block.Yaw);
        const FVector2D D=FVector2D(Bounds.GetCenter())-Block.C;
        const float PadX=FMath::Abs(C)*Extent.X+FMath::Abs(S)*Extent.Y+45.f;
        const float PadY=FMath::Abs(S)*Extent.X+FMath::Abs(C)*Extent.Y+45.f;
        if(FMath::Abs(D.X*C+D.Y*S)<Block.Half.X+PadX && FMath::Abs(-D.X*S+D.Y*C)<Block.Half.Y+PadY)
            return Fail(Why,TEXT("scenery footprint"));
    }
    const float Bottom=FMath::Max(Ground+18.f,Bounds.Min.Z+10.f),Top=FMath::Max(Bottom+20.f,Bounds.Max.Z+35.f);
    if(Occupied(R,FVector(Bounds.GetCenter().X,Bounds.GetCenter().Y,(Top+Bottom)*.5f),FVector(Extent.X+45,Extent.Y+45,(Top-Bottom)*.5f),Why))return false;
    if(Why)Why->Reset();return true;
}

bool RobotMenuPreview::CameraClear(const ARobotPawn* R,const FVector& Eye)
{
    if(!R || Eye.Z<FRobotGround::Z(Eye)+100.f || Occupied(R,Eye,FVector(35.f)))return false;
    const auto Q=Query(R);const FVector Mid=R->TorsoPos(),P=R->GetActorLocation();
    const float Ground=FRobotGround::Z(P);const FBox Bounds=RobotMenuPreview::Bounds(R);
    const FVector Side=R->GetActorRightVector()*FMath::Min(150.f,Bounds.GetExtent().Y*.7f);
    const FVector Targets[]={Mid,Mid+Side,Mid-Side,FVector(P.X,P.Y,Ground+45.f),FVector(Mid.X,Mid.Y,Bounds.Max.Z-20.f)};
    for(const auto& Target:Targets)
    {
        for(int32 I=1;I<=20;++I)
        {
            const FVector T=FMath::Lerp(Target,Eye,I/20.f);
            if(T.Z<FRobotGround::Z(T)+15.f)return false;
        }
        FHitResult Hit;if(R->GetWorld()->LineTraceSingleByChannel(Hit,Target,Eye,ECC_Visibility,Q))return false;
    }
    return true;
}

bool RobotMenuPreview::Place(ARobotPawn* A,ARobotPawn* B,const FMapDef& Map)
{
    if(!A || !B)return false;
    bool All=true;
    for(auto* R:{A,B})
    {
        const FVector2D Preferred=ARobotArena::ToUE(R==A?-5.5f:5.5f,0.f);
        const float Yaw=R==A?.35f:-.35f;const ARobotPawn* Other=R==A?nullptr:A;
        TOptional<FVector2D> Safe;bool Found=false;TMap<FString,int32> Rejected;
        const int32 Rings=FMath::CeilToInt(Map.Radius/5.f);
        for(int32 Ring=0;Ring<=Rings && !Found;++Ring)
        {
            const float Radius=Ring*500.f;const int32 Samples=Ring?FMath::Clamp(Ring*8,16,96):1;
            for(int32 I=0;I<Samples && !Found;++I)
            {
                const float Angle=I*2.f*PI/Samples;const FVector2D XY=Preferred+FVector2D(FMath::Cos(Angle),FMath::Sin(Angle))*Radius;
                if(XY.Size()>Map.Radius*100.f-650.f)continue;
                R->Place(XY,Yaw);FString Why;if(!Clear(R,Other,Map,&Why)){++Rejected.FindOrAdd(Why);continue;}
                if(!Safe.IsSet())Safe=XY;
                // Reserve the slow menu sway as well as the current camera angle.
                bool View=true;
                for(float Sway:{-10.f,0.f,10.f})
                {
                    bool One=false;const float ViewYaw=FMath::RadiansToDegrees(Yaw)+180.f+(R==A?16.f:-16.f)+Sway;
                    for(float Pitch:{-5.f,-14.f,-24.f,-36.f,-50.f})if(CameraClear(R,R->TorsoPos()-FRotator(Pitch,ViewYaw,0).Vector()*1500.f)){One=true;break;}
                    View&=One;
                }
                Found=View;
            }
        }
        if(!Found && Safe.IsSet())R->Place(Safe.GetValue(),Yaw);
        All&=Found || Safe.IsSet();
        if(!Safe.IsSet())for(const auto& Entry:Rejected)UE_LOG(LogTemp,Display,TEXT("MENU_PREVIEW_REJECT team=%d %s count=%d bounds=%s"),R->Team,*Entry.Key,Entry.Value,*R->GetComponentsBoundingBox(true).ToString());
        UE_LOG(LogTemp,Display,TEXT("MENU_PREVIEW_PLACE team=%d safe=%d camera=%d pos=%s"),R->Team,Safe.IsSet(),Found,*R->GetActorLocation().ToCompactString());
    }
    return All;
}
