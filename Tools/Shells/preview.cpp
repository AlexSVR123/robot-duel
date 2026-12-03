// Pictures of the sculpted lobbed rounds (Source/RobotDuel/Private/RobotShellShapes.h), without the engine.
//
//   python -I Tools/Shells/preview.py      builds this and writes Saved/Shells/shells.ppm (and .png with Pillow)
//   preview <out.ppm> [model names...]
//
// Three tiles per round: from the side, three-quarter from the front and from behind (what the pilot sees of a
// round leaving the launcher). A plain software rasteriser with one light, for judging shape and detail only;
// the colours approximate the paints of RobotShellArt.cpp.
#include "../../Source/RobotDuel/Private/RobotShellShapes.h"

#include <cstdio>
#include <cstdint>
#include <cstring>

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
	void Colours(RDShell::EModel M, V3& Paint, V3& Band)
	{
		using RDShell::EModel;
		switch (M)
		{
		case EModel::Grenade: Paint = V3(0.25, 0.28, 0.17); Band = V3(0.85, 0.66, 0.12); break;
		case EModel::Cluster: Paint = V3(0.46, 0.48, 0.45); Band = V3(0.85, 0.66, 0.12); break;
		case EModel::Carpet: Paint = V3(0.30, 0.31, 0.30); Band = V3(0.90, 0.45, 0.10); break;
		case EModel::Firebomb: Paint = V3(0.42, 0.10, 0.07); Band = V3(0.95, 0.50, 0.10); break;
		case EModel::Mortar: Paint = V3(0.24, 0.27, 0.18); Band = V3(0.85, 0.66, 0.12); break;
		case EModel::HeavyMortar: Paint = V3(0.20, 0.22, 0.20); Band = V3(0.85, 0.66, 0.12); break;
		case EModel::Thunder: Paint = V3(0.22, 0.27, 0.33); Band = V3(0.95, 0.80, 0.30); break;
		case EModel::Earthshaker: Paint = V3(0.10, 0.10, 0.11); Band = V3(0.75, 0.12, 0.08); break;
		case EModel::Barrage: Paint = V3(0.33, 0.30, 0.22); Band = V3(0.75, 0.12, 0.08); break;
		default: Paint = V3(0.25, 0.28, 0.17); Band = V3(0.85, 0.66, 0.12); break;
		}
	}
}

int main(int Argc, char** Argv)
{
	if (Argc < 2) { std::printf("preview <out.ppm> [models...]\n"); return 1; }
	std::vector<RDShell::EModel> Models;
	for (int I = 0; I < int(RDShell::EModel::Count); ++I)
	{
		bool bWant = Argc == 2; for (int A = 2; A < Argc; ++A) if (!std::strcmp(Argv[A], RDShell::Name(RDShell::EModel(I)))) bWant = true;
		if (bWant) Models.push_back(RDShell::EModel(I));
	}
	const int Ss = 2, Tw = 520 * Ss, Th = 340 * Ss, Cols = 3, Rows = int(Models.size());
	Img I(Tw * Cols, Th * Rows);
	for (int R = 0; R < Rows; ++R)
	{
		const RDShell::Shell S = RDShell::Build(Models[R]);
		const double L = S.Front - S.Back, Mid = (S.Front + S.Back) * 0.5;
		const Cam Cams[3] = { Look(V3(Mid + L * 0.15, -L * 1.35, L * 0.35), V3(Mid, 0, 0), 40), Look(V3(S.Front + L * 0.9, -L * 0.75, L * 0.35), V3(Mid + L * 0.1, 0, 0), 40),
			Look(V3(S.Back - L * 1.0, L * 0.55, L * 0.4), V3(Mid - L * 0.1, 0, 0), 40) };
		V3 Paint, Band; Colours(Models[R], Paint, Band);
		const V3 Steel(0.55, 0.57, 0.60), Copper(0.72, 0.40, 0.20), Dark(0.08, 0.08, 0.09), Cloth(0.55, 0.50, 0.36);
		size_t Tris = 0;
		for (int C = 0; C < Cols; ++C)
		{
			const int X0 = C * Tw, Y0 = R * Th;
			Draw(I, X0, Y0, Tw, Th, Cams[C], S.L[RDShell::Paint], Paint, 0.2, 0);
			Draw(I, X0, Y0, Tw, Th, Cams[C], S.L[RDShell::Band], Band, 0.2, 0);
			Draw(I, X0, Y0, Tw, Th, Cams[C], S.L[RDShell::Steel], Steel, 0.9, 0);
			Draw(I, X0, Y0, Tw, Th, Cams[C], S.L[RDShell::Copper], Copper, 0.9, 0);
			Draw(I, X0, Y0, Tw, Th, Cams[C], S.L[RDShell::Dark], Dark, 0.3, 0);
			Draw(I, X0, Y0, Tw, Th, Cams[C], S.L[RDShell::Cloth], Cloth, 0.0, 0);
		}
		for (const RDCore::Kit& K : S.L) Tris += K.T.size();
		std::printf("%-12s length %.3f m, radius %.3f m, triangles %zu\n", RDShell::Name(Models[R]), L, S.Radius, Tris);
	}
	Ao(I);
	const int Ow = I.W / Ss, Oh = I.H / Ss;
	std::FILE* Out = std::fopen(Argv[1], "wb"); if (!Out) return 1;
	std::fprintf(Out, "P6\n%d %d\n255\n", Ow, Oh);
	for (int Y = 0; Y < Oh; ++Y) for (int X = 0; X < Ow; ++X)
	{
		V3 S; for (int Dy = 0; Dy < Ss; ++Dy) for (int Dx = 0; Dx < Ss; ++Dx) S = S + I.C[size_t(Y * Ss + Dy) * I.W + X * Ss + Dx];
		S = S / double(Ss * Ss);
		const double Ch[3] = { S.X, S.Y, S.Z };
		for (double V : Ch) std::fputc(int(255.0 * std::pow((std::min)(1.0, (std::max)(0.0, V)), 1.0 / 1.6)), Out);
	}
	std::fclose(Out);
	return 0;
}
