// Cabin glass: the dust, dirt and cracks of the windscreen, and how they catch the light.
//
// Plain C++ (std only, no engine types), like RobotCockpitShapes.h: Tools/Cockpit/glass.cpp compiles the same code
// outside Unreal and draws the windscreen, so the glass can be judged without starting the engine.
//
// The windscreen is a stack of thin layers on one pane, each a grey picture and a colour set every frame:
//   dust    glows: a film over the whole pane, thick and uneven along the frame, thin where the wiper reaches.
//           It lights up when the sun is ahead, as a dirty windscreen does, and almost vanishes in shade.
//   grime   darkens: mud thrown up in a fight, and the faint dark trace of every crack.
//   glints  glow: the cracks themselves, sorted into three pictures by the way their broken faces point. A face
//           shows only while it throws the sun (or a muzzle flash) at the eye, so as the robot turns some rays of
//           a star light up, others fade to a hairline and others are not seen at all.
//
// Pictures are bytes with gamma, as a colour texture keeps them: Encode() gives the byte a material reads back as
// the value drawn. Pane space: U 0..1 left to right, V 0..1 top to bottom, as texture coordinates.
#pragma once

#include "RobotCockpitShapes.h"

#include <utility>

namespace RDGlass
{
	using RDCab::V3;
	using RDCab::TanH;
	using RDCab::TanV;
	constexpr double Pi = RDCab::Pi;
	constexpr int GlintClasses = 3;
	constexpr int DustW = 1024, DustH = 512, CrackW = 1536, CrackH = 768;

	inline double Clamp01(double X) { return X < 0 ? 0 : X > 1 ? 1 : X; }
	inline double Smooth(double E0, double E1, double X) { const double T = Clamp01((X - E0) / (E1 - E0)); return T * T * (3 - 2 * T); }
	inline double Mix(double A, double B, double T) { return A + (B - A) * T; }

	inline unsigned Hash(int X, int Y, unsigned Seed)
	{
		unsigned H = unsigned(X) * 374761393u + unsigned(Y) * 668265263u + Seed * 1442695041u;
		H = (H ^ (H >> 13)) * 1274126177u;
		return H ^ (H >> 16);
	}
	inline double Rand01(int X, int Y, unsigned Seed) { return double(Hash(X, Y, Seed) & 0xffffffu) / double(0xffffffu); }
	/** Smooth noise 0..1 with one lump per unit. */
	inline double Noise(double X, double Y, unsigned Seed)
	{
		const double Fx0 = std::floor(X), Fy0 = std::floor(Y);
		const int X0 = int(Fx0), Y0 = int(Fy0);
		const double Fx = X - Fx0, Fy = Y - Fy0;
		const double Sx = Fx * Fx * (3 - 2 * Fx), Sy = Fy * Fy * (3 - 2 * Fy);
		const double A = Mix(Rand01(X0, Y0, Seed), Rand01(X0 + 1, Y0, Seed), Sx);
		const double B = Mix(Rand01(X0, Y0 + 1, Seed), Rand01(X0 + 1, Y0 + 1, Seed), Sx);
		return Mix(A, B, Sy);
	}
	inline double Fbm(double X, double Y, int Octaves, unsigned Seed)
	{
		double Sum = 0, Amp = 0.5, Total = 0;
		for (int O = 0; O < Octaves; ++O)
		{
			Sum += Noise(X, Y, Seed + unsigned(O) * 31u) * Amp;
			Total += Amp;
			Amp *= 0.5; X *= 2.03; Y *= 2.03;
		}
		return Sum / Total;
	}

	struct Rng
	{
		unsigned State = 1;
		explicit Rng(unsigned Seed) : State(Seed * 2654435761u + 0x9E3779B9u) {}
		double Next() { State = State * 1664525u + 1013904223u; return double((State >> 8) & 0xFFFFu) / 65535.0; }
		double Range(double A, double B) { return A + (B - A) * Next(); }
	};

	inline double Decode(unsigned char B)
	{
		const double C = B / 255.0;
		return C <= 0.04045 ? C / 12.92 : std::pow((C + 0.055) / 1.055, 2.4);
	}
	inline unsigned char Encode(double V)
	{
		V = Clamp01(V);
		const double C = V <= 0.0031308 ? V * 12.92 : 1.055 * std::pow(V, 1.0 / 2.4) - 0.055;
		return static_cast<unsigned char>(C * 255.0 + 0.5);
	}

	/** One grey picture, four bytes a pixel (the three colours alike, alpha full), row 0 at the top. It remembers
	 *  which rows were drawn on since Clean(), so only those need to go to the graphics card. */
	struct Canvas
	{
		int W = 0, H = 0;
		std::vector<unsigned char> Px;
		int DirtyY0 = 1 << 30, DirtyY1 = -1;

		void Init(int InW, int InH)
		{
			W = InW; H = InH;
			Px.assign(size_t(W) * size_t(H) * 4, 0);
			for (size_t I = 3; I < Px.size(); I += 4) Px[I] = 255;
			DirtyY0 = 0; DirtyY1 = H - 1;
		}
		bool Dirty() const { return DirtyY1 >= DirtyY0; }
		void Clean() { DirtyY0 = 1 << 30; DirtyY1 = -1; }
		unsigned char Byte(int X, int Y) const { return X < 0 || Y < 0 || X >= W || Y >= H ? 0 : Px[(size_t(Y) * size_t(W) + size_t(X)) * 4]; }
		double Value(int X, int Y) const { return Decode(Byte(X, Y)); }
		void SetByte(int X, int Y, unsigned char B)
		{
			if (X < 0 || Y < 0 || X >= W || Y >= H) return;
			unsigned char* P = &Px[(size_t(Y) * size_t(W) + size_t(X)) * 4];
			P[0] = P[1] = P[2] = B;
			DirtyY0 = std::min(DirtyY0, Y); DirtyY1 = std::max(DirtyY1, Y);
		}
		/** Keeps the stronger of what is there and V. */
		void Max(int X, int Y, double V)
		{
			const unsigned char B = Encode(V);
			if (B > Byte(X, Y)) SetByte(X, Y, B);
		}
		/** Lays V over what is there, as one more thin coat. */
		void Over(int X, int Y, double V)
		{
			if (V <= 0.002 || X < 0 || Y < 0 || X >= W || Y >= H) return;
			SetByte(X, Y, Encode(1.0 - (1.0 - Value(X, Y)) * (1.0 - Clamp01(V))));
		}
		/** Bilinear read at pane coordinates. */
		double Sample(double U, double V) const
		{
			const double X = U * W - 0.5, Y = V * H - 0.5;
			const int X0 = int(std::floor(X)), Y0 = int(std::floor(Y));
			const double Fx = X - X0, Fy = Y - Y0;
			auto At = [this](int Ix, int Iy) { return Value(std::max(0, std::min(W - 1, Ix)), std::max(0, std::min(H - 1, Iy))); };
			return Mix(Mix(At(X0, Y0), At(X0 + 1, Y0), Fx), Mix(At(X0, Y0 + 1), At(X0 + 1, Y0 + 1), Fx), Fy);
		}
		/** A soft-edged line in pixels; its strength runs from A0 to A1. bCoat lays it over, otherwise the stronger stays. */
		void Line(double X0, double Y0, double X1, double Y1, double Width, double A0, double A1, bool bCoat = false)
		{
			const double R = Width * 0.5 + 1.0;
			const int MinX = int(std::floor(std::min(X0, X1) - R)), MaxX = int(std::ceil(std::max(X0, X1) + R));
			const int MinY = int(std::floor(std::min(Y0, Y1) - R)), MaxY = int(std::ceil(std::max(Y0, Y1) + R));
			const double Dx = X1 - X0, Dy = Y1 - Y0, L2 = std::max(Dx * Dx + Dy * Dy, 1e-6);
			for (int Y = std::max(0, MinY); Y <= std::min(H - 1, MaxY); ++Y)
				for (int X = std::max(0, MinX); X <= std::min(W - 1, MaxX); ++X)
				{
					const double Qx = X + 0.5 - X0, Qy = Y + 0.5 - Y0;
					const double T = Clamp01((Qx * Dx + Qy * Dy) / L2);
					const double Ex = Qx - Dx * T, Ey = Qy - Dy * T;
					const double Cover = Clamp01(Width * 0.5 + 0.5 - std::sqrt(Ex * Ex + Ey * Ey));
					if (Cover <= 0) continue;
					const double V = Cover * Mix(A0, A1, T);
					if (bCoat) Over(X, Y, V); else Max(X, Y, V);
				}
		}
		/** A soft blot: full strength inside R0, gone at R1 (pixels). */
		void Blot(double Cx, double Cy, double R0, double R1, double A, bool bCoat = true)
		{
			for (int Y = std::max(0, int(std::floor(Cy - R1))); Y <= std::min(H - 1, int(std::ceil(Cy + R1))); ++Y)
				for (int X = std::max(0, int(std::floor(Cx - R1))); X <= std::min(W - 1, int(std::ceil(Cx + R1))); ++X)
				{
					const double D = std::sqrt((X + 0.5 - Cx) * (X + 0.5 - Cx) + (Y + 0.5 - Cy) * (Y + 0.5 - Cy));
					const double V = A * (1.0 - Smooth(R0, std::max(R0 + 0.5, R1), D));
					if (bCoat) Over(X, Y, V); else Max(X, Y, V);
				}
		}
		/** Thins everything out, oldest dirt first to go: what is left is K of what was there. */
		void Fade(double K)
		{
			for (size_t I = 0; I < Px.size(); I += 4)
				if (Px[I]) { const unsigned char B = Encode(Decode(Px[I]) * K); Px[I] = Px[I + 1] = Px[I + 2] = B; }
			DirtyY0 = 0; DirtyY1 = H - 1;
		}
		/** Mean value over the whole picture. */
		double Mean() const
		{
			double Sum = 0;
			for (size_t I = 0; I < Px.size(); I += 4) Sum += Decode(Px[I]);
			return Px.empty() ? 0 : Sum / double(Px.size() / 4);
		}
	};

	/** The windscreen sheet (m, cabin space): it lies against the back of the frame, flush with the outside as glazing
	 *  is, and reaches under the brow, the pillars and the rails, so the frame overlaps its edges. */
	struct Pane
	{
		double Depth = 0.8, Y0 = -0.8, Y1 = 0.8, Z0 = -0.4, Z1 = 0.4;
		double DividerY = 0, DividerWidth = 0;
		double Width() const { return Y1 - Y0; }
		double Height() const { return Z1 - Z0; }
		/** Pane coordinates of the point on the sheet with cabin Y, Z. */
		double U(double InY) const { return (InY - Y0) / (Y1 - Y0); }
		double V(double InZ) const { return (Z1 - InZ) / (Z1 - Z0); }
		double Y(double InU) const { return Y0 + InU * (Y1 - Y0); }
		double Z(double InV) const { return Z1 - InV * (Z1 - Z0); }
	};
	inline Pane PaneOf(const RDCab::Fit& F)
	{
		Pane P;
		P.Depth = F.Depth + 0.03;
		P.DividerY = F.DividerU * F.Depth * TanH;
		P.DividerWidth = F.DividerWidth;
		P.Y1 = (F.PillarU + F.PillarLean + 0.06) * F.Depth * TanH;
		P.Y0 = -P.Y1;
		P.Z1 = (F.BrowV + 0.07) * F.Depth * TanV;
		P.Z0 = (F.RailV - 0.05) * F.Depth * TanV;
		return P;
	}

	/** How far a point of the sheet is inside the opening the pilot sees through (m): the brow above, the pillars at
	 *  the sides, the console in the middle below (where its far edge shows against the sheet) and the rails under
	 *  the corner windows. Negative behind the frame. OutLow is 1 where the nearest edge is one dust settles on
	 *  (console and rails), 0 under the brow. */
	inline double Inside(const RDCab::Fit& F, double Y, double Z, double& OutLow)
	{
		const double D = F.Depth, Ay = std::fabs(Y);
		const double Brow = F.BrowV * D * TanV - Z;
		// inner face of the pillar: a line from its foot to its head, moved in by half its thickness
		const double Fy = (F.PillarU + F.PillarLean) * D * TanH, Fz = (F.RailV - 0.25) * D * TanV;
		const double Hy = F.PillarU * D * TanH, Hz = (F.BrowV + 0.08) * D * TanV;
		const double Ly = Hy - Fy, Lz = Hz - Fz, Ll = std::max(1e-6, std::sqrt(Ly * Ly + Lz * Lz));
		const double Pillar = ((Fy - Ay) * Lz + (Z - Fz) * Ly) / Ll - F.Pillar * 0.5;
		const double Rail = Z - F.RailV * D * TanV;
		// the console block: everything below the sill between its sides
		const double Dp = D + 0.03;
		const double Cy = Ay - F.ConsoleU * Dp * TanH, Cz = Z - F.SillV * Dp * TanV;
		const double Console = Cy > 0 ? (Cz > 0 ? std::sqrt(Cy * Cy + Cz * Cz) : Cy) : Cz;
		const double Low = std::min(Rail, Console);
		const double Divider = F.DividerWidth > 0 ? std::fabs(Y - F.DividerU * D * TanH) - F.DividerWidth * 0.5 : 1e9;
		const double Side = std::min(Brow, std::min(Pillar, Divider));
		OutLow = Low < Side ? 1.0 : Low < Side + 0.05 ? 1.0 - (Low - Side) / 0.05 : 0.0;
		return std::min(Low, Side);
	}

	/** Rows Row0..Row1-1 of the dust picture of a frame. The cost is a few noise lookups a pixel, so the game
	 *  paints a strip of rows a frame. The same seed gives the same glass. */
	inline void PaintDust(Canvas& C, const RDCab::Fit& F, unsigned Seed, int Row0, int Row1)
	{
		const Pane P = PaneOf(F);
		// two wipers turn about points under the sill and clear two fans that overlap in the middle
		const double Sill = F.SillV * P.Depth * TanV, Brow = F.BrowV * F.Depth * TanV;
		const double WipeZ = Sill - 0.06, WipeR = (Brow - Sill) * (0.80 + 0.06 * Rand01(1, 1, Seed)) + 0.06;
		const double WipeY = P.Y1 * (0.40 + 0.05 * Rand01(2, 1, Seed)), WipeTilt = 0.30;
		for (int Y = std::max(0, Row0); Y < std::min(C.H, Row1); ++Y)
			for (int X = 0; X < C.W; ++X)
			{
				const double My = P.Y((X + 0.5) / C.W), Mz = P.Z((Y + 0.5) / C.H);
				double Low = 0;
				const double In = Inside(F, My, Mz, Low);
				if (In < -0.03) { C.SetByte(X, Y, Encode(0.6)); continue; } // never seen: under the frame
				const double Dist = std::max(0.0, In);
				// lumps a hand wide, patches a finger wide, grains
				const double Big = Fbm(My * 3.1 + 7.0, Mz * 3.1, 3, Seed + 11u);
				const double Mid = Fbm(My * 14.0, Mz * 14.0 + 3.0, 3, Seed + 23u);
				const double Fine = Fbm(My * 90.0, Mz * 90.0, 2, Seed + 37u);
				// along the frame: a band whose width wanders, wider and heavier where dust settles
				const double Reach = (0.022 + 0.075 * Big * Big) * (1.0 + 0.9 * Low);
				double Edge = std::exp(-Dist / Reach) * (0.55 + 0.45 * Low);
				Edge *= 0.55 + 0.9 * Mid;
				// right against the seal it is packed in
				Edge += (0.08 + 0.34 * Mid * Big) * std::exp(-Dist / (0.004 + 0.008 * Mid));
				// runs: where water once ran down from the brow and dried, each wavering on its way
				const double LaneY = My + 0.006 * std::sin(Mz * 37.0 + Big * 9.0);
				const double Lane = Noise(LaneY * 70.0, 0.5, Seed + 41u);
				const double Run = Smooth(0.78, 0.93, Lane) * std::exp(-std::max(0.0, Brow - Mz) / (0.02 + 0.13 * Noise(LaneY * 11.0, 2.5, Seed + 43u))) * (0.4 + 0.6 * Mid);
				// the film over everything, blotchy, thinner where a blade reaches
				double Fan = 0, Ridge = 0, Arcs = 0;
				for (int Sd = -1; Sd <= 1; Sd += 2)
				{
					// each blade rests towards the middle and sweeps outwards and up
					const double Wy = (My - Sd * WipeY) * Sd, Wz = Mz - WipeZ, Wr = std::sqrt(Wy * Wy + Wz * Wz);
					const double Ang = std::atan2(Wy, std::max(1e-6, Wz)) + WipeTilt; // 0 = the middle of the sweep
					const double Span = (1.0 - Smooth(1.02, 1.10, std::fabs(Ang))) * Smooth(0.0, 0.03, Wz);
					const double Hub = Smooth(0.05, 0.09, Wr);
					const double Wob = WipeR * (1.0 + 0.012 * std::sin(Ang * 9.0 + Sd));
					Fan = std::max(Fan, (1.0 - Smooth(Wob - 0.010, Wob + 0.010, Wr)) * Span * Hub);
					// what the blade pushed aside lies at the end of its sweep, more of it where it parks
					Ridge = std::max(Ridge, std::exp(-std::fabs(Wr - Wob) / 0.004) * Span * (0.03 + 0.20 * Mid * Mid));
					Ridge = std::max(Ridge, std::exp(-std::fabs(std::fabs(Ang) - 1.06) * Wr / 0.004) * (1.0 - Smooth(Wob - 0.01, Wob + 0.01, Wr)) * Hub * Smooth(0.0, 0.03, Wz) * (0.02 + 0.16 * Mid * Big));
					// and the faint arcs a worn blade leaves
					Arcs = std::max(Arcs, Span * (1.0 - Smooth(Wob - 0.01, Wob, Wr)) * Hub * 0.035 * Smooth(0.62, 0.88, Noise(Wr * 160.0, Sd * 3.0, Seed + 47u)) * (0.3 + Big));
				}
				double Film = (0.035 + 0.075 * Big) * (0.6 + 0.8 * Mid);
				Film *= 1.0 - 0.66 * Fan;
				// specks
				const double Speck = Smooth(0.86, 0.95, Fine) * 0.10 * (0.4 + Big);
				double V = 1.0 - (1.0 - Clamp01(Edge)) * (1.0 - Film) * (1.0 - 0.22 * Run) * (1.0 - Ridge) * (1.0 - Arcs) * (1.0 - Speck);
				V *= 0.9 + 0.2 * Fine;
				C.SetByte(X, Y, Encode(Clamp01(V)));
			}
	}

	/** The way the broken faces of each class of crack point (cabin space, X out through the glass): mostly across
	 *  the sheet, sixty degrees apart, each leaning towards the pilot. A face throws the sun at the eye when it
	 *  lies half way between the two, so the first class lights with the sun up on the right, the second with the
	 *  sun high ahead and the third with the sun up on the left, each some thirty to forty degrees off the nose. */
	inline V3 FacetNormal(int Class)
	{
		static const double Lean[GlintClasses] = { -0.26, -0.34, -0.26 };
		const double A = (Class + 0.5) * Pi / double(GlintClasses);
		const V3 N(Lean[Class], std::cos(A), std::sin(A));
		return N * (1.0 / RDCab::Len(N));
	}
	/** The class of a crack that runs along (Dy, Dz) on the sheet: its faces point across it. */
	inline int ClassOf(double Dy, double Dz)
	{
		double A = std::atan2(Dy, -Dz); // the direction across the crack
		A = std::fmod(A, Pi);
		if (A < 0) A += Pi;
		return std::min(GlintClasses - 1, int(A / (Pi / double(GlintClasses))));
	}

	/** One blow on the glass. U, V in pane coordinates, Reach the longest ray (m). */
	struct Star
	{
		double U = 0.5, V = 0.5, Reach = 0.15;
		unsigned Seed = 1;
	};
	struct StarStats
	{
		int Rays = 0, Forks = 0, Rungs = 0, Chips = 0;
		int PerClass[GlintClasses] = { 0, 0, 0 };
		/** Total length of crack drawn (m). */
		double Length = 0;
	};

	/** Draws the star of one blow: a crushed spot, rays that wander and fork, rungs between neighbouring rays.
	 *  Each piece of crack goes into the glint picture of its class with a brightness that comes and goes along it;
	 *  a faint trace of all of it goes into the grime, and the crushed spot frosts the dust. */
	inline StarStats PaintStar(Canvas Glint[GlintClasses], Canvas& Grime, Canvas& Dust, const Pane& P, const Star& S)
	{
		StarStats Out;
		Rng R(S.Seed);
		const double Reach = std::max(0.05, std::min(0.6, S.Reach));
		const double Cy = P.Y(Clamp01(S.U)), Cz = P.Z(Clamp01(S.V));
		// A crack belongs to the pane that took the hit. It cannot jump the Titan's metal mullion and
		// continue through the neighbouring glass. Keep texture coordinates on the common backing sheet.
		double GlassY0 = P.Y0, GlassY1 = P.Y1;
		if (P.DividerWidth > 0)
		{
			if (std::fabs(Cy - P.DividerY) <= P.DividerWidth * 0.5) return Out;
			if (Cy < P.DividerY) GlassY1 = P.DividerY - P.DividerWidth * 0.5;
			else GlassY0 = P.DividerY + P.DividerWidth * 0.5;
		}
		const double Gx = Glint[0].W / P.Width(), Gz = Glint[0].H / P.Height();
		const double Mx = Grime.W / P.Width(), Mz = Grime.H / P.Height();
		const unsigned Wave = S.Seed * 7919u + 13u;
		double Run = R.Range(0, 100); // where along the brightness noise the next piece starts

		// one straight piece of crack between two points of the sheet (m)
		auto Piece = [&](double Ay, double Az, double By, double Bz, double Width, double Strength)
		{
			if (P.DividerWidth > 0)
			{
				if ((Ay < GlassY0 && By < GlassY0) || (Ay > GlassY1 && By > GlassY1)) return;
				const double Dy0 = By - Ay;
				if (std::fabs(Dy0) > 1e-9)
				{
					const double ClipA = std::max(GlassY0, std::min(GlassY1, Ay)), ClipB = std::max(GlassY0, std::min(GlassY1, By));
					const double Dz0 = Bz - Az, OriginalAz = Az;
					Az = OriginalAz + Dz0 * ((ClipA - Ay) / Dy0); Bz = OriginalAz + Dz0 * ((ClipB - Ay) / Dy0);
					Ay = ClipA; By = ClipB;
				}
			}
			const double Dy = By - Ay, Dz = Bz - Az, Len = std::sqrt(Dy * Dy + Dz * Dz);
			if (Len < 1e-4) return;
			const int K = ClassOf(Dy, Dz);
			// brightness wanders along the crack and drops out altogether in places: a closed crack shows nothing
			const int Parts = std::max(1, int(Len / 0.012));
			for (int I = 0; I < Parts; ++I)
			{
				const double T0 = double(I) / Parts, T1 = double(I + 1) / Parts;
				const double N0 = Noise(Run + Len * T0 * 38.0, 0.5, Wave), N1 = Noise(Run + Len * T1 * 38.0, 0.5, Wave);
				const double A0 = Strength * Smooth(0.22, 0.62, N0), A1 = Strength * Smooth(0.22, 0.62, N1);
				const double Y0 = Ay + Dy * T0, Z0 = Az + Dz * T0, Y1 = Ay + Dy * T1, Z1 = Az + Dz * T1;
				if (A0 > 0.01 || A1 > 0.01)
					Glint[K].Line((Y0 - P.Y0) * Gx, (P.Z1 - Z0) * Gz, (Y1 - P.Y0) * Gx, (P.Z1 - Z1) * Gz, Width, A0, A1);
				// the trace in the grime is there even where the glint is not, but never strong
				const double Trace = 0.10 + 0.22 * Noise(Run + Len * T0 * 21.0, 3.5, Wave);
				Grime.Line((Y0 - P.Y0) * Mx, (P.Z1 - Z0) * Mz, (Y1 - P.Y0) * Mx, (P.Z1 - Z1) * Mz, 0.9, Trace * Strength, Trace * Strength, true);
			}
			Run += Len * 38.0 + 3.0;
			Out.PerClass[K]++;
			Out.Length += Len;
		};
		auto InPane = [&P, GlassY0, GlassY1](double Y, double Z) { return Y > GlassY0 && Y < GlassY1 && Z > P.Z0 && Z < P.Z1; };

		// the crushed spot: glass powdered where it was struck, splinters every way
		const double Core = Reach * R.Range(0.035, 0.06);
		Dust.Blot((Cy - P.Y0) * Dust.W / P.Width(), (P.Z1 - Cz) * Dust.H / P.Height(), Core * 0.5 * Dust.W / P.Width(), Core * 2.2 * Dust.W / P.Width(), 0.75);
		Grime.Blot((Cy - P.Y0) * Mx, (P.Z1 - Cz) * Mz, 0.5, Core * 0.8 * Mx + 1.0, 0.55);
		const int Chips = 26 + int(R.Next() * 22);
		for (int I = 0; I < Chips; ++I)
		{
			const double A = R.Range(0, 2 * Pi), Rad = Core * 1.8 * std::sqrt(R.Next()), L = Core * R.Range(0.25, 0.9), B = R.Range(0, 2 * Pi);
			Piece(Cy + std::cos(A) * Rad, Cz + std::sin(A) * Rad, Cy + std::cos(A) * Rad + std::cos(B) * L, Cz + std::sin(A) * Rad + std::sin(B) * L, 1.0, R.Range(0.5, 1.0));
		}
		Out.Chips = Chips;

		// rays: a few run far, most stop short. Each wanders a little, and may throw a fork
		const int Rays = 7 + int(R.Next() * 5.99);
		const double Turn = R.Range(0, 2 * Pi);
		std::vector<std::vector<std::pair<double, double>>> Path(Rays);
		for (int I = 0; I < Rays; ++I)
		{
			double A = Turn + (I + R.Range(-0.3, 0.3)) * 2 * Pi / Rays;
			const double Far = R.Next();
			const double Long = Reach * (0.22 + 0.78 * Far * Far);
			const int Steps = std::max(2, int(Long / 0.028));
			double Y = Cy + std::cos(A) * Core * 0.6, Z = Cz + std::sin(A) * Core * 0.6;
			Path[I].push_back(std::make_pair(Y, Z));
			const double Bend = R.Range(-0.05, 0.05);
			int ForkAt = R.Next() < 0.45 ? 1 + int(R.Next() * (Steps - 1)) : -1;
			for (int K = 0; K < Steps; ++K)
			{
				const double T = double(K) / Steps;
				A += Bend + R.Range(-0.07, 0.07);
				const double Ny = Y + std::cos(A) * Long / Steps, Nz = Z + std::sin(A) * Long / Steps;
				if (!InPane(Ny, Nz)) break; // the crack has run under the frame
				Piece(Y, Z, Ny, Nz, 1.45 - 0.5 * T, 1.0 - 0.35 * T);
				Y = Ny; Z = Nz;
				Path[I].push_back(std::make_pair(Y, Z));
				if (K == ForkAt)
				{
					double Fa = A + (R.Next() < 0.5 ? -1.0 : 1.0) * R.Range(0.3, 0.6), Fy = Y, Fz = Z;
					const double Fl = Long * (1.0 - T) * R.Range(0.3, 0.7);
					const int Fs = std::max(1, int(Fl / 0.03));
					for (int Q = 0; Q < Fs; ++Q)
					{
						Fa += R.Range(-0.08, 0.08);
						const double Qy = Fy + std::cos(Fa) * Fl / Fs, Qz = Fz + std::sin(Fa) * Fl / Fs;
						if (!InPane(Qy, Qz)) break;
						Piece(Fy, Fz, Qy, Qz, 1.1 - 0.3 * Q / Fs, 0.8);
						Fy = Qy; Fz = Qz;
					}
					Out.Forks++;
				}
			}
			Out.Rays++;
		}
		// rungs: the web between neighbouring rays, nearer the middle more often than far out
		for (int I = 0; I < Rays; ++I)
		{
			const std::vector<std::pair<double, double>>& A = Path[I];
			const std::vector<std::pair<double, double>>& B = Path[(I + 1) % Rays];
			const size_t N = std::min(A.size(), B.size());
			for (size_t K = 1; K < N; ++K)
			{
				if (R.Next() > 0.62 / double(K)) continue;
				const size_t J = std::min(B.size() - 1, K + (R.Next() < 0.3 ? 1 : 0));
				// a rung sags a little towards the blow
				const double My = (A[K].first + B[J].first) * 0.5, Mz2 = (A[K].second + B[J].second) * 0.5;
				const double Sag = R.Range(0.04, 0.16);
				const double Ky = My + (Cy - My) * Sag, Kz = Mz2 + (Cz - Mz2) * Sag;
				Piece(A[K].first, A[K].second, Ky, Kz, 1.0, 0.75);
				Piece(Ky, Kz, B[J].first, B[J].second, 1.0, 0.75);
				Out.Rungs++;
			}
		}
		return Out;
	}

	/** Mud thrown onto the glass round a point: a ragged blot, a spray of drops on the side away from Dir (the way
	 *  it flew, as an angle on the sheet), and a short run down from the biggest. Size is the blot's width (m). */
	inline void PaintSplat(Canvas& Grime, const Pane& P, double U, double V, double Size, double Dir, unsigned Seed)
	{
		Rng R(Seed);
		const double Sx = Grime.W / P.Width(), Sz = Grime.H / P.Height();
		const double Cx = Clamp01(U) * Grime.W, Cy = Clamp01(V) * Grime.H;
		const double Rad = std::max(0.004, Size * 0.5);
		// the blot: a disc whose edge wanders
		const int Rx = int(Rad * Sx * 1.6) + 2, Rz = int(Rad * Sz * 1.6) + 2;
		for (int Y = -Rz; Y <= Rz; ++Y)
			for (int X = -Rx; X <= Rx; ++X)
			{
				const double My = X / Sx, Mz = Y / Sz, D = std::sqrt(My * My + Mz * Mz);
				const double Wob = Rad * (0.62 + 0.75 * Fbm(My * 60.0 + 5.0, Mz * 60.0, 3, Seed));
				const double A = (1.0 - Smooth(Wob * 0.72, Wob, D)) * (0.72 + 0.26 * Fbm(My * 150.0, Mz * 150.0, 2, Seed + 5u));
				Grime.Over(int(Cx) + X, int(Cy) + Y, A);
			}
		// drops: small, many near, few far, thrown mostly one way
		const int Drops = 10 + int(R.Next() * 16);
		for (int I = 0; I < Drops; ++I)
		{
			const double A = Dir + R.Range(-1.1, 1.1) * R.Range(0.2, 1.0), Far = Rad * (1.2 + 7.0 * R.Next() * R.Next());
			const double Dr = Rad * R.Range(0.05, 0.3);
			const double Px = Cx + std::cos(A) * Far * Sx, Py = Cy - std::sin(A) * Far * Sz;
			Grime.Blot(Px, Py, Dr * Sx * 0.6, Dr * Sx + 0.8, R.Range(0.45, 0.9));
			// a drop that flew fast leaves a short tail behind it
			if (R.Next() < 0.4) Grime.Line(Px, Py, Px - std::cos(A) * Dr * Sx * 3.0, Py + std::sin(A) * Dr * Sz * 3.0, std::max(1.0, Dr * Sx), 0.5, 0.0, true);
		}
		// wet mud runs: down, wavering, thinning out
		if (R.Next() < 0.7)
		{
			double X = Cx + R.Range(-0.4, 0.4) * Rad * Sx, Y = Cy + Rad * Sz * 0.5;
			const double Long = Rad * Sz * R.Range(1.5, 5.0);
			const int Steps = std::max(2, int(Long / 3.0));
			for (int I = 0; I < Steps; ++I)
			{
				const double T = double(I) / Steps, Nx = X + R.Range(-0.7, 0.7), Ny = Y + Long / Steps;
				Grime.Line(X, Y, Nx, Ny, std::max(1.0, Rad * Sx * 0.35 * (1.0 - 0.7 * T)), 0.6 * (1.0 - T), 0.6 * (1.0 - (T + 1.0 / Steps)), true);
				X = Nx; Y = Ny;
			}
		}
	}

	/** Light on the glass this frame. Colours are luminances in the scene's own units (a white wall in the sun is
	 *  about SunLum). Sun is the unit vector towards the sun in cabin space. */
	struct Light
	{
		V3 Sun = V3(0.5, 0.3, 0.8);
		/** 0 when a building stands between the robot and the sun. */
		double SunSeen = 1;
		V3 SunLum = V3(3.2, 3.1, 2.9), SkyLum = V3(0.35, 0.42, 0.5);
		/** A muzzle flash or a blast close ahead, fading in a few frames. */
		V3 Flash;
	};
	/** What to give each layer this frame. */
	struct Look
	{
		/** The glow of the dust, and how much of the view the dust itself takes away (it has DustBody's colour). */
		V3 Dust;
		double DustCover = 0;
		V3 Glint[GlintClasses];
		/** The glare of the sun through dirty glass: where on the pane, how wide (m), how bright. Width 0: none. */
		double GlareU = 0.5, GlareV = 0.5, GlareSize = 0;
		V3 Glare;
	};
	inline V3 Mul(const V3& A, const V3& B) { return V3(A.X * B.X, A.Y * B.Y, A.Z * B.Z); }
	/** The colours of dust and of mud as surfaces, and how solid the thickest mud is. */
	inline V3 DustBody() { return V3(0.46, 0.42, 0.36); }
	inline V3 MudBody() { return V3(0.085, 0.066, 0.048); }
	constexpr double MudCover = 0.92;

	/** DustLevel 0..1 is how dusty the glass has become; DustAtSun the dust picture's value where the sun shows
	 *  through; Eye is the pilot's eye in cabin space (the head moves with the walk, so the glints live). */
	inline Look Shade(const Pane& P, const Light& L, const V3& Eye, double DustLevel, double DustAtSun)
	{
		Look O;
		const V3 Tint(0.80, 0.72, 0.60);
		// dust scatters the sun forward: brightest when the robot faces the sun
		const double Ahead = std::max(0.0, L.Sun.X);
		const double Front = Smooth(-0.05, 0.25, L.Sun.X);
		const double Forward = 0.035 * Front + 0.42 * Ahead * Ahead * Ahead;
		O.Dust = Mul(Tint, L.SunLum * (Forward * L.SunSeen) + L.SkyLum * 0.30 + L.Flash * 0.5) * DustLevel;
		O.DustCover = 0.62 * DustLevel;

		// a broken face shows when it lies half way between the way to the sun and the way to the eye
		const V3 Mid(P.Depth, (P.Y0 + P.Y1) * 0.5, (P.Z0 + P.Z1) * 0.5);
		V3 E = Eye - Mid;
		E = E * (1.0 / std::max(1e-6, RDCab::Len(E)));
		const V3 Half = E + L.Sun;
		const double HalfLen = RDCab::Len(Half);
		for (int K = 0; K < GlintClasses; ++K)
		{
			const V3 N = FacetNormal(K);
			// looking almost into the sun every splinter is alight
			double Spark = 0.55;
			if (HalfLen > 0.3)
			{
				const double C = std::fabs(RDCab::Dot(N, Half)) / HalfLen;
				Spark = std::pow(C, 22.0) + 0.05 * C * C;
				Spark = Mix(Spark, 0.55, 1.0 - Smooth(0.3, 0.5, HalfLen));
			}
			// faces that look up or down borrow a little of the sky; a flash ahead lights them all
			const double Sky = 0.035 + 0.11 * std::fabs(N.Z);
			O.Glint[K] = L.SunLum * (Spark * 1.7 * Front * L.SunSeen) + L.SkyLum * Sky + L.Flash * 0.9;
		}

		if (L.Sun.X > 0.12 && L.SunSeen > 0.01)
		{
			// where the line from the eye to the sun goes through the sheet
			const double T = (P.Depth - Eye.X) / L.Sun.X;
			O.GlareU = P.U(Eye.Y + L.Sun.Y * T);
			O.GlareV = P.V(Eye.Z + L.Sun.Z * T);
			if (O.GlareU > -0.1 && O.GlareU < 1.1 && O.GlareV > -0.2 && O.GlareV < 1.1)
			{
				const double Dirt = Clamp01(DustAtSun * DustLevel);
				O.GlareSize = 0.5 + 0.9 * Dirt;
				O.Glare = Mul(Tint, L.SunLum) * (L.SunSeen * (0.10 + 1.6 * Dirt));
			}
		}
		return O;
	}

	/** Row of a round glow picture for the glare: bright in the middle, a long soft skirt. */
	inline void PaintGlare(Canvas& C)
	{
		for (int Y = 0; Y < C.H; ++Y)
			for (int X = 0; X < C.W; ++X)
			{
				const double Dx = (X + 0.5) / C.W * 2 - 1, Dy = (Y + 0.5) / C.H * 2 - 1, R = std::sqrt(Dx * Dx + Dy * Dy);
				const double V = (0.55 / (1.0 + 60.0 * R * R) + 0.45 * std::exp(-R * R * 5.0)) * (1.0 - Smooth(0.75, 1.0, R));
				C.SetByte(X, Y, Encode(V));
			}
	}

	/** How dusty the glass gets with use, and when mud may land on it.
	 *  Dust climbs from a third to full over about seven minutes of driving; a robot standing still gathers almost none. */
	struct Soil
	{
		double Dust = 0.34;
		/** Metres driven since the last speck from the ground. */
		double Trip = 0;

		/** Speed m/s. Tracked and wheeled frames throw up more than walkers. Returns true when the ground throws a speck. */
		bool Drive(double Speed, double Dt, double Kick)
		{
			const double Step = std::fabs(Speed) * std::max(0.0, Dt);
			Dust = std::min(1.0, Dust + Step * 0.00016 * Kick + std::max(0.0, Dt) * 0.00010);
			Trip += Step * Kick;
			if (Trip < 70.0) return false;
			Trip = 0;
			return true;
		}
	};
}
