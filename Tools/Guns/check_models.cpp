// Lightweight geometry/architecture regression for every sculpted model, without Unreal.
// check_models <specs.txt> (the same input as preview.cpp).
#include "../../Source/RobotDuel/Private/RobotGunShapes.h"
#include <cstdio>
#include <fstream>
#include <sstream>

int main(int Argc, char** Argv)
{
	if (Argc != 2) return 2;
	std::ifstream Input(Argv[1]); std::string Line; int Passed = 0, Failed = 0, Models = 0;
	auto Check = [&](bool Good, const std::string& Label)
	{
		Good ? ++Passed : ++Failed;
		if (!Good) std::printf("FAIL %s\n", Label.c_str());
	};
	while (std::getline(Input, Line))
	{
		std::istringstream Row(Line); RDGun::Spec S; std::string Fx;
		if (!(Row >> S.Id >> S.Kind >> Fx >> S.Damage >> S.FireRate >> S.Range >> S.Pellets >> S.Salvo >> S.FuseTier)) continue;
		S.Fx = Fx == "-" ? "" : Fx; ++Models;
		const auto A = RobotWeaponArchitecture::ForWeapon(S.Kind, S.Id);
		const auto G = RDGun::Build(S);
		const RDCore::Kit* Fixed[] = {&G.Barrel, &G.Body, &G.Dark, &G.Steel, &G.Accent, &G.Glow};
		size_t Tris = 0; bool Finite = true; double MaxX = -1e9, MinX = 1e9, Side = 0;
		auto Layer = [&](const RDCore::Kit& K, const RDCore::V3& Shift)
		{
			Tris += K.T.size();
			for (const auto& T : K.T) for (int V = 0; V < 3; ++V)
			{
				const auto P = T.P[V] + Shift;
				Finite &= std::isfinite(P.X) && std::isfinite(P.Y) && std::isfinite(P.Z) && std::fabs(RDCore::Len(T.N[V]) - 1.0) < .01;
				MaxX = (std::max)(MaxX, P.X); MinX = (std::min)(MinX, P.X);
				Side = (std::max)(Side, (std::max)(std::fabs(P.Y), std::fabs(P.Z)));
			}
		};
		for (const auto* K : Fixed) Layer(*K, RDCore::V3());
		for (const auto& R : G.Rotors) { Layer(G.SpinBarrel, R.Centre); Layer(G.SpinSteel, R.Centre); }
		Check(Finite, S.Id + ": finite geometry and unit normals");
		Check(Tris >= 2500 && Tris <= 16000, S.Id + ": rendered geometry budget " + std::to_string(Tris));
		Check(std::fabs(MaxX - G.Front) < .012 && MinX > -.3 && Side < .48, S.Id + ": muzzle and mount/cockpit clearance");
		Check(!G.Body.T.empty() && !G.Dark.T.empty() && !G.Steel.T.empty() && !G.Glow.T.empty()
			&& (!G.Barrel.T.empty() || !G.SpinBarrel.T.empty()), S.Id + ": detailed material layers");
		Check(G.Dark.Boxes.empty() && G.Steel.Boxes.empty() && G.Glow.Boxes.empty()
			&& G.Body.Boxes.size() + G.Barrel.Boxes.size() + G.SpinBarrel.Boxes.size() > 0, S.Id + ": solid collision only");
		Check(G.bSpin == (A.RotaryBarrels() > 0) && G.Rotors.size() == size_t(A.Clusters), S.Id + ": explicit rotary architecture");
		for (const auto& R : G.Rotors)
		{
			Check(R.Muzzles.size() == size_t(A.BarrelsPerCluster), S.Id + ": real bores per independent shaft");
			for (const auto& M : R.Muzzles)
			{
				int CrownVertices = 0;
				for (const auto& T : G.SpinBarrel.T) for (const auto& P : T.P)
				{
					const double Dy = P.Y - M.Y, Dz = P.Z - M.Z, Radius = std::sqrt(Dy * Dy + Dz * Dz);
					if (std::fabs(P.X - M.X) < 1e-8 && Radius > .005 && Radius < .055) ++CrownVertices;
				}
				Check(std::fabs(R.Centre.X + M.X - G.Front) < 1e-8 && CrownVertices >= 12,
					S.Id + ": scaled physical tip lies in its rendered bore crown");
			}
		}
		if (S.Id == "twinHmg")
			Check(G.FixedMuzzles.size() == 2 && G.FixedMuzzles[0].Y < 0 && G.FixedMuzzles[1].Y > 0
				&& std::fabs(G.FixedMuzzles[0].X - G.Front) < 1e-8 && std::fabs(G.FixedMuzzles[1].X - G.Front) < 1e-8,
				S.Id + ": fixed twin mouths coincide with brake ends");
		if (S.Id == "twinCannon") Check(!G.bSpin && G.FixedMuzzles.empty(), S.Id + ": two belts feed one barrel");
		if (S.Id == "mg") { auto Fast = S; Fast.FireRate = 80; Check(!RDGun::Build(Fast).bSpin, "high cyclic rate alone never creates a rotor"); }
	}
	Check(Models >= 60, "all weapon data rows were checked");
	const std::pair<const char*, int> Expected[] = {{"basicMg", 3}, {"minigun", 6}, {"vulcan", 6}, {"hellfire", 6}, {"shredder", 9}, {"reaper", 4}};
	for (const auto& E : Expected) Check(RobotWeaponArchitecture::ForWeapon("bullet", E.first).RotaryBarrels() == E.second, std::string(E.first) + ": authored barrel count");
	std::printf("GUN_MODELS_COMPLETE models=%d passed=%d failed=%d\n", Models, Passed, Failed);
	return Failed ? 1 : 0;
}
