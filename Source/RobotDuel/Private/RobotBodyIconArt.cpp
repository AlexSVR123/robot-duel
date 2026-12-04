// See RobotBodyIconArt.h. No engine headers here: Tools/Icons/body_preview.cpp builds this file alone.
#include "RobotBodyIconArt.h"

#include "RobotCoreShapes.h"

#include <algorithm>
#include <cstring>
#include <deque>
#include <map>

namespace RobotBodyIcon
{
namespace
{
	using namespace RDCore;

	/** One solid piece of one part. Ink lines are drawn where two pieces meet. */
	struct FChunk
	{
		EPart Part = Torso;
		ELayer Layer = ELayer::Paint;
		Kit K;
	};

	struct FScene
	{
		std::deque<FChunk> Chunks;
		Kit& Add(EPart P, ELayer L, const Frame& F = Frame())
		{
			Chunks.emplace_back();
			Chunks.back().Part = P; Chunks.back().Layer = L; Chunks.back().K.F = F; Chunks.back().K.bCollide = false;
			return Chunks.back().K;
		}
		/** A chamfered box: centre, full size. */
		void Box(EPart P, ELayer L, const Frame& F, const V3& C, const V3& Size, double Bev = 0.05)
		{
			Add(P, L, F).Block(C, Size * 0.5, Bev);
		}
		void Tube(EPart P, ELayer L, const Frame& F, const V3& A, const V3& B, double RA, double RB, int Sides = 14)
		{
			Add(P, L, F).Tube(A, B, RA, RB, Sides);
		}
	};

	bool Is(const char* A, const char* B) { return A && std::strcmp(A, B) == 0; }

	// ---- legs: the shapes of ARobotPawn::BuildModel, in ground space (Z = 0 is the ground)

	void BuildLegs(FScene& S, const FSpec& Q)
	{
		const double W = Q.W, Dp = Q.D, Hip = Q.Hip;
		for (int Side = 0; Side < 2; ++Side)
		{
			const double Sg = Side == 0 ? -1.0 : 1.0;
			const EPart P = Side == 0 ? LegL : LegR;
			if (Is(Q.Legs, "tracks"))
			{
				const double Y = Sg * (W * 0.5 + 0.05), L = Dp + 1.6, Hl = L * 0.5;
				Kit& Belt = S.Add(P, ELayer::Dark);
				Belt.Fin({ { -Hl + 0.4, 0.0 }, { Hl - 0.4, 0.0 }, { Hl, Hip * 0.3 }, { Hl, Hip * 0.64 }, { Hl - 0.32, Hip },
					{ -Hl + 0.32, Hip }, { -Hl, Hip * 0.64 }, { -Hl, Hip * 0.3 } }, Y - 0.45, Y + 0.45, 0.05);
				// tread bars over the top run and down the nose
				const int Bars = 9;
				for (int k = 0; k < Bars; ++k)
					S.Box(P, ELayer::Steel, Frame(), V3(-Hl + 0.42 + (L - 0.84) * k / double(Bars - 1), Y, Hip + 0.02), V3(0.13, 0.86, 0.07), 0.02);
				for (int k = 0; k < 3; ++k)
					S.Box(P, ELayer::Steel, Frame(), V3(Hl + 0.02, Y, Hip * (0.06 + 0.09 * k) + 0.02), V3(0.07, 0.86, 0.09), 0.02);
				S.Box(P, ELayer::Plate, Frame(), V3(Hl + 0.05, Y, Hip * 0.55), V3(0.09, 0.8, Hip * 0.46), 0.03);
				S.Box(P, ELayer::Plate, Frame(), V3(0, Y + Sg * 0.48, Hip * 0.6), V3(Dp + 1.0, 0.08, Hip * 0.45), 0.03);
				S.Box(P, ELayer::Steel, Frame(), V3(0, Y - Sg * 0.5, Hip * 0.82), V3(0.5, 0.3, 0.3), 0.05); // the mount under the hull
			}
			else if (Is(Q.Legs, "hover"))
			{
				const double Y = Sg * W * 0.32;
				S.Box(P, ELayer::Steel, Frame(), V3(0, Y, Hip * 0.78), V3(0.35, 0.35, Hip * 0.46), 0.06);
				S.Box(P, ELayer::Dark, Frame(), V3(0, Y, Hip * 0.35), V3(1.6, 1.0, Hip * 0.5), 0.14);
				S.Box(P, ELayer::Plate, Frame(), V3(0, Y, Hip * 0.62), V3(1.3, 0.8, 0.08), 0.03);
				S.Box(P, ELayer::Plate, Frame(), V3(0.84, Y, Hip * 0.35), V3(0.08, 0.8, Hip * 0.4), 0.03);
				S.Box(P, ELayer::Plate, Frame(), V3(0, Y + Sg * 0.54, Hip * 0.35), V3(1.3, 0.08, Hip * 0.4), 0.03);
				S.Tube(P, ELayer::Steel, Frame(), V3(0, Y, Hip * 0.02), V3(0, Y, Hip * 0.14), 0.52, 0.58, 18);
				S.Tube(P, ELayer::Glow, Frame(), V3(0, Y, 0.0), V3(0, Y, Hip * 0.05), 0.4, 0.46, 18);
			}
			else if (Is(Q.Legs, "paws"))
			{
				const double Y = Sg * W * 0.32;
				for (int k = 0; k < 2; ++k)
				{
					const double X = (k == 0 ? 1.0 : -1.0) * Dp * 0.35;
					// the hock half way up (RobotLegFit::Knee), the paw plate on the upper leg above it (RobotLegFit::Shells)
					const Frame F = Frame::At(X, Y, Hip * 0.5);
					S.Box(P, ELayer::Paint, F, V3(0, 0, Hip * 0.22), V3(0.44, 0.44, Hip * 0.56), 0.07);
					S.Box(P, ELayer::Dark, F, V3(0, 0, -Hip * 0.22), V3(0.34, 0.34, Hip * 0.52), 0.06);
					S.Tube(P, ELayer::Steel, F, V3(0, -0.27, 0), V3(0, 0.27, 0), 0.19, 0.19);
					const double Lo = std::max(Hip * 0.4, Hip * 0.5 + 0.02), Hi = Hip * 0.8;
					S.Box(P, ELayer::Plate, F, V3(0.24, 0, (Lo + Hi) * 0.5 - Hip * 0.5), V3(0.08, 0.36, Hi - Lo), 0.03);
					S.Add(P, ELayer::Dark).Block(V3(X + 0.15, Y, 0.1), V3(0.3, 0.225, 0.1), 0.04, 0.7, 0.6, -0.03);
				}
			}
			else // walker, strider
			{
				const bool bStrider = Is(Q.Legs, "strider");
				const double Y = Sg * W * 0.32;
				const Frame Thigh = Frame::At(0, Y, Hip * 0.72) * Frame::Pitch(bStrider ? 18.0 : 0.0);
				const Frame Shin = Frame::At(bStrider ? -0.1 : 0.0, Y, Hip * 0.28) * Frame::Pitch(bStrider ? -22.0 : 0.0);
				S.Box(P, ELayer::Paint, Thigh, V3(), V3(0.6, 0.55, Hip * 0.56), 0.08);
				S.Box(P, ELayer::Paint, Shin, V3(), V3(0.5, 0.48, Hip * 0.56), 0.07);
				S.Tube(P, ELayer::Steel, Frame(), V3(bStrider ? -0.12 : 0.02, Y - 0.33, Hip * 0.5), V3(bStrider ? -0.12 : 0.02, Y + 0.33, Hip * 0.5), 0.2, 0.2);
				S.Tube(P, ELayer::Steel, Frame(), V3(0, Y - 0.3, Hip * 0.97), V3(0, Y + 0.3, Hip * 0.97), 0.17, 0.17);
				S.Add(P, ELayer::Dark).Block(V3(0.15, Y, 0.11), V3(0.5, 0.325, 0.11), 0.04, 0.78, 0.55, -0.04);
				S.Box(P, ELayer::Plate, Thigh, V3(0.34, 0, -Hip * 0.02), V3(0.08, 0.5, Hip * 0.35), 0.03);
				S.Box(P, ELayer::Plate, Thigh, V3(0, Sg * 0.365, -Hip * 0.02), V3(0.5, 0.08, Hip * 0.35), 0.03);
				// below the knee nothing comes lower than 0.75 m, clear of the foot, nor up to the knee (half way up the leg):
				// the numbers of RobotLegFit::Shells
				const double ShinFloor = 0.75, KneeCeil = Hip * 0.5 - 0.02;
				if (!bStrider)
				{
					const double Lo = std::max(Hip * 0.125, ShinFloor), Hi = std::min(std::max(Hip * 0.475, Lo + 0.16), KneeCeil);
					S.Box(P, ELayer::Plate, Shin, V3(0.3, 0, (Lo + Hi) * 0.5 - Hip * 0.28), V3(0.08, 0.45, Hi - Lo), 0.03);
					S.Box(P, ELayer::Plate, Shin, V3(0, Sg * 0.27, (Lo + Hi) * 0.5 - Hip * 0.28), V3(0.45, 0.08, Hi - Lo), 0.03);
				}
				else S.Tube(P, ELayer::Steel, Frame(), V3(-0.3, Y, Hip * 0.78), V3(-0.22, Y, Hip * 0.3), 0.05, 0.05, 8); // the piston behind the reversed knee
				if (Is(Q.Chassis, "aegis"))
				{
					S.Box(P, ELayer::Paint, Frame::At(0.17, Y, KneeCeil - 0.246) * Frame::Pitch(-12.0), V3(), V3(0.48, 0.62, 0.40), 0.08);
					const double Lo = std::max(Hip * 0.08, ShinFloor), Hi = std::max(Hip * 0.32, Lo + 0.16);
					S.Box(P, ELayer::Paint, Frame(), V3(0.32, Y, (Lo + Hi) * 0.5), V3(0.18, 0.56, Hi - Lo), 0.04);
				}
			}
		}
	}

	// ---- guns: one shape per weapon family, +X out of the mount

	void BuildGun(FScene& S, EPart P, EGun G, const V3& Mount, double Sc)
	{
		if (G == EGun::None) return;
		const Frame F = Frame::At(Mount);
		auto B = [&](ELayer L, double X, double Y, double Z, double Sx, double Sy, double Sz, double Bev = 0.04) { S.Box(P, L, F, V3(X, Y, Z) * Sc, V3(Sx, Sy, Sz) * Sc, Bev * Sc); };
		auto T = [&](ELayer L, double X0, double X1, double R0, double R1, double Y = 0, double Z = 0) { S.Tube(P, L, F, V3(X0, Y, Z) * Sc, V3(X1, Y, Z) * Sc, R0 * Sc, R1 * Sc); };
		switch (G)
		{
		case EGun::Rocket:
			B(ELayer::Steel, 0.3, 0, 0, 0.9, 0.72, 0.72, 0.06);
			for (int i = 0; i < 4; ++i)
			{
				const double Y = (i % 2 ? 0.17 : -0.17), Z = (i / 2 ? 0.17 : -0.17);
				T(ELayer::Accent, 0.70, 0.79, 0.15, 0.15, Y, Z);
				T(ELayer::Dark, 0.72, 0.81, 0.10, 0.10, Y, Z);
			}
			break;
		case EGun::Shell:
			B(ELayer::Steel, 0.2, 0, 0, 0.8, 0.5, 0.5, 0.06);
			T(ELayer::Dark, 0.6, 1.6, 0.13, 0.12);
			T(ELayer::Steel, 1.5, 1.83, 0.19, 0.19);
			T(ELayer::Dark, 1.80, 1.85, 0.11, 0.11);
			break;
		case EGun::Rail:
			B(ELayer::Steel, 0.2, 0, 0, 1.0, 0.36, 0.4, 0.05);
			B(ELayer::Dark, 1.1, 0.11, 0, 1.8, 0.07, 0.18, 0.02);
			B(ELayer::Dark, 1.1, -0.11, 0, 1.8, 0.07, 0.18, 0.02);
			B(ELayer::Glow, 1.1, 0, 0, 1.7, 0.05, 0.05, 0.01);
			break;
		case EGun::Flame:
			T(ELayer::Steel, -0.25, 0.45, 0.2, 0.2, 0, 0.12);
			T(ELayer::Dark, 0.3, 1.1, 0.07, 0.07, 0, -0.05);
			T(ELayer::Steel, 1.05, 1.29, 0.08, 0.14, 0, -0.05);
			T(ELayer::Glow, 1.27, 1.31, 0.09, 0.09, 0, -0.05);
			break;
		case EGun::Energy:
			B(ELayer::Steel, 0.2, 0, 0, 0.8, 0.38, 0.38, 0.05);
			T(ELayer::Dark, 0.5, 1.22, 0.11, 0.11);
			for (int i = 0; i < 3; ++i) T(ELayer::Glow, 0.68 + i * 0.2, 0.74 + i * 0.2, 0.17, 0.17);
			T(ELayer::Glow, 1.22, 1.32, 0.13, 0.09);
			break;
		default: // bullets
			B(ELayer::Steel, 0.15, 0, 0, 0.8, 0.36, 0.42, 0.05);
			T(ELayer::Dark, 0.55, 1.6, 0.07, 0.07);
			T(ELayer::Steel, 1.5, 1.75, 0.1, 0.1);
			T(ELayer::Dark, 1.72, 1.77, 0.055, 0.055);
			break;
		}
	}

	// ---- box frames: torso, cockpit and arms as ARobotPawn::BuildModel lays them out

	void BuildBoxCore(FScene& S, const FSpec& Q)
	{
		const double W = Q.W, H = Q.H, Dp = Q.D, As = Q.ArmScale;
		const Frame T = Frame::At(0, 0, Q.Hip);
		S.Box(Torso, ELayer::Paint, T, V3(0, 0, H * 0.5), V3(Dp, W, H), 0.1);
		S.Box(Torso, ELayer::Dark, T, V3(0, 0, -0.1), V3(Dp * 0.6, W * 0.5, 0.3), 0.06); // pelvis under the hull
		{
			const int Cols = (std::max)(1, Q.PlateCols), Rows = (std::max)(1, Q.PlateRows);
			const double GW = W * 0.8 / Cols, GH = H * 0.7 / Rows;
			for (int c = 0; c < Cols; ++c)
				for (int r = 0; r < Rows; ++r)
				{
					const V3 C(Dp * 0.5 + 0.05, -W * 0.4 + GW * (c + 0.5), H * 0.18 + GH * (r + 0.5));
					S.Box(Torso, ELayer::Plate, T, C, V3(0.1, GW * 0.92, GH * 0.92), 0.035);
					S.Box(Torso, ELayer::Accent, T, C + V3(0.05, 0, GH * 0.26), V3(0.03, GW * 0.5, GH * 0.09), 0.01);
				}
		}
		for (int Side = 0; Side < 2; ++Side)
		{
			const double Sg = Side == 0 ? -1.0 : 1.0;
			for (int c = 0; c < 2; ++c)
				for (int r = 0; r < 2; ++r)
					S.Box(Torso, ELayer::Plate, T, V3(-Dp * 0.2 + c * Dp * 0.4, Sg * (W * 0.5 + 0.04), H * 0.32 + r * H * 0.36), V3(Dp * 0.36, 0.08, H * 0.32), 0.03);
		}
		for (int k = 0; k < 2; ++k)
			S.Box(Torso, ELayer::Plate, T, V3(-Dp * 0.22 + k * Dp * 0.44, 0, H + 0.04), V3(Dp * 0.4, W * 0.7, 0.08), 0.03);
		for (int k = 0; k < 2; ++k)
			S.Box(Torso, ELayer::Plate, T, V3(Dp * 0.5 + 0.04, (k ? 1.0 : -1.0) * W * 0.2, H * 0.07), V3(0.08, W * 0.32, H * 0.12), 0.03);

		// cockpit
		{
			V3 Sz, Loc;
			if (Is(Q.CockpitStyle, "top")) { Sz = V3(Dp * 0.45, W * 0.45, H * 0.35); Loc = V3(Dp * 0.12, 0, H + Sz.Z * 0.5); }
			else if (Is(Q.CockpitStyle, "collar")) { Sz = V3(Dp * 0.35, W * 0.4, H * 0.3); Loc = V3(Dp * 0.3, 0, H + Sz.Z * 0.4); }
			else if (Is(Q.CockpitStyle, "cat")) { Sz = V3(Dp * 0.3, W * 0.55, H * 0.45); Loc = V3(Dp * 0.5 + Sz.X * 0.35, 0, H * 0.62); }
			else { Sz = V3(Dp * 0.3, W * 0.5, H * 0.35); Loc = V3(Dp * 0.5 + Sz.X * 0.3, 0, H * 0.72); }
			S.Box(Cockpit, ELayer::Paint, T, Loc, Sz, 0.07);
			S.Box(Cockpit, ELayer::Glass, T, Loc + V3(Sz.X * 0.5 + 0.01, 0, Sz.Z * 0.1), V3(0.06, Sz.Y * 0.8, Sz.Z * 0.46), 0.02);
			for (int i = -1; i <= 1; ++i)
				S.Box(Cockpit, ELayer::Glow, T, Loc + V3(Sz.X * 0.5 + 0.045, i * Sz.Y * 0.2, Sz.Z * 0.1), V3(0.03, Sz.Y * 0.09, Sz.Z * 0.14), 0.01);
			for (int Side = 0; Side < 2; ++Side)
				S.Box(Cockpit, ELayer::Plate, T, Loc + V3(0, (Side ? 1.0 : -1.0) * (Sz.Y * 0.5 + 0.04), 0), V3(Sz.X * 0.8, 0.08, Sz.Z * 0.7), 0.03);
		}

		// arms, their guns, the shoulder guns
		for (int Side = 0; Side < 2; ++Side)
		{
			const double Sg = Side == 0 ? -1.0 : 1.0;
			const EPart P = Side == 0 ? ArmL : ArmR;
			const Frame A = T * Frame::At(0, Sg * (W * 0.5 + 0.4 * As), H * 0.6);
			S.Box(P, ELayer::Paint, A, V3(), V3(0.9, 0.6, 1.0) * As, 0.07 * As);
			S.Box(P, ELayer::Dark, A, V3(0, -Sg * 0.3 * As, 0.3 * As), V3(0.4, 0.3, 0.4) * As, 0.04);
			S.Box(P, ELayer::Plate, A, V3(0, Sg * (0.3 * As + 0.04), 0), V3(0.7, 0.08, 0.8) * As, 0.03);
			S.Box(P, ELayer::Plate, A, V3(0, 0, 0.5 * As + 0.04), V3(0.7, 0.5, 0.08) * As, 0.03);
			S.Box(P, ELayer::Accent, A, V3(0.45 * As + 0.01, 0, 0.3 * As), V3(0.03, 0.4 * As, 0.07 * As), 0.01);
			BuildGun(S, Side == 0 ? GunArmL : GunArmR, Q.Guns[Side], A.P(V3(0.45 * As, 0, -0.1 * As)), (std::max)(0.75, As));
			if (Q.Guns[2 + Side] != EGun::None)
			{
				const EPart Gp = Side == 0 ? GunShoulderL : GunShoulderR;
				const V3 Mount = T.P(V3(Dp * 0.05, Sg * W * 0.3, H + 0.35));
				S.Box(Gp, ELayer::Dark, Frame::At(Mount), V3(-0.2, 0, -0.2), V3(0.5, 0.4, 0.3), 0.04);
				BuildGun(S, Gp, Q.Guns[2 + Side], Mount, 1.0);
			}
		}
	}

	// ---- sculpted frames: the game's own triangles

	const Model& Sculpted(const std::string& Id)
	{
		static std::map<std::string, Model> Cache;
		auto It = Cache.find(Id);
		if (It == Cache.end()) It = Cache.emplace(Id, Build(Id)).first;
		return It->second;
	}

	void BuildSculptedCore(FScene& S, const FSpec& Q)
	{
		const Model& M = Sculpted(Q.Chassis);
		const V3 Up(0, 0, Q.Hip);
		auto Copy = [&](const Piece& Pc, EPart P, const V3& Offset, bool bMirror)
		{
			if (Pc.K.T.empty()) return;
			Kit& K = S.Add(P, Pc.Layer);
			K.T.reserve(Pc.K.T.size());
			for (const Tri& Tr : Pc.K.T)
			{
				Tri O;
				for (int I = 0; I < 3; ++I) { O.P[I] = (bMirror ? MirY(Tr.P[I]) : Tr.P[I]) + Offset; O.N[I] = bMirror ? MirY(Tr.N[I]) : Tr.N[I]; }
				K.T.push_back(O);
			}
		};
		for (const Piece& Pc : M.Pieces)
		{
			if (Pc.Zone != EZone::Arm) { Copy(Pc, Pc.Zone == EZone::Cockpit ? Cockpit : Torso, Up, false); continue; }
			Copy(Pc, ArmR, Up + M.ArmPivot, false);
			Copy(Pc, ArmL, Up + MirY(M.ArmPivot), true);
		}
		for (int Side = 0; Side < 2; ++Side)
		{
			const bool bLeft = Side == 0;
			const V3 Pivot = bLeft ? MirY(M.ArmPivot) : M.ArmPivot, Mount = bLeft ? MirY(M.ArmMount) : M.ArmMount;
			BuildGun(S, bLeft ? GunArmL : GunArmR, Q.Guns[Side], Up + Pivot + Mount, M.GunScale);
			BuildGun(S, bLeft ? GunShoulderL : GunShoulderR, Q.Guns[2 + Side], Up + (bLeft ? MirY(M.ShoulderMount) : M.ShoulderMount), 1.0);
		}
	}

	// ---- the painter: a small software render, then one tile per part

	constexpr int SS = 4; // samples per pixel, each way
	constexpr double Elevation = 20.0;

	struct FSample
	{
		float Depth = -1e9f, Lum = 0.f;
		float Nx = 0.f, Ny = 0.f, Nz = 1.f;
		unsigned short Chunk = 0xffff;
		unsigned char Part = 0xff;
	};

	float Albedo(ELayer L)
	{
		switch (L)
		{
		case ELayer::Paint: return 1.0f;
		case ELayer::Plate: return 0.9f;
		case ELayer::Steel: return 0.66f;
		case ELayer::Accent: return 0.74f;
		case ELayer::Dark: return 0.46f;
		case ELayer::Glass: return 0.3f;
		default: return 1.0f; // glow
		}
	}
}

FIcon Paint(const FSpec& Spec, int Size, unsigned char* Dest, int Stride)
{
	FIcon Icon;
	if (Size < 8 || !Dest) return Icon;
	for (int y = 0; y < Size * Grid; ++y) std::memset(Dest + size_t(y) * Stride, 0, size_t(Size) * Grid * 4);

	FScene Scene;
	BuildLegs(Scene, Spec);
	if (IsSculpted(Spec.Chassis)) BuildSculptedCore(Scene, Spec);
	else BuildBoxCore(Scene, Spec);

	// the view: from the front and above, mirrored (the robot's +Y is to the right of the picture)
	const double Ce = std::cos(Elevation * RdDeg), Se = std::sin(Elevation * RdDeg);
	auto Sx = [](const V3& P) { return P.Y; };
	auto Sy = [&](const V3& P) { return P.Z * Ce - P.X * Se; };
	auto Sz = [&](const V3& P) { return P.X * Ce + P.Z * Se; };
	double HalfW = 0.1, Lo = 1e9, Hi = -1e9;
	for (const FChunk& C : Scene.Chunks)
		for (const Tri& T : C.K.T)
			for (const V3& P : T.P) { HalfW = (std::max)(HalfW, std::fabs(Sx(P))); Lo = (std::min)(Lo, Sy(P)); Hi = (std::max)(Hi, Sy(P)); }
	if (Hi <= Lo) return Icon;
	const int N = Size * SS;
	const double Margin = (std::max)(1.5, Size * 0.02) * SS;
	const double Scale = (std::min)((N - 2 * Margin) / (2 * HalfW), (N - 2 * Margin) / (Hi - Lo));
	const double Ox = N * 0.5, Oy = N * 0.5 + (Hi + Lo) * 0.5 * Scale;

	std::vector<FSample> Buf(size_t(N) * N);
	const V3 Light = Norm(V3(-0.42, 0.62, 0.66)); // screen right, screen up, toward the viewer
	unsigned short ChunkId = 0;
	for (const FChunk& C : Scene.Chunks)
	{
		const float Alb = Albedo(C.Layer);
		const bool bGlow = C.Layer == ELayer::Glow;
		for (const Tri& T : C.K.T)
		{
			double X[3], Y[3], Z[3];
			V3 Nv[3];
			for (int I = 0; I < 3; ++I)
			{
				X[I] = Ox + Sx(T.P[I]) * Scale; Y[I] = Oy - Sy(T.P[I]) * Scale; Z[I] = Sz(T.P[I]);
				Nv[I] = V3(T.N[I].Y, T.N[I].Z * Ce - T.N[I].X * Se, T.N[I].X * Ce + T.N[I].Z * Se);
			}
			const double Area = (X[1] - X[0]) * (Y[2] - Y[0]) - (X[2] - X[0]) * (Y[1] - Y[0]);
			if (std::fabs(Area) < 1e-9) continue;
			const int X0 = (std::max)(0, int(std::floor((std::min)(X[0], (std::min)(X[1], X[2]))))), X1 = (std::min)(N - 1, int(std::ceil((std::max)(X[0], (std::max)(X[1], X[2])))));
			const int Y0 = (std::max)(0, int(std::floor((std::min)(Y[0], (std::min)(Y[1], Y[2]))))), Y1 = (std::min)(N - 1, int(std::ceil((std::max)(Y[0], (std::max)(Y[1], Y[2])))));
			for (int Py = Y0; Py <= Y1; ++Py)
				for (int Px = X0; Px <= X1; ++Px)
				{
					const double Cx = Px + 0.5, Cy = Py + 0.5;
					const double W0 = ((X[1] - Cx) * (Y[2] - Cy) - (X[2] - Cx) * (Y[1] - Cy)) / Area;
					const double W1 = ((X[2] - Cx) * (Y[0] - Cy) - (X[0] - Cx) * (Y[2] - Cy)) / Area;
					const double W2 = 1.0 - W0 - W1;
					if (W0 < 0 || W1 < 0 || W2 < 0) continue;
					const float Depth = float(W0 * Z[0] + W1 * Z[1] + W2 * Z[2]);
					FSample& Sm = Buf[size_t(Py) * N + Px];
					if (Depth <= Sm.Depth) continue;
					V3 Nn = Norm(Nv[0] * W0 + Nv[1] * W1 + Nv[2] * W2);
					if (Nn.Z < 0) Nn = -Nn;
					Sm.Depth = Depth;
					Sm.Nx = float(Nn.X); Sm.Ny = float(Nn.Y); Sm.Nz = float(Nn.Z);
					Sm.Lum = bGlow ? 1.f : Alb * float(0.36 + 0.64 * (std::max)(0.0, Dot(Nn, Light)));
					Sm.Chunk = ChunkId;
					Sm.Part = static_cast<unsigned char>(C.Part);
				}
		}
		++ChunkId;
	}

	// ink: where two surfaces meet, and a line round the whole robot
	std::vector<float> Ink(size_t(N) * N, 0.f);
	auto Mark = [&](int X, int Y, float V) { float& I = Ink[size_t(Y) * N + X]; I = (std::max)(I, V); };
	for (int Y = 0; Y < N; ++Y)
		for (int X = 0; X < N; ++X)
		{
			const FSample& A = Buf[size_t(Y) * N + X];
			for (int Dir = 0; Dir < 2; ++Dir)
			{
				const int Bx = X + (Dir == 0), By = Y + (Dir == 1);
				if (Bx >= N || By >= N) continue;
				const FSample& B = Buf[size_t(By) * N + Bx];
				const bool bA = A.Part != 0xff, bB = B.Part != 0xff;
				if (!bA && !bB) continue;
				float V = 0.f;
				if (bA != bB) V = 1.f;
				else if (A.Part != B.Part) V = 1.f;
				else if (std::fabs(A.Depth - B.Depth) > 0.09f) V = 0.8f;
				else if (A.Chunk != B.Chunk) V = 0.55f;
				else if (A.Nx * B.Nx + A.Ny * B.Ny + A.Nz * B.Nz < 0.6f) V = 0.32f;
				if (V <= 0.f) continue;
				if (bA != bB)
				{
					// the outline grows outward, over the empty side
					const int Ex = bA ? Bx : X, Ey = bA ? By : Y, R = SS - 1;
					for (int Dy = -R; Dy <= R; ++Dy)
						for (int Dx = -R; Dx <= R; ++Dx)
						{
							const int Qx = Ex + Dx, Qy = Ey + Dy;
							if (Qx < 0 || Qy < 0 || Qx >= N || Qy >= N || Dx * Dx + Dy * Dy > R * R + 1) continue;
							if (Buf[size_t(Qy) * N + Qx].Part == 0xff) Mark(Qx, Qy, 1.f);
						}
					continue;
				}
				// the line sits on the surface behind, so the nearer shape keeps its edge
				const bool bOnA = A.Depth < B.Depth;
				Mark(bOnA ? X : Bx, bOnA ? Y : By, V);
				const int Fx = bOnA ? X - (Dir == 0) : Bx + (Dir == 0), Fy = bOnA ? Y - (Dir == 1) : By + (Dir == 1);
				if (Fx >= 0 && Fy >= 0 && Fx < N && Fy < N && Buf[size_t(Fy) * N + Fx].Part != 0xff) Mark(Fx, Fy, V);
			}
		}

	// part edges, for the rim tiles
	std::vector<unsigned char> Edge(size_t(N) * N, 0);
	for (int Y = 0; Y < N; ++Y)
		for (int X = 0; X < N; ++X)
		{
			const unsigned char P = Buf[size_t(Y) * N + X].Part;
			if (P == 0xff) continue;
			const bool bEdge = X == 0 || Y == 0 || X == N - 1 || Y == N - 1
				|| Buf[size_t(Y) * N + X - 1].Part != P || Buf[size_t(Y) * N + X + 1].Part != P
				|| Buf[size_t(Y - 1) * N + X].Part != P || Buf[size_t(Y + 1) * N + X].Part != P;
			Edge[size_t(Y) * N + X] = bEdge;
		}
	const int RimR = (std::max)(SS * 3 / 4, int(std::lround(Size / 128.0 * SS)));
	std::vector<unsigned char> Rim(size_t(N) * N, 0);
	for (int Y = 0; Y < N; ++Y)
		for (int X = 0; X < N; ++X)
		{
			if (!Edge[size_t(Y) * N + X]) continue;
			const unsigned char P = Buf[size_t(Y) * N + X].Part;
			for (int Dy = -RimR; Dy <= RimR; ++Dy)
				for (int Dx = -RimR; Dx <= RimR; ++Dx)
				{
					const int Qx = X + Dx, Qy = Y + Dy;
					if (Qx < 0 || Qy < 0 || Qx >= N || Qy >= N || Dx * Dx + Dy * Dy > RimR * RimR) continue;
					if (Buf[size_t(Qy) * N + Qx].Part == P) Rim[size_t(Qy) * N + Qx] = 1;
				}
		}

	// tiles
	auto Tile = [&](int Index, int X, int Y) { return Dest + size_t((Index / Grid) * Size + Y) * Stride + size_t((Index % Grid) * Size + X) * 4; };
	auto Byte = [](float V) { return static_cast<unsigned char>((std::min)(255.f, (std::max)(0.f, V * 255.f + 0.5f))); };
	std::vector<unsigned char> Solid(size_t(PartCount) * Size * Size, 0);
	const float Inv = 1.f / float(SS * SS);
	for (int Y = 0; Y < Size; ++Y)
		for (int X = 0; X < Size; ++X)
		{
			float Cover[PartCount] = {}, Lum[PartCount] = {}, RimCover[PartCount] = {}, InkSum = 0.f;
			for (int Dy = 0; Dy < SS; ++Dy)
				for (int Dx = 0; Dx < SS; ++Dx)
				{
					const size_t At = size_t(Y * SS + Dy) * N + X * SS + Dx;
					InkSum += Ink[At];
					const FSample& Sm = Buf[At];
					if (Sm.Part >= PartCount) continue;
					Cover[Sm.Part] += 1.f; Lum[Sm.Part] += Sm.Lum; RimCover[Sm.Part] += Rim[At];
				}
			for (int P = 0; P < PartCount; ++P)
			{
				if (Cover[P] <= 0.f) continue;
				unsigned char* O = Tile(P, X, Y);
				O[0] = O[1] = O[2] = Byte(Lum[P] / Cover[P]);
				O[3] = Byte(Cover[P] * Inv);
				if (Cover[P] * Inv > 0.75f) Solid[(size_t(P) * Size + Y) * Size + X] = 1;
				if (RimCover[P] > 0.f) { unsigned char* Ro = Tile(PartCount + P, X, Y); Ro[0] = Ro[1] = Ro[2] = 255; Ro[3] = Byte(RimCover[P] * Inv); }
			}
			if (InkSum > 0.f)
			{
				unsigned char* O = Tile(InkTile, X, Y);
				O[0] = 6; O[1] = 9; O[2] = 12;
				O[3] = Byte((std::min)(0.92f, InkSum * Inv * 1.9f));
			}
		}

	// part boxes and the clear spot for a number
	for (int P = 0; P < PartCount; ++P)
	{
		const unsigned char* M = &Solid[size_t(P) * Size * Size];
		int X0 = Size, Y0 = Size, X1 = -1, Y1 = -1;
		for (int Y = 0; Y < Size; ++Y)
			for (int X = 0; X < Size; ++X)
				if (Tile(P, X, Y)[3] > 24) { X0 = (std::min)(X0, X); X1 = (std::max)(X1, X); Y0 = (std::min)(Y0, Y); Y1 = (std::max)(Y1, Y); }
		if (X1 < X0) continue;
		FPartInfo& Info = Icon.Parts[P];
		Info.bVisible = true;
		Info.X0 = X0 / float(Size); Info.Y0 = Y0 / float(Size); Info.X1 = (X1 + 1) / float(Size); Info.Y1 = (Y1 + 1) / float(Size);
		// largest box, twice as wide as tall, that lies wholly inside the part
		std::vector<int> Sum(size_t(Size + 1) * (Size + 1), 0);
		for (int Y = 0; Y < Size; ++Y)
			for (int X = 0; X < Size; ++X)
				Sum[size_t(Y + 1) * (Size + 1) + X + 1] = M[size_t(Y) * Size + X] + Sum[size_t(Y) * (Size + 1) + X + 1] + Sum[size_t(Y + 1) * (Size + 1) + X] - Sum[size_t(Y) * (Size + 1) + X];
		auto Full = [&](int Ax, int Ay, int Bx, int By) { return Sum[size_t(By) * (Size + 1) + Bx] - Sum[size_t(Ay) * (Size + 1) + Bx] - Sum[size_t(By) * (Size + 1) + Ax] + Sum[size_t(Ay) * (Size + 1) + Ax] == (Bx - Ax) * (By - Ay); };
		int Best = 0, BestX = 0, BestY = 0;
		float BestOff = 1e9f;
		for (int Y = Y0; Y <= Y1; ++Y)
			for (int X = X0; X <= X1; ++X)
			{
				int K = Best;
				while (K < Size && X - (K + 1) * 2 >= 0 && X + (K + 1) * 2 <= Size && Y - (K + 1) >= 0 && Y + (K + 1) <= Size && Full(X - (K + 1) * 2, Y - (K + 1), X + (K + 1) * 2, Y + (K + 1))) ++K;
				if (K < 1 || !Full(X - K * 2, Y - K, X + K * 2, Y + K)) continue;
				// between equal boxes, the one nearest the part's own axis reads best
				const float Off = std::fabs(X - (X0 + X1 + 1) * 0.5f) + 0.25f * std::fabs(Y - (Y0 + Y1 + 1) * 0.5f);
				if (K > Best || Off < BestOff) { Best = K; BestX = X; BestY = Y; BestOff = Off; }
			}
		if (Best > 0)
		{
			Info.LabelX = BestX / float(Size); Info.LabelY = BestY / float(Size);
			Info.LabelW = Best * 4 / float(Size); Info.LabelH = Best * 2 / float(Size);
		}
	}
	return Icon;
}
}
