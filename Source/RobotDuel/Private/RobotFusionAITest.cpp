#include "RobotWar.h"
#include "RobotDuelGameMode.h"
#include "RobotPawn.h"
#include "RobotWarAI.h"
#include "RobotCombat.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "TimerManager.h"

#if !UE_BUILD_SHIPPING
namespace
{
	int32 FusionTier(const FRobotDuelData& D,const FRobotLoadout& L)
	{
		int32 Tier=0;for(const auto& Gun:L.Weapons)if(const auto* Def=D.Weapons.Find(Gun.Value))Tier=FMath::Max(Tier,Def->FuseTier);return Tier;
	}
	void ApplyQuote(FWarSide& P,const FWarQuote& Q)
	{
		P.Credits-=Q.Cost;P.Lo=Q.Lo;P.Mk=Q.Mk;if(Q.Level>=0)P.Wl.Add(Q.LevelId,Q.Level);P.Plan.RemoveAt(0);
	}
	void RunFusionAIReview(const TArray<FString>& Args,UWorld* World)
	{
		if(!World)return;
		const auto& D=URobotDuelDataSubsystem::D(World);
		auto* War=World->SpawnActor<ARobotWar>();War->SetActorTickEnabled(false);
		int32 Passed=0,Failed=0,Total=0,Reached=0,Invalid=0,SkippedTotal=0,MinCost=MAX_int32,MaxCost=0;TSet<FString> Finals;
		auto Check=[&](bool Good,const TCHAR* Label){Good?++Passed:++Failed;UE_LOG(LogTemp,Display,TEXT("FUSION_AI_TEST %s: %s"),Good?TEXT("PASS"):TEXT("FAIL"),Label);};
		// Every real preset's starting frame, plus each chassis on the standard walking frame.
		TArray<FRobotLoadout> Frames;for(const auto& Preset:D.Presets)Frames.Add(Preset.Loadout);
		for(const auto& Ch:D.Chassis){FRobotLoadout L;L.Chassis=Ch.Key;Frames.Add(L);}
		for(const auto& Frame:Frames)
		{
			int32 N=0,Got=0,Skipped=0;
			for(int32 Seed=0;Seed<32;++Seed)
			{
				FMath::RandInit(173+Seed*7919);auto& P=War->Economy(0);P=FWarSide();P.Lo=Frame;P.Lo.Weapons.Reset();P.Lo.Modules.Reset();P.Lo.Weapons.Add(TEXT("armL"),TEXT("basicMg"));P.Credits=100000.f;
				if(URobotDuelDataSubsystem::ComputeStats(D,P.Lo,War->StateFn(0)).bOverloaded)continue;
				int32 Best=0;
				for(int32 Step=0;Step<64;++Step)
				{
					const int32 Before=P.Plan.Num();const bool Made=P.bPlanMade;const auto* Item=War->NextBuy(0);if(Made)Skipped+=FMath::Max(0,Before-P.Plan.Num());if(!Item)break;
					const auto Q=War->Quote(0,*Item);if(!Q.bOk){++Invalid;break;}ApplyQuote(P,Q);Best=FMath::Max(Best,FusionTier(D,P.Lo));
					if(Best==3 && Q.Level>=0){const int32 Cost=FMath::RoundToInt(100000.f-P.Credits);MinCost=FMath::Min(MinCost,Cost);MaxCost=FMath::Max(MaxCost,Cost);}
					if(URobotDuelDataSubsystem::ComputeStats(D,P.Lo,War->StateFn(0)).bOverloaded)++Invalid;
				}
				++N;++Total;if(Best==3){++Got;++Reached;for(const auto& Gun:P.Lo.Weapons)if(D.Weapons.FindChecked(Gun.Value).FuseTier==3)Finals.Add(Gun.Value);}
			}
			SkippedTotal+=Skipped;UE_LOG(LogTemp,Display,TEXT("FUSION_AI_AUDIT frame=%s/%s/%s/%s tier3=%d/%d skipped_steps=%d"),*Frame.Chassis,*Frame.Legs,*Frame.Reactor,*Frame.Armor,Got,N,Skipped);
		}
		Check(Invalid==0,TEXT("all offered plan purchases use legal shop quotes and obey payload capacity"));
		Check(Reached==Total && Total>0,TEXT("all sampled feasible starting builds commit to a complete tier-III chain"));
		Check(SkippedTotal==0,TEXT("optional equipment never makes a planned recipe step impossible"));
		Check(Finals.Num()==8,TEXT("the plans retain all eight tier-III weapon families"));
		UE_LOG(LogTemp,Display,TEXT("FUSION_AI_AUDIT_COMPLETE tier3=%d/%d distinct_final_weapons=%d invalid=%d tier3_spend=%d..%d"),Reached,Total,Finals.Num(),Invalid,MinCost,MaxCost);
		// Resume all tier-II recipes from either hand; a stale plan must not sell
		// an existing fusion to start over, nor silently discard the final fusion.
		bool Resumed=true,Kept=true,Reserved=true,ShortSaved=true;int32 ResumeCount=0;
		for(const auto& Def:D.Weapons)if(Def.Value.FuseTier==2)for(const FString& MainSlot:{FString(TEXT("armL")),FString(TEXT("armR"))})
		{
			auto& P=War->Economy(0);P=FWarSide();P.Lo.Weapons.Add(MainSlot,Def.Key);P.Lo.Weapons.Add(MainSlot==TEXT("armL")?TEXT("armR"):TEXT("armL"),TEXT("basicMg"));P.Credits=0.f;P.bPlanMade=true;P.Plan.Add(FWarItem::Fuse());
			int32 Budget=0;const auto* Next=War->NextBuy(0,&Budget);const auto Saved=P.Plan;
			ShortSaved&=Next && P.Credits==0.f && P.Lo.Weapons.FindRef(MainSlot)==Def.Key;
			if(!Next){Resumed=false;continue;}const auto Q=War->Quote(0,*Next);
			Reserved&=Q.bShort && Budget>Q.Cost && P.Plan.IsValidIndex(1) && P.Plan[1].T==EWarItem::Fuse;
			int32 AgainCost=0;War->NextBuy(0,&AgainCost);ShortSaved&=P.Plan.Num()==Saved.Num() && AgainCost==Budget;
			P.Credits=10000.f;
			for(int32 Step=0;Step<2;++Step){const auto* It=War->NextBuy(0);if(!It){Resumed=false;break;}const auto Buy=War->Quote(0,*It);if(!Buy.bOk){Resumed=false;break;}if(Step==0)Kept&=Buy.Lo.Weapons.FindRef(MainSlot)==Def.Key;ApplyQuote(P,Buy);}
			Resumed&=FusionTier(D,P.Lo)==3;++ResumeCount;
		}
		Check(Resumed && ResumeCount==30,TEXT("all 15 tier-II weapons resume to tier III from either hand after stale plans"));
		Check(Kept,TEXT("purchasing a catalyst preserves the existing tier-II gun"));
		Check(Reserved,TEXT("shop-trip budget reserves catalyst plus fusion fee"));
		Check(ShortSaved,TEXT("insufficient funds retain the same goal and never grant free gear"));
		War->Destroy();
		// Exercise actual AI shop purchases, actor rebuilds and ten distinct wallets.
		if(auto* G=World->GetAuthGameMode<ARobotDuelGameMode>())
		{
			G->EnterMenu();G->SetMode(ERobotMatchMode::Team5v5Watch);G->SetMapChoice(1);G->StartMatch();G->Countdown=0.f;G->Tick(.016f);G->SetActorTickEnabled(false);
			auto* Live=G->War.Get();bool BoughtAll=Live && G->Robots.Num()==10,Wallets=BoughtAll,EmptyDenied=BoughtAll,WantsShop=BoughtAll;
			if(Live)
			{
				Live->SetActorTickEnabled(false);Live->T=30.f;
				for(int32 Idx=0;Idx<G->Robots.Num();++Idx)
				{
					auto* R=G->Robots[Idx].Get();R->SetActorTickEnabled(false);if(auto* AI=R->GetController())AI->SetActorTickEnabled(false);R->bSafe=true;
					auto& P=Live->Economy(Idx);P.Credits=0.f;EmptyDenied&=Live->AiShop(Idx)==0 && P.Credits==0.f && FusionTier(D,P.Lo)==0;
					P.Credits=12000.f;float Other[ARobotWar::MaxEconomies];for(int32 J=0;J<G->Robots.Num();++J)Other[J]=Live->Economy(J).Credits;
					if(auto* AI=Cast<ARobotWarAI>(R->GetController()))
					{
						P.ShopCd=0.f;AI->Mode=EWarAIMode::Farm;R->Place(Live->Shops[0]+FVector2D(2000.f,0.f),0.f);R->bSafe=false;AI->Tick(.6f);WantsShop&=AI->Mode==EWarAIMode::Shop;
						R->Place(Live->Shops[0],0.f);R->bSafe=true;AI->Tick(.01f);
					}
					else {WantsShop=false;Live->AiShop(Idx);}
					BoughtAll&=FusionTier(D,P.Lo)==3 && FusionTier(D,G->Robots[Idx]->Loadout)==3 && P.Credits>=0.f && P.Credits<12000.f;
					for(int32 J=0;J<G->Robots.Num();++J)if(J!=Idx)Wallets&=Live->Economy(J).Credits==Other[J];
					G->Robots[Idx]->SetActorTickEnabled(false);if(auto* AI=G->Robots[Idx]->GetController())AI->SetActorTickEnabled(false);
				}
			}
			Check(EmptyDenied,TEXT("real AI shops refuse unaffordable weapons for all ten pilots"));
			Check(WantsShop,TEXT("all ten AI controllers choose a shop trip when their fusion budget is available"));
			Check(BoughtAll,TEXT("all ten AI pilots buy and equip tier III through the actual shop and robot rebuild"));
			Check(Wallets,TEXT("each AI upgrade spends only its own wallet"));
			G->EnterMenu();
		}
		UE_LOG(LogTemp,Display,TEXT("FUSION_AI_TEST_COMPLETE passed=%d failed=%d"),Passed,Failed);
		if(Args.Contains(TEXT("quit"))){FTimerHandle Exit;World->GetTimerManager().SetTimer(Exit,[]{FPlatformMisc::RequestExit(false);},.2f,false);}
	}
	FAutoConsoleCommandWithWorldAndArgs FusionAIReview(TEXT("rd.FusionAIReview"),TEXT("Exercise actual AI shopping plans, recipe quotes and frame payloads. [quit]"),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunFusionAIReview));
}
#endif
