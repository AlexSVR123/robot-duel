// Sculpted guns: every weapon family as a hard-surface model built with the kit in RobotCoreShapes.h.
//
// Plain C++ (std only, no engine types) on purpose, like the sculpted frames: Tools\Guns\preview.cpp compiles the
// same code outside Unreal to draw the designs. RobotGunArt.cpp turns each layer into a runtime UStaticMesh.
//
// Space: metres before the mount's scale, origin at the gun mount, X forward along the bore, Y right, Z up.
// Barrel-end metadata is emitted by the same assembly that makes each bore. Its distance remains RDGun::Front;
// no extra gap is added between a sculpted muzzle and the rounds, gas or residual smoke that leave it.
#pragma once

#include "RobotCoreShapes.h"
#include "../Public/RobotWeaponArchitecture.h"

namespace RDGun
{
	using RDCore::V3;
	using RDCore::Kit;
	using RDCore::Ring;
	using RDCore::Frame;

	/** What the shapes are driven by: a weapon's family and the few numbers that change its silhouette. */
	struct Spec
	{
		std::string Kind = "bullet"; // bullet, shell, rail, flame, beam, plasma, arc, rocket
		std::string Id;              // data id ("mg", "gauss", ...)
		std::string Fx;              // tier II/III style ("rotary", "rail", ...), empty below tier II
		double Damage = 10, FireRate = 5, Range = 50;
		int Pellets = 1, Salvo = 1, FuseTier = 0;
	};

	/** One gun, split by material. Barrel is the gunmetal of the barrel, shroud and nose (the part that heats); Body is
	 *  the rear housing that takes the gun's paint, so a gun reads two-tone rather than as one painted toy. */
	struct Gun
	{
		struct Rotor
		{
			V3 Centre; // mount-space axis origin
			std::vector<V3> Muzzles; // carrier-local bore ends, in exact prototype geometry order
		};
		Kit Barrel, Body, Dark, Steel, Accent, Glow;
		/** A barrel cluster that turns about the bore (rotary guns): modelled about the X axis at SpinX. */
		Kit SpinBarrel, SpinSteel;
		bool bSpin = false;
		double SpinX = 0.5;
		/** A single prototype is instanced on independent parallel shafts (three on Shredder). */
		std::vector<Rotor> Rotors;
		std::vector<V3> FixedMuzzles;
		double Front = 1.75;
		/** The model is designed at 1/Scale and grown uniformly, so it has a mech's girth and still ends at Front. */
		double Scale = 1.0;
		/** The receiver as built (design space): where tier II/III light lines go. */
		bool bReceiver = false;
		double RecLen = 0, RecW = 0, RecH = 0, RecZ = 0;
	};

	/** Muzzle distance by family (m, before scale). These are the values the game has shipped with. */
	inline double Front(const std::string& K)
	{
		if (K == "rocket") return 0.98;
		if (K == "shell") return 1.83;
		if (K == "rail") return 2.0;
		if (K == "flame") return 1.29;
		if (K == "beam" || K == "plasma" || K == "arc") return 1.32;
		return 1.75;
	}

	// ------------------------------------------------------------------ modelling helpers

	using Prof = std::vector<std::pair<double, double>>; // (x along the axis, radius)

	/** Surface of revolution about an axis parallel to X through (0, Y0, Z0). Round the way, crisp at every profile
	 *  corner. A profile that ends by running back inside itself makes a real bore; start or end at radius 0 to close. */
	inline void Lathe(Kit& K, const Prof& P, double Y0 = 0, double Z0 = 0, int Sides = 20, double Squash = 1.0)
	{
		// round parts get enough sides that a low sun does not pick out each facet as a step in the shadow edge (the
		// shadow terminator of faceted geometry, which no shadow-map resolution removes): at most about 0.9 cm a facet,
		// and 24 sides for anything wider than a thin pipe
		double Widest = 0;
		for (const auto& Pt : P) Widest = (std::max)(Widest, Pt.second);
		Sides = (std::max)(Sides, (std::min)(48, int(std::ceil(RDCore::RdTau * Widest / 0.009))));
		if (Widest > 0.025) Sides = (std::max)(Sides, 24);
		const size_t M0 = K.Mark();
		for (size_t S = 0; S + 1 < P.size(); ++S)
		{
			const double X0 = P[S].first, R0 = P[S].second, X1 = P[S + 1].first, R1 = P[S + 1].second;
			const double Dx = X1 - X0, Dr = R1 - R0, L = std::sqrt(Dx * Dx + Dr * Dr);
			if (L < 1e-9) continue;
			const double Na = -Dr / L, Nr = Dx / L;
			for (int I = 0; I < Sides; ++I)
			{
				const double A0 = RDCore::RdTau * double(I) / double(Sides), A1 = RDCore::RdTau * double(I + 1) / double(Sides);
				const V3 U0(0, std::cos(A0), std::sin(A0) * Squash), U1(0, std::cos(A1), std::sin(A1) * Squash);
				const V3 O0(X0, Y0, Z0), O1(X1, Y0, Z0);
				const V3 N0 = RDCore::Norm(K.F.D(V3(Na, U0.Y * Nr, U0.Z * Nr))), N1 = RDCore::Norm(K.F.D(V3(Na, U1.Y * Nr, U1.Z * Nr)));
				K.FaceS(K.F.P(O0 + U0 * R0), K.F.P(O0 + U1 * R0), K.F.P(O1 + U1 * R1), K.F.P(O1 + U0 * R1), N0, N1, N1, N0);
			}
		}
		K.Seal(M0);
	}

	/** Skin rings (same point count) with true smooth normals: sleek shrouds and fairings. */
	inline void Skin(Kit& K, const std::vector<Ring>& In, bool bCapA = true, bool bCapB = true)
	{
		if (In.size() < 2) return;
		const size_t M0 = K.Mark();
		std::vector<Ring> R;
		for (const Ring& Src : In) { Ring W; for (const V3& P : Src) W.push_back(K.F.P(P)); R.push_back(W); }
		const size_t Rows = R.size(), N = R[0].size();
		std::vector<std::vector<V3>> Nm(Rows, std::vector<V3>(N));
		for (size_t A = 0; A < Rows; ++A)
		{
			const V3 Cen = Kit::Centroid(R[A]);
			for (size_t I = 0; I < N; ++I)
			{
				const V3 Tu = R[A][(I + 1) % N] - R[A][(I + N - 1) % N];
				const V3 Tv = R[A + 1 < Rows ? A + 1 : A][I] - R[A > 0 ? A - 1 : A][I];
				V3 Nv = RDCore::Cross(Tu, Tv);
				if (RDCore::Len(Nv) < 1e-12) Nv = R[A][I] - Cen;
				Nv = RDCore::Norm(Nv);
				if (RDCore::Dot(Nv, R[A][I] - Cen) < 0) Nv = -Nv;
				Nm[A][I] = Nv;
			}
		}
		for (size_t A = 0; A + 1 < Rows; ++A)
			for (size_t I = 0; I < N; ++I)
			{
				const size_t J = (I + 1) % N;
				K.FaceS(R[A][I], R[A][J], R[A + 1][J], R[A + 1][I], Nm[A][I], Nm[A][J], Nm[A + 1][J], Nm[A + 1][I]);
			}
		if (bCapA) K.Cap(R.front(), Kit::Centroid(R[1]));
		if (bCapB) K.Cap(R.back(), Kit::Centroid(R[Rows - 2]));
		K.Seal(M0);
	}

	/** Rounded-box section at X (superellipse), centre (Y0, Zc), half width W, half height H. */
	inline Ring Sq(double X, double W, double H, double Y0 = 0, double Zc = 0, double E = 4.0, int N = 28)
	{
		return RDCore::SecE(X, W, Zc - H, Zc + H, E, N, Y0);
	}

	/** Half width of a superellipse section (half width W, half height H, exponent E) at height Dz from its centre:
	 *  where a strip must sit so it lies on the flank instead of floating off it. */
	inline double SideY(double W, double H, double E, double Dz)
	{
		const double T = (std::min)(1.0, std::fabs(Dz) / H);
		return W * std::pow((std::max)(0.0, 1.0 - std::pow(T, E)), 1.0 / E);
	}

	/** Small parts never take a hit box of their own: the barrel and the body carry the collision. */
	struct NoHit
	{
		Kit& K; bool bWas;
		explicit NoHit(Kit& In) : K(In), bWas(In.bCollide) { K.bCollide = false; }
		~NoHit() { K.bCollide = bWas; }
	};

	/** Hex bolt head sitting on a surface at P, pointing along Dir. */
	inline void Bolt(Kit& K, const V3& P, const V3& Dir, double R = 0.011)
	{
		NoHit Scope(K);
		const V3 D = RDCore::Norm(Dir);
		K.Tube(P - D * 0.002, P + D * 0.008, R, R * 0.92, 6, true, false);
	}

	/** A pipe through points with a hex union nut at each end and a clip at every joint. */
	inline void Pipe(Kit& Line, Kit& Fit, const std::vector<V3>& Pts, double R)
	{
		if (Pts.size() < 2) return;
		NoHit ScopeA(Line), ScopeB(Fit);
		Line.Hose(Pts, R, 10);
		const V3 D0 = RDCore::Norm(Pts[1] - Pts[0]), D1 = RDCore::Norm(Pts[Pts.size() - 2] - Pts.back());
		Fit.Tube(Pts[0] - D0 * 0.004, Pts[0] + D0 * 0.03, R * 1.75, R * 1.75, 6, true, false);
		Fit.Tube(Pts.back() - D1 * 0.004, Pts.back() + D1 * 0.03, R * 1.75, R * 1.75, 6, true, false);
		for (size_t I = 1; I + 1 < Pts.size(); ++I) Fit.Ellipsoid(Pts[I], V3(R * 1.5, R * 1.5, R * 1.5), 10, 6);
	}

	/** Hydraulic or recoil cylinder: a dark sleeve from A, a bright rod out to B, an eye at each end. */
	inline void Piston(Kit& Sleeve, Kit& Rod, const V3& A, const V3& B, double R, double Split = 0.58)
	{
		NoHit ScopeA(Sleeve), ScopeB(Rod);
		const V3 Mid = RDCore::Lerp(A, B, Split), D = RDCore::Norm(B - A);
		Sleeve.Tube(A, Mid, R, R, 14);
		Sleeve.Tube(Mid - D * 0.02, Mid, R * 1.18, R * 1.18, 14);
		Sleeve.Tube(A, A + D * 0.025, R * 1.18, R * 1.18, 14);
		Rod.Tube(Mid, B, R * 0.55, R * 0.55, 12);
		Rod.Ellipsoid(B, V3(R * 0.8, R * 0.8, R * 0.8), 10, 6);
	}

	/** A thin strip lying on a body side: panel seams, light strips, markings. */
	inline void Strip(Kit& K, const V3& C, const V3& Half)
	{
		NoHit Scope(K);
		K.Block(C, Half, (std::min)(Half.X, (std::min)(Half.Y, Half.Z)) * 0.5);
	}

	/** A strip lying on the flank of a superellipse body (half width W, half height H, exponent E, centre height Zc) at
	 *  height Dz on side S: turned to the surface there and set into it, so it neither floats nor sinks at an edge.
	 *  Embed is how much of its thickness goes below the surface (0.5 = half). */
	inline void FlankStrip(Kit& K, double X, double W, double H, double E, double Zc, double Dz, double S, const V3& Half, double Embed = 0.4)
	{
		const double Y = SideY(W, H, E, Dz), Ds = H * 0.01;
		const double Slope = (SideY(W, H, E, Dz + Ds) - SideY(W, H, E, Dz - Ds)) / (2.0 * Ds);
		const double Ang = std::atan(-Slope);
		const double Off = Half.Y * (1.0 - 2.0 * Embed);
		const Frame Save = K.F;
		K.F = Save * Frame::At(X, S * (Y + std::cos(Ang) * Off), Zc + Dz + std::sin(Ang) * Off) * Frame::Roll(S * Ang / RDCore::RdDeg);
		Strip(K, V3(0, 0, 0), Half);
		K.F = Save;
	}

	/** Ring of N fins standing on a barrel: a heat sink. */
	inline void Fins(Kit& K, double X0, double X1, int Count, double RIn, double ROut, double Y0 = 0, double Z0 = 0, int Sides = 20)
	{
		NoHit Scope(K);
		for (int I = 0; I < Count; ++I)
		{
			const double X = X0 + (X1 - X0) * (double(I) + 0.5) / double(Count), T = (X1 - X0) / double(Count) * 0.22;
			Lathe(K, { { X - T, RIn }, { X - T, ROut - T * 0.6 }, { X - T * 0.4, ROut }, { X + T * 0.4, ROut }, { X + T, ROut - T * 0.6 }, { X + T, RIn } }, Y0, Z0, Sides);
		}
	}

	/** A barrel: breech collar, tube, optional flutes shown as a stepped mid section, a bore you can look into.
	 *  Returns nothing; the muzzle face lands exactly at X1. */
	inline void Tube(Kit& Steel, Kit& Bore, double X0, double X1, double R, double BoreR, double Y0 = 0, double Z0 = 0, int Sides = 20)
	{
		const double Ch = R * 0.18;
		Lathe(Steel, { { X0, 0 }, { X0, R }, { X1 - Ch, R }, { X1, R - Ch }, { X1, BoreR }, { X1 - 0.012, BoreR * 0.94 } }, Y0, Z0, Sides);
		NoHit Scope(Bore);
		Lathe(Bore, { { X1 - 0.012, BoreR * 0.94 }, { X1 - (std::min)(0.3, (X1 - X0) * 0.6), BoreR * 0.9 }, { X1 - (std::min)(0.3, (X1 - X0) * 0.6), 0 } }, Y0, Z0, Sides);
	}

	/** Slotted muzzle brake from X0 to X1 (the muzzle face): a sleeve with dark side ports and a crisp crown. */
	inline void Brake(Kit& Steel, Kit& Dark, double X0, double X1, double R, double BoreR, int Ports, double Y0 = 0, double Z0 = 0)
	{
		const double Ch = R * 0.16, L = X1 - X0;
		Lathe(Steel, { { X0 - R * 0.5, BoreR }, { X0, R }, { X1 - Ch, R }, { X1, R - Ch }, { X1, BoreR * 1.08 }, { X1 - 0.02, BoreR } }, Y0, Z0, 20);
		NoHit ScopeA(Dark);
		Lathe(Dark, { { X1 - 0.02, BoreR }, { X0 - 0.2, BoreR * 0.92 }, { X0 - 0.2, 0 } }, Y0, Z0, 16);
		for (int I = 0; I < Ports; ++I)
		{
			const double X = X0 + L * (double(I) + 0.6) / (double(Ports) + 0.4), W = L / (double(Ports) + 0.4) * 0.27;
			for (double S : { -1.0, 1.0 }) Strip(Dark, V3(X, Y0 + S * R * 0.985, Z0), V3(W, R * 0.05, R * 0.56));
		}
	}

	// ------------------------------------------------------------------ shared assemblies

	/** The receiver every gun starts from: a sleek shell on the mount with a sloped nose, seams, louvres, an access
	 *  panel, bolts, a marking stripe, trunnions and a status light. */
	inline void Receiver(Gun& G, double Len, double W, double H, double Nose, double Zc = 0)
	{
		G.bReceiver = true; G.RecLen = Len; G.RecW = W; G.RecH = H; G.RecZ = Zc;
		// painted housing back to the seam, gunmetal nose ahead of it
		Skin(G.Body, { Sq(-0.18, W * 0.6, H * 0.62, 0, Zc + H * 0.06, 3.4), Sq(-0.13, W * 0.93, H * 0.93, 0, Zc + H * 0.02, 3.4), Sq(-0.04, W, H, 0, Zc, 3.4), Sq(Len * 0.5, W, H, 0, Zc, 3.4),
			Sq(Len * 0.56, W * 0.9825, H * 0.975, 0, Zc - H * 0.0075, 3.35) });
		Skin(G.Barrel, { Sq(Len * 0.56, W * 0.9825, H * 0.975, 0, Zc - H * 0.0075, 3.35), Sq(Len * 0.74, W * 0.93, H * 0.9, 0, Zc - H * 0.03, 3.2),
			Sq(Len * 0.92, W * (0.5 + Nose * 0.5), H * (0.45 + Nose * 0.5), 0, Zc - H * 0.04, 3.0), Sq(Len + 0.02, W * Nose, H * Nose, 0, Zc - H * 0.02, 2.8),
			Sq(Len + 0.05, W * Nose * 0.82, H * Nose * 0.82, 0, Zc - H * 0.02, 2.6) });
		// under-structure: a dark keel the cradle grips, narrow enough that its flanks meet the housing's underside
		// steeply (a shallow crossing of two faceted shells draws a saw-tooth seam)
		Skin(G.Dark, { Sq(-0.1, W * 0.32, H * 0.22, 0, Zc - H * 1.02, 3.6, 24), Sq(0.0, W * 0.42, H * 0.3, 0, Zc - H * 1.04, 3.6, 24), Sq(Len * 0.6, W * 0.4, H * 0.28, 0, Zc - H * 1.02, 3.6, 24),
			Sq(Len * 0.78, W * 0.26, H * 0.16, 0, Zc - H * 0.96, 3.6, 24) });
		for (double S : { -1.0, 1.0 })
		{
			// seams: one round the shell behind the nose, one along the flank
			Strip(G.Dark, V3(Len * 0.56, S * W * 0.995, Zc), V3(0.005, W * 0.02, H * 0.78));
			FlankStrip(G.Dark, Len * 0.22, W, H, 3.4, Zc, H * 0.36, S, V3(Len * 0.33, W * 0.012, 0.004));
			// service panel with four bolts below the seam, cooling louvres behind it; the panel is a flat plate set
			// into the curved flank, standing proud at its middle and flush at its edges
			const double Pz = -H * 0.18, Py = SideY(W, H, 3.4, Pz) + W * 0.024;
			FlankStrip(G.Dark, Len * 0.3, W, H, 3.4, Zc, Pz, S, V3(Len * 0.15, W * 0.03, H * 0.36), 0.6);
			Strip(G.Steel, V3(Len * 0.3, S * (Py + W * 0.004), Zc + Pz), V3(Len * 0.12, W * 0.008, H * 0.05));
			for (double Bx : { -1.0, 1.0 }) for (double Bz : { -1.0, 1.0 })
				Bolt(G.Steel, V3(Len * 0.3 + Bx * Len * 0.125, S * (Py - W * 0.002), Zc + Pz + Bz * H * 0.27), V3(0, S, 0), 0.008);
			for (int I = 0; I < 4; ++I) Strip(G.Dark, V3(-0.085 + I * 0.034, S * W * 0.995, Zc - H * 0.15), V3(0.008, W * 0.03, H * 0.4));
			// marking stripe in the gun's colour and a short warning tick near the nose
			FlankStrip(G.Accent, Len * 0.22, W, H, 3.4, Zc, H * 0.58, S, V3(Len * 0.3, W * 0.012, H * 0.05));
			Strip(G.Accent, V3(Len * 0.66, S * W * 0.95, Zc + H * 0.3), V3(0.012, W * 0.02, H * 0.2));
			// trunnion: the pin the gun elevates on
			{ NoHit Scope(G.Steel); G.Steel.Tube(V3(0.02, S * W * 0.8, Zc + H * 0.05), V3(0.02, S * (W + 0.026), Zc + H * 0.05), H * 0.27, H * 0.24, 18); }
			{ NoHit Scope(G.Dark); G.Dark.Tube(V3(0.02, S * (W + 0.024), Zc + H * 0.05), V3(0.02, S * (W + 0.032), Zc + H * 0.05), H * 0.13, H * 0.13, 6, true, false); }
		}
		// spine: a dark accessory rail with cross cuts, a hatch seam, a status light
		Strip(G.Dark, V3(Len * 0.3, 0, Zc + H * 0.99), V3(Len * 0.27, W * 0.2, H * 0.05));
		for (int I = 0; I < 8; ++I) Strip(G.Steel, V3(Len * (0.06 + 0.068 * I), 0, Zc + H * 1.04), V3(0.007, W * 0.22, H * 0.018));
		Strip(G.Glow, V3(Len * 0.66, 0, Zc + H * 0.955), V3(Len * 0.04, W * 0.09, H * 0.025));
		Strip(G.Dark, V3(-0.09, 0, Zc + H * 0.97), V3(0.004, W * 0.6, H * 0.03));
	}

	/** Barrel shroud: a slim faired sleeve from the receiver's nose out to X1, slotted so the barrel shows through. */
	inline void Shroud(Gun& G, double X0, double X1, double R0, double R1, double Y0 = 0, double Z0 = 0)
	{
		Skin(G.Barrel, { Sq(X0, R0, R0, Y0, Z0, 2.6, 24), Sq(X0 + (X1 - X0) * 0.25, R0 * 0.55 + R1 * 0.45, R0 * 0.55 + R1 * 0.45, Y0, Z0, 2.6, 24), Sq(X1 - 0.04, R1, R1, Y0, Z0, 2.6, 24), Sq(X1, R1 * 0.9, R1 * 0.9, Y0, Z0, 2.6, 24) }, false, false);
		Lathe(G.Steel, { { X1 - 0.012, R1 * 0.6 }, { X1 - 0.012, R1 * 0.97 }, { X1 + 0.014, R1 * 0.97 }, { X1 + 0.02, R1 * 0.8 }, { X1 + 0.02, R1 * 0.6 } }, Y0, Z0, 20);
		for (int Q = 0; Q < 4; ++Q)
		{
			NoHit Scope(G.Dark);
			const Frame Save = G.Dark.F;
			G.Dark.F = Save * Frame::At(0, Y0, Z0) * Frame::Roll(45.0 + 90.0 * Q);
			for (int I = 0; I < 3; ++I)
			{
				const double T = 0.36 + 0.24 * I, X = X0 + (X1 - X0) * T, R = (T < 0.25 ? R0 : R0 * 0.55 + R1 * 0.45) + (R1 - (R0 * 0.55 + R1 * 0.45)) * (std::max)(0.0, (T - 0.25) / 0.75);
				G.Dark.Block(V3(X, 0, R * 1.068), V3((X1 - X0) * 0.085, R * 0.2, 0.004), 0.003);
			}
			G.Dark.F = Save;
		}
	}

	/** Coolant feed and return: two lines from the receiver's flank forward to a manifold collar on the barrel. */
	inline void CoolantLines(Gun& G, double XFrom, double XTo, double W, double R, double Zc = 0, double Side = 1.0)
	{
		const double Y = Side * W;
		Pipe(G.Dark, G.Steel, { V3(XFrom, Y * 0.98, Zc - 0.05), V3(XFrom + 0.06, Y * 1.12, Zc - 0.065), V3(XTo - 0.1, Y * 0.8, Zc - 0.075), V3(XTo, Side * (R + 0.012), Zc - 0.02) }, 0.011);
		Pipe(G.Steel, G.Dark, { V3(XFrom + 0.05, Y * 0.98, Zc - 0.1), V3(XFrom + 0.1, Y * 1.08, Zc - 0.115), V3(XTo - 0.16, Y * 0.74, Zc - 0.11), V3(XTo - 0.07, Side * (R + 0.01), Zc - 0.05) }, 0.008);
	}

	// ------------------------------------------------------------------ families

	/** Machine guns, autocannons, shotguns, needlers and rotary cannons. */
	inline void BuildBullet(Gun& G, const Spec& S)
	{
		const double F = G.Front;
		const auto Architecture = RobotWeaponArchitecture::ForWeapon(S.Kind, S.Id);
		const bool bRotary = Architecture.RotaryBarrels() > 0;
		const bool bScatter = S.Pellets > 1;
		const bool bTwin = Architecture.FixedBarrels == 2;
		const bool bNeedle = !bScatter && S.Salvo > 1;
		const bool bCannon = !bRotary && !bScatter && S.Damage >= 20.0;
		const double Cal = (std::max)(0.02, (std::min)(0.06, 0.018 + S.Damage / 2200.0 + (bCannon ? 0.014 : 0.0)));

		if (bRotary)
		{
			// Detailed stationary drive, linked shafts and a reusable rotating barrel carrier.
			const bool Triple = Architecture.Clusters > 1;
			Receiver(G, 0.5, Triple ? 0.21 : 0.17, Triple ? 0.205 : 0.165, 0.9);
			const int N = Architecture.BarrelsPerCluster;
			const double Rc = Triple ? 0.05 : S.FuseTier >= 3 ? 0.105 : 0.092, Rb = Triple ? 0.019 : 0.022, X0 = 0.5;
			G.bSpin = true; G.SpinX = X0;
			for (int C = 0; C < Architecture.Clusters; ++C)
			{
				Gun::Rotor Rotor;
				const double A = RDCore::RdTau * C / Architecture.Clusters + RDCore::RdTau * 0.25;
				Rotor.Centre = Triple ? V3(X0, std::cos(A) * 0.12, std::sin(A) * 0.12) : V3(X0, 0, 0);
				G.Rotors.push_back(Rotor);
			}
			// cluster is modelled about its own origin (the spin pivot)
			for (int I = 0; I < N; ++I)
			{
				const double A = RDCore::RdTau * double(I) / double(N), Y = std::cos(A) * Rc, Z = std::sin(A) * Rc;
				Tube(G.SpinBarrel, G.SpinSteel, 0.0, F - X0, Rb, Rb * 0.55, Y, Z, 12);
				for (auto& Rotor : G.Rotors) Rotor.Muzzles.push_back(V3(F - X0, Y, Z));
			}
			Lathe(G.SpinSteel, { { 0.0, 0 }, { 0.0, Rc + 0.045 }, { 0.1, Rc + 0.045 }, { 0.13, Rc + 0.02 }, { 0.13, 0.03 } }, 0, 0, 24);
			for (double X : { 0.32, 0.6, F - X0 - 0.09 })
				Lathe(G.SpinSteel, { { X - 0.02, Rc - 0.03 }, { X - 0.02, Rc + 0.034 }, { X + 0.02, Rc + 0.034 }, { X + 0.02, Rc - 0.03 } }, 0, 0, 24);
			// An indexed clamp bolt breaks radial symmetry, keeping acceleration readable.
			Bolt(G.SpinSteel, V3(F - X0 - 0.09, Rc + 0.034, 0), V3(0, 1, 0), 0.008);
			Lathe(G.SpinBarrel, { { 0.1, 0.03 }, { F - X0 - 0.12, 0.03 }, { F - X0 - 0.1, 0 } }, 0, 0, 12);
			// fixed parts: drive motor and gearbox under the breech, a yoke arm out to the front bearing
			{ NoHit Scope(G.Dark); G.Dark.Tube(V3(0.12, 0, -0.26), V3(0.47, 0, -0.26), 0.075, 0.075, 18); }
			Lathe(G.Steel, { { 0.47, 0.0 }, { 0.47, 0.085 }, { 0.5, 0.085 }, { 0.5, 0.0 } }, 0, -0.26, 18);
			Fins(G.Steel, 0.16, 0.42, 6, 0.07, 0.088, 0, -0.26, 18);
			for (const auto& Rotor : G.Rotors)
			{
				Piston(G.Dark, G.Steel, V3(0.3, Rotor.Centre.Y, Rotor.Centre.Z + Rc + 0.1), V3(X0 + 0.44, Rotor.Centre.Y, Rotor.Centre.Z + Rc + 0.07), 0.02, 0.5);
				Strip(G.Dark, V3(X0 + 0.44, Rotor.Centre.Y, Rotor.Centre.Z + Rc + 0.05), V3(0.03, 0.05, 0.02));
			}
			CoolantLines(G, 0.2, 0.52, 0.17, 0.15);
			// ammunition chute: curved links from a drum behind the receiver
			for (int I = 0; I < 7; ++I)
			{
				const double T = double(I) / 6.0, A = T * 80.0 * RDCore::RdDeg;
				NoHit Scope(G.Steel);
				const Frame Save = G.Steel.F;
				G.Steel.F = Save * Frame::At(0.22, 0.165 + 0.1 * std::sin(A), -0.02 - 0.2 * (1 - std::cos(A))) * Frame::Roll(-T * 80.0);
				G.Steel.Block(V3(0, 0, 0), V3(0.05, 0.011, 0.024), 0.005);
				G.Steel.F = Save;
			}
			return;
		}

		if (bScatter)
		{
			// a short, wide gun: three bores in a flat muzzle block, a heat shield with vents, a tube magazine below
			Receiver(G, 0.62, 0.16, 0.15, 0.82);
			const double X0 = 0.55, Rb = 0.047;
			for (double Y : { -0.1, 0.0, 0.1 }) Tube(G.Barrel, G.Dark, X0, F, Rb, Rb * 0.74, Y, Y == 0.0 ? 0.02 : -0.012, 18);
			Skin(G.Barrel, { Sq(F - 0.24, 0.165, 0.075, 0, 0, 3.2), Sq(F - 0.2, 0.175, 0.085, 0, 0, 3.2), Sq(F - 0.045, 0.175, 0.085, 0, 0, 3.2), Sq(F - 0.025, 0.168, 0.078, 0, 0, 3.2) }, true, true);
			Skin(G.Barrel, { Sq(0.6, 0.15, 0.03, 0, 0.1, 3.0, 20), Sq(0.75, 0.165, 0.028, 0, 0.098, 3.0, 20), Sq(F - 0.3, 0.165, 0.026, 0, 0.096, 3.0, 20), Sq(F - 0.25, 0.15, 0.02, 0, 0.09, 3.0, 20) });
			for (int I = 0; I < 8; ++I) Strip(G.Dark, V3(0.78 + I * (F - 1.12) / 7.0, 0, 0.125), V3(0.016, 0.11, 0.004));
			{ NoHit Scope(G.Dark); G.Dark.Tube(V3(0.3, 0, -0.2), V3(F - 0.42, 0, -0.14), 0.05, 0.045, 16); }
			Lathe(G.Steel, { { F - 0.42, 0 }, { F - 0.42, 0.052 }, { F - 0.38, 0.052 }, { F - 0.38, 0 } }, 0, -0.14, 16);
			Piston(G.Dark, G.Steel, V3(0.45, 0.13, -0.09), V3(F - 0.26, 0.15, -0.045), 0.017, 0.55);
			Piston(G.Dark, G.Steel, V3(0.45, -0.13, -0.09), V3(F - 0.26, -0.15, -0.045), 0.017, 0.55);
			return;
		}

		// single (or twin) barrel: receiver, faired shroud, stepped barrel, brake, actuator, sealed feed
		const double Rl = bCannon ? 0.62 : 0.54, Rw = bCannon ? 0.165 : 0.135, Rh = bCannon ? 0.16 : 0.135;
		const double Off = bTwin ? Cal * 2.3 + 0.03 : 0.0;
		Receiver(G, Rl, Rw + Off * 0.3, Rh, bTwin ? 0.9 : bCannon ? 0.66 : 0.56);
		const int Barrels = bTwin ? 2 : 1;
		const double Rb = Cal * (bNeedle ? 0.82 : 1.0), Jx = Rl + 0.03, Jl = (F - Jx) * (bCannon ? 0.34 : bNeedle ? 0.66 : 0.5);
		const double Bl = bCannon ? 0.26 : bNeedle ? 0.1 : 0.17, Rs = Rb * (bCannon ? 2.35 : 2.6);
		for (int B = 0; B < Barrels; ++B)
		{
			const double Y = bTwin ? (B == 0 ? -Off : Off) : 0.0;
			// stepped barrel: chamber section inside the shroud, a taper, the tube with two bands, a brake
			Lathe(G.Barrel, { { Jx - 0.1, 0 }, { Jx - 0.1, Rb * 1.7 }, { Jx + Jl + 0.02, Rb * 1.7 }, { Jx + Jl + 0.07, Rb * 1.18 }, { F - Bl - Rb, Rb * 1.18 }, { F - Bl, Rb * 1.05 } }, Y, 0, 22);
			Brake(G.Barrel, G.Dark, F - Bl, F, Rb * (bCannon ? 2.2 : 1.8), Rb * 0.62, bCannon ? 3 : bNeedle ? 1 : 2, Y, 0);
			if (bTwin) G.FixedMuzzles.push_back(V3(F, Y, 0));
			const double Gx = Jx + Jl + (F - Bl - Jx - Jl) * 0.5;
			Lathe(G.Steel, { { Gx - 0.03, Rb * 1.18 }, { Gx - 0.022, Rb * 1.6 }, { Gx + 0.022, Rb * 1.6 }, { Gx + 0.03, Rb * 1.18 } }, Y, 0, 18);
			if (bNeedle)
			{
				// accelerator sleeve: slim dark tube with lit bands
				Lathe(G.Dark, { { Jx - 0.02, Rb * 1.7 }, { Jx, Rb * 2.5 }, { Jx + Jl, Rb * 2.5 }, { Jx + Jl + 0.04, Rb * 1.7 } }, Y, 0, 22);
				for (int I = 0; I < 4; ++I) { const double X = Jx + Jl * (0.14 + 0.24 * I); NoHit Scope(G.Glow); Lathe(G.Glow, { { X, Rb * 2.5 }, { X, Rb * 2.6 }, { X + 0.014, Rb * 2.6 }, { X + 0.014, Rb * 2.5 } }, Y, 0, 22); }
				for (double Sd : { -1.0, 1.0 }) { NoHit Scope(G.Steel); G.Steel.Tube(V3(Jx - 0.02, Y + Sd * Rb * 2.6, 0), V3(Jx + Jl + 0.01, Y + Sd * Rb * 2.6, 0), 0.008, 0.008, 8); }
			}
			else Shroud(G, Rl + 0.02, Jx + Jl, (std::max)(Rs, Rh * (bCannon ? 0.6 : 0.5)), Rs, Y, 0);
			if (bCannon)
			{
				// recoil cylinders either side of the barrel, from the shroud's collar to a yoke on the tube
				for (double Sd : { -1.0, 1.0 }) Piston(G.Dark, G.Steel, V3(Jx + Jl - 0.2, Y + Sd * (Rs + 0.02), -Rs * 0.5), V3(Gx, Y + Sd * (Rb * 1.6 + 0.012), -Rb * 0.6), 0.02, 0.55);
			}
			else
			{
				// gas return: a thin line from the block back under the shroud
				NoHit Scope(G.Steel);
				G.Steel.Tube(V3(Jx + Jl - 0.03, Y, -Rs * 0.82), V3(Gx, Y, -Rb * 1.6 - 0.008), 0.009, 0.009, 10);
			}
		}
		// feed: a sealed ammunition pod under the receiver, latches, an armoured chute up into the flank
		Skin(G.Dark, { Sq(0.0, Rw * 0.5, 0.05, 0, -Rh - 0.075, 3.2, 20), Sq(0.05, Rw * 0.78, 0.085, 0, -Rh - 0.085, 3.2, 20), Sq(0.36, Rw * 0.78, 0.085, 0, -Rh - 0.085, 3.2, 20), Sq(0.44, Rw * 0.5, 0.045, 0, -Rh - 0.06, 3.2, 20) });
		for (double X : { 0.1, 0.31 }) for (double Sd : { -1.0, 1.0 }) Strip(G.Steel, V3(X, Sd * Rw * 0.79, -Rh - 0.05), V3(0.014, 0.005, 0.04));
		Strip(G.Accent, V3(0.205, 0, -Rh - 0.172), V3(0.12, Rw * 0.3, 0.003));
		for (int I = 0; I < 6; ++I)
		{
			const double T = double(I) / 5.0;
			NoHit Scope(G.Steel);
			const Frame Save = G.Steel.F;
			G.Steel.F = Save * Frame::At(0.2, Rw * (0.8 + 0.34 * std::sin(T * 3.14159)), -Rh - 0.07 + T * (Rh + 0.03)) * Frame::Roll(55.0 - T * 110.0);
			G.Steel.Block(V3(0, 0, 0), V3(0.05, 0.011, 0.024), 0.005);
			G.Steel.F = Save;
		}
		CoolantLines(G, 0.24, Rl + 0.12, Rw, Rs * 0.8, 0, -1.0);
		// optic: a low sensor pod on the spine with a lit lens
		Skin(G.Dark, { Sq(0.1, 0.026, 0.02, 0, Rh + 0.03, 3.0, 16), Sq(0.16, 0.036, 0.03, 0, Rh + 0.036, 3.0, 16), Sq(0.34, 0.036, 0.03, 0, Rh + 0.036, 3.0, 16), Sq(0.38, 0.03, 0.025, 0, Rh + 0.036, 3.0, 16) });
		{ NoHit Scope(G.Glow); G.Glow.Ellipsoid(V3(0.379, 0, Rh + 0.036), V3(0.01, 0.02, 0.017), 12, 6); }
	}

	/** Mortars and launchers. */
	inline void BuildShell(Gun& G, const Spec& S)
	{
		const double F = G.Front;
		const bool bMortar = S.FireRate < 0.5;
		if (bMortar)
		{
			// a fat rifled tube in a recoil cradle: reinforcing bands, twin buffers, a breech with a locking wheel
			const double R = S.FuseTier >= 3 ? 0.17 : S.Damage > 120 ? 0.15 : 0.13;
			Receiver(G, 0.5, 0.2, 0.19, 0.95);
			Lathe(G.Barrel, { { 0.42, 0 }, { 0.42, R * 1.22 }, { 0.62, R * 1.22 }, { 0.66, R }, { F - 0.16, R }, { F - 0.14, R * 1.12 }, { F - 0.02, R * 1.12 }, { F, R * 1.04 }, { F, R * 0.8 }, { F - 0.03, R * 0.76 } }, 0, 0, 28);
			{ NoHit Scope(G.Dark); Lathe(G.Dark, { { F - 0.03, R * 0.76 }, { F - 0.5, R * 0.74 }, { F - 0.5, 0 } }, 0, 0, 24); }
			for (int I = 0; I < 12; ++I)
			{
				// rifling lands just inside the crown
				const double A = RDCore::RdTau * I / 12.0;
				NoHit Scope(G.Steel);
				G.Steel.Tube(V3(F - 0.3, std::cos(A) * R * 0.75, std::sin(A) * R * 0.75), V3(F - 0.025, std::cos(A + 0.5) * R * 0.76, std::sin(A + 0.5) * R * 0.76), 0.006, 0.006, 5, false);
			}
			for (double X : { 0.82, 1.02, 1.22 })
				Lathe(G.Steel, { { X - 0.03, R }, { X - 0.024, R * 1.09 }, { X + 0.024, R * 1.09 }, { X + 0.03, R } }, 0, 0, 28);
			for (double Sd : { -1.0, 1.0 })
			{
				Piston(G.Dark, G.Steel, V3(0.3, Sd * (R + 0.075), 0.06), V3(1.02, Sd * (R * 1.09 + 0.03), 0.06), 0.03, 0.62);
				Strip(G.Steel, V3(1.02, Sd * (R * 1.09 + 0.02), 0.06), V3(0.03, 0.03, 0.035));
			}
			Pipe(G.Dark, G.Steel, { V3(0.2, 0.195, -0.1), V3(0.4, 0.2, -0.13), V3(0.8, R + 0.03, -0.1), V3(0.86, R * 0.9, -R * 0.62) }, 0.013);
			// ranging sensor on a stalk
			Skin(G.Dark, { Sq(0.5, 0.035, 0.04, 0, R * 1.22 + 0.06, 3.0, 16), Sq(0.56, 0.045, 0.05, 0, R * 1.22 + 0.06, 3.0, 16), Sq(0.72, 0.045, 0.05, 0, R * 1.22 + 0.06, 3.0, 16), Sq(0.75, 0.035, 0.04, 0, R * 1.22 + 0.06, 3.0, 16) });
			{ NoHit Scope(G.Glow); G.Glow.Ellipsoid(V3(0.75, 0, R * 1.22 + 0.06), V3(0.012, 0.028, 0.03), 12, 6); }
			return;
		}
		// revolver launcher: a six-chamber cylinder you can see into, an indexing arm, a short wide barrel
		Receiver(G, 0.46, 0.17, 0.17, 0.9);
		const double Rc = 0.17, Xc0 = 0.5, Xc1 = 0.98, Rb = 0.075;
		Lathe(G.Steel, { { Xc0, 0 }, { Xc0, Rc - 0.012 }, { Xc0 + 0.012, Rc }, { Xc1 - 0.012, Rc }, { Xc1, Rc - 0.012 }, { Xc1, 0 } }, 0, -0.02, 30);
		for (int I = 0; I < 6; ++I)
		{
			const double A = RDCore::RdTau * (I + 0.5) / 6.0, Y = std::cos(A) * 0.1, Z = -0.02 + std::sin(A) * 0.1;
			NoHit Scope(G.Dark);
			Lathe(G.Dark, { { Xc1 + 0.002, 0.045 }, { Xc1 + 0.002, 0.0 } }, Y, Z, 14);
			// flutes between the chambers
			const double Af = RDCore::RdTau * I / 6.0;
			G.Dark.Tube(V3(Xc0 + 0.08, std::cos(Af) * (Rc + 0.004), -0.02 + std::sin(Af) * (Rc + 0.004)), V3(Xc1 - 0.08, std::cos(Af) * (Rc + 0.004), -0.02 + std::sin(Af) * (Rc + 0.004)), 0.02, 0.02, 8);
		}
		// the firing chamber lines up with the barrel at the top of the cylinder
		Lathe(G.Barrel, { { Xc1 + 0.01, Rb * 0.8 }, { Xc1 + 0.01, Rb * 1.3 }, { Xc1 + 0.1, Rb * 1.3 }, { Xc1 + 0.13, Rb }, { F - 0.12, Rb }, { F - 0.1, Rb * 1.2 }, { F - 0.015, Rb * 1.2 }, { F, Rb * 1.1 }, { F, Rb * 0.8 }, { F - 0.02, Rb * 0.76 } }, 0, 0.08, 24);
		{ NoHit Scope(G.Dark); Lathe(G.Dark, { { F - 0.02, Rb * 0.76 }, { Xc1 + 0.05, Rb * 0.74 }, { Xc1 + 0.05, 0 } }, 0, 0.08, 20); }
		Skin(G.Barrel, { Sq(0.44, 0.1, 0.05, 0, 0.19, 3.0, 20), Sq(0.6, 0.11, 0.045, 0, 0.2, 3.0, 20), Sq(Xc1 + 0.06, 0.1, 0.04, 0, 0.2, 3.0, 20), Sq(Xc1 + 0.12, 0.07, 0.03, 0, 0.185, 3.0, 20) });
		Piston(G.Dark, G.Steel, V3(0.3, 0.15, -0.14), V3(Xc0 + 0.1, 0.14, -0.14), 0.02, 0.5);
		Lathe(G.Steel, { { Xc1, 0.03 }, { Xc1 + 0.04, 0.03 }, { Xc1 + 0.04, 0.0 } }, 0, -0.02, 12);
		Skin(G.Dark, { Sq(Xc1 + 0.02, 0.03, 0.09, 0, -0.1, 3.0, 16), Sq(Xc1 + 0.05, 0.03, 0.12, 0, -0.07, 3.0, 16), Sq(Xc1 + 0.1, 0.025, 0.1, 0, -0.05, 3.0, 16) });
		CoolantLines(G, 0.2, Xc1 + 0.12, 0.17, Rb * 1.3, 0.08, -1.0);
	}

	/** Railguns and coilguns. */
	inline void BuildRail(Gun& G, const Spec& S)
	{
		const double F = G.Front;
		const bool bCoil = S.Id == "coil" || S.Id == "gauss" || S.Id == "massDriver";
		const bool bBig = S.Damage > 150;
		Receiver(G, 0.6, 0.15, 0.16, 0.85);
		// capacitor banks along both flanks with lit charge windows
		for (double Sd : { -1.0, 1.0 })
		{
			Skin(G.Dark, { Sq(-0.1, 0.04, 0.08, Sd * 0.19, 0, 3.0, 16), Sq(-0.06, 0.055, 0.1, Sd * 0.2, 0, 3.0, 16), Sq(0.36, 0.055, 0.1, Sd * 0.2, 0, 3.0, 16), Sq(0.44, 0.035, 0.06, Sd * 0.18, 0, 3.0, 16) });
			for (int I = 0; I < 4; ++I) Strip(G.Glow, V3(0.0 + I * 0.09, Sd * 0.256, 0.0), V3(0.03, 0.004, 0.05));
			Pipe(G.Steel, G.Dark, { V3(0.4, Sd * 0.2, 0.04), V3(0.52, Sd * 0.19, 0.06), V3(0.68, Sd * 0.1, 0.07), V3(0.74, Sd * 0.06, 0.05) }, 0.012);
		}
		if (bCoil)
		{
			// a slim barrel through a row of accelerator coils, tie rods, a flared flux crown
			const double Rb = bBig ? 0.05 : 0.04;
			Lathe(G.Barrel, { { 0.55, 0 }, { 0.55, Rb * 1.5 }, { 0.7, Rb * 1.5 }, { 0.72, Rb }, { F - 0.1, Rb }, { F - 0.08, Rb * 1.5 }, { F - 0.01, Rb * 1.7 }, { F, Rb * 1.6 }, { F, Rb * 0.6 }, { F - 0.02, Rb * 0.55 } }, 0, 0, 22);
			{ NoHit Scope(G.Dark); Lathe(G.Dark, { { F - 0.02, Rb * 0.55 }, { F - 0.4, Rb * 0.5 }, { F - 0.4, 0 } }, 0, 0, 16); }
			const int Coils = bBig ? 7 : 5;
			for (int I = 0; I < Coils; ++I)
			{
				const double X = 0.82 + (F - 1.02) * double(I) / double(Coils - 1), Ro = Rb * 2.9 - I * 0.006;
				Lathe(G.Dark, { { X - 0.045, Rb }, { X - 0.045, Ro - 0.01 }, { X - 0.035, Ro }, { X + 0.035, Ro }, { X + 0.045, Ro - 0.01 }, { X + 0.045, Rb } }, 0, 0, 24);
				NoHit Scope(G.Glow);
				Lathe(G.Glow, { { X - 0.012, Ro }, { X - 0.012, Ro + 0.005 }, { X + 0.012, Ro + 0.005 }, { X + 0.012, Ro } }, 0, 0, 24);
			}
			for (int I = 0; I < 3; ++I)
			{
				const double A = (90.0 + 120.0 * I) * RDCore::RdDeg, Rr = Rb * 2.9 + 0.012;
				NoHit Scope(G.Steel);
				G.Steel.Tube(V3(0.6, std::cos(A) * Rr, std::sin(A) * Rr), V3(F - 0.12, std::cos(A) * (Rr - Coils * 0.006), std::sin(A) * (Rr - Coils * 0.006)), 0.009, 0.009, 8);
			}
			return;
		}
		// open rails: two long blades with a lit gap, insulating spacers, bus bars along the outside
		const double Gap = bBig ? 0.05 : 0.04, Rh = bBig ? 0.1 : 0.085, Rt = 0.035;
		for (double Sd : { -1.0, 1.0 })
		{
			const double Y = Sd * (Gap + Rt);
			Skin(G.Barrel, { Sq(0.5, Rt, Rh * 1.1, Y, 0, 3.5, 20), Sq(0.9, Rt, Rh, Y, 0, 3.5, 20), Sq(F - 0.25, Rt * 0.9, Rh * 0.85, Y, 0, 3.5, 20), Sq(F - 0.03, Rt * 0.7, Rh * 0.5, Y, 0, 3.5, 20), Sq(F, Rt * 0.5, Rh * 0.36, Y, 0, 3.5, 20) });
			Strip(G.Glow, V3((0.62 + F - 0.1) * 0.5, Sd * (Gap - 0.002), 0), V3((F - 0.72) * 0.5, 0.003, Rh * 0.2));
			{ NoHit Scope(G.Steel); G.Steel.Tube(V3(0.62, Y + Sd * (Rt + 0.008), Rh * 0.45), V3(F - 0.4, Y + Sd * (Rt + 0.004), Rh * 0.4), 0.012, 0.012, 8); }
			for (int I = 0; I < 5; ++I) Bolt(G.Steel, V3(0.72 + I * (F - 1.1) / 4.0, Y + Sd * Rt, -Rh * 0.45), V3(0, Sd, 0), 0.012);
		}
		const int Spacers = bBig ? 5 : 4;
		for (int I = 0; I < Spacers; ++I)
		{
			const double X = 0.72 + (F - 1.05) * double(I) / double(Spacers - 1), K = 1.0 - 0.1 * I;
			Skin(G.Dark, { Sq(X - 0.03, Gap + Rt * 2 + 0.012, Rh * K + 0.02, 0, 0, 5.0, 24), Sq(X + 0.03, Gap + Rt * 2 + 0.012, Rh * K + 0.02, 0, 0, 5.0, 24) });
			Strip(G.Accent, V3(X, 0, Rh * K + 0.022), V3(0.012, Gap + Rt * 1.6, 0.003));
		}
	}

	/** Flamethrowers. */
	inline void BuildFlame(Gun& G, const Spec& S)
	{
		const double F = G.Front;
		Receiver(G, 0.48, 0.15, 0.15, 0.8);
		// twin pressure tanks over the receiver, strapped, with a manifold and braided hoses down to the nozzle
		for (double Sd : { -1.0, 1.0 })
		{
			const double Y = Sd * 0.085, Z = 0.2;
			Lathe(G.Body, { { -0.2, 0 }, { -0.18, 0.05 }, { -0.14, 0.072 }, { 0.36, 0.072 }, { 0.4, 0.05 }, { 0.42, 0.02 }, { 0.44, 0.02 } }, Y, Z, 20);
			for (double X : { -0.06, 0.28 }) Lathe(G.Steel, { { X - 0.014, 0.072 }, { X - 0.014, 0.078 }, { X + 0.014, 0.078 }, { X + 0.014, 0.072 } }, Y, Z, 20);
			Lathe(G.Steel, { { 0.44, 0.0 }, { 0.44, 0.026 }, { 0.48, 0.026 }, { 0.48, 0.0 } }, Y, Z, 6);
			Pipe(G.Dark, G.Steel, { V3(0.48, Y, Z), V3(0.54, Y * 1.1, Z - 0.03), V3(0.59, Y * 0.8, 0.1), V3(0.61, Y * 0.5, 0.075) }, 0.016);
		}
		// lance: a jacketed fuel tube, a vented heat shield, a flared ceramic nozzle
		const double R = S.FuseTier >= 2 ? 0.05 : 0.042;
		Lathe(G.Barrel, { { 0.45, 0 }, { 0.45, R * 1.6 }, { 0.62, R * 1.6 }, { 0.645, R }, { F - 0.2, R }, { F - 0.18, R * 1.3 }, { F - 0.1, R * 1.35 }, { F, R * 2.1 }, { F, R * 1.85 }, { F - 0.08, R * 0.8 } }, 0, 0, 24);
		{ NoHit Scope(G.Dark); Lathe(G.Dark, { { F - 0.08, R * 0.8 }, { F - 0.28, R * 0.7 }, { F - 0.28, 0 } }, 0, 0, 16); }
		Fins(G.Dark, 0.665, F - 0.215, 5, R, R * 1.9, 0, 0, 20);
		Skin(G.Barrel, { Sq(0.63, 0.07, 0.016, 0, R * 1.9 + 0.022, 3.0, 16), Sq(0.67, 0.085, 0.016, 0, R * 1.9 + 0.022, 3.0, 16), Sq(F - 0.215, 0.085, 0.016, 0, R * 1.9 + 0.022, 3.0, 16), Sq(F - 0.18, 0.06, 0.012, 0, R * 1.9 + 0.018, 3.0, 16) });
		// pilot igniter under the nozzle: a thin line, an electrode, a small lit jet
		Pipe(G.Steel, G.Dark, { V3(0.5, 0, -0.14), V3(0.7, 0, -0.12), V3(F - 0.16, 0, -R * 2.0), V3(F - 0.03, 0, -R * 2.3) }, 0.009);
		{ NoHit Scope(G.Glow); G.Glow.Ellipsoid(V3(F - 0.012, 0, -R * 2.3), V3(0.01, 0.008, 0.008), 10, 6); }
		// pressure regulator with a gauge on the flank
		{ NoHit Scope(G.Steel); G.Steel.Tube(V3(0.3, 0.14, 0.02), V3(0.3, 0.185, 0.02), 0.045, 0.045, 18); }
		{ NoHit Scope(G.Glow); G.Glow.Tube(V3(0.3, 0.185, 0.02), V3(0.3, 0.188, 0.02), 0.034, 0.034, 18); }
		Bolt(G.Dark, V3(0.3, 0.188, 0.02), V3(0, 1, 0), 0.008);
	}

	/** Lasers, plasma guns and arc projectors. */
	inline void BuildEnergy(Gun& G, const Spec& S)
	{
		const double F = G.Front;
		const bool bPlasma = S.Kind == "plasma", bArc = S.Kind == "arc";
		Receiver(G, 0.5, 0.15, 0.15, 0.85);
		if (bArc)
		{
			// insulator stack, then three electrodes that curve in toward a discharge point
			Lathe(G.Barrel, { { 0.45, 0 }, { 0.45, 0.085 }, { 0.6, 0.085 }, { 0.62, 0.05 }, { 0.98, 0.04 }, { 1.0, 0.0 } }, 0, 0, 22);
			for (int I = 0; I < 5; ++I)
			{
				const double X = 0.66 + I * 0.065, Ro = 0.115 - I * 0.011;
				Lathe(G.Dark, { { X - 0.02, 0.045 }, { X - 0.008, Ro }, { X + 0.008, Ro }, { X + 0.02, 0.045 } }, 0, 0, 24);
			}
			const int Tines = S.FuseTier >= 2 ? 4 : 3;
			for (int I = 0; I < Tines; ++I)
			{
				const double A = (90.0 + 360.0 / Tines * I) * RDCore::RdDeg, Cy = std::cos(A), Cz = std::sin(A);
				NoHit ScopeA(G.Steel), ScopeB(G.Glow);
				const V3 TipA(F - 0.1, Cy * 0.088, Cz * 0.088), TipB(F - 0.045, Cy * 0.05, Cz * 0.05), Dir = RDCore::Norm(TipB - TipA);
				G.Steel.Hose({ V3(0.52, Cy * 0.085, Cz * 0.085), V3(0.6, Cy * 0.15, Cz * 0.15), V3(0.98, Cy * 0.16, Cz * 0.16), TipA, TipB }, 0.016, 10);
				// electrode: a ceramic collar, a tapered tungsten point, a pin-prick of light where the arc strikes
				{ NoHit Scope(G.Dark); G.Dark.Tube(TipA - Dir * 0.012, TipA + Dir * 0.014, 0.022, 0.02, 12); }
				G.Steel.Tube(TipB - Dir * 0.004, TipB + Dir * 0.026, 0.017, 0.005, 12);
				G.Glow.Ellipsoid(TipB + Dir * 0.029, V3(0.006, 0.006, 0.006), 8, 5);
				G.Steel.Tube(V3(0.6, Cy * 0.15, Cz * 0.15), V3(0.62, Cy * 0.05, Cz * 0.05), 0.012, 0.012, 8);
			}
			// the discharge post on the axis: a steel stub with a small lit cap that marks the muzzle
			Lathe(G.Steel, { { 0.99, 0.0 }, { 0.99, 0.03 }, { F - 0.03, 0.022 }, { F - 0.016, 0.015 }, { F - 0.016, 0.0 } }, 0, 0, 16);
			{ NoHit Scope(G.Glow); Lathe(G.Glow, { { F - 0.016, 0.0 }, { F - 0.016, 0.012 }, { F - 0.006, 0.009 }, { F, 0.0 } }, 0, 0, 14); }
			CoolantLines(G, 0.18, 0.56, 0.15, 0.085);
			return;
		}
		if (bPlasma)
		{
			// containment bottle with lit windows, a neck through two magnetic rings, an open three-prong muzzle
			const double R = S.Damage > 60 ? 0.105 : 0.085;
			Lathe(G.Barrel, { { 0.44, 0 }, { 0.44, R * 0.9 }, { 0.48, R * 1.15 }, { 0.66, R * 1.15 }, { 0.7, R * 0.8 }, { 0.72, R * 0.5 }, { F - 0.2, R * 0.5 }, { F - 0.185, R * 0.82 }, { F - 0.12, R * 0.82 }, { F - 0.1, R * 0.56 }, { F - 0.1, R * 0.4 } }, 0, 0, 26);
			{ NoHit Scope(G.Dark); Lathe(G.Dark, { { F - 0.1, R * 0.4 }, { F - 0.3, R * 0.38 }, { F - 0.3, 0 } }, 0, 0, 16); }
			{ NoHit Scope(G.Glow); Lathe(G.Glow, { { F - 0.11, R * 0.37 }, { F - 0.105, R * 0.2 }, { F - 0.1, 0.0 } }, 0, 0, 16); }
			for (int I = 0; I < 6; ++I)
			{
				const double A = RDCore::RdTau * (I + 0.5) / 6.0;
				NoHit Scope(G.Glow);
				const Frame Save = G.Glow.F;
				G.Glow.F = Save * Frame::Roll(A / RDCore::RdDeg);
				G.Glow.Block(V3(0.57, 0, R * 1.15), V3(0.055, R * 0.15, 0.004), 0.003);
				G.Glow.F = Save;
			}
			for (double X : { 0.5, 0.64 }) Lathe(G.Steel, { { X - 0.018, R * 1.15 }, { X - 0.012, R * 1.24 }, { X + 0.012, R * 1.24 }, { X + 0.018, R * 1.15 } }, 0, 0, 26);
			for (double X : { 0.765, 0.825 })
			{
				// magnetic ring: a chamfered steel collar with a lit band let into its face
				Lathe(G.Steel, { { X - 0.02, R * 0.5 }, { X - 0.02, R * 0.86 }, { X - 0.012, R * 0.95 }, { X + 0.012, R * 0.95 }, { X + 0.02, R * 0.86 }, { X + 0.02, R * 0.5 } }, 0, 0, 26);
				NoHit Scope(G.Glow);
				Lathe(G.Glow, { { X - 0.005, R * 0.945 }, { X - 0.005, R * 0.962 }, { X + 0.005, R * 0.962 }, { X + 0.005, R * 0.945 } }, 0, 0, 26);
			}
			for (int I = 0; I < 3; ++I)
			{
				// stays from the bottle shoulder to the collars, and prongs: blades that sweep forward to the muzzle plane
				const double A = (90.0 + 120.0 * I) * RDCore::RdDeg;
				{ NoHit Scope(G.Steel); G.Steel.Tube(V3(0.67, std::cos(A) * R * 1.02, std::sin(A) * R * 1.02), V3(0.825, std::cos(A) * R * 0.92, std::sin(A) * R * 0.92), 0.007, 0.007, 8); }
				const Frame Save = G.Barrel.F;
				G.Barrel.F = Save * Frame::Roll(90.0 + 120.0 * I);
				G.Barrel.Fin({ { F - 0.2, R * 0.6 }, { F - 0.15, R * 1.22 }, { F - 0.04, R * 1.05 }, { F, R * 0.7 }, { F - 0.02, R * 0.52 }, { F - 0.12, R * 0.6 } }, -0.013, 0.013, 0.005);
				G.Barrel.F = Save;
			}
			CoolantLines(G, 0.18, 0.5, 0.15, R * 1.15);
			CoolantLines(G, 0.18, 0.5, 0.15, R * 1.15, 0, -1.0);
			return;
		}
		// beam: heat-sink stack, a focusing collar, an optical tube held by three rods, a lens you can see glow
		const bool bTwin = S.Id.rfind("twin", 0) == 0;
		const double R = S.Damage > 20 ? 0.07 : 0.058, Xh = F - 0.235;
		for (int B = 0; B < (bTwin ? 2 : 1); ++B)
		{
			const double Z = bTwin ? (B == 0 ? -0.075 : 0.075) : 0.0, K = bTwin ? 0.72 : 1.0, Rr = R * K;
			Lathe(G.Barrel, { { 0.45, 0 }, { 0.45, Rr * 1.25 }, { 0.555, Rr * 1.25 }, { 0.575, Rr * 0.75 }, { Xh, Rr * 0.75 }, { Xh + 0.015, Rr * 1.28 }, { F - 0.03, Rr * 1.28 }, { F, Rr * 1.14 }, { F, Rr * 0.95 }, { F - 0.035, Rr * 0.9 } }, 0, Z, 26);
			{ NoHit Scope(G.Glow); Lathe(G.Glow, { { F - 0.035, Rr * 0.9 }, { F - 0.02, Rr * 0.5 }, { F - 0.015, 0 } }, 0, Z, 20); }
			Fins(G.Dark, 0.585, 0.735, bTwin ? 5 : 6, Rr * 0.75, Rr * 1.62, 0, Z, 22);
			{
				// focusing collar: chamfered steel with a lit band let into it
				const double X = 0.775;
				Lathe(G.Steel, { { X - 0.018, Rr * 0.75 }, { X - 0.018, Rr * 1.1 }, { X - 0.01, Rr * 1.22 }, { X + 0.01, Rr * 1.22 }, { X + 0.018, Rr * 1.1 }, { X + 0.018, Rr * 0.75 } }, 0, Z, 24);
				NoHit Scope(G.Glow);
				Lathe(G.Glow, { { X - 0.004, Rr * 1.215 }, { X - 0.004, Rr * 1.235 }, { X + 0.004, Rr * 1.235 }, { X + 0.004, Rr * 1.215 } }, 0, Z, 24);
			}
			for (double X : { F - 0.19, F - 0.12, F - 0.05 }) Strip(G.Dark, V3(X, 0, Z + Rr * 1.28), V3(0.02, Rr * 0.5, 0.003));
		}
		// rods from the receiver's nose to a flange round the lens housing
		const double Rod = R * (bTwin ? 2.3 : 1.72);
		if (bTwin) Skin(G.Steel, { Sq(Xh + 0.01, Rod * 1.05, Rod * 1.05, 0, 0, 3.2, 24), Sq(Xh + 0.035, Rod * 1.05, Rod * 1.05, 0, 0, 3.2, 24) });
		else Lathe(G.Steel, { { Xh + 0.01, R * 1.2 }, { Xh + 0.01, Rod * 1.1 }, { Xh + 0.02, Rod * 1.16 }, { Xh + 0.035, Rod * 1.16 }, { Xh + 0.045, Rod * 1.05 }, { Xh + 0.045, R * 1.2 } }, 0, 0, 26);
		for (int I = 0; I < 3; ++I)
		{
			const double A = (30.0 + 120.0 * I) * RDCore::RdDeg;
			NoHit Scope(G.Steel);
			G.Steel.Tube(V3(0.5, std::cos(A) * Rod, std::sin(A) * Rod), V3(Xh + 0.02, std::cos(A) * Rod, std::sin(A) * Rod), 0.008, 0.008, 8);
			Bolt(G.Steel, V3(Xh + 0.045, std::cos(A) * Rod, std::sin(A) * Rod), V3(1, 0, 0), 0.009);
		}
		CoolantLines(G, 0.18, 0.56, 0.15, R * 1.1);
		// power coupling on top: a fat cable into the optical bench
		Pipe(G.Dark, G.Steel, { V3(0.1, 0, 0.15), V3(0.3, 0.04, 0.2), V3(0.5, 0.03, 0.17), V3(0.56, 0.0, R * 1.05) }, 0.02);
	}

	/** Rocket pods and missile launchers. */
	inline void BuildRocket(Gun& G, const Spec& S)
	{
		const double F = G.Front;
		const int Tubes = (std::max)(1, (std::min)(8, S.Salvo));
		const int Cols = Tubes >= 6 ? (Tubes == 6 ? 3 : 4) : Tubes >= 3 ? (Tubes == 3 ? 3 : 2) : Tubes, Rows = Tubes >= 4 ? 2 : 1;
		const double Rt = Tubes == 1 ? 0.11 : Tubes <= 3 ? 0.085 : Tubes <= 4 ? 0.075 : 0.062, Pitch = Rt * 2.0 + 0.03;
		const double W = Cols * Pitch * 0.5 + 0.035, H = Rows * Pitch * 0.5 + 0.035, X0 = -0.2, Zc = 0.04;
		// one sleek shell round all the tubes, cut back at the mouth, a dark face plate set inside it
		Skin(G.Body, { Sq(X0, W * 0.7, H * 0.7, 0, Zc, 5.0, 32), Sq(X0 + 0.06, W * 0.96, H * 0.96, 0, Zc, 5.0, 32), Sq(X0 + 0.2, W, H, 0, Zc, 5.0, 32), Sq(F - 0.12, W, H, 0, Zc, 5.0, 32), Sq(F - 0.02, W * 0.97, H * 0.96, 0, Zc, 5.0, 32) }, true, false);
		Skin(G.Dark, { Sq(F - 0.05, W * 0.955, H * 0.94, 0, Zc, 5.0, 32), Sq(F - 0.035, W * 0.955, H * 0.94, 0, Zc, 5.0, 32) });
		for (int R = 0; R < Rows; ++R)
			for (int C = 0; C < Cols; ++C)
			{
				const double Y = (C - (Cols - 1) * 0.5) * Pitch, Z = Zc + (R - (Rows - 1) * 0.5) * Pitch;
				NoHit ScopeA(G.Steel), ScopeB(G.Accent), ScopeC(G.Barrel);
				// tube liner standing proud of the face, and the rocket's nose inside it
				Lathe(G.Barrel, { { F - 0.04, Rt * 1.12 }, { F - 0.005, Rt * 1.12 }, { F, Rt * 1.06 }, { F, Rt * 0.93 }, { F - 0.14, Rt * 0.9 }, { F - 0.14, 0 } }, Y, Z, 20);
				Lathe(G.Accent, { { F - 0.14, Rt * 0.8 }, { F - 0.09, Rt * 0.78 }, { F - 0.045, Rt * 0.5 }, { F - 0.025, Rt * 0.18 }, { F - 0.02, 0 } }, Y, Z, 16);
				Lathe(G.Steel, { { F - 0.1, Rt * 0.8 }, { F - 0.1, Rt * 0.83 }, { F - 0.09, Rt * 0.83 }, { F - 0.09, Rt * 0.78 } }, Y, Z, 16);
			}
		for (double Sd : { -1.0, 1.0 })
		{
			// flank: long seam, vent louvres at the rear, marking stripe, hinge bolts of the reload door
			Strip(G.Dark, V3((X0 + F) * 0.5 + 0.05, Sd * W * 0.998, Zc + H * 0.45), V3((F - X0) * 0.36, 0.003, 0.004));
			for (int I = 0; I < 5; ++I) Strip(G.Dark, V3(X0 + 0.14 + I * 0.05, Sd * W * 1.0, Zc - H * 0.2), V3(0.014, 0.004, H * 0.34));
			Strip(G.Accent, V3(F - 0.25, Sd * W * 1.004, Zc), V3(0.022, 0.003, H * 0.7));
			for (int I = 0; I < 4; ++I) Bolt(G.Steel, V3(0.2 + I * 0.16, Sd * W * 1.0, Zc + H * 0.62), V3(0, Sd, 0), 0.01);
		}
		// top: guidance blister with a lit seeker window; underneath: the mounting saddle and an elevation ram
		Skin(G.Dark, { Sq(0.2, 0.05, 0.02, 0, Zc + H + 0.012, 3.0, 16), Sq(0.3, 0.075, 0.03, 0, Zc + H + 0.02, 3.0, 16), Sq(0.62, 0.075, 0.03, 0, Zc + H + 0.02, 3.0, 16), Sq(0.7, 0.05, 0.022, 0, Zc + H + 0.014, 3.0, 16) });
		{ NoHit Scope(G.Glow); G.Glow.Ellipsoid(V3(0.7, 0, Zc + H + 0.016), V3(0.012, 0.035, 0.016), 12, 6); }
		Skin(G.Dark, { Sq(-0.1, W * 0.5, 0.05, 0, Zc - H - 0.03, 3.0, 16), Sq(0.0, W * 0.6, 0.06, 0, Zc - H - 0.035, 3.0, 16), Sq(0.3, W * 0.6, 0.06, 0, Zc - H - 0.035, 3.0, 16), Sq(0.42, W * 0.4, 0.04, 0, Zc - H - 0.02, 3.0, 16) });
		Piston(G.Dark, G.Steel, V3(0.3, 0, Zc - H - 0.08), V3(0.72, 0, Zc - H - 0.02), 0.022, 0.55);
		Strip(G.Steel, V3(0.72, 0, Zc - H - 0.008), V3(0.03, 0.04, 0.02));
		// rear: blast vents
		for (int C = 0; C < Cols; ++C)
		{
			const double Y = (C - (Cols - 1) * 0.5) * Pitch;
			NoHit Scope(G.Dark);
			Lathe(G.Dark, { { X0 - 0.004, 0.0 }, { X0 - 0.004, Rt * 0.62 }, { X0 + 0.02, Rt * 0.7 } }, Y, Zc, 14);
		}
	}

	/** The whole gun for one weapon. */
	inline Gun Build(const Spec& S)
	{
		Gun G;
		// designed at 1/Scale with the muzzle at Front/Scale, then grown: a mech's girth, the muzzle where it always was
		G.Scale = S.Kind == "rocket" ? 1.1 : 1.25;
		G.Front = Front(S.Kind) / G.Scale;
		// greebles never collide; Barrel and Body carry the hit boxes
		G.Dark.bCollide = G.Steel.bCollide = G.Accent.bCollide = G.Glow.bCollide = G.SpinSteel.bCollide = false;
		if (S.Kind == "rocket") BuildRocket(G, S);
		else if (S.Kind == "shell") BuildShell(G, S);
		else if (S.Kind == "rail") BuildRail(G, S);
		else if (S.Kind == "flame") BuildFlame(G, S);
		else if (S.Kind == "beam" || S.Kind == "plasma" || S.Kind == "arc") BuildEnergy(G, S);
		else BuildBullet(G, S);
		if (S.FuseTier >= 2 && G.bReceiver)
		{
			// fusion tiers II and III: the flank seam becomes a light line in the gun's colour, tier III adds a second below
			for (double Sd : { -1.0, 1.0 })
			{
				FlankStrip(G.Glow, G.RecLen * 0.22, G.RecW, G.RecH, 3.4, G.RecZ, G.RecH * 0.36, Sd, V3(G.RecLen * 0.31, G.RecW * 0.014, 0.005), 0.3);
				if (S.FuseTier >= 3) FlankStrip(G.Glow, G.RecLen * 0.3, G.RecW, G.RecH, 3.4, G.RecZ, -G.RecH * 0.64, Sd, V3(G.RecLen * 0.16, G.RecW * 0.014, 0.004), 0.3);
			}
		}
		const double K = G.Scale;
		for (Kit* L : { &G.Barrel, &G.Body, &G.Dark, &G.Steel, &G.Accent, &G.Glow, &G.SpinBarrel, &G.SpinSteel })
		{
			for (RDCore::Tri& T : L->T) for (V3& P : T.P) P = P * K;
			for (std::pair<V3, V3>& B : L->Boxes) { B.first = B.first * K; B.second = B.second * K; }
		}
		G.SpinX *= K;
		for (auto& Rotor : G.Rotors)
		{
			Rotor.Centre = Rotor.Centre * K;
			for (V3& Muzzle : Rotor.Muzzles) Muzzle = Muzzle * K;
		}
		for (V3& Muzzle : G.FixedMuzzles) Muzzle = Muzzle * K;
		G.Front = Front(S.Kind);
		return G;
	}

	/** Key that names the shape: two weapons with the same key share meshes. */
	inline std::string ShapeKey(const Spec& S)
	{
		return S.Id.empty() ? S.Kind : S.Id;
	}
}
