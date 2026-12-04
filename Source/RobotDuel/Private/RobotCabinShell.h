// The cabin as solids: the boxes of RobotCockpitShapes.h with their edges taken off, and the small fittings a
// cabin has (bolts along the brow, conduits and ribs on the walls, a seat with its sticks).
//
// Plain C++ (std only, no engine types). The layout, what is covered and where the guns show, stays the business
// of MakeCabin; this only says how its pieces are finished. Everything of one material becomes one solid, so a
// cabin is three meshes and its lamps.
#pragma once

#include "RobotCockpitShapes.h"
#include "RobotCoreShapes.h"

namespace RDCab
{
	inline RDCore::V3 ToCore(const V3& A) { return RDCore::V3(A.X, A.Y, A.Z); }

	/** How much is taken off the edges of a box this size (m): enough to catch the light, never a third of its thinnest side. */
	inline double BevelOf(const V3& Size)
	{
		const double Small = std::min(Size.X, std::min(Size.Y, Size.Z));
		return std::max(0.0008, std::min(0.006, Small * 0.22));
	}

	/** One box of the cabin with its twelve edges bevelled. */
	inline void AddBevelled(RDCore::Kit& K, const Piece& P)
	{
		K.F = RDCore::Frame::At(ToCore(P.Loc)) * RDCore::Frame::Yaw(P.Yaw) * RDCore::Frame::Pitch(P.Pitch);
		K.Block(RDCore::V3(0, 0, 0), RDCore::V3(P.Size.X * 0.5, P.Size.Y * 0.5, P.Size.Z * 0.5), BevelOf(P.Size));
		K.F = RDCore::Frame();
	}

	/** The fittings of one material. None of them shows in the windscreen with the head at rest: the bolts sit on
	 *  the brow, the rest on the walls and round the seat, where the pilot finds them by looking about. */
	inline void AddFittings(RDCore::Kit& K, const Fit& F, EMat Mat)
	{
		typedef RDCore::V3 P3;
		const double D = F.Depth;
		const double Roof = (F.BrowV + 0.35) * D * TanV, Floor = -0.82, Back = -1.25 * D;
		const double Wall = (F.PillarU + F.PillarLean + 0.06) * D - 0.03; // the inner face of a side wall
		K.F = RDCore::Frame();
		if (Mat == EMat::Panel)
		{
			// Instrument housings are removable assemblies, not featureless cubes: four captive hex fasteners
			// sit in each front face. They add no separate components or materials to the merged cabin mesh.
			for (const Piece& P : MakeCabin(F))
			{
				if (P.Mat != EMat::Panel || P.Pitch != 0 || P.Yaw != 0 || P.Size.X > 0.12 || P.Loc.X < 0.35 || P.Size.Y < 0.05 || P.Size.Z < 0.045) continue;
				for (double Sy : { -1.0, 1.0 })
					for (double Sz : { -1.0, 1.0 })
					{
						const P3 A(P.Loc.X - P.Size.X * 0.5 - 0.001, P.Loc.Y + Sy * (P.Size.Y * 0.5 - 0.009), P.Loc.Z + Sz * (P.Size.Z * 0.5 - 0.009));
						K.Tube(A, A - P3(0.004, 0, 0), 0.0035, 0.0035, 6, true, false);
					}
			}
			// bolt heads along the brow, a hand apart
			const double Z = std::min(Roof - 0.02, (F.BrowV + 0.07) * D * TanV), Reach = F.PillarU * D * TanH * 0.92;
			const int N = std::max(4, int(2.0 * Reach / 0.11));
			for (int I = 0; I <= N; ++I)
			{
				const double Y = -Reach + 2.0 * Reach * double(I) / double(N);
				K.Tube(P3(D - 0.039, Y, Z), P3(D - 0.046, Y, Z), 0.007, 0.006, 6, true, false);
			}
			for (double S : { -1.0, 1.0 })
			{
				// two conduits along the wall over the window
				const double Zc = std::min(Roof - 0.03, F.SideBrow + 0.06);
				K.Tube(P3(D - 0.05, S * (Wall - 0.012), Zc), P3(Back + 0.02, S * (Wall - 0.012), Zc), 0.009, 0.009, 10);
				K.Tube(P3(D - 0.05, S * (Wall - 0.009), Zc - 0.026), P3(Back + 0.02, S * (Wall - 0.009), Zc - 0.026), 0.006, 0.006, 8);
				// the columns of the two sticks
				K.Tube(P3(0.20, S * 0.30, -0.52), P3(0.235, S * 0.30, -0.41), 0.012, 0.010, 10);
			}
		}
		else if (Mat == EMat::Frame)
		{
			for (double S : { -1.0, 1.0 })
			{
				// clamps that hold the conduits, and ribs that stiffen the wall under the window
				const double Zc = std::min(Roof - 0.03, F.SideBrow + 0.06);
				for (double X = D - 0.18; X > Back + 0.1; X -= 0.34)
					K.Block(P3(X, S * (Wall - 0.008), Zc - 0.012), P3(0.012, 0.008, 0.030), 0.003);
				const double RibTop = F.SideSill - 0.05, RibLow = Floor + 0.06;
				if (RibTop - RibLow > 0.12)
					for (double X : { 0.62 * D, 0.24 * D, -0.14 * D, -0.52 * D })
						K.Block(P3(X, S * (Wall - 0.007), (RibTop + RibLow) * 0.5), P3(0.014, 0.007, (RibTop - RibLow) * 0.5), 0.004);
				// arm rest and the grip of the stick at its end
				K.Block(P3(-0.04, S * 0.30, -0.53), P3(0.21, 0.036, 0.018), 0.010);
				K.Tube(P3(0.235, S * 0.30, -0.41), P3(0.262, S * 0.30, -0.315), 0.019, 0.016, 12);
				K.Ellipsoid(P3(0.264, S * 0.30, -0.310), P3(0.017, 0.017, 0.012), 10, 6);
			}
			// the seat: pan, the roll at its front edge, the back with its head rest
			K.Block(P3(-0.22, 0, -0.63), P3(0.23, 0.23, 0.035), 0.014);
			K.Tube(P3(0.01, -0.21, -0.615), P3(0.01, 0.21, -0.615), 0.028, 0.028, 12);
			K.F = RDCore::Frame::At(P3(-0.47, 0, -0.33)) * RDCore::Frame::Pitch(-12.0);
			K.Block(P3(0, 0, 0), P3(0.035, 0.21, 0.30), 0.014);
			K.Block(P3(0.01, 0, 0.36), P3(0.035, 0.11, 0.07), 0.016);
			K.F = RDCore::Frame();
		}
		else if (Mat == EMat::Paint)
		{
			// a band of the robot's own colour round each stick, under the grip
			for (double S : { -1.0, 1.0 })
				K.Tube(P3(0.231, S * 0.30, -0.425), P3(0.236, S * 0.30, -0.408), 0.0135, 0.0135, 10);
		}

		// Continuous compression seals follow the actual hull's window opening. They sit on the metal, outside
		// the pane, rather than floating across the view. Small couplings break the long service runs into things
		// that could be removed and maintained.
		if (Mat == EMat::Frame)
		{
			const double SealZ = (F.BrowV + 0.028) * D * TanV;
			K.Tube(P3(D - 0.046, -F.PillarU * D, SealZ), P3(D - 0.046, F.PillarU * D, SealZ), 0.007, 0.007, 10);
			for (double S : { -1.0, 1.0 })
			{
				K.Tube(P3(D - 0.039, S * (F.PillarU + 0.035) * D, F.BrowV * D * TanV),
					P3(D - 0.039, S * (F.PillarU + F.PillarLean + 0.035) * D, F.RailV * D * TanV), 0.006, 0.006, 10);
				for (double X : { -0.65 * D, 0.45 * D })
					K.Block(P3(X, S * (Wall - 0.019), F.SideSill - 0.095), P3(0.024, 0.026, 0.045), 0.006);
			}
		}

		// Each frame's service equipment follows its role. Housings are bolted below the side windows: a pilot
		// sees them while checking a side console, with no extra silhouette over an enemy or a gun muzzle.
		const bool Heavy = F.Chassis == "juggernaut" || F.Chassis == "titan" || F.Chassis == "anvil" || F.Chassis == "aegis";
		const bool Electronic = F.Chassis == "hornet" || F.Chassis == "specter" || F.Chassis == "heron";
		const bool Service = F.Chassis == "warden";
		const double CabinetX = Electronic ? 0.12 * D : Heavy ? -0.18 * D : 0.32 * D;
		const double CabinetTop = F.SideSill - 0.075;
		const double CabinetH = Heavy ? 0.30 : Electronic ? 0.22 : 0.18;
		const double CabinetL = Service ? 0.60 : Electronic ? 0.36 : Heavy ? 0.48 : 0.28;
		for (double S : { -1.0, 1.0 })
		{
			const double FaceY = S * (Wall - 0.052);
			if (Mat == EMat::Frame)
			{
				K.Block(P3(CabinetX, S * (Wall - 0.025), CabinetTop - CabinetH * 0.5), P3(CabinetL * 0.5, 0.027, CabinetH * 0.5), 0.012);
				// Removable cover gasket inside the raised rim.
				for (double Xs : { -1.0, 1.0 })
					K.Block(P3(CabinetX + Xs * (CabinetL * 0.5 - 0.016), FaceY, CabinetTop - CabinetH * 0.5), P3(0.004, 0.005, CabinetH * 0.5 - 0.018), 0.002);
			}
			if (Mat == EMat::Panel)
			{
				K.Block(P3(CabinetX, FaceY, CabinetTop - CabinetH * 0.5), P3(CabinetL * 0.5 - 0.024, 0.007, CabinetH * 0.5 - 0.024), 0.006);
				for (double Xs : { -1.0, 1.0 })
					for (double Zs : { -1.0, 1.0 })
					{
						const P3 A(CabinetX + Xs * (CabinetL * 0.5 - 0.015), FaceY - S * 0.008, CabinetTop - CabinetH * 0.5 + Zs * (CabinetH * 0.5 - 0.015));
						K.Tube(A, A + P3(0, -S * 0.006, 0), 0.005, 0.005, 6, true, false);
					}
				const int Rows = Electronic ? 5 : Heavy ? 4 : 3;
				for (int I = 0; I < Rows; ++I)
				{
					const double X = CabinetX + (double(I) / double(Rows - 1) - 0.5) * (CabinetL - 0.10);
					// Guarded connectors on EW/optics cabinets, louvres on heat/power cabinets.
					if (Electronic)
					{
						K.Tube(P3(X, FaceY - S * 0.009, CabinetTop - 0.08), P3(X, FaceY - S * 0.023, CabinetTop - 0.08), 0.014, 0.012, 10, true, false);
						K.Tube(P3(X, FaceY - S * 0.021, CabinetTop - 0.08), P3(X, FaceY - S * 0.021, CabinetTop - CabinetH + 0.02), 0.005, 0.005, 8);
					}
					else K.Block(P3(X, FaceY - S * 0.010, CabinetTop - CabinetH * 0.5), P3(0.010, 0.010, CabinetH * 0.5 - 0.055), 0.003);
				}
			}
			if (Mat == EMat::Paint)
			{
				// Identification strip is inset behind its protective frame; the medical/service frame gets a
				// broad cross, the military frames a short serial-bar group. No luminous decorative screen.
				const double X = CabinetX - CabinetL * 0.30, Z = CabinetTop - CabinetH * 0.5;
				K.Block(P3(X, FaceY - S * 0.017, Z), P3(0.021, 0.003, 0.005), 0.001);
				if (Service) K.Block(P3(X, FaceY - S * 0.018, Z), P3(0.005, 0.003, 0.021), 0.001);
			}
		}
	}

	/** Everything of one material in the cabin as one solid (m, cabin space). Lamps and cracks are not part of it:
	 *  they are lit and drawn one by one. bFittings false gives the bevelled boxes alone. */
	inline RDCore::Kit MakeShell(const Fit& F, EMat Mat, bool bFittings = true)
	{
		RDCore::Kit K;
		K.bCollide = false;
		if (Mat == EMat::Lamp || Mat == EMat::Crack) return K;
		for (const Piece& P : MakeCabin(F))
			if (P.Mat == Mat) AddBevelled(K, P);
		if (bFittings) AddFittings(K, F, Mat);
		return K;
	}

	/** All diffuser segments of one lighting circuit share one owner-only solid and material. */
	inline RDCore::Kit MakeLightingShell(const Fit& F, int Role)
	{
		RDCore::Kit K;
		K.bCollide = false;
		for (const Piece& P : MakeCabin(F))
			if (P.Mat == EMat::Lamp && P.Lamp == Role) AddBevelled(K, P);
		return K;
	}
}
