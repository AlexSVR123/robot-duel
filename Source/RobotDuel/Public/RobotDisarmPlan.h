// What an AI pilot does once it has lost its main gun (issue #80). Pure: the controller (RobotAIController.cpp)
// gathers the facts, this picks the plan, so the rule can be tested without a world.
//
// Before this, a pilot that lost its main gun only noticed through ARobotPawn::Reach(), which skips broken guns:
// with a short-range gun left (24 m or less) it rushed, with nothing left Reach() was 0 and it also rushed, unarmed,
// to 7 m from the enemy; with a longer gun left it held range as if nothing had happened.
#pragma once

#include "CoreMinimal.h"

enum class ERobotDisarmPlan : uint8
{
	/** The main gun works: the usual tactics. */
	None,
	/** Back off behind the nearest cover from the enemy (moves like "heal"). */
	Cover,
	/** Stay by the nearest living ally, on its far side from the enemy. */
	Guard,
	/** Close in to fight with the short-range gun that is left (moves like "rush"). */
	Close,
};

struct FRobotDisarmFacts
{
	/** The gun that does the most damage in the loadout is destroyed or has lost its mount. */
	bool bMainGunLost = false;
	/** Range (m) of the best working gun that is short-ranged (CloseGunRangeM or less); 0 = none left. */
	float ShortGunRangeM = 0.f;
	/** ARobotPawn::Health01. */
	float Health01 = 1.f;
	/** To the enemy as this pilot knows it (m). */
	float EnemyDistM = 1.e6f;
	/** Distance (m) to the nearest living ally; a very large number when there is none. */
	float AllyDistM = 1.e6f;
};

struct ROBOTDUEL_API FRobotDisarmRules
{
	/** A gun this short-ranged is one to close in with. */
	static constexpr float CloseGunRangeM = 30.f;
	/** Close in only while this healthy, and only from this near: further off it would be shot to pieces on the way. */
	static constexpr float CloseHealth = .45f;
	static constexpr float CloseKeepHealth = .3f;
	static constexpr float CloseFromM = 45.f;
	static constexpr float CloseKeepFromM = 60.f;
	/** An ally this near is worth guarding (and stays so out to the keep distance). */
	static constexpr float GuardAllyM = 60.f;
	static constexpr float GuardKeepAllyM = 85.f;

	static bool CanClose(const FRobotDisarmFacts& F, bool bKeep)
	{
		return F.ShortGunRangeM > 0.f && F.Health01 >= (bKeep ? CloseKeepHealth : CloseHealth) && F.EnemyDistM <= (bKeep ? CloseKeepFromM : CloseFromM);
	}
	static bool CanGuard(const FRobotDisarmFacts& F, bool bKeep) { return F.AllyDistM <= (bKeep ? GuardKeepAllyM : GuardAllyM); }

	/** The plan for these facts. Current is the plan in use: it is kept while it still holds, so a pilot does not
	 *  flip between plans twice a second at a boundary. */
	static ERobotDisarmPlan Choose(const FRobotDisarmFacts& F, ERobotDisarmPlan Current = ERobotDisarmPlan::None)
	{
		if (!F.bMainGunLost) return ERobotDisarmPlan::None;
		if (Current == ERobotDisarmPlan::Close && CanClose(F, true)) return Current;
		if (Current == ERobotDisarmPlan::Guard && CanGuard(F, true) && !CanClose(F, false)) return Current;
		if (CanClose(F, false)) return ERobotDisarmPlan::Close;
		if (CanGuard(F, false)) return ERobotDisarmPlan::Guard;
		return ERobotDisarmPlan::Cover;
	}

	/** The tactic name the controller and the rd.BotMatch log use. */
	static const TCHAR* Tactic(ERobotDisarmPlan P)
	{
		switch (P)
		{
		case ERobotDisarmPlan::Cover: return TEXT("cover");
		case ERobotDisarmPlan::Guard: return TEXT("guard");
		case ERobotDisarmPlan::Close: return TEXT("close");
		default: return TEXT("");
		}
	}
};
