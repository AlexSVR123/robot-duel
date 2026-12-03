// Weapon architecture shared by the runtime drive and the std-only sculpted model builder.
#pragma once
#include <string>

namespace RobotWeaponArchitecture
{
	struct Layout
	{
		int Clusters = 0, BarrelsPerCluster = 0, FixedBarrels = 1;
		int RotaryBarrels() const { return Clusters * BarrelsPerCluster; }
	};
	inline Layout ForWeapon(const std::string& Kind, const std::string& Id)
	{
		Layout L;
		if (Kind != "bullet") return L;
		if (Id == "basicMg") { L.Clusters = 1; L.BarrelsPerCluster = 3; }
		else if (Id == "minigun" || Id == "vulcan" || Id == "hellfire") { L.Clusters = 1; L.BarrelsPerCluster = 6; }
		else if (Id == "shredder") { L.Clusters = 3; L.BarrelsPerCluster = 3; }
		else if (Id == "reaper") { L.Clusters = 1; L.BarrelsPerCluster = 4; }
		else if (Id == "twinHmg") L.FixedBarrels = 2;
		return L;
	}
}
