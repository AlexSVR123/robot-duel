// Pictures of the sculpted guns (Source/RobotDuel/Private/RobotGunShapes.h), without the engine.
//
//   python Tools/Guns/preview.py            builds this, reads Content/Data/RobotDuelData.json and writes Saved/Guns/guns.ppm
//   preview <specs.txt> <out.ppm> [ids...]  specs.txt: one gun per line: id kind fx damage fireRate range pellets salvo tier
//
// Two tiles per gun: a three-quarter view and the view down the barrel from behind the breech (about what the
// pilot sees). A plain software rasteriser with one light: it is for judging shape and detail, not materials.
#include "../../Source/RobotDuel/Private/RobotGunShapes.h"

#include <cstdio>
#include <cstdint>
#include <fstream>
#include <sstream>

using RDCore::V3;
namespace
{
	struct Img
	{
		int W, H; std::vector<float> Z; std::vector<V3> C;
		Img(int InW, int InH) : W(InW), H(InH), Z(size_t(InW) * InH, 1e9f), C(size_t(InW) * InH, V3(0.16, 0.18, 0.21)) {}
	};
	struct Cam { V3 Eye, Fw, Rt, Up; double Focal; };
	Cam Look(const V3& Eye, const V3& At, double FovDeg)
	{
		Cam C; C.Eye = Eye; C.Fw = RDCore::Norm(At - Eye); C.Rt = RDCore::Norm(RDCore::Cross(V3(0, 0, 1), C.Fw)); C.Up = RDCore::Cross(C.Fw, C.Rt);
		C.Focal = 1.0 / std::tan(FovDeg * RDCore::RdDeg * 0.5); return C;
	}
	void Draw(Img& I, int X0, int Y0, int Tw, int Th, const Cam& C, const RDCore::Kit& K, const V3& Col, double Metal, double Glow, const V3& Shift = V3())
	{
		const V3 L = RDCore::Norm(V3(-0.35, -0.55, 0.75));
		for (const RDCore::Tri& T : K.T)
		{
			double Sx[3], Sy[3], Sz[3]; bool bOk = true;
			for (int V = 0; V < 3; ++V)
			{
				const V3 D = T.P[V] + Shift - C.Eye; const double Zc = RDCore::Dot(D, C.Fw);
				if (Zc < 0.05) { bOk = false; break; }
				Sx[V] = X0 + Tw * 0.5 + RDCore::Dot(D, C.Rt) / Zc * C.Focal * Th * 0.5;
				Sy[V] = Y0 + Th * 0.5 - RDCore::Dot(D, C.Up) / Zc * C.Focal * Th * 0.5; Sz[V] = Zc;
			}
			if (!bOk) continue;
			const double Area = (Sx[1] - Sx[0]) * (Sy[2] - Sy[0]) - (Sx[2] - Sx[0]) * (Sy[1] - Sy[0]);
			if (std::fabs(Area) < 1e-9) continue;
			const int Ax = (std::max)(X0, int(std::floor((std::min)(Sx[0], (std::min)(Sx[1], Sx[2]))))), Bx = (std::min)(X0 + Tw - 1, int(std::ceil((std::max)(Sx[0], (std::max)(Sx[1], Sx[2])))));
			const int Ay = (std::max)(Y0, int(std::floor((std::min)(Sy[0], (std::min)(Sy[1], Sy[2]))))), By = (std::min)(Y0 + Th - 1, int(std::ceil((std::max)(Sy[0], (std::max)(Sy[1], Sy[2])))));
			for (int Y = Ay; Y <= By; ++Y)
				for (int X = Ax; X <= Bx; ++X)
				{
					const double Px = X + 0.5, Py = Y + 0.5;
					double W0 = ((Sx[1] - Px) * (Sy[2] - Py) - (Sx[2] - Px) * (Sy[1] - Py)) / Area;
					double W1 = ((Sx[2] - Px) * (Sy[0] - Py) - (Sx[0] - Px) * (Sy[2] - Py)) / Area;
					double W2 = 1 - W0 - W1;
					if (W0 < 0 || W1 < 0 || W2 < 0) continue;
					const double Iz = W0 / Sz[0] + W1 / Sz[1] + W2 / Sz[2], Zc = 1.0 / Iz;
					float& Zb = I.Z[size_t(Y) * I.W + X];
					if (Zc >= Zb) continue;
					Zb = float(Zc);
					W0 = W0 / Sz[0] * Zc; W1 = W1 / Sz[1] * Zc; W2 = W2 / Sz[2] * Zc;
					V3 N = RDCore::Norm(T.N[0] * W0 + T.N[1] * W1 + T.N[2] * W2);
					const V3 P = T.P[0] * W0 + T.P[1] * W1 + T.P[2] * W2 + Shift, Vw = RDCore::Norm(C.Eye - P);
					if (RDCore::Dot(N, Vw) < 0) N = -N;
					const double Dif = (std::max)(0.0, RDCore::Dot(N, L)), Sky = 0.5 + 0.5 * N.Z;
					const V3 Hv = RDCore::Norm(L + Vw); const double Sp = std::pow((std::max)(0.0, RDCore::Dot(N, Hv)), Metal > 0.5 ? 60.0 : 24.0) * (Metal > 0.5 ? 0.9 : 0.25);
					const double Rim = std::pow(1.0 - (std::max)(0.0, RDCore::Dot(N, Vw)), 3.0) * 0.12;
					const double Lit = 0.22 + 0.25 * Sky + 0.75 * Dif;
					I.C[size_t(Y) * I.W + X] = Glow > 0 ? Col * (1.2 + Glow) : Col * Lit + V3(1, 1, 1) * (Sp + Rim);
				}
		}
	}
	void Ao(Img& I)
	{
		// darken pixels that sit behind their neighbours: reads creases and gaps
		std::vector<V3> Out = I.C;
		for (int Y = 4; Y < I.H - 4; ++Y) for (int X = 4; X < I.W - 4; ++X)
		{
			const float Z = I.Z[size_t(Y) * I.W + X]; if (Z > 1e8f) continue;
			double Occ = 0; int N = 0;
			for (int Dy = -4; Dy <= 4; Dy += 2) for (int Dx = -4; Dx <= 4; Dx += 2)
			{
				const float Zn = I.Z[size_t(Y + Dy) * I.W + X + Dx]; ++N;
				const double D = Z - Zn; if (D > 0.004 && D < 0.12) Occ += 1.0;
			}
			Out[size_t(Y) * I.W + X] = I.C[size_t(Y) * I.W + X] * (1.0 - 0.55 * Occ / N);
		}
		I.C = Out;
	}
}

int main(int Argc, char** Argv)
{
	if (Argc < 3) { std::printf("preview <specs.txt> <out.ppm> [ids...]\n"); return 1; }
	std::ifstream In(Argv[1]); std::string Line; std::vector<RDGun::Spec> Specs;
	while (std::getline(In, Line))
	{
		std::istringstream S(Line); RDGun::Spec P; std::string Fx;
		if (!(S >> P.Id >> P.Kind >> Fx >> P.Damage >> P.FireRate >> P.Range >> P.Pellets >> P.Salvo >> P.FuseTier)) continue;
		P.Fx = Fx == "-" ? "" : Fx;
		bool bWant = Argc == 3; for (int A = 3; A < Argc; ++A) if (P.Id == Argv[A]) bWant = true;
		if (bWant) Specs.push_back(P);
	}
	const int Ss = 2, Tw = 760 * Ss, Th = 430 * Ss, Cols = 2, Rows = int(Specs.size());
	Img I(Tw * Cols, Th * Rows);
	size_t Tris = 0;
	for (int R = 0; R < Rows; ++R)
	{
		const RDGun::Gun G = RDGun::Build(Specs[R]);
		const double F = G.Front;
		const Cam Cams[2] = { Look(V3(F * 0.5 + 0.95, -1.45, 0.65), V3(F * 0.5, 0, -0.03), 42), Look(V3(-0.75, 0.75, 0.45), V3(F * 0.6, 0, -0.05), 48) };
		const V3 Paint(0.60, 0.62, 0.60), Dark(0.10, 0.11, 0.13), Steel(0.56, 0.59, 0.63), Gunmetal(0.27, 0.29, 0.32), Acc(0.95, 0.45, 0.12), Glow(0.3, 0.85, 1.0);
		for (int C = 0; C < Cols; ++C)
		{
			const int X0 = C * Tw, Y0 = R * Th;
			Draw(I, X0, Y0, Tw, Th, Cams[C], G.Body, Paint, 0.2, 0);
			Draw(I, X0, Y0, Tw, Th, Cams[C], G.Barrel, Gunmetal, 0.9, 0);
			Draw(I, X0, Y0, Tw, Th, Cams[C], G.Dark, Dark, 0.3, 0);
			Draw(I, X0, Y0, Tw, Th, Cams[C], G.Steel, Steel, 0.9, 0);
			Draw(I, X0, Y0, Tw, Th, Cams[C], G.Accent, Acc, 0.1, 0);
			Draw(I, X0, Y0, Tw, Th, Cams[C], G.Glow, Glow, 0, 1);
			for (const auto& Rotor : G.Rotors)
			{
				Draw(I, X0, Y0, Tw, Th, Cams[C], G.SpinBarrel, Gunmetal, 0.9, 0, Rotor.Centre);
				Draw(I, X0, Y0, Tw, Th, Cams[C], G.SpinSteel, Steel, 0.9, 0, Rotor.Centre);
			}
		}
		const size_t N = G.Body.T.size() + G.Barrel.T.size() + G.Dark.T.size() + G.Steel.T.size() + G.Accent.T.size() + G.Glow.T.size() + G.Rotors.size() * (G.SpinBarrel.T.size() + G.SpinSteel.T.size());
		std::printf("%-12s %-7s triangles %zu, hit boxes %zu\n", Specs[R].Id.c_str(), Specs[R].Kind.c_str(), N, G.Body.Boxes.size() + G.Barrel.Boxes.size() + G.Rotors.size() * G.SpinBarrel.Boxes.size());
		Tris += N;
	}
	Ao(I);
	const int Ow = I.W / Ss, Oh = I.H / Ss;
	std::FILE* Out = std::fopen(Argv[2], "wb"); if (!Out) return 1;
	std::fprintf(Out, "P6\n%d %d\n255\n", Ow, Oh);
	for (int Y = 0; Y < Oh; ++Y) for (int X = 0; X < Ow; ++X)
	{
		V3 S; for (int Dy = 0; Dy < Ss; ++Dy) for (int Dx = 0; Dx < Ss; ++Dx) S = S + I.C[size_t(Y * Ss + Dy) * I.W + X * Ss + Dx];
		S = S / double(Ss * Ss);
		const double Ch[3] = { S.X, S.Y, S.Z };
		for (double V : Ch) std::fputc(int(255.0 * std::pow((std::min)(1.0, (std::max)(0.0, V)), 1.0 / 1.6)), Out);
	}
	std::fclose(Out);
	std::printf("%d guns, %zu triangles\n", Rows, Tris);
	return 0;
}
