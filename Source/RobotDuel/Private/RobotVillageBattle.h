// Hand-authored battle layer over the surveyed Alesino plan. Map metres (x,z), not Unreal XY.
// Keep the reference roads/houses in RobotVillageLayout.inl; gameplay, art and review share these additions.
#pragma once
#include "CoreMinimal.h"

namespace RobotAlesino::Battle
{
	/** Snapshot this when building a map. Any-thread read; shipping always uses the authored battle layer. */
	bool Enabled();
	inline FVector2D BaseCourt(int32 Team) { return FVector2D(0.f, Team == 0 ? -83.f : 83.f); }
	inline FVector2D BaseHalf() { return FVector2D(25.f, 8.f); }
	inline FVector2D TowerCenter() { return FVector2D(32.f, 26.f); }
	constexpr float TowerRadius = 3.8f, TowerPadRadius = 5.8f;

	struct FBeaconSpec { const TCHAR* Name; FVector2D C; float R; };
	inline const FBeaconSpec BeaconSpecs[] = {
		{ TEXT("Farm yard"), FVector2D(-48.f, 40.f), 8.f },
		{ TEXT("Water tower court"), FVector2D(32.f, 12.f), 8.f },
		{ TEXT("Cottage yard"), FVector2D(59.f, -20.f), 8.f },
	};
	/** Deg is the long-axis angle from map +x toward +z. All dimensions are full metres.
	 *  Permanent masonry stays after surrounding fences, sheds and houses have been destroyed. */
	enum class ECoverRole : uint8 { Base, Pocket };
	struct FCoverSpec { const TCHAR* Name; FVector2D C; float Deg, L, W, H; ECoverRole Role; };
	inline const FCoverSpec CoverSpecs[] = {
		// Requisitioned farm/service yards: eight-metre portals, ten-metre stagger, and open outer flanks.
		{ TEXT("Blue yard screen"), FVector2D(0.f, -76.f), 0.f, 48.f, .8f, 5.2f, ECoverRole::Base },
		{ TEXT("Blue west screen"), FVector2D(-42.f, -76.f), 0.f, 20.f, .8f, 5.2f, ECoverRole::Base },
		{ TEXT("Blue east screen"), FVector2D(42.f, -76.f), 0.f, 20.f, .8f, 5.2f, ECoverRole::Base },
		{ TEXT("Blue west baffle"), FVector2D(-25.f, -66.f), 0.f, 20.f, .8f, 5.2f, ECoverRole::Base },
		{ TEXT("Blue east baffle"), FVector2D(28.f, -66.f), 0.f, 22.f, .8f, 5.2f, ECoverRole::Base },
		{ TEXT("Red yard screen"), FVector2D(0.f, 76.f), 0.f, 48.f, .8f, 5.2f, ECoverRole::Base },
		{ TEXT("Red west screen"), FVector2D(-42.f, 76.f), 0.f, 20.f, .8f, 5.2f, ECoverRole::Base },
		{ TEXT("Red east screen"), FVector2D(42.f, 76.f), 0.f, 20.f, .8f, 5.2f, ECoverRole::Base },
		{ TEXT("Red west baffle"), FVector2D(-25.f, 66.f), 0.f, 20.f, .8f, 5.2f, ECoverRole::Base },
		{ TEXT("Red east baffle"), FVector2D(28.f, 66.f), 0.f, 22.f, .8f, 5.2f, ECoverRole::Base },
		// Broken courtyard outlines, not enclosures: opposing entries and a wide rear approach at every beacon.
		{ TEXT("Farm road screen"), FVector2D(-48.f, 28.f), 0.f, 24.f, .8f, 5.2f, ECoverRole::Pocket },
		{ TEXT("Farm west return"), FVector2D(-64.f, 43.f), 90.f, 10.f, .8f, 5.2f, ECoverRole::Pocket },
		{ TEXT("Farm east return"), FVector2D(-32.f, 28.f), 90.f, 16.f, .8f, 5.2f, ECoverRole::Pocket },
		{ TEXT("Farm rear return"), FVector2D(-32.f, 48.f), 90.f, 8.f, .8f, 5.2f, ECoverRole::Pocket },
		{ TEXT("Tower road screen"), FVector2D(32.f, 4.6f), 0.f, 16.f, .8f, 5.2f, ECoverRole::Pocket },
		{ TEXT("Tower west return"), FVector2D(20.f, 28.f), 90.f, 8.f, .8f, 5.2f, ECoverRole::Pocket },
		{ TEXT("Tower east return"), FVector2D(46.f, 22.f), 90.f, 8.f, .8f, 5.2f, ECoverRole::Pocket },
		{ TEXT("Cottage road screen"), FVector2D(59.f, -8.f), 0.f, 24.f, .8f, 5.2f, ECoverRole::Pocket },
		{ TEXT("Cottage west return"), FVector2D(43.f, -17.f), 90.f, 6.f, .8f, 5.2f, ECoverRole::Pocket },
		{ TEXT("Cottage east return"), FVector2D(75.f, -26.f), 90.f, 12.f, .8f, 5.2f, ECoverRole::Pocket },
	};
}
