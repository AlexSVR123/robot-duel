// A picture of the windscreen (Source/RobotDuel/Private/RobotGlassShapes.h), without the engine.
//
//   glass <out.bmp> [style] [sun yaw] [sun height] [dust 0..1] [blows] [mud] [seed]
//
// style: canopy, facet, prow, visor, cupola, slit, sensor. Sun yaw is degrees to the right of straight ahead and
// sun height degrees above the horizon. Blows is the number of hits the glass has taken, mud the number of splats.
//
// The glass is the real thing: the same dust, mud and crack pictures the game makes, put together with the same
// sums (RDGlass::Shade) and blended the way the game's two effect materials blend. Everything else is a stand-in:
// the cabin is the plain boxes of RobotCockpitShapes.h under a simple light, the world is a sky, a plain and a few
// blocks, and no guns are drawn. So it shows how the glass will look against light and dark, not the game's picture.
#include "../../Source/RobotDuel/Private/RobotGlassShapes.h"

#include <cstdio>
#include <cstdint>
#include <cstdlib>

namespace
{
	using RDCab::V3;
	using RDCab::Dot;
	using RDCab::Len;
	V3 Unit(const V3& A) { const double L = Len(A); return L > 1e-12 ? A * (1.0 / L) : V3(1, 0, 0); }
	V3 Mul(const V3& A, const V3& B) { return V3(A.X * B.X, A.Y * B.Y, A.Z * B.Z); }

	struct FBox { V3 C, Ax[3]; double Half[3]; V3 Albedo; double Glow = 0; };

	bool HitBox(const FBox& B, const V3& O, const V3& D, double& T, V3& N)
	{
		double T0 = 1e-4, T1 = 1e18;
		int Axis = 0; double Sign = 1;
		for (int I = 0; I < 3; ++I)
		{
			const double Oo = Dot(O - B.C, B.Ax[I]), Dd = Dot(D, B.Ax[I]);
			if (std::fabs(Dd) < 1e-12) { if (std::fabs(Oo) > B.Half[I]) return false; continue; }
			double A = (-B.Half[I] - Oo) / Dd, Bq = (B.Half[I] - Oo) / Dd, Sg = -1;
			if (A > Bq) { std::swap(A, Bq); Sg = 1; }
			if (A > T0) { T0 = A; Axis = I; Sign = Sg; }
			T1 = std::min(T1, Bq);
			if (T0 > T1) return false;
		}
		if (T0 <= 1e-4) return false;
		T = T0; N = B.Ax[Axis] * Sign;
		return true;
	}

	struct FScene
	{
		std::vector<FBox> Cabin, World;
		V3 Sun, SunLum, SkyLum;
		double Ground = -5.0;

		bool Shadowed(const std::vector<FBox>& Set, const V3& P) const
		{
			double T; V3 N;
			for (const FBox& B : Set) if (HitBox(B, P, Sun, T, N)) return true;
			return false;
		}
		V3 Sky(const V3& D) const
		{
			const double Up = std::max(0.0, D.Z);
			V3 C = V3(0.75, 0.85, 1.0) * (1.5 - 0.9 * std::pow(Up, 0.45)) + V3(0.0, 0.05, 0.25) * Up;
			C = Mul(C, SkyLum) * 2.2;
			const double S = Dot(D, Sun);
			if (S > 0.99996) C = C + SunLum * 400.0;
			C = C + SunLum * (0.9 * std::pow(std::max(0.0, S), 900.0) + 0.12 * std::pow(std::max(0.0, S), 40.0));
			return C;
		}
		/** Light on a surface with this albedo and normal at P. */
		V3 Lit(const V3& Albedo, const V3& N, const V3& P, bool bInCabin) const
		{
			double Direct = std::max(0.0, Dot(N, Sun));
			if (Direct > 0 && (Shadowed(Cabin, P + N * 1e-3) || (!bInCabin && Shadowed(World, P + N * 1e-3)))) Direct = 0;
			const double Open = bInCabin ? 0.22 : 0.5 + 0.5 * N.Z;
			return Mul(Albedo, SunLum * Direct + SkyLum * (3.14159 * 0.55 * Open));
		}
		/** The world outside and the cabin; OutCabinT is how far the cabin was hit along the ray (1e18: not at all). */
		V3 Trace(const V3& O, const V3& D, double& OutCabinT) const
		{
			double Best = 1e18, T; V3 N, BestN; const FBox* Hit = nullptr; bool bCabin = false;
			for (const FBox& B : Cabin) if (HitBox(B, O, D, T, N) && T < Best) { Best = T; BestN = N; Hit = &B; bCabin = true; }
			OutCabinT = bCabin ? Best : 1e18;
			for (const FBox& B : World) if (HitBox(B, O, D, T, N) && T < Best) { Best = T; BestN = N; Hit = &B; bCabin = false; }
			if (D.Z < -1e-6)
			{
				const double Tg = (Ground - O.Z) / D.Z;
				if (Tg < Best)
				{
					const V3 P = O + D * Tg;
					const double Patch = RDGlass::Fbm(P.X * 0.05, P.Y * 0.05, 4, 7u), Fine = RDGlass::Fbm(P.X * 0.9, P.Y * 0.9, 3, 9u);
					const V3 Alb = V3(0.30, 0.25, 0.18) * (0.6 + 0.6 * Patch) * (0.8 + 0.4 * Fine);
					const V3 C = Lit(Alb, V3(0, 0, 1), P, false);
					const double Fog = 1.0 - std::exp(-Tg / 900.0);
					return C * (1.0 - Fog) + Sky(Unit(V3(D.X, D.Y, 0.02))) * Fog;
				}
			}
			if (!Hit) return Sky(D);
			const V3 P = O + D * Best;
			V3 C = Lit(Hit->Albedo, BestN, P, bCabin) + Hit->Albedo * Hit->Glow;
			if (!bCabin) { const double Fog = 1.0 - std::exp(-Best / 900.0); C = C * (1.0 - Fog) + Sky(Unit(V3(D.X, D.Y, 0.02))) * Fog; }
			return C;
		}
	};

	FBox BoxOf(const RDCab::Piece& P)
	{
		const double R = RDCab::Pi / 180.0, Cp = std::cos(P.Pitch * R), Sp = std::sin(P.Pitch * R), Cy = std::cos(P.Yaw * R), Sy = std::sin(P.Yaw * R);
		FBox B; B.C = P.Loc;
		B.Ax[0] = V3(Cp * Cy, Cp * Sy, Sp); B.Ax[1] = V3(-Sy, Cy, 0); B.Ax[2] = V3(-Sp * Cy, -Sp * Sy, Cp);
		B.Half[0] = P.Size.X * 0.5; B.Half[1] = P.Size.Y * 0.5; B.Half[2] = P.Size.Z * 0.5;
		B.Albedo = P.Mat == RDCab::EMat::Panel ? V3(0.075, 0.08, 0.09) : P.Mat == RDCab::EMat::Paint ? V3(0.06, 0.17, 0.24) : P.Mat == RDCab::EMat::Lamp ? V3(0.02, 0.5, 0.8) : V3(0.026, 0.029, 0.034);
		if (P.Mat == RDCab::EMat::Lamp) B.Glow = 1.5;
		return B;
	}

	void WriteBmp(const char* Path, int W, int H, const std::vector<unsigned char>& Rgb)
	{
		FILE* F = std::fopen(Path, "wb");
		if (!F) return;
		const int Row = (W * 3 + 3) & ~3, Size = 54 + Row * H;
		unsigned char Hd[54] = { 'B', 'M' };
		auto Put = [&Hd](int At, int V) { Hd[At] = (unsigned char)(V); Hd[At + 1] = (unsigned char)(V >> 8); Hd[At + 2] = (unsigned char)(V >> 16); Hd[At + 3] = (unsigned char)(V >> 24); };
		Put(2, Size); Put(10, 54); Put(14, 40); Put(18, W); Put(22, H); Hd[26] = 1; Hd[28] = 24; Put(34, Row * H);
		std::fwrite(Hd, 1, 54, F);
		std::vector<unsigned char> Line(size_t(Row), 0);
		for (int Y = H - 1; Y >= 0; --Y)
		{
			for (int X = 0; X < W; ++X) { Line[X * 3] = Rgb[(Y * W + X) * 3 + 2]; Line[X * 3 + 1] = Rgb[(Y * W + X) * 3 + 1]; Line[X * 3 + 2] = Rgb[(Y * W + X) * 3]; }
			std::fwrite(Line.data(), 1, size_t(Row), F);
		}
		std::fclose(F);
	}
}

int main(int Argc, char** Argv)
{
	if (Argc < 2) { std::printf("glass <out.bmp> [style] [sun yaw] [sun height] [dust 0..1] [blows] [mud] [seed]\n"); return 2; }
	const std::string Style = Argc > 2 ? Argv[2] : "canopy";
	const double SunYaw = Argc > 3 ? std::atof(Argv[3]) : 25, SunUp = Argc > 4 ? std::atof(Argv[4]) : 30;
	const double DustLevel = Argc > 5 ? std::atof(Argv[5]) : 0.6;
	const int Blows = Argc > 6 ? std::atoi(Argv[6]) : 2, Mud = Argc > 7 ? std::atoi(Argv[7]) : 2;
	const unsigned Seed = Argc > 8 ? unsigned(std::atoi(Argv[8])) : 5u;

	RDCab::Frame Frame;
	Frame.W = 2.6; Frame.H = 2.4; Frame.D = 2.6;
	if (Style == "facet") Frame.Chassis = "specter";
	else if (Style == "prow") Frame.Chassis = "corvid";
	else if (Style == "sensor") Frame.Chassis = "aegis";
	else if (Style == "visor") Frame.Style = "cat";
	else if (Style == "cupola") Frame.Style = "top";
	else if (Style == "slit") Frame.Style = "collar";
	Frame.ArmMuzzles.push_back(V3(3.0, 1.8, 1.3)); Frame.ArmMuzzles.push_back(V3(3.0, -1.8, 1.3));
	const RDCab::Fit Fit = RDCab::MakeFit(Frame);
	const RDGlass::Pane Pane = RDGlass::PaneOf(Fit);

	// the pictures, as the game makes them
	RDGlass::Canvas Dust, Grime, Glare, Glint[RDGlass::GlintClasses];
	Dust.Init(RDGlass::DustW, RDGlass::DustH); Grime.Init(RDGlass::DustW, RDGlass::DustH); Glare.Init(128, 128);
	for (RDGlass::Canvas& C : Glint) C.Init(RDGlass::CrackW, RDGlass::CrackH);
	RDGlass::PaintDust(Dust, Fit, Seed, 0, Dust.H);
	RDGlass::PaintGlare(Glare);
	RDGlass::Rng R(Seed + 77u);
	for (int I = 0; I < Blows; ++I)
	{
		RDGlass::Star S;
		S.U = I == 0 ? 0.36 : R.Range(0.2, 0.8); S.V = I == 0 ? 0.42 : R.Range(0.2, 0.6); S.Reach = I == 0 ? 0.26 : R.Range(0.08, 0.3); S.Seed = Seed + unsigned(I) * 7919u;
		const RDGlass::StarStats St = RDGlass::PaintStar(Glint, Grime, Dust, Pane, S);
		std::printf("blow %d: %d rays, %d forks, %d rungs, %.2f m of crack, by class %d %d %d\n", I, St.Rays, St.Forks, St.Rungs, St.Length, St.PerClass[0], St.PerClass[1], St.PerClass[2]);
	}
	for (int I = 0; I < Mud; ++I)
		RDGlass::PaintSplat(Grime, Pane, R.Range(0.15, 0.85), R.Range(0.3, 0.7), R.Range(0.02, 0.06), R.Range(0.5, 2.6), Seed + 100u + unsigned(I));

	FScene Scene;
	const double Ry = SunYaw * RDCab::Pi / 180.0, Ru = SunUp * RDCab::Pi / 180.0;
	Scene.Sun = V3(std::cos(Ru) * std::cos(Ry), std::cos(Ru) * std::sin(Ry), std::sin(Ru));
	Scene.SunLum = V3(3.2, 3.05, 2.8); Scene.SkyLum = V3(0.30, 0.38, 0.48);
	for (const RDCab::Piece& P : RDCab::MakeCabin(Fit)) if (P.Mat != RDCab::EMat::Crack) Scene.Cabin.push_back(BoxOf(P));
	RDGlass::Rng Town(11u);
	for (int I = 0; I < 26; ++I)
	{
		FBox B; const double Hh = Town.Range(4, 22), Wd = Town.Range(6, 16);
		B.C = V3(Town.Range(60, 420), Town.Range(-260, 260), Scene.Ground + Hh);
		B.Ax[0] = V3(1, 0, 0); B.Ax[1] = V3(0, 1, 0); B.Ax[2] = V3(0, 0, 1);
		B.Half[0] = Wd; B.Half[1] = Wd * Town.Range(0.6, 1.4); B.Half[2] = Hh;
		const double G = Town.Range(0.18, 0.42); B.Albedo = V3(G, G * 0.97, G * 0.92);
		Scene.World.push_back(B);
	}

	RDGlass::Light Light;
	Light.Sun = Scene.Sun; Light.SunLum = Scene.SunLum; Light.SkyLum = Scene.SkyLum;
	const V3 Eye(0, 0, 0);
	const RDGlass::Look Look = RDGlass::Shade(Pane, Light, Eye, DustLevel, 0.0);
	// the dust where the sun shows through, as the game reads it
	const RDGlass::Look Lit = RDGlass::Shade(Pane, Light, Eye, DustLevel, Dust.Sample(RDGlass::Clamp01(Look.GlareU), RDGlass::Clamp01(Look.GlareV)));
	std::printf("%s: dust %.2f %.2f %.2f, glints %.2f %.2f %.2f, glare %.2f wide %.2f\n", RDCab::StyleName(Fit.Style), Lit.Dust.X, Lit.Dust.Y, Lit.Dust.Z,
		Lit.Glint[0].X, Lit.Glint[1].X, Lit.Glint[2].X, Lit.Glare.X, Lit.GlareSize);
	// mud and the body of the dust are lit surfaces in the game: here the shade of the cabin with a little of the sky and sun
	const V3 Shade = Scene.SkyLum * 2.0 + Scene.SunLum * (0.06 + 0.25 * std::max(0.0, Scene.Sun.X));
	const V3 MudLit = Mul(RDGlass::MudBody(), Shade), DustLit = Mul(RDGlass::DustBody(), Shade);

	const int W = 1600, H = 900, Ss = 2;
	std::vector<V3> Hdr(size_t(W) * size_t(H));
	for (int Y = 0; Y < H; ++Y)
		for (int X = 0; X < W; ++X)
		{
			V3 Sum;
			for (int Sy = 0; Sy < Ss; ++Sy)
				for (int Sx = 0; Sx < Ss; ++Sx)
				{
					const double U = ((X + (Sx + 0.5) / Ss) / W) * 2 - 1, V = 1 - ((Y + (Sy + 0.5) / Ss) / H) * 2;
					const V3 D = Unit(V3(1, U * RDCab::TanH, V * RDCab::TanV));
					double CabinT = 1e18;
					V3 C = Scene.Trace(Eye, D, CabinT);
					// the sheet, where no part of the cabin stands in front of it
					const double T = (Pane.Depth - Eye.X) / D.X;
					const double Pu = Pane.U(Eye.Y + D.Y * T), Pv = Pane.V(Eye.Z + D.Z * T);
					if (T < CabinT && Pu > 0 && Pu < 1 && Pv > 0 && Pv < 1)
					{
						const double Dc = RDGlass::Clamp01(Dust.Sample(Pu, Pv) * Lit.DustCover);
						C = C * (1.0 - Dc) + DustLit * Dc;
						const double G = RDGlass::Clamp01(Grime.Sample(Pu, Pv) * RDGlass::MudCover);
						C = C * (1.0 - G) + MudLit * G;
						C = C + Lit.Dust * Dust.Sample(Pu, Pv);
						for (int K = 0; K < RDGlass::GlintClasses; ++K) C = C + Lit.Glint[K] * Glint[K].Sample(Pu, Pv);
						if (Lit.GlareSize > 0)
						{
							const double Gu = (Pane.Y(Pu) - Pane.Y(Lit.GlareU)) / Lit.GlareSize + 0.5, Gv = (Pane.Z(Lit.GlareV) - Pane.Z(Pv)) / Lit.GlareSize + 0.5;
							if (Gu > 0 && Gu < 1 && Gv > 0 && Gv < 1) C = C + Lit.Glare * Glare.Sample(Gu, Gv);
						}
					}
					Sum = Sum + C;
				}
			Hdr[size_t(Y) * W + X] = Sum * (1.0 / (Ss * Ss));
		}
	// a little bloom, as the game's camera has: what is brighter than white spreads
	std::vector<V3> Bright(Hdr.size()), Tmp(Hdr.size());
	for (size_t I = 0; I < Hdr.size(); ++I) { const V3& C = Hdr[I]; const double L = std::max(C.X, std::max(C.Y, C.Z)); Bright[I] = L > 1.6 ? C * ((L - 1.6) / L) : V3(); }
	for (int Pass = 0; Pass < 3; ++Pass)
	{
		const int Rad = 5 + Pass * 6;
		for (int Y = 0; Y < H; ++Y) for (int X = 0; X < W; ++X) { V3 S; for (int K = -Rad; K <= Rad; ++K) S = S + Bright[size_t(Y) * W + std::max(0, std::min(W - 1, X + K))]; Tmp[size_t(Y) * W + X] = S * (1.0 / (2 * Rad + 1)); }
		for (int Y = 0; Y < H; ++Y) for (int X = 0; X < W; ++X) { V3 S; for (int K = -Rad; K <= Rad; ++K) S = S + Tmp[size_t(std::max(0, std::min(H - 1, Y + K))) * W + X]; Bright[size_t(Y) * W + X] = S * (1.0 / (2 * Rad + 1)); }
		for (size_t I = 0; I < Hdr.size(); ++I) Hdr[I] = Hdr[I] + Bright[I] * 0.22;
	}
	std::vector<unsigned char> Out(size_t(W) * H * 3);
	auto Tone = [](double X) { X *= 0.62; const double Y = (X * (2.51 * X + 0.03)) / (X * (2.43 * X + 0.59) + 0.14); return (unsigned char)(std::pow(RDGlass::Clamp01(Y), 1.0 / 2.2) * 255.0 + 0.5); };
	for (size_t I = 0; I < Hdr.size(); ++I) { Out[I * 3] = Tone(Hdr[I].X); Out[I * 3 + 1] = Tone(Hdr[I].Y); Out[I * 3 + 2] = Tone(Hdr[I].Z); }
	WriteBmp(Argv[1], W, H, Out);
	return 0;
}
