// Sculpted lobbed rounds: grenade-launcher grenades (plain, cluster carrier, firebomb, carpet carrier), mortar bombs
// (light, heavy, thunder, earthshaker, the barrage superpower's shell) and the cluster bomblets they scatter.
//
// Plain C++ (std only, no engine types) on purpose, like RobotCoreShapes.h: Tools/Shells/preview.cpp draws the same
// models without the engine. RobotShellArt.cpp turns each layer into a runtime UStaticMesh and hangs it on the round.
//
// Space: metres, X along the flight (nose at +X), origin near the centre of mass. Bodies of revolution are turned on a
// lathe from a profile (X, radius) so noses, bands and grooves are round and smoothly shaded; fins, plugs and seams
// are solid parts on top.
#pragma once

#include "RobotCoreShapes.h"

namespace RDShell
{
	using RDCore::V3;
	using RDCore::Kit;
	using RDCore::Frame;

	enum class EModel : int { Grenade, Cluster, Firebomb, Carpet, Mortar, HeavyMortar, Thunder, Earthshaker, Barrage, Bomblet, Count };

	/** Material layers. Paint and Band take the model's colours (RobotShellArt.cpp); the rest are shared metals. */
	enum ELayer : int { Paint, Band, Steel, Copper, Dark, Cloth, LayerCount };

	struct Shell
	{
		Kit L[LayerCount];
		/** Rearmost point (m, negative): where the tracer and the smoke trail start. */
		double Back = 0;
		double Front = 0;
		/** Largest radius, for the trail size. */
		double Radius = 0;
		/** Rifled rounds spin fast; fin-stabilised bombs barely roll (degrees per second, sign free). */
		double Spin = 0;
	};

	/** One profile point; L is the layer of the segment from this point to the next. */
	struct PP { double X, R; int L; };

	/** Surface of revolution about X from a back-to-front profile. Neighbouring segments share smooth normals when
	 *  they meet at less than SmoothDeg, so curves read round and steps, grooves and shoulders stay crisp. */
	inline void Lathe(Shell& S, const std::vector<PP>& P, int Sides, double SmoothDeg = 32.0)
	{
		const size_t N = P.size();
		if (N < 2) return;
		std::vector<double> Nx(N - 1, 0), Nr(N - 1, 0), Len(N - 1, 0);
		for (size_t I = 0; I + 1 < N; ++I)
		{
			const double Dx = P[I + 1].X - P[I].X, Dr = P[I + 1].R - P[I].R;
			Len[I] = std::sqrt(Dx * Dx + Dr * Dr);
			if (Len[I] < 1e-9) continue;
			Nx[I] = -Dr / Len[I]; Nr[I] = Dx / Len[I];
		}
		const double CosSmooth = std::cos(SmoothDeg * RDCore::RdDeg);
		auto Prev = [&](size_t I) { for (size_t J = I; J-- > 0;) if (Len[J] > 1e-9) return int(J); return -1; };
		auto Next = [&](size_t I) { for (size_t J = I + 1; J + 1 < N; ++J) if (Len[J] > 1e-9) return int(J); return -1; };
		// the normal a segment uses at one of its ends
		auto EndNormal = [&](size_t Seg, int Other, double& Ox, double& Or)
		{
			Ox = Nx[Seg]; Or = Nr[Seg];
			if (Other < 0) return;
			if (Nx[Seg] * Nx[Other] + Nr[Seg] * Nr[Other] < CosSmooth) return;
			const double X = Nx[Seg] + Nx[Other], R = Nr[Seg] + Nr[Other], L = std::sqrt(X * X + R * R);
			if (L > 1e-9) { Ox = X / L; Or = R / L; }
		};
		for (size_t I = 0; I + 1 < N; ++I)
		{
			if (Len[I] < 1e-9) continue;
			Kit& K = S.L[P[I].L];
			double AxN, ArN, BxN, BrN;
			EndNormal(I, Prev(I), AxN, ArN);
			EndNormal(I, Next(I), BxN, BrN);
			for (int J = 0; J < Sides; ++J)
			{
				const double T0 = RDCore::RdTau * J / Sides, T1 = RDCore::RdTau * (J + 1) / Sides;
				const double C0 = std::cos(T0), S0 = std::sin(T0), C1 = std::cos(T1), S1 = std::sin(T1);
				auto Pt = [&](size_t K2, double C, double Sn) { return K.F.P(V3(P[K2].X, P[K2].R * C, P[K2].R * Sn)); };
				auto Nm = [&](double X, double R, double C, double Sn) { return RDCore::Norm(K.F.D(V3(X, R * C, R * Sn))); };
				const V3 A = Pt(I, C0, S0), B = Pt(I, C1, S1), Cc = Pt(I + 1, C1, S1), D = Pt(I + 1, C0, S0);
				const V3 NA = Nm(AxN, ArN, C0, S0), NB = Nm(AxN, ArN, C1, S1), NC = Nm(BxN, BrN, C1, S1), ND = Nm(BxN, BrN, C0, S0);
				if (P[I].R > 1e-9) K.Emit(A, B, Cc, NA, NB, NC);
				if (P[I + 1].R > 1e-9) K.Emit(A, Cc, D, NA, NC, ND);
			}
		}
		for (const PP& Q : P) { S.Radius = (std::max)(S.Radius, Q.R); }
		S.Back = (std::min)(S.Back, P.front().X);
		S.Front = (std::max)(S.Front, P.back().X);
	}

	/** Points of a tangent ogive that leaves radius R at X0 and would close to a point after Lf; cut where X0 + Lcut. */
	inline void Ogive(std::vector<PP>& Out, double X0, double R, double Lf, double Lcut, int Steps, int Layer)
	{
		const double Rho = (R * R + Lf * Lf) / (2 * R);
		for (int I = 1; I <= Steps; ++I)
		{
			const double X = Lcut * I / Steps;
			const double Y = std::sqrt((std::max)(0.0, Rho * Rho - X * X)) + R - Rho;
			Out.push_back({ X0 + X, (std::max)(0.0, Y), Layer });
		}
	}
	inline double OgiveR(double R, double Lf, double X)
	{
		const double Rho = (R * R + Lf * Lf) / (2 * R);
		return std::sqrt((std::max)(0.0, Rho * Rho - X * X)) + R - Rho;
	}

	/** A smooth bulge from (X0, R0) to (X1, R1) through a rounded maximum Rm at Xm (mortar bomb bodies). */
	inline void Swell(std::vector<PP>& Out, double X0, double R0, double Xm, double Rm, int Steps, int Layer)
	{
		for (int I = 1; I <= Steps; ++I)
		{
			const double T = double(I) / Steps;
			const double E = std::sin(T * 3.14159265358979 * 0.5);
			Out.push_back({ X0 + (Xm - X0) * T, R0 + (Rm - R0) * E, Layer });
		}
	}

	/** Raised knurl ring pairs and the like: a groove (down then up) at X of width W and depth D. */
	inline void Groove(std::vector<PP>& Out, double X, double R, double W, double D, int Layer, int After)
	{
		Out.push_back({ X, R, Layer });
		Out.push_back({ X, R - D, Layer });
		Out.push_back({ X + W, R - D, Layer });
		Out.push_back({ X + W, R, After });
	}

	inline void Scale(Shell& S, double K)
	{
		for (Kit& L : S.L) for (RDCore::Tri& T : L.T) for (V3& P : T.P) P = P * K;
		S.Back *= K; S.Front *= K; S.Radius *= K;
	}

	/** Thin flat plate in the XZ plane of frame F (fins, seam strips, lugs). */
	inline void Plate(Kit& K, const Frame& F, const std::vector<std::pair<double, double>>& XZ, double Thick)
	{
		const Frame Save = K.F;
		K.F = F;
		K.Fin(XZ, -Thick * 0.5, Thick * 0.5, Thick * 0.3);
		K.F = Save;
	}

	// ------------------------------------------------------------------ grenade-launcher rounds

	/** A spin-stabilised launcher grenade, about 40 cm long and 19 cm across (the robots' scale): copper driving band
	 *  with its grooves near the base, a short boat tail with the primer recess, painted body with the filling band,
	 *  ogive nose and a point-detonating fuze with knurled rings. Variants: a blunt carrier with ejection seams for
	 *  the cluster and carpet rounds, a fat incendiary body with a filler plug for the firebomb. */
	inline Shell BuildGrenade(EModel M)
	{
		Shell S;
		const bool bCarrier = M == EModel::Cluster || M == EModel::Carpet;
		const bool bFire = M == EModel::Firebomb;
		const double R = bFire ? 0.099 : 0.093;          // body radius
		const double Xb = -0.200, Xn = 0.085; // base, start of the nose
		const double Len = M == EModel::Carpet ? 0.05 : 0.0;     // the carpet carrier is a little longer
		std::vector<PP> P;
		// base: primer cup in a recess, chamfered heel, boat tail
		P.push_back({ Xb - Len + 0.008, 0.000, Copper });
		P.push_back({ Xb - Len + 0.008, 0.014, Dark });
		P.push_back({ Xb - Len + 0.004, 0.018, Dark });
		P.push_back({ Xb - Len + 0.004, 0.030, Steel });
		P.push_back({ Xb - Len, 0.034, Steel });
		P.push_back({ Xb - Len, 0.064, Steel });
		P.push_back({ Xb - Len + 0.004, 0.076, Steel });
		P.push_back({ Xb - Len + 0.020, 0.086, Steel });
		P.push_back({ -0.155 - Len, R - 0.003, Steel });
		// copper driving band, cut by two grooves where the rifling bit in
		P.push_back({ -0.152 - Len, R - 0.003, Copper });
		P.push_back({ -0.152 - Len, R + 0.0045, Copper });
		Groove(P, -0.141 - Len, R + 0.0045, 0.004, 0.0035, Copper, Copper);
		Groove(P, -0.129 - Len, R + 0.0045, 0.004, 0.0035, Copper, Copper);
		P.push_back({ -0.114 - Len, R + 0.0045, Copper });
		P.push_back({ -0.114 - Len, R - 0.002, Steel });
		// body: a fine weld line, then paint with the filling band
		P.push_back({ -0.108 - Len, R - 0.002, Paint });
		P.push_back({ -0.104 - Len, R, Paint });
		if (bCarrier)
		{
			// carrier: a joint ring between the base and the payload body
			Groove(P, -0.070 - Len * 0.5, R, 0.003, 0.003, Paint, Paint);
		}
		const double B0 = bCarrier ? 0.026 : 0.020, B1 = bCarrier ? 0.046 : 0.052;
		P.push_back({ B0, R, Band });
		P.push_back({ B1, R, Paint });
		if (bCarrier) P.push_back({ B1 + 0.012, R, Band }), P.push_back({ B1 + 0.018, R, Paint });
		Groove(P, Xn - 0.012, R, 0.003, 0.002, Paint, Paint);
		P.push_back({ Xn, R, Paint });
		// ogive nose to the fuze seat; a carrier wears a longer, slimmer nose for its time fuze
		const double Lf = bCarrier ? 0.20 : bFire ? 0.15 : 0.16, Cut = bCarrier ? 0.125 : bFire ? 0.098 : 0.110;
		for (int I = 1; I <= 14; ++I) { const double X = Cut * I / 14; P.push_back({ Xn + X, OgiveR(R, Lf, X), Paint }); }
		double Xf = Xn + Cut;
		const double Rf = OgiveR(R, Lf, Cut);
		// fuze: a collar proud of the nose, two knurled rings, (a carrier's copper setting ring with its scale
		// grooves), a tapered body and a dark impact tip with the striker pin
		P.back().L = Steel;
		P.push_back({ Xf, Rf + 0.003, Steel });
		P.push_back({ Xf + 0.010, Rf + 0.003, Steel });
		P.push_back({ Xf + 0.010, Rf - 0.003, Steel });
		Groove(P, Xf + 0.015, Rf - 0.003, 0.003, 0.0025, Steel, Steel);
		Groove(P, Xf + 0.022, Rf - 0.003, 0.003, 0.0025, Steel, bCarrier ? Copper : Steel);
		double Rs = Rf - 0.003;
		Xf += 0.028;
		if (bCarrier)
		{
			P.push_back({ Xf, Rs, Copper });
			for (int I = 0; I < 4; ++I) Groove(P, Xf + 0.003 + I * 0.006, Rs, 0.0015, 0.0015, Copper, Copper);
			P.push_back({ Xf + 0.026, Rs, Copper });
			P.push_back({ Xf + 0.026, Rs - 0.004, Steel });
			Xf += 0.026; Rs -= 0.004;
		}
		const double Xt = Xf + 0.050, Rt = 0.011;
		for (int I = 1; I <= 8; ++I)
		{
			const double T = double(I) / 8, E = 1 - (1 - T) * (1 - T);
			P.push_back({ Xf + (Xt - Xf) * T, Rs + (Rt - Rs) * E, I == 8 ? Dark : Steel });
		}
		P.push_back({ Xt + 0.006, Rt - 0.002, Dark });
		P.push_back({ Xt + 0.009, 0.005, Dark });
		P.push_back({ Xt + 0.009, 0.0035, Steel });
		P.push_back({ Xt + 0.013, 0.0025, Steel });
		P.push_back({ Xt + 0.0135, 0.000, Steel });
		Lathe(S, P, 48);
		if (bCarrier)
		{
			// three ejection seams down the payload body and the shear-pin heads that hold it shut
			for (int I = 0; I < 3; ++I)
			{
				const Frame F = Frame::Roll(30.0 + I * 120.0);
				Plate(S.L[Dark], F, { { -0.098 - Len, R - 0.002 }, { Xn, R - 0.002 }, { Xn, R + 0.0012 }, { -0.098 - Len, R + 0.0012 } }, 0.003);
				const V3 Pin = F.D(V3(0, 0, 1));
				S.L[Steel].Tube(V3(-0.085 - Len, 0, 0) + Pin * (R - 0.002), V3(-0.085 - Len, 0, 0) + Pin * (R + 0.004), 0.006, 0.006, 10);
			}
		}
		if (bFire)
		{
			// filler plug of the incendiary charge: a screwed boss with a hex head
			S.L[Steel].Tube(V3(-0.040, 0, R - 0.004), V3(-0.040, 0, R + 0.006), 0.020, 0.020, 18);
			S.L[Steel].Tube(V3(-0.040, 0, R + 0.006), V3(-0.040, 0, R + 0.013), 0.013, 0.013, 6);
			// two rows of stencilled warning dashes round the body
			for (int I = 0; I < 8; ++I)
			{
				const Frame F = Frame::Roll(I * 45.0);
				Plate(S.L[Dark], F, { { 0.004, R - 0.001 }, { 0.016, R - 0.001 }, { 0.016, R + 0.0018 }, { 0.004, R + 0.0018 } }, 0.018);
			}
		}
		S.Spin = M == EModel::Firebomb ? 1500 : 1900;
		return S;
	}

	// ------------------------------------------------------------------ mortar bombs

	/** A fin-stabilised mortar bomb, about 80 cm long at scale 1: a teardrop body with the obturating bourrelet grooves,
	 *  a filling band, a fuze with a wrench collar and a dark nose, and behind the body a tail boom with its
	 *  perforation ring, horseshoe propellant charges and eight swept fins braced by a ring. */
	inline Shell BuildMortar(EModel M)
	{
		Shell S;
		const bool bThunder = M == EModel::Thunder, bQuake = M == EModel::Earthshaker;
		const double Rb = 0.110;          // body radius at the bourrelet
		const double Rboom = 0.030;
		std::vector<PP> P;
		// tail boom: cartridge cap at the very back, then the boom with a perforated band
		P.push_back({ -0.430, 0.000, Copper });
		P.push_back({ -0.430, 0.018, Copper });
		P.push_back({ -0.426, 0.024, Copper });
		P.push_back({ -0.415, 0.024, Steel });
		P.push_back({ -0.415, Rboom + 0.004, Steel });
		P.push_back({ -0.405, Rboom + 0.004, Steel });
		P.push_back({ -0.405, Rboom, Steel });
		for (int I = 0; I < 3; ++I) Groove(P, -0.300 + I * 0.022, Rboom, 0.010, 0.006, Steel, Steel);
		P.push_back({ -0.190, Rboom, Steel });
		P.push_back({ -0.190, Rboom + 0.006, Steel });
		P.push_back({ -0.178, Rboom + 0.006, Steel });
		P.push_back({ -0.178, Rboom + 0.002, Steel });
		// body: the rear taper swells into the bourrelet
		P.push_back({ -0.172, 0.036, Paint });
		Swell(P, -0.172, 0.036, 0.020, Rb, 14, Paint);
		// bourrelet: three obturating grooves
		for (int I = 0; I < 3; ++I) Groove(P, 0.030 + I * 0.016, Rb, 0.006, 0.004, Dark, Paint);
		P.push_back({ 0.090, Rb, Paint });
		// the filling band sits on the shoulder
		const double Lf = 0.30;
		for (int I = 1; I <= 16; ++I)
		{
			const double X = 0.215 * I / 16;
			const double Xa = 0.090 + X;
			P.push_back({ Xa, OgiveR(Rb, Lf, X), Paint });
		}
		// recompute the segment layers of the nose so the band covers exactly its span
		for (PP& Q : P) if (Q.X > 0.0901 && Q.X <= 0.305 + 1e-9)
		{
			const double X = Q.X - 0.090;
			Q.L = (X >= 0.040 - 1e-9 && X < 0.075 - 1e-9) || ((bQuake || M == EModel::HeavyMortar) && X >= 0.095 - 1e-9 && X < 0.115 - 1e-9) ? Band : Paint;
		}
		const double Xf = 0.305, Rf = OgiveR(Rb, Lf, 0.215);
		// fuze: seat ring, wrench collar with flats faked by grooves, tapered body, dark nose cap with a striker
		P.back().L = Steel;
		P.push_back({ Xf, Rf + 0.004, Steel });
		P.push_back({ Xf + 0.010, Rf + 0.004, Steel });
		P.push_back({ Xf + 0.010, Rf - 0.002, Steel });
		Groove(P, Xf + 0.016, Rf - 0.002, 0.003, 0.003, Steel, Steel);
		Groove(P, Xf + 0.023, Rf - 0.002, 0.003, 0.003, Steel, Steel);
		const double Xt = Xf + 0.070, Rt = 0.016;
		for (int I = 1; I <= 6; ++I)
		{
			const double T = double(I) / 6, E = 1 - (1 - T) * (1 - T);
			P.push_back({ Xf + 0.029 + (Xt - Xf - 0.029) * T, Rf - 0.002 + (Rt - (Rf - 0.002)) * E, Steel });
		}
		P.push_back({ Xt, Rt, Dark });
		P.push_back({ Xt + 0.008, Rt - 0.002, Dark });
		P.push_back({ Xt + 0.014, 0.008, Dark });
		P.push_back({ Xt + 0.014, 0.004, Copper });
		P.push_back({ Xt + 0.018, 0.000, Copper });
		Lathe(S, P, 48);

		// horseshoe propellant increments clipped round the boom (cloth bags), two of them
		for (int I = 0; I < 2; ++I)
		{
			std::vector<PP> C;
			const double X0 = -0.255 + I * 0.034;
			C.push_back({ X0, Rboom, Cloth });
			C.push_back({ X0 + 0.002, Rboom + 0.014, Cloth });
			C.push_back({ X0 + 0.008, Rboom + 0.020, Cloth });
			C.push_back({ X0 + 0.022, Rboom + 0.020, Cloth });
			C.push_back({ X0 + 0.028, Rboom + 0.014, Cloth });
			C.push_back({ X0 + 0.030, Rboom, Cloth });
			Shell Tmp; Lathe(Tmp, C, 24);
			S.L[Cloth].Append(Tmp.L[Cloth]);
		}
		// eight swept fins from the boom, braced at the tips by a thin ring
		const double Rfin = 0.104;
		for (int I = 0; I < 8; ++I)
		{
			const Frame F = Frame::Roll(22.5 + I * 45.0);
			Plate(S.L[Steel], F, { { -0.412, Rboom - 0.002 }, { -0.412, Rfin }, { -0.335, Rfin }, { -0.250, Rboom + 0.012 }, { -0.250, Rboom - 0.002 } }, 0.006);
		}
		{
			std::vector<PP> Ring;
			Ring.push_back({ -0.414, Rfin - 0.004, Steel });
			Ring.push_back({ -0.414, Rfin + 0.005, Steel });
			Ring.push_back({ -0.398, Rfin + 0.005, Steel });
			Ring.push_back({ -0.398, Rfin - 0.004, Steel });
			Ring.push_back({ -0.414, Rfin - 0.004, Steel });
			Shell Tmp; Lathe(Tmp, Ring, 36, 10);
			S.L[Steel].Append(Tmp.L[Steel]);
		}
		if (bThunder || bQuake || M == EModel::HeavyMortar)
		{
			// heavy bombs: two stiffening webs where the boom meets the body
			for (int I = 0; I < 2; ++I)
			{
				const Frame F = Frame::Roll(90.0 + I * 180.0);
				Plate(S.L[Dark], F, { { -0.150, 0.042 }, { -0.020, Rb - 0.004 }, { -0.010, Rb - 0.004 }, { -0.140, 0.040 } }, 0.004);
			}
		}
		if (bThunder)
		{
			// a cargo bomb: three ejection seams along the body
			for (int I = 0; I < 3; ++I)
			{
				const Frame F = Frame::Roll(I * 120.0);
				Plate(S.L[Dark], F, { { 0.090, Rb - 0.002 }, { 0.150, OgiveR(Rb, Lf, 0.06) - 0.002 }, { 0.150, OgiveR(Rb, Lf, 0.06) + 0.0025 }, { 0.090, Rb + 0.0025 } }, 0.004);
			}
		}
		S.Back = -0.430; S.Radius = Rb;
		S.Spin = 40;
		return S;
	}

	// ------------------------------------------------------------------ bomblets

	/** A cluster bomblet, 16 cm long: a domed nose with a stand-off probe, a ribbed body with a coloured band and a
	 *  ring of four small drag fins at the back. */
	inline Shell BuildBomblet()
	{
		Shell S;
		const double R = 0.034;
		std::vector<PP> P;
		P.push_back({ -0.080, 0.000, Dark });
		P.push_back({ -0.080, 0.026, Dark });
		P.push_back({ -0.076, 0.030, Steel });
		P.push_back({ -0.060, R, Steel });
		P.push_back({ -0.052, R, Paint });
		Groove(P, -0.030, R, 0.003, 0.0025, Paint, Paint);
		P.push_back({ -0.006, R, Band });
		P.push_back({ 0.012, R, Paint });
		Groove(P, 0.022, R, 0.003, 0.0025, Paint, Paint);
		P.push_back({ 0.034, R, Paint });
		for (int I = 1; I <= 8; ++I)
		{
			const double A = 3.14159265358979 * 0.5 * I / 8;
			P.push_back({ 0.034 + std::sin(A) * 0.026, std::cos(A) * (R - 0.010) + 0.010 * (1 - double(I) / 8), I < 8 ? Paint : Steel });
		}
		P.back().R = 0.007; P.back().L = Steel;
		P.push_back({ 0.074, 0.006, Steel });
		P.push_back({ 0.080, 0.003, Steel });
		P.push_back({ 0.081, 0.000, Steel });
		Lathe(S, P, 20);
		for (int I = 0; I < 4; ++I)
		{
			const Frame F = Frame::Roll(45.0 + I * 90.0);
			Plate(S.L[Steel], F, { { -0.078, R - 0.004 }, { -0.078, R + 0.016 }, { -0.064, R + 0.016 }, { -0.050, R - 0.004 } }, 0.003);
		}
		S.Spin = 600;
		return S;
	}

	inline Shell Build(EModel M)
	{
		switch (M)
		{
		case EModel::Grenade: case EModel::Cluster: case EModel::Firebomb: case EModel::Carpet: return BuildGrenade(M);
		case EModel::Bomblet: return BuildBomblet();
		default:
		{
			Shell S = BuildMortar(M);
			const double K = M == EModel::HeavyMortar ? 1.2 : M == EModel::Thunder ? 1.25 : M == EModel::Earthshaker ? 1.45 : M == EModel::Barrage ? 1.3 : 1.0;
			if (K != 1.0) Scale(S, K);
			return S;
		}
		}
	}

	inline const char* Name(EModel M)
	{
		static const char* Names[] = { "grenade", "cluster", "firebomb", "carpet", "mortar", "heavyMortar", "thunder", "earthshaker", "barrage", "bomblet" };
		return Names[int(M)];
	}
}
