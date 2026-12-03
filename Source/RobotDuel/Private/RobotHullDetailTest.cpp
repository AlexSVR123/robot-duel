#include "RobotHullDetailShapes.h"
#include "RobotHullDetail.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "RobotDuelData.h"
#include "JsonObjectConverter.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include <limits>

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotHullCoolingTest,"RobotDuel.Art.HullCooling",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRobotHullCoolingTest::RunTest(const FString&)
{
	RDHull::Cooling Cold, Hot;
	for(int32 I=0;I<300;++I){Cold.Step(.33,-20.,true,1./60.);Hot.Step(.33,38.,true,1./60.);}
	TestTrue(TEXT("a warm environment starts the fans earlier; a cold, lightly loaded robot stays quiet"),!Cold.Running&&Cold.Speed==0.&&Hot.Running&&Hot.Speed>.3);
	for(int32 I=0;I<180;++I)Cold.Step(.95,-20.,true,1./60.);
	TestTrue(TEXT("even the cold biome spins up a genuinely hot robot"),Cold.Running&&Cold.Speed>.75);
	const double Before=Cold.Speed;
	Cold.Step(0.,-20.,true,1./60.);
	TestTrue(TEXT("cooling down turns off the motor, with mechanical coast rather than an instant stop"),!Cold.Running&&Cold.Speed>0.&&Cold.Speed<Before);
	for(int32 I=0;I<900;++I)Cold.Step(0.,-20.,true,1./60.);
	TestTrue(TEXT("a cooled robot eventually becomes stationary and silent"),Cold.Speed==0.);
	RDHull::Cooling Chatter;
	Chatter.Step(.8,18.,true,.05);
	for(int32 I=0;I<200;++I)Chatter.Step(I%2?.34:.38,18.,true,.01);
	TestTrue(TEXT("noise inside the hysteresis band does not chatter the contactor off"),Chatter.Running);
	Chatter.Step(.1,18.,true,.01);
	for(int32 I=0;I<200;++I)Chatter.Step(I%2?.34:.38,18.,true,.01);
	TestFalse(TEXT("the same band does not restart a motor that has stopped"),Chatter.Running);
	const double Frozen=Hot.Angle, FrozenSpeed=Hot.Speed;
	Hot.Step(1.,38.,true,0.);
	TestTrue(TEXT("a paused clock freezes both rotor and spool state"),Hot.Angle==Frozen&&Hot.Speed==FrozenSpeed);
	Hot.Step(1.,38.,false,.05);
	TestTrue(TEXT("loss of the core removes the motor drive even at maximum heat"),!Hot.Running&&Hot.Speed<FrozenSpeed);
	RDHull::Cooling A,B;
	for(int32 I=0;I<240;++I)A.Step(.85,22.,true,1./60.);
	for(int32 I=0;I<120;++I)B.Step(.85,22.,true,1./30.);
	TestTrue(TEXT("spool response is independent of 30/60 Hz frame partitioning"),std::abs(A.Speed-B.Speed)<1.e-8);
	A.Step(std::numeric_limits<double>::quiet_NaN(),18.,true,.05);
	A.Step(1.,18.,true,std::numeric_limits<double>::infinity());
	TestTrue(TEXT("invalid heat or elapsed time never puts NaNs into component transforms"),std::isfinite(A.Speed)&&std::isfinite(A.Angle)&&A.Angle>=0.&&A.Angle<360.);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotHullGeometryTest,"RobotDuel.Art.HullFittings",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRobotHullGeometryTest::RunTest(const FString&)
{
	FRobotDuelData Data;FString Json;
	if(!TestTrue(TEXT("load actual chassis dimensions"),FFileHelper::LoadFileToString(Json,*(FPaths::ProjectContentDir()/TEXT("Data/RobotDuelData.json")))&&FJsonObjectConverter::JsonObjectStringToUStruct(Json,&Data,0,0)))return false;
	for(const auto& Entry:Data.Chassis)
	{
		const FChassisDef& C=Entry.Value;const std::string Id=TCHAR_TO_UTF8(*Entry.Key);
		const RDHull::Design D=RDHull::Build(Id,C.Size.W,C.Size.H,C.Size.D);
		const RDHull::Design Again=RDHull::Build(Id,C.Size.W,C.Size.H,C.Size.D);
		bool Finite=true,Clear=true,NoFineCollision=true;int32 Tris=0;double Fingerprint=0.,Repeat=0.;
		for(const RDCore::Kit* K:{&D.Paint,&D.Rubber,&D.Steel,&D.Marks,&D.Optics,&D.Rotor})
		{
			if(K!=&D.Paint)NoFineCollision&=K->Boxes.empty();Tris+=int32(K->T.size());
			for(const RDCore::Tri& T:K->T)for(int32 I=0;I<3;++I)
			{
				const auto& P=T.P[I];const auto& N=T.N[I];
				Finite&=std::isfinite(P.X)&&std::isfinite(P.Y)&&std::isfinite(P.Z)&&std::isfinite(N.X)&&std::isfinite(N.Y)&&std::isfinite(N.Z);
				Fingerprint+=P.X*.31+P.Y*.17+P.Z*.73;
			}
		}
		for(const RDCore::Kit* K:{&Again.Paint,&Again.Rubber,&Again.Steel,&Again.Marks,&Again.Optics,&Again.Rotor})for(const RDCore::Tri& T:K->T)for(const auto& P:T.P)Repeat+=P.X*.31+P.Y*.17+P.Z*.73;
		// Everything except rotor-local geometry sits above the torso pivot: no new leg/sole sweep.
		for(const RDCore::Kit* K:{&D.Paint,&D.Rubber,&D.Steel,&D.Marks,&D.Optics})for(const RDCore::Tri& T:K->T)for(const auto& P:T.P)Clear&=P.Z>.02;
		TestTrue(Entry.Key+TEXT(": factory fittings stay finite, deterministic and below a bounded mesh budget"),Finite&&Fingerprint==Repeat&&Tris>100&&Tris<16000);
		TestTrue(Entry.Key+TEXT(": fine fittings stay collisionless, protective housings can be shot, and nothing enters leg clearance"),NoFineCollision&&!D.Paint.Boxes.empty()&&Clear);
		TestTrue(Entry.Key+TEXT(": headlights are role-specific and bounded"),D.Lamps.size()==(Id=="scout"||Id=="warden"?2:Id=="raider"?1:0));
		if(Id=="titan"||Id=="juggernaut"||Id=="warden"||Id=="aegis")
		{
			const double EyeZ=Id=="aegis"?2.25:C.Size.H*1.12;
			int32 CenterBlocks=0;
			for(const auto& B:D.Paint.Boxes)
				if(B.first.Y<=0.&&B.second.Y>=0.&&B.first.Z<=EyeZ&&B.second.Z>=EyeZ)++CenterBlocks;
			TestTrue(Entry.Key+TEXT(": stand-off guard collision leaves the central windscreen genuinely open"),CenterBlocks==0);
		}
		TestTrue(Entry.Key+TEXT(": cooling cartridge has one or two real rotors"),D.Fans.size()>=1&&D.Fans.size()<=2&&!D.Rotor.T.empty());
		for(int32 Team=0;Team<2;++Team)
		{
			const FRobotPaintColors Factory=RobotHullDetail::FactoryPaint(Entry.Key,Team), Own=FRobotCosmetics::TeamColors(Team), Other=FRobotCosmetics::TeamColors(1-Team);
			TestTrue(Entry.Key+TEXT(": free factory coating preserves team hue and team separation"),FMath::Abs(Factory.Primary.LinearRGBToHSV().R-Own.Primary.LinearRGBToHSV().R)<.01f&&FLinearColor::Dist(Factory.Primary,Own.Primary)<FLinearColor::Dist(Factory.Primary,Other.Primary));
		}
	}
	return true;
}
#endif
