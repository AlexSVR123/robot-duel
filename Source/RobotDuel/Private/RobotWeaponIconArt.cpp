// See RobotWeaponIconArt.h. No engine headers here: Tools/Icons/preview.cpp builds this file alone.
#include "RobotWeaponIconArt.h"

#include <cmath>
#include <cstring>
#include <initializer_list>
#include <vector>

namespace RobotIconArt
{
namespace
{
	const float Deg = 3.14159265f / 180.f;
	struct V2 { float x, y; };

	enum EMat : unsigned char { Steel, Light, Dark, Hole, Accent, Hot, Brass, Tank, Blue };
	enum EKind : unsigned char { KBox, KCap, KCirc, KRing, KPoly };

	struct FPrim
	{
		EKind K = KBox;
		EMat M = Steel;
		/** a soft halo in the shape's colour */
		float Glow = 0.f;
		/** pure light (beams, tracers): no dark outline round it */
		bool bLight = false;
		V2 C = { 0, 0 }, H = { 0, 0 }, A = { 0, 0 }, B = { 0, 0 };
		float R = 0.f, Rot = 0.f, Cs = 1.f, Sn = 0.f;
		V2 P[12];
		int N = 0;
		float Y0 = 0.f, Y1 = 64.f;
		FPrim& G(float Amount = 1.f) { Glow = Amount; return *this; }
		FPrim& L() { bLight = true; if (Glow <= 0.f) Glow = 1.f; return *this; }
	};

	float Clamp01(float V) { return V < 0.f ? 0.f : V > 1.f ? 1.f : V; }
	float Min(float A, float B) { return A < B ? A : B; }
	float Max(float A, float B) { return A > B ? A : B; }

	float Dist(const FPrim& Q, float X, float Y)
	{
		switch (Q.K)
		{
		case KBox:
		{
			const float Dx = X - Q.C.x, Dy = Y - Q.C.y, Cs = Q.Cs, Sn = Q.Sn;
			const float Lx = std::fabs(Dx * Cs + Dy * Sn) - (Q.H.x - Q.R), Ly = std::fabs(-Dx * Sn + Dy * Cs) - (Q.H.y - Q.R);
			const float Ox = Max(Lx, 0.f), Oy = Max(Ly, 0.f);
			return std::sqrt(Ox * Ox + Oy * Oy) + Min(Max(Lx, Ly), 0.f) - Q.R;
		}
		case KCap:
		{
			const float Ex = Q.B.x - Q.A.x, Ey = Q.B.y - Q.A.y, Wx = X - Q.A.x, Wy = Y - Q.A.y;
			const float T = Clamp01((Wx * Ex + Wy * Ey) / Max(Ex * Ex + Ey * Ey, 1e-6f));
			const float Bx = Wx - Ex * T, By = Wy - Ey * T;
			return std::sqrt(Bx * Bx + By * By) - Q.R;
		}
		case KCirc: return std::sqrt((X - Q.C.x) * (X - Q.C.x) + (Y - Q.C.y) * (Y - Q.C.y)) - Q.R;
		case KRing: return std::fabs(std::sqrt((X - Q.C.x) * (X - Q.C.x) + (Y - Q.C.y) * (Y - Q.C.y)) - Q.R) - Q.H.x;
		default:
		{
			float D = 1e9f, S = 1.f;
			for (int i = 0, j = Q.N - 1; i < Q.N; j = i, ++i)
			{
				const float Ex = Q.P[j].x - Q.P[i].x, Ey = Q.P[j].y - Q.P[i].y, Wx = X - Q.P[i].x, Wy = Y - Q.P[i].y;
				const float T = Clamp01((Wx * Ex + Wy * Ey) / Max(Ex * Ex + Ey * Ey, 1e-6f));
				const float Bx = Wx - Ex * T, By = Wy - Ey * T;
				D = Min(D, Bx * Bx + By * By);
				const bool C1 = Y >= Q.P[i].y, C2 = Y < Q.P[j].y, C3 = Ex * Wy > Ey * Wx;
				if ((C1 && C2 && C3) || (!C1 && !C2 && !C3)) S = -S;
			}
			return S * std::sqrt(D) - Q.R;
		}
		}
	}

	/** The shape list of one icon, with the parts every gun family shares. */
	struct FB
	{
		std::vector<FPrim> P;
		FPrim& Add(EKind K, EMat M) { P.emplace_back(); P.back().K = K; P.back().M = M; return P.back(); }
		FPrim& Bx(EMat M, float X, float Y, float W, float H, float R = 1.f, float RotDeg = 0.f)
		{
			FPrim& Q = Add(KBox, M);
			Q.C = { X + W * 0.5f, Y + H * 0.5f }; Q.H = { W * 0.5f, H * 0.5f }; Q.R = Min(R, Min(W, H) * 0.5f); Q.Rot = RotDeg * Deg;
			return Q;
		}
		FPrim& Cp(EMat M, float X0, float Y0, float X1, float Y1, float Rad) { FPrim& Q = Add(KCap, M); Q.A = { X0, Y0 }; Q.B = { X1, Y1 }; Q.R = Rad; return Q; }
		FPrim& Ci(EMat M, float Cx, float Cy, float Rad) { FPrim& Q = Add(KCirc, M); Q.C = { Cx, Cy }; Q.R = Rad; return Q; }
		FPrim& Rg(EMat M, float Cx, float Cy, float Rad, float HalfW) { FPrim& Q = Add(KRing, M); Q.C = { Cx, Cy }; Q.R = Rad; Q.H = { HalfW, 0 }; return Q; }
		FPrim& Po(EMat M, std::initializer_list<V2> Pts, float Round = 0.f)
		{
			FPrim& Q = Add(KPoly, M);
			for (const V2& V : Pts) if (Q.N < 12) Q.P[Q.N++] = V;
			Q.R = Round;
			return Q;
		}
		/** A polygon given in its own frame: unit points scaled by S, turned by AngDeg (clockwise on screen), moved to Cx, Cy. */
		FPrim& PoAt(EMat M, float Cx, float Cy, float S, float AngDeg, std::initializer_list<V2> Pts, float Round = 0.f)
		{
			FPrim& Q = Add(KPoly, M);
			const float Cs = std::cos(AngDeg * Deg), Sn = std::sin(AngDeg * Deg);
			for (const V2& V : Pts) if (Q.N < 12) Q.P[Q.N++] = { Cx + (V.x * Cs - V.y * Sn) * S, Cy + (V.x * Sn + V.y * Cs) * S };
			Q.R = Round;
			return Q;
		}

		// ---- shared parts
		void Recv(float X, float Y, float W, float H) { Bx(Steel, X, Y, W, H, 1.6f); Bx(Dark, X + 1.5f, Y + H - 3.6f, W - 3.f, 2.f, 0.6f); }
		void Grip(float X, float Y) { Po(Dark, { { X, Y }, { X + 6.f, Y }, { X + 4.f, Y + 10.f }, { X - 2.5f, Y + 10.f } }, 0.8f); }
		void Barrel(float X, float Y, float Len, float Th, EMat M = Dark) { Bx(M, X, Y - Th * 0.5f, Len, Th, Min(1.f, Th / 3.f)); }
		void Brake(float X, float Y, float W, float H)
		{
			Bx(Steel, X, Y - H * 0.5f, W, H, 1.2f);
			Bx(Hole, X + W * 0.22f, Y - H * 0.5f + 1.6f, W * 0.2f, H - 3.2f, 0.4f);
			Bx(Hole, X + W * 0.6f, Y - H * 0.5f + 1.6f, W * 0.2f, H - 3.2f, 0.4f);
		}
		void Drum(float Cx, float Cy, float Rad) { Ci(Steel, Cx, Cy, Rad); Ci(Dark, Cx, Cy, Rad * 0.45f); Ci(Light, Cx, Cy, Rad * 0.16f); }
		/** Tip up at 0 degrees, tip to the right at 90. */
		void Flame(float Cx, float Cy, float S, float AngDeg = 0.f)
		{
			PoAt(Accent, Cx, Cy, S, AngDeg, { { 0.05f, -1.2f }, { 0.5f, -0.4f }, { 0.72f, -0.62f }, { 0.8f, 0.3f }, { 0.4f, 0.9f }, { -0.4f, 0.9f }, { -0.8f, 0.3f }, { -0.62f, -0.35f }, { -0.3f, -0.05f }, { -0.25f, -0.6f } }, S * 0.1f).G(1.f);
			PoAt(Hot, Cx, Cy, S, AngDeg, { { 0.05f, -0.3f }, { 0.4f, 0.3f }, { 0.22f, 0.72f }, { -0.25f, 0.72f }, { -0.42f, 0.3f }, { -0.15f, 0.05f } }, S * 0.06f);
		}
		void Bolt(float X0, float Y0, float X1, float Y1)
		{
			const float Dx = X1 - X0, Dy = Y1 - Y0, Len = std::sqrt(Dx * Dx + Dy * Dy), Ang = std::atan2(Dy, Dx) / Deg;
			PoAt(Accent, X0, Y0, Len, Ang, { { 0.f, -0.16f }, { 0.58f, -0.16f }, { 0.44f, 0.f }, { 1.f, 0.06f }, { 0.4f, 0.24f }, { 0.52f, 0.08f }, { 0.f, 0.14f } }, 0.2f).G(1.f);
		}
		void Star(float Cx, float Cy, float Rad)
		{
			PoAt(Accent, Cx, Cy, Rad, 0.f, { { 0, -1 }, { 0.22f, -0.22f }, { 1, 0 }, { 0.22f, 0.22f }, { 0, 1 }, { -0.22f, 0.22f }, { -1, 0 }, { -0.22f, -0.22f } }, 0.2f).G(1.2f);
			Ci(Hot, Cx, Cy, Rad * 0.3f);
		}
		void Lens(float Cx, float Cy, float Rad) { Ci(Accent, Cx, Cy, Rad).G(1.f); Ci(Hot, Cx - Rad * 0.25f, Cy - Rad * 0.25f, Rad * 0.38f); }
		/** A rocket flying along AngDeg (0 = to the right). */
		void Rocket(float Cx, float Cy, float Len, float Th, float AngDeg = 0.f, bool bSeeker = false)
		{
			const float S = 1.f, Hl = Len * 0.5f, Ht = Th * 0.5f;
			PoAt(Dark, Cx, Cy, S, AngDeg, { { -Hl + Th * 0.9f, -Ht }, { -Hl, -Ht }, { -Hl - Th * 0.35f, -Th * 1.15f } }, 0.3f);
			PoAt(Dark, Cx, Cy, S, AngDeg, { { -Hl + Th * 0.9f, Ht }, { -Hl, Ht }, { -Hl - Th * 0.35f, Th * 1.15f } }, 0.3f);
			Bx(Light, Cx - Hl, Cy - Ht, Len - Th * 0.5f, Th, Ht * 0.5f, AngDeg);
			P.back().C = { Cx - Th * 0.25f * std::cos(AngDeg * Deg), Cy - Th * 0.25f * std::sin(AngDeg * Deg) };
			PoAt(Accent, Cx, Cy, S, AngDeg, { { Hl - Th * 0.75f, -Ht }, { Hl + Th * 0.45f, 0.f }, { Hl - Th * 0.75f, Ht } }, 0.35f).G(bSeeker ? 0.9f : 0.f);
			PoAt(Dark, Cx, Cy, S, AngDeg, { { -Hl * 0.25f, -Ht }, { -Hl * 0.25f + 1.4f, -Ht }, { -Hl * 0.25f + 1.4f, Ht }, { -Hl * 0.25f, Ht } });
		}
		void PodFront(float X, float Y, float W, float H, int Cols, int Rows, bool bAllLoaded)
		{
			Bx(Steel, X, Y, W, H, 3.f);
			Bx(Dark, X + 2.f, Y + 2.f, W - 4.f, H - 4.f, 2.f);
			const float Cw = (W - 6.f) / Cols, Ch = (H - 6.f) / Rows, Rad = Min(Cw, Ch) * 0.36f;
			for (int r = 0; r < Rows; ++r)
				for (int c = 0; c < Cols; ++c)
				{
					const float Cx = X + 3.f + (c + 0.5f) * Cw, Cy = Y + 3.f + (r + 0.5f) * Ch;
					Ci(Hole, Cx, Cy, Rad);
					if (bAllLoaded || ((r + c) & 1) == 0) Ci(Accent, Cx, Cy, Rad * 0.55f);
				}
		}
	};

	// ------------------------------------------------------------------ gun families (V picks the variant)

	void MgFam(FB& b, int V)
	{
		if (V == 1) // salvage MG: wire stock, a riveted patch, no flash hider
		{
			b.Cp(Dark, 2.5f, 24.5f, 8, 25, 1.f); b.Cp(Dark, 2.5f, 24.5f, 2.5f, 35, 1.f); b.Cp(Dark, 2.5f, 35, 8, 32.5f, 1.f);
			b.Recv(7, 24, 18, 11); b.Grip(11, 35);
			b.Bx(Brass, 10, 25.5f, 7, 5, 0.6f); b.Ci(Hole, 11.5f, 27, 0.7f); b.Ci(Hole, 15.5f, 29, 0.7f);
			b.Bx(Dark, 17.5f, 34, 6, 11, 1.f, -7.f);
			b.Barrel(25, 29.5f, 22, 3.2f); b.Bx(Dark, 43, 25, 2.2f, 3.4f, 0.5f);
			return;
		}
		b.Bx(Dark, 2.5f, 25.5f, 5.5f, 7.5f, 1.6f);
		b.Recv(7, 24, 20, 11); b.Grip(11, 35);
		b.Bx(Dark, 21, 21.3f, 4.5f, 2.7f, 0.5f);
		if (V == 3) // storm MG: twin barrels, a drum, tracers
		{
			b.Drum(21.5f, 41.5f, 7.f);
			b.Barrel(27, 27, 24, 2.8f); b.Barrel(27, 32.5f, 24, 2.8f);
			b.Bx(Steel, 49, 25, 4.5f, 9.5f, 1.2f);
			b.Cp(Accent, 55.5f, 24.5f, 61, 23.6f, 0.9f).L(); b.Cp(Accent, 56, 29.8f, 62, 29.8f, 0.9f).L(); b.Cp(Accent, 55.5f, 35, 61, 36, 0.9f).L();
			return;
		}
		b.Bx(Dark, 19, 34, 6, 12, 1.f, 8.f);
		b.Barrel(27, 29.5f, 24, 3.2f); b.Bx(Steel, 50, 27, 6.5f, 5, 1.2f);
		if (V == 2) // incendiary MG: fuel bottle on the receiver, a flame at the muzzle
		{
			b.Bx(Tank, 9, 16.5f, 13, 6.5f, 3.2f); b.Cp(Dark, 22, 20, 30, 27.5f, 0.9f);
			b.Flame(56, 19, 7.f);
		}
	}

	void HmgFam(FB& b, int V)
	{
		auto Line = [&](float Y, bool bJacket)
		{
			if (bJacket)
			{
				b.Bx(Steel, 30, Y - 3.6f, 17, 7.2f, 1.6f);
				for (int i = 0; i < 3; ++i) b.Bx(Hole, 33.f + i * 4.6f, Y - 1.5f, 2.6f, 3.f, 0.6f);
				b.Barrel(46.5f, Y, 11, 3.4f); b.Bx(Steel, 56, Y - 2.7f, 4.5f, 5.4f, 1.f);
			}
		};
		b.Bx(Steel, 4.5f, 22, 3, 14, 1.f); b.Bx(Dark, 2, 23, 3.5f, 4, 1.f); b.Bx(Dark, 2, 31, 3.5f, 4, 1.f);
		if (V == 2) // twin HMG
		{
			b.Recv(8, 18, 22, 23);
			Line(24, true); Line(35.5f, true);
			b.Bx(Dark, 10, 42, 12, 8, 1.2f); b.Ci(Brass, 13, 41.5f, 1.2f); b.Ci(Brass, 16, 41.5f, 1.2f); b.Ci(Brass, 19, 41.5f, 1.2f);
			return;
		}
		b.Recv(8, 21, 22, 15);
		b.Bx(Dark, 9, 38.5f, 13, 10, 1.2f); b.Ci(Brass, 23.5f, 41, 1.3f); b.Ci(Brass, 25.5f, 38.5f, 1.3f); b.Ci(Brass, 12.5f, 38.2f, 1.2f); b.Ci(Brass, 15.5f, 38.2f, 1.2f); b.Ci(Brass, 18.5f, 38.2f, 1.2f);
		if (V == 3) // typhoon: long finned barrel, slotted brake, a scope
		{
			b.Barrel(30, 28.5f, 24, 4.f);
			for (int i = 0; i < 4; ++i) b.Bx(Light, 33.f + i * 4.2f, 24.5f, 1.7f, 8.f, 0.5f);
			b.Brake(52.5f, 28.5f, 8.5f, 9.5f);
			b.Bx(Dark, 13, 17.5f, 2, 4, 0.4f); b.Bx(Dark, 23, 17.5f, 2, 4, 0.4f);
			b.Bx(Steel, 9, 12, 20, 6.5f, 3.2f); b.Lens(28.5f, 15.2f, 2.7f);
			return;
		}
		Line(28.5f, true);
		if (V == 1) { b.Bx(Tank, 30, 34.5f, 15, 6.5f, 3.2f); b.Flame(56, 17.5f, 8.f); }
	}

	void CannonFam(FB& b, int V)
	{
		switch (V)
		{
		case 1: // battle cannon: armoured mantlet, heavy double brake
			b.Recv(4, 22, 18, 16); b.Bx(Dark, 8, 14, 12, 9, 1.5f); b.Bx(Brass, 10, 16.5f, 8, 2, 0.5f);
			b.Barrel(26, 30, 24, 7.5f);
			b.Po(Steel, { { 21, 17 }, { 30, 22 }, { 30, 38 }, { 21, 43 } }, 1.f);
			b.Brake(47, 30, 6.5f, 14); b.Bx(Steel, 55, 24, 5, 12, 1.2f); b.Bx(Hole, 56.6f, 26, 1.8f, 8, 0.4f);
			break;
		case 2: // twin-feed autocannon
			b.Recv(4, 18, 18, 24);
			b.Barrel(22, 24, 27, 5.f); b.Barrel(22, 36, 27, 5.f);
			b.Brake(48, 24, 8.5f, 9.5f); b.Brake(48, 36, 8.5f, 9.5f);
			b.Bx(Dark, 22, 28.2f, 14, 3.6f, 1.f); b.Bx(Accent, 24, 29.2f, 10, 1.6f, 0.8f).G(0.8f);
			break;
		case 3: // siege cannon: recoil cylinders, an HE shell
			b.Recv(4, 22, 17, 16);
			b.Cp(Light, 23, 23.3f, 37, 23.3f, 1.8f); b.Cp(Light, 23, 37.7f, 37, 37.7f, 1.8f);
			b.Barrel(21, 30.5f, 28, 8.f);
			b.Brake(46.5f, 30.5f, 11, 15.5f);
			b.Bx(Brass, 6, 44, 13, 6.5f, 1.2f); b.Po(Accent, { { 19, 44 }, { 25.5f, 47.2f }, { 19, 50.5f } }, 0.5f).G(0.7f);
			break;
		case 4: // warhammer: a huge bore, bore evacuator, hammer-head brake
			b.Recv(3, 22, 15, 17);
			b.Cp(Light, 18, 21.6f, 29, 21.6f, 1.7f);
			b.Barrel(17, 30.5f, 31, 10.f);
			b.Bx(Steel, 29, 23, 9.5f, 15, 3.5f);
			b.Bx(Accent, 43.6f, 24.5f, 1.8f, 12, 0.9f).G(0.9f);
			b.Bx(Steel, 46.5f, 18.5f, 14, 24, 2.2f); b.Bx(Hole, 49.6f, 22, 2.6f, 17, 0.6f); b.Bx(Hole, 54.8f, 22, 2.6f, 17, 0.6f);
			break;
		default: // autocannon
			b.Recv(5, 22, 18, 16); b.Bx(Dark, 9, 14, 12, 9, 1.5f); b.Bx(Brass, 11, 16.5f, 8, 2, 0.5f);
			b.Barrel(23, 29.5f, 28, 6.f);
			b.Brake(50, 29.5f, 9.5f, 12.5f);
			break;
		}
	}

	void ScatterFam(FB& b, int V)
	{
		b.Bx(Dark, 2, 26.5f, 6, 8, 2.f);
		b.Recv(7, 24, 16, 12); b.Grip(10, 36);
		switch (V)
		{
		case 1: // dragon's breath: three tongues of flame
			b.Barrel(23, 30, 16, 8.f); b.Po(Steel, { { 38, 25 }, { 45, 22 }, { 45, 38 }, { 38, 35 } }, 0.8f); b.Bx(Dark, 25, 35, 10, 4, 1.5f);
			b.Flame(52, 20, 5.5f, 55.f); b.Flame(55.5f, 30, 6.5f, 90.f); b.Flame(52, 40, 5.5f, 125.f);
			break;
		case 2: // breacher: drum, heavy muzzle, a ram spike, slugs
			b.Drum(19.5f, 42, 7.f);
			b.Barrel(23, 29.5f, 18, 10.f);
			b.Bx(Steel, 39, 22.5f, 7.5f, 14, 1.6f);
			b.Po(Light, { { 44, 36.5f }, { 58, 40 }, { 44, 43 } }, 0.3f);
			b.Ci(Accent, 52.5f, 25, 2.7f).G(0.8f); b.Ci(Accent, 59, 29.5f, 2.2f).G(0.8f);
			break;
		case 3: // dragon's maw: a toothed bell muzzle full of fire
			b.Barrel(23, 30, 14, 9.f); b.Bx(Dark, 25, 35.5f, 9, 4, 1.5f);
			b.Po(Steel, { { 35, 24 }, { 46, 16.5f }, { 46, 43.5f }, { 35, 36 } }, 0.9f);
			b.Flame(55, 30, 8.5f, 90.f);
			b.Po(Light, { { 45.5f, 16.5f }, { 52, 19 }, { 46.5f, 23.5f } }, 0.3f); b.Po(Light, { { 50, 18.3f }, { 56.5f, 21.3f }, { 51, 24.5f } }, 0.3f);
			b.Po(Light, { { 45.5f, 43.5f }, { 52, 41 }, { 46.5f, 36.5f } }, 0.3f); b.Po(Light, { { 50, 41.7f }, { 56.5f, 38.7f }, { 51, 35.5f } }, 0.3f);
			break;
		default: // scatter cannon: flared muzzle, pump, a fan of pellets
			b.Barrel(23, 30, 16, 8.f); b.Po(Steel, { { 38, 25 }, { 45, 22 }, { 45, 38 }, { 38, 35 } }, 0.8f); b.Bx(Dark, 25, 35, 10, 4, 1.5f);
			b.Ci(Brass, 50, 19.5f, 1.8f); b.Ci(Brass, 54.5f, 24.5f, 1.8f); b.Ci(Brass, 57.5f, 30, 1.8f); b.Ci(Brass, 54.5f, 35.5f, 1.8f); b.Ci(Brass, 50, 40.5f, 1.8f);
			break;
		}
	}

	void RotaryFam(FB& b, int V)
	{
		const int N = V == 0 ? 4 : V <= 2 ? 5 : 7;
		const float Sp = V == 0 ? 4.2f : V <= 2 ? 3.7f : 3.1f, Th = V == 0 ? 2.7f : V <= 2 ? 2.4f : 2.1f, Hh = (N - 1) * Sp * 0.5f + Th * 0.5f + 2.2f;
		if (V == 0) b.Po(Dark, { { 9, 37 }, { 18, 37 }, { 16, 48 }, { 6, 48 } }, 1.f);
		if (V == 1) b.Drum(15, 46, 7.5f);
		if (V == 2) { b.Bx(Tank, 6, 13.5f, 16, 6.5f, 3.2f); b.Cp(Dark, 21, 17, 27, 22, 0.9f); }
		if (V == 3) { b.Bx(Brass, 22, 46, 4.5f, 2.2f, 0.6f, 28.f); b.Bx(Brass, 29, 50, 4.5f, 2.2f, 0.6f, -18.f); b.Bx(Brass, 36, 47, 4.5f, 2.2f, 0.6f, 52.f); }
		if (V == 4) { b.Bx(Steel, 5, 11.5f, 17, 8, 3.f); b.Bx(Steel, 5, 40.5f, 17, 8, 3.f); }
		for (int i = 0; i < N; ++i) b.Bx(Dark, 22, 30.f + (i - (N - 1) * 0.5f) * Sp - Th * 0.5f, 34, Th, 0.8f);
		b.Bx(Steel, 29, 30.f - Hh, 3.2f, Hh * 2.f, 1.2f); b.Bx(Steel, 48, 30.f - Hh, 3.2f, Hh * 2.f, 1.2f);
		b.Ci(Steel, 14, 30, 9.5f); b.Ci(Dark, 14, 30, 4.4f); b.Ci(Light, 14, 30, 1.6f);
		if (V == 1) b.Bx(Brass, 54.5f, 30.f - Hh + 1.f, 2.6f, Hh * 2.f - 2.f, 1.f);
		if (V == 2) { b.Bx(Accent, 53, 30.f - Hh + 1.f, 4.5f, Hh * 2.f - 2.f, 1.5f).G(1.f); b.Flame(55.5f, 11.5f, 6.5f); }
		if (V == 3) for (int i = 0; i < 4; ++i) b.Po(Light, { { 56, 19.5f + i * 5.6f }, { 61, 22.f + i * 5.6f }, { 56, 24.5f + i * 5.6f } }, 0.2f);
		if (V == 4)
		{
			b.Bx(Hot, 53, 30.f - Hh + 1.f, 4.5f, Hh * 2.f - 2.f, 1.5f).G(1.f);
			b.Po(Light, { { 25, 44.5f }, { 47, 43.5f }, { 61, 53 }, { 48, 48.6f }, { 27, 49 } }, 0.5f); // the scythe
		}
	}

	void FlameFam(FB& b, int V)
	{
		if (V == 0) { b.Bx(Tank, 5, 16.5f, 22, 9.5f, 4.7f); b.Bx(Light, 8, 18.5f, 7, 1.5f, 0.7f); }
		else
		{
			const EMat M = V == 3 ? Steel : Tank;
			const float Th = V == 1 ? 7.5f : 8.5f, Y0 = V == 1 ? 11.5f : 9.5f;
			b.Bx(M, 4, Y0, 23, Th, Th * 0.5f); b.Bx(M, 4, Y0 + Th + 0.8f, 23, Th, Th * 0.5f);
			if (V >= 2) { b.Bx(Dark, 10, Y0 - 0.5f, 2.2f, Th * 2.f + 1.8f, 0.6f); b.Bx(Dark, 19, Y0 - 0.5f, 2.2f, Th * 2.f + 1.8f, 0.6f); b.Cp(Dark, 27, Y0 + Th, 33, 27, 1.f); }
		}
		b.Bx(Steel, 8, 27, 16, 8.5f, 1.6f); b.Grip(11, 35.5f);
		switch (V)
		{
		case 1:
			b.Barrel(24, 31, 17, 3.6f); b.Bx(Steel, 39.5f, 28, 5, 6, 1.f);
			b.Flame(52.5f, 29, 10.5f, 90.f);
			b.Ci(Accent, 50, 43.5f, 1.9f).G(0.8f); b.Ci(Accent, 55, 48, 1.4f).G(0.8f);
			break;
		case 2:
			b.Barrel(24, 31, 15, 5.2f); b.Bx(Steel, 38, 27, 5.5f, 8, 1.f);
			b.Ci(Blue, 42, 37.5f, 1.7f).G(1.f);
			b.Flame(53, 28, 12.f, 90.f);
			break;
		case 3:
			b.Barrel(24, 31, 14, 5.2f);
			for (int i = 0; i < 3; ++i) b.Bx(Light, 27.f + i * 3.8f, 26, 1.7f, 10, 0.5f);
			b.Bx(Hot, 39.5f, 26.5f, 2.2f, 9, 1.f).G(1.f);
			b.Po(Accent, { { 44, 23 }, { 55, 8 }, { 52.5f, 16 }, { 61, 11.5f }, { 54, 23 } }, 0.6f).G(1.f);
			b.Po(Accent, { { 44, 37 }, { 55, 52 }, { 52.5f, 44 }, { 61, 48.5f }, { 54, 37 } }, 0.6f).G(1.f);
			b.Flame(52.5f, 30, 10.f, 90.f);
			break;
		default:
			b.Barrel(24, 31, 17, 3.4f); b.Bx(Steel, 40, 28.2f, 5, 5.6f, 1.f);
			b.Flame(52.5f, 30, 9.5f, 90.f);
			break;
		}
	}

	void RocketFam(FB& b, int V)
	{
		switch (V)
		{
		case 1: // rocket storm: nine tubes
			b.Bx(Dark, 20, 46, 12, 9, 1.2f);
			b.PodFront(5, 7, 40, 40, 3, 3, false);
			b.Rocket(54.5f, 15, 12, 4.4f, -22.f); b.Rocket(55.5f, 38, 12, 4.4f, 22.f);
			break;
		case 2: // hydra: a wide eight-tube pod, every tube loaded
			b.Bx(Dark, 22, 42, 14, 10, 1.2f);
			b.PodFront(4, 13, 50, 29, 4, 2, true);
			b.Bx(Accent, 6, 44.5f, 14, 1.8f, 0.9f).G(0.8f); b.Bx(Accent, 38, 44.5f, 14, 1.8f, 0.9f).G(0.8f);
			b.Rocket(55, 7, 10, 3.8f, -25.f);
			break;
		case 3: // doomsday battery: six tubes under one big missile
			b.Bx(Dark, 18, 50, 14, 8, 1.2f);
			b.PodFront(4, 24, 42, 28, 3, 2, true);
			b.Bx(Dark, 8, 19.5f, 36, 3.2f, 1.f);
			b.Ci(Accent, 6, 17, 3.f).G(1.2f);
			b.Rocket(33, 12, 44, 8.5f, -7.f, true);
			b.Bx(Brass, 49, 33, 9, 2.2f, 0.6f, -30.f); b.Bx(Brass, 49, 41, 9, 2.2f, 0.6f, -30.f);
			break;
		default: // rocket pod: four tubes
			b.Bx(Dark, 21, 44, 12, 9, 1.2f);
			b.PodFront(9, 9, 36, 36, 2, 2, false);
			b.Rocket(54.5f, 20, 13, 4.8f, -12.f);
			break;
		}
	}

	void MissileFam(FB& b, int V)
	{
		switch (V)
		{
		case 1: // swarm: three small homing rockets
			b.Bx(Steel, 3, 19, 19, 22, 2.f); b.Ci(Hole, 17.5f, 24.5f, 2.2f); b.Ci(Hole, 17.5f, 30, 2.2f); b.Ci(Hole, 17.5f, 35.5f, 2.2f);
			b.Lens(9, 30, 2.7f); b.Bx(Dark, 8, 41, 9, 8, 1.f);
			b.Rocket(41, 14.5f, 19, 4.6f, -22.f, true); b.Rocket(45, 30, 19, 4.6f, 0.f, true); b.Rocket(41, 45.5f, 19, 4.6f, 22.f, true);
			break;
		case 2: // tandem: two missiles on one rail
			b.Po(Dark, { { 22, 40 }, { 34, 40 }, { 32, 50 }, { 24, 50 } }, 0.6f);
			b.Bx(Dark, 7, 27, 46, 3.f, 1.f);
			b.Rocket(37, 20.5f, 40, 7.f, 0.f, true); b.Rocket(28, 36.5f, 40, 7.f, 0.f, true);
			break;
		case 3: // hunter-killer: a seeker missile and its lock
			b.Bx(Dark, 8, 41, 30, 3.4f, 1.f, -10.f); b.Po(Dark, { { 18, 43 }, { 28, 41.5f }, { 28, 52 }, { 20, 52 } }, 0.6f);
			b.Rocket(29, 31.5f, 44, 8.5f, -10.f, true);
			b.PoAt(Dark, 29, 31.5f, 1.f, -10.f, { { 4, -4.2f }, { 9, -4.2f }, { 5, -8.5f } }, 0.3f); b.PoAt(Dark, 29, 31.5f, 1.f, -10.f, { { 4, 4.2f }, { 9, 4.2f }, { 5, 8.5f } }, 0.3f);
			b.Rg(Accent, 51, 13, 6.5f, 0.9f).G(0.9f); b.Ci(Accent, 51, 13, 1.5f).G(0.9f);
			b.Cp(Accent, 51, 2.5f, 51, 6, 0.8f).L(); b.Cp(Accent, 51, 20, 51, 23.5f, 0.8f).L(); b.Cp(Accent, 40.5f, 13, 44, 13, 0.8f).L(); b.Cp(Accent, 58, 13, 61.5f, 13, 0.8f).L();
			break;
		default: // guided missile on its rail, with the sight that steers it
			b.Bx(Dark, 12, 32, 36, 3.6f, 1.f); b.Po(Dark, { { 24, 35 }, { 34, 35 }, { 32, 47 }, { 26, 47 } }, 0.6f);
			b.Bx(Steel, 4, 37, 11, 9, 1.6f); b.Lens(9.5f, 41.5f, 2.5f);
			b.Rocket(32, 24.5f, 42, 8.f, 0.f, true);
			break;
		}
	}

	void RailFam(FB& b, int V)
	{
		auto Coil = [&](float X, float Y, float W, float H) { b.Bx(Accent, X, Y - H * 0.5f, W, H, W * 0.5f).G(1.f); b.Bx(Hot, X + W * 0.3f, Y - H * 0.5f + 2.f, W * 0.3f, H - 4.f, W * 0.15f); };
		switch (V)
		{
		case 1: // gauss cannon: three coil rings
			b.Recv(4, 22, 17, 16); b.Bx(Dark, 6, 38.5f, 13, 8, 1.2f); b.Bx(Accent, 8, 41.5f, 9, 1.8f, 0.9f).G(0.8f);
			b.Bx(Dark, 21, 24, 37, 3.2f, 0.8f); b.Bx(Dark, 21, 33.8f, 37, 3.2f, 0.8f);
			for (int i = 0; i < 3; ++i) Coil(28.f + i * 10.f, 30.5f, 4.4f, 21.f);
			break;
		case 2: // mass driver: capacitor banks above and below
			b.Recv(4, 23, 17, 15);
			b.Bx(Steel, 6, 12, 24, 8.5f, 1.6f); b.Bx(Accent, 8.5f, 15.3f, 19, 1.8f, 0.9f).G(0.9f);
			b.Bx(Steel, 6, 40.5f, 24, 8.5f, 1.6f); b.Bx(Accent, 8.5f, 43.8f, 19, 1.8f, 0.9f).G(0.9f);
			b.Bx(Dark, 21, 24.5f, 39, 3.4f, 0.8f); b.Bx(Dark, 21, 33.2f, 39, 3.4f, 0.8f);
			for (int i = 0; i < 4; ++i) Coil(32.f + i * 7.2f, 30.5f, 3.6f, 18.f);
			break;
		case 3: // starfall: four rails, five rings, a star at the muzzle
			b.Recv(3, 21, 15, 19);
			for (float Y : { 20.5f, 26.3f, 32.1f, 37.9f }) b.Bx(Dark, 18, Y, 33, 2.6f, 0.8f);
			for (int i = 0; i < 5; ++i) Coil(21.5f + i * 6.2f, 30.5f, 3.2f, 25.f);
			b.Star(56, 30.5f, 7.5f);
			break;
		case 4: // coilgun: one slim barrel wound with coils
			b.Bx(Dark, 2, 26, 5, 7, 1.6f); b.Recv(6, 25, 18, 10.5f); b.Grip(10, 35.5f); b.Bx(Dark, 18, 35, 5.5f, 10, 1.f, 6.f);
			b.Barrel(24, 30, 33, 3.f);
			for (int i = 0; i < 4; ++i) Coil(28.f + i * 7.f, 30.f, 3.2f, 8.f);
			b.Bx(Steel, 56, 27.6f, 4, 4.8f, 1.f);
			break;
		case 5: // rail carbine: short rails, a stock and a foregrip
			b.Po(Dark, { { 2, 24 }, { 8, 25 }, { 8, 35 }, { 2, 38.5f } }, 1.f);
			b.Recv(8, 24, 16, 12.5f); b.Grip(12, 36.5f); b.Bx(Dark, 32, 36.5f, 4.5f, 9, 1.2f);
			b.Bx(Dark, 24, 25, 27, 2.8f, 0.8f); b.Bx(Dark, 24, 33, 27, 2.8f, 0.8f);
			for (int i = 0; i < 3; ++i) Coil(29.f + i * 7.f, 30.4f, 3.4f, 15.f);
			b.Cp(Accent, 54.5f, 30.4f, 60, 30.4f, 1.3f).L();
			break;
		default: // railgun: two rails with a slug between them
			b.Recv(5, 23, 16, 15); b.Bx(Dark, 7, 38.5f, 12, 7.5f, 1.2f); b.Bx(Accent, 9, 41.2f, 8, 1.8f, 0.9f).G(0.8f);
			b.Bx(Dark, 21, 23.6f, 37, 3.2f, 0.8f); b.Bx(Dark, 21, 34.2f, 37, 3.2f, 0.8f);
			for (float X : { 27.f, 40.f, 53.f }) b.Bx(Steel, X, 22.2f, 3.2f, 16.6f, 1.f);
			b.Cp(Accent, 32.5f, 30.5f, 37, 30.5f, 1.6f).L();
			break;
		}
	}

	void BeamFam(FB& b, int V)
	{
		switch (V)
		{
		case 1: // cutting laser: a continuous beam held on one hot spot
			b.Bx(Dark, 8, 16.5f, 14, 7, 1.2f); for (int i = 0; i < 3; ++i) b.Bx(Light, 10.5f + i * 3.6f, 18, 1.5f, 4, 0.4f);
			b.Bx(Steel, 5, 23, 20, 14, 2.f); b.Bx(Dark, 7, 33, 16, 2.4f, 0.6f); b.Grip(9, 37);
			b.Bx(Dark, 25, 27, 12, 6.5f, 1.2f); b.Lens(40, 30.2f, 3.f);
			b.Cp(Accent, 44, 30.2f, 56, 30.2f, 1.4f).L(); b.Star(57, 30.2f, 5.5f);
			break;
		case 2: // beam lance: a long tapering emitter
			b.Bx(Steel, 4, 24, 16, 12.5f, 2.f); b.Bx(Dark, 6, 33, 12, 2.2f, 0.6f); b.Grip(7, 36.5f);
			b.Po(Dark, { { 20, 25 }, { 48, 27.6f }, { 48, 32.6f }, { 20, 35.2f } }, 0.5f);
			b.Bx(Light, 27, 24.6f, 2.2f, 11, 0.7f); b.Bx(Light, 37, 25.6f, 2.2f, 9, 0.7f);
			b.Lens(50.5f, 30.1f, 2.8f); b.Cp(Accent, 54, 30.1f, 62, 30.1f, 1.f).L();
			break;
		case 3: // twin cutter: two beams meeting on one point
			b.Bx(Steel, 4, 18.5f, 19, 23, 2.2f); for (int i = 0; i < 3; ++i) b.Bx(Hole, 7.5f + i * 4.4f, 27, 2, 6, 0.5f);
			b.Bx(Dark, 23, 20, 12, 6, 1.2f); b.Bx(Dark, 23, 34, 12, 6, 1.2f);
			b.Cp(Accent, 40, 23, 56.5f, 30, 1.2f).L(); b.Cp(Accent, 40, 37, 56.5f, 30, 1.2f).L();
			b.Lens(37.5f, 23, 2.7f); b.Lens(37.5f, 37, 2.7f);
			b.Star(57, 30, 5.8f);
			break;
		case 4: // fusion lance: finned body, a fusion cell, a big lens housing
			for (int i = 0; i < 4; ++i) b.Bx(Light, 6.f + i * 3.9f, 16.5f, 1.7f, 6.5f, 0.5f);
			b.Bx(Steel, 4, 22, 18, 14, 2.f); b.Bx(Dark, 7, 36, 12, 3, 1.f); b.Lens(13, 42.5f, 4.6f);
			b.Po(Dark, { { 22, 24 }, { 42, 26 }, { 42, 34.5f }, { 22, 36.5f } }, 0.5f);
			b.Bx(Light, 28, 24, 2.2f, 12.5f, 0.7f);
			b.Ci(Steel, 46, 30.2f, 8.f); b.Ci(Accent, 46, 30.2f, 5.4f).G(1.1f); b.Ci(Hot, 46, 30.2f, 2.3f);
			b.Cp(Accent, 54.5f, 30.2f, 62, 30.2f, 1.9f).L();
			break;
		case 5: // sun lance: the lens is a small sun
			b.Bx(Steel, 3, 23, 16, 14, 2.f); b.Bx(Dark, 5, 33.5f, 12, 2.2f, 0.6f); b.Grip(6, 37);
			b.Po(Dark, { { 19, 25 }, { 34, 27 }, { 34, 34 }, { 19, 36 } }, 0.5f); b.Bx(Light, 24, 24.6f, 2.2f, 11.8f, 0.7f);
			for (int i = 0; i < 8; ++i)
			{
				const float A = (i * 45.f + 22.5f) * Deg;
				b.Cp(Accent, 42.f + std::cos(A) * 10.f, 30.5f + std::sin(A) * 10.f, 42.f + std::cos(A) * 14.f, 30.5f + std::sin(A) * 14.f, 1.1f).L();
			}
			b.Ci(Accent, 42, 30.5f, 7.2f).G(1.3f); b.Ci(Hot, 42, 30.5f, 4.f);
			b.Cp(Hot, 50.5f, 30.5f, 62, 30.5f, 2.1f).L();
			break;
		default: // pulse laser: finned body, short bolts of light
			b.Bx(Steel, 5, 22, 24, 16, 2.f); for (int i = 0; i < 3; ++i) b.Bx(Hole, 9.f + i * 5.f, 24.5f, 2.2f, 6.5f, 0.5f);
			b.Bx(Dark, 7, 33.5f, 20, 2.6f, 0.6f); b.Grip(10, 38);
			b.Bx(Dark, 29, 26, 13, 8.5f, 1.5f); b.Bx(Steel, 41.5f, 24.5f, 4, 11.5f, 1.f);
			b.Lens(48.5f, 30.2f, 3.3f);
			b.Cp(Accent, 54.5f, 30.2f, 57.5f, 30.2f, 1.3f).L(); b.Cp(Accent, 60.5f, 30.2f, 61.8f, 30.2f, 1.2f).L();
			break;
		}
	}

	void PlasmaFam(FB& b, int V)
	{
		auto Ring = [&](float X, float Y, float H) { b.Bx(Accent, X, Y - H * 0.5f, 3.2f, H, 1.6f).G(1.f); };
		switch (V)
		{
		case 1: // heavy plasma: a containment bottle, two rings, a big bolt
			b.Bx(Dark, 8, 21.5f, 15, 3.4f, 1.f); b.Ci(Accent, 15.5f, 16.5f, 6.4f).G(1.f); b.Ci(Hot, 13.8f, 14.8f, 2.2f);
			b.Bx(Steel, 4, 24, 22, 14.5f, 2.f); b.Bx(Dark, 6, 34.5f, 18, 2.4f, 0.6f); b.Grip(9, 38.5f);
			b.Barrel(26, 31, 17, 7.f); Ring(29.5f, 31, 13.f); Ring(36.5f, 31, 13.f);
			b.Bx(Steel, 42, 26.5f, 3.6f, 9, 1.f);
			b.Ci(Accent, 54, 31, 7.2f).G(1.2f); b.Ci(Hot, 52.2f, 29.2f, 2.8f);
			break;
		case 2: // plasma repeater: three rings, a string of bolts
			b.Bx(Steel, 4, 24, 18, 12.5f, 2.f); b.Bx(Dark, 6, 33, 14, 2.2f, 0.6f); b.Grip(8, 36.5f); b.Bx(Dark, 16, 36.5f, 5.5f, 9, 1.f);
			b.Barrel(22, 30, 19, 5.f); Ring(24.5f, 30, 11.f); Ring(30, 30, 11.f); Ring(35.5f, 30, 11.f);
			b.Ci(Accent, 45, 30, 2.3f).G(1.f); b.Ci(Accent, 50.5f, 30, 3.2f).G(1.f); b.Ci(Accent, 57.5f, 30, 4.3f).G(1.2f); b.Ci(Hot, 56.4f, 28.9f, 1.6f);
			break;
		default: // light plasma gun
			b.Bx(Steel, 5, 24, 18, 12.5f, 2.f); b.Bx(Dark, 7, 33, 14, 2.2f, 0.6f); b.Grip(9, 36.5f);
			b.Barrel(23, 30, 18, 5.f); Ring(31, 30, 12.f); b.Bx(Steel, 40, 26, 3.6f, 8, 1.f);
			b.Ci(Accent, 52, 30, 5.2f).G(1.1f); b.Ci(Hot, 50.7f, 28.7f, 2.f);
			break;
		}
	}

	void ArcFam(FB& b, int V)
	{
		if (V == 0) // arc projector: a spark gap
		{
			b.Bx(Steel, 5, 24, 16, 13, 2.f); b.Bx(Dark, 7, 37, 12, 6.5f, 1.2f);
			b.Po(Dark, { { 21, 24 }, { 38, 19 }, { 40, 21.5f }, { 21, 29 } }, 0.5f); b.Po(Dark, { { 21, 32 }, { 40, 39.5f }, { 38, 42 }, { 21, 37 } }, 0.5f);
			b.Ci(Light, 39.5f, 20.3f, 2.1f); b.Ci(Light, 39.5f, 40.7f, 2.1f);
			b.Bolt(36, 30.5f, 61, 30.5f);
			return;
		}
		// tesla stacks: a rod through discs that shrink toward a glowing terminal
		const int N = V == 1 ? 3 : V == 2 ? 4 : 6;
		const float X0 = V == 3 ? 17.5f : 20.5f, Sp = V == 1 ? 6.5f : V == 2 ? 5.4f : 4.5f, H0 = V == 1 ? 21.f : V == 2 ? 23.f : 27.f, Tx = V == 3 ? 48.f : 47.f, Tr = V == 1 ? 5.f : V == 2 ? 5.6f : 6.2f;
		b.Bx(Steel, 4, 23, 13, 14, 2.f); b.Bx(Dark, 6, 37, 9, 6, 1.2f);
		b.Barrel(16, 30, Tx - 16.f, 2.4f, Light);
		for (int i = 0; i < N; ++i) { const float H = H0 - i * (H0 - 9.f) / Max(1.f, N - 1.f); b.Bx(Steel, X0 + i * Sp, 30.f - H * 0.5f, 3.f, H, 1.5f); }
		if (V == 3) b.Rg(Accent, Tx, 30, 9.5f, 0.8f).G(0.9f);
		b.Ci(Accent, Tx, 30, Tr).G(1.2f); b.Ci(Hot, Tx - 1.3f, 28.7f, Tr * 0.36f);
		if (V == 1) b.Bolt(51, 27, 62, 17);
		if (V == 2) { b.Bolt(51.5f, 26.5f, 62, 15.5f); b.Bolt(51.5f, 33.5f, 62, 44.5f); }
		if (V == 3) { b.Bolt(53, 24, 62, 11); b.Bolt(55.5f, 30, 63.5f, 30); b.Bolt(53, 36, 62, 49); }
	}

	void NeedleFam(FB& b, int V)
	{
		b.Bx(Dark, 2, 26, 4.5f, 7, 1.6f); b.Recv(5, 25, 20, 10.5f); b.Grip(9, 35.5f);
		if (V == 0)
		{
			b.Bx(Dark, 18, 35, 5.5f, 10, 1.f, -9.f);
			for (float Y : { 26.6f, 30.2f, 33.8f }) { b.Bx(Light, 25, Y - 0.95f, 28, 1.9f, 0.6f); b.Po(Light, { { 52.5f, Y - 1.6f }, { 59.5f, Y }, { 52.5f, Y + 1.6f } }, 0.2f); }
			return;
		}
		b.Bx(Dark, 17, 35, 7, 10, 1.f, -9.f); b.Bx(Accent, 18.2f, 38, 4.5f, 1.6f, 0.7f, -9.f).G(0.6f);
		b.Bx(Steel, 24, 25.5f, 6, 9.5f, 1.2f);
		for (int i = 0; i < 5; ++i)
		{
			const float Y0 = 30.2f + (i - 2) * 1.7f, Y1 = 30.2f + (i - 2) * 5.6f;
			b.Cp(Light, 29, Y0, 55, Y1, 0.95f); b.Ci(Accent, 57, Y1 + (i - 2) * 0.4f, 1.5f).G(0.9f);
		}
	}

	void MortarFam(FB& b, int V)
	{
		const float Th = V == 0 ? 9.f : V == 1 ? 13.f : V == 2 ? 12.f : 15.f, Ang = -51.3f, Cs = std::cos(Ang * Deg), Sn = std::sin(Ang * Deg);
		const float Cx = 27, Cy = 32, Len = 38;
		auto At = [&](float T, float& X, float& Y) { X = Cx + Cs * Len * (T - 0.5f); Y = Cy + Sn * Len * (T - 0.5f); };
		auto Band = [&](float T, EMat M, float W) { float X, Y; At(T, X, Y); FPrim& Q = b.Bx(M, X - W * 0.5f, Y - Th * 0.5f - 1.2f, W, Th + 2.4f, 1.f, Ang); if (M == Accent) Q.G(0.9f); };
		auto Shell = [&](float X, float Y, float S)
		{
			b.PoAt(Dark, X, Y, S, Ang, { { -5.5f, -0.6f }, { -3, -0.6f }, { -6.5f, -3.4f } }, 0.3f); b.PoAt(Dark, X, Y, S, Ang, { { -5.5f, 0.6f }, { -3, 0.6f }, { -6.5f, 3.4f } }, 0.3f);
			b.Cp(Brass, X - Cs * 3.f * S, Y - Sn * 3.f * S, X + Cs * 1.5f * S, Y + Sn * 1.5f * S, 2.5f * S);
			b.Ci(Accent, X + Cs * 3.2f * S, Y + Sn * 3.2f * S, 1.9f * S).G(0.8f);
		};
		// bipod and base plate
		b.Cp(Dark, 33, 27, 46, 50.5f, 1.4f); b.Bx(Dark, 42, 50, 8, 2.8f, 1.2f);
		if (V == 3) { b.Po(Steel, { { 1, 47 }, { 31, 47 }, { 34, 53.5f }, { 28, 53.5f }, { 26, 57 }, { 22, 53.5f }, { 10, 53.5f }, { 8, 57 }, { 4, 53.5f }, { 1, 53.5f } }, 0.6f); }
		else b.Bx(Steel, V == 0 ? 5.f : 3.f, 47.5f, V == 0 ? 24.f : 29.f, V == 0 ? 5.f : 6.f, 1.5f);
		b.Bx(Dark, Cx - Len * 0.5f, Cy - Th * 0.5f, Len, Th, Th * 0.28f, Ang);
		float Mx, My; At(1.f, Mx, My);
		b.Bx(Steel, Mx - 2.f - Cs * 1.f, My - Th * 0.5f - 1.4f - Sn * 1.f, 4.f, Th + 2.8f, 1.2f, Ang);
		switch (V)
		{
		case 1: Band(0.3f, Steel, 3.f); Band(0.62f, Steel, 3.f); Shell(51, 12.5f, 1.25f); break;
		case 2: // thunder mortar: a shell that breaks into bomblets
			Band(0.3f, Steel, 3.f); Band(0.6f, Accent, 2.2f);
			Shell(48.5f, 15, 1.05f);
			b.Ci(Accent, 57.5f, 16.5f, 2.f).G(1.f); b.Ci(Accent, 55.5f, 7.5f, 2.f).G(1.f); b.Ci(Accent, 48.5f, 5, 1.8f).G(1.f);
			break;
		case 3: // earthshaker: the ground cracks under it
			Band(0.25f, Steel, 3.2f); Band(0.5f, Steel, 3.2f); Band(0.73f, Accent, 2.4f);
			Shell(53.5f, 12.5f, 1.45f);
			b.Bolt(36, 58.5f, 61, 55.5f); b.Bolt(52, 50.5f, 62, 46);
			break;
		default: Band(0.55f, Steel, 2.8f); Shell(49, 10.5f, 1.f); break;
		}
	}

	void GrenadeFam(FB& b, int V)
	{
		b.Po(Dark, { { 2, 26 }, { 7, 25 }, { 7, 35 }, { 2, 38 } }, 1.f);
		b.Recv(7, 24, 12, 12); b.Grip(9, 36);
		b.Bx(Dark, 33, 25.5f, 14, 10.5f, 2.f); b.Bx(Steel, 45.5f, 24.3f, 3.2f, 13, 1.f);
		const float Rad = V == 3 ? 10.5f : 9.f;
		b.Ci(Steel, 26, 31, Rad); b.Ci(Hole, 26, 31.f - Rad * 0.55f, 2.3f); b.Ci(Hole, 26.f - Rad * 0.48f, 31.f + Rad * 0.3f, 2.3f); b.Ci(Hole, 26.f + Rad * 0.48f, 31.f + Rad * 0.3f, 2.3f); b.Ci(Dark, 26, 31, 1.5f);
		switch (V)
		{
		case 1: // cluster launcher: the grenade breaks into bomblets
			b.Cp(Brass, 51.5f, 22.5f, 54.5f, 21, 2.7f);
			b.Ci(Accent, 57, 12.5f, 2.f).G(0.9f); b.Ci(Accent, 61, 19.5f, 1.8f).G(0.9f); b.Ci(Accent, 60.5f, 27.5f, 1.9f).G(0.9f); b.Ci(Accent, 51.5f, 11.5f, 1.6f).G(0.9f);
			break;
		case 2: // firebomb launcher
			b.Cp(Tank, 53, 25, 57, 23, 3.3f); b.Ci(Dark, 59.3f, 21.8f, 1.2f);
			b.Flame(56, 12.5f, 7.f);
			break;
		case 3: // carpet launcher: a row of burning bomblets
			b.Ci(Accent, 51.5f, 19, 2.1f).G(0.9f); b.Ci(Accent, 55, 26.5f, 2.1f).G(0.9f); b.Ci(Accent, 58, 34, 2.1f).G(0.9f); b.Ci(Accent, 60.5f, 41.5f, 2.1f).G(0.9f);
			b.Flame(49, 47.5f, 4.2f); b.Flame(56, 49, 4.6f);
			break;
		default: // grenade launcher
			b.Cp(Brass, 54, 21, 58, 19, 3.1f); b.Bx(Dark, 55.2f, 16, 1.6f, 8, 0.4f, 64.f);
			b.Ci(Light, 50.5f, 24.5f, 0.9f);
			break;
		}
	}

	struct FEntry { const char* Id; unsigned Col; void (*Fn)(FB&, int); int V; };
	// Accent colours of the fused guns are their "col" in RobotDuelData.json; shop guns use the colour of their kind.
	const FEntry Table[] = {
		{ "mg", 0xffd27a, &MgFam, 0 }, { "autocannon", 0xffb35a, &CannonFam, 0 }, { "scatter", 0xffcf7a, &ScatterFam, 0 }, { "rockets", 0xff8a5a, &RocketFam, 0 },
		{ "railgun", 0x6fd0ff, &RailFam, 0 }, { "laser", 0xff5a5a, &BeamFam, 0 }, { "cwLaser", 0xff7a3c, &BeamFam, 1 }, { "minigun", 0xffd060, &RotaryFam, 0 },
		{ "flamer", 0xff7a2a, &FlameFam, 0 }, { "mortar", 0xffb35a, &MortarFam, 0 }, { "arc", 0xb9a0ff, &ArcFam, 0 }, { "needler", 0xbfe6ff, &NeedleFam, 0 },
		{ "grenade", 0xffd27a, &GrenadeFam, 0 }, { "hmg", 0xffd27a, &HmgFam, 0 }, { "atgm", 0xff8a70, &MissileFam, 0 }, { "basicMg", 0xd8b070, &MgFam, 1 },
		{ "incMg", 0xff8a3a, &MgFam, 2 }, { "incHmg", 0xff7a2a, &HmgFam, 1 }, { "dragon", 0xff6a1a, &ScatterFam, 1 }, { "napalm", 0xff4a1a, &FlameFam, 1 },
		{ "plasmaL", 0x7fe8ff, &PlasmaFam, 0 }, { "plasmaH", 0xc49bff, &PlasmaFam, 1 }, { "lance", 0xff3a9a, &BeamFam, 2 }, { "tesla", 0xd0b8ff, &ArcFam, 1 },
		{ "coil", 0x6fd0ff, &RailFam, 4 }, { "flechette", 0xbfe6ff, &NeedleFam, 1 }, { "vulcan", 0xffd060, &RotaryFam, 1 }, { "stormMg", 0xffe08a, &MgFam, 3 },
		{ "battle", 0xffb35a, &CannonFam, 1 }, { "twinCannon", 0xffc870, &CannonFam, 2 }, { "heavyMortar", 0xffb35a, &MortarFam, 1 }, { "cluster", 0xffe08a, &GrenadeFam, 1 },
		{ "firebomb", 0xff6a1a, &GrenadeFam, 2 }, { "rocketStorm", 0xffb35a, &RocketFam, 1 }, { "swarm", 0x9fe3ff, &MissileFam, 1 }, { "gauss", 0x8fd8ff, &RailFam, 1 },
		{ "breacher", 0xffcf7a, &ScatterFam, 2 }, { "twinHmg", 0xe0c070, &HmgFam, 2 }, { "tandem", 0xffb0b0, &MissileFam, 2 }, { "twinCutter", 0xff7ad0, &BeamFam, 3 },
		{ "hellfire", 0xff7a2a, &RotaryFam, 2 }, { "dragonMaw", 0xff5a1a, &ScatterFam, 3 }, { "inferno", 0xff3a0a, &FlameFam, 2 }, { "typhoon", 0xffd27a, &HmgFam, 3 },
		{ "shredder", 0xffe060, &RotaryFam, 3 }, { "siege", 0xffb060, &CannonFam, 3 }, { "railCarbine", 0x9ae0ff, &RailFam, 5 }, { "massDriver", 0xb0e8ff, &RailFam, 2 },
		{ "plasmaRep", 0x7ff0ff, &PlasmaFam, 2 }, { "fusionLance", 0xff2a8a, &BeamFam, 4 }, { "stormCoil", 0xc0a8ff, &ArcFam, 2 }, { "hydra", 0xffa070, &RocketFam, 2 },
		{ "hunter", 0xff9090, &MissileFam, 3 }, { "thunder", 0xffd070, &MortarFam, 2 }, { "carpet", 0xffb040, &GrenadeFam, 3 }, { "phoenix", 0xffcf3a, &FlameFam, 3 },
		{ "reaper", 0xfff080, &RotaryFam, 4 }, { "warhammer", 0xff9040, &CannonFam, 4 }, { "starfall", 0xe0f6ff, &RailFam, 3 }, { "sunLance", 0xffd0f0, &BeamFam, 5 },
		{ "tempest", 0xe8d8ff, &ArcFam, 3 }, { "doomsday", 0xff6a6a, &RocketFam, 3 }, { "earthshaker", 0xffe090, &MortarFam, 3 }
	};
	const int TableCount = int(sizeof(Table) / sizeof(Table[0]));

	void Bounds(FPrim& Q)
	{
		switch (Q.K)
		{
		case KBox: { Q.Cs = std::cos(Q.Rot); Q.Sn = std::sin(Q.Rot); const float E = std::fabs(Q.Sn) * Q.H.x + std::fabs(Q.Cs) * Q.H.y; Q.Y0 = Q.C.y - E; Q.Y1 = Q.C.y + E; break; }
		case KCap: Q.Y0 = Min(Q.A.y, Q.B.y) - Q.R; Q.Y1 = Max(Q.A.y, Q.B.y) + Q.R; break;
		case KCirc: Q.Y0 = Q.C.y - Q.R; Q.Y1 = Q.C.y + Q.R; break;
		case KRing: Q.Y0 = Q.C.y - Q.R - Q.H.x; Q.Y1 = Q.C.y + Q.R + Q.H.x; break;
		default:
			Q.Y0 = 1e9f; Q.Y1 = -1e9f;
			for (int i = 0; i < Q.N; ++i) { Q.Y0 = Min(Q.Y0, Q.P[i].y - Q.R); Q.Y1 = Max(Q.Y1, Q.P[i].y + Q.R); }
			break;
		}
	}

	void MatColor(EMat M, const float* Acc, float* Out)
	{
		static const float Base[][3] = { { 0.60f, 0.65f, 0.71f }, { 0.84f, 0.88f, 0.92f }, { 0.27f, 0.31f, 0.36f }, { 0.06f, 0.08f, 0.10f }, { 0, 0, 0 }, { 0, 0, 0 }, { 0.93f, 0.74f, 0.36f }, { 0.66f, 0.26f, 0.17f }, { 0.35f, 0.62f, 1.f } };
		if (M == Accent) { Out[0] = Acc[0]; Out[1] = Acc[1]; Out[2] = Acc[2]; }
		else if (M == Hot) { for (int i = 0; i < 3; ++i) Out[i] = Acc[i] + (1.f - Acc[i]) * 0.72f; }
		else { Out[0] = Base[M][0]; Out[1] = Base[M][1]; Out[2] = Base[M][2]; }
	}

	float MatGrey(EMat M)
	{
		static const float Grey[] = { 0.78f, 1.f, 0.5f, 0.16f, 1.f, 1.f, 0.9f, 0.62f, 0.9f };
		return Grey[M];
	}
}

int Count() { return TableCount; }
const char* Id(int Index) { return Index >= 0 && Index < TableCount ? Table[Index].Id : ""; }

int Find(const char* WeaponId)
{
	if (WeaponId) for (int i = 0; i < TableCount; ++i) if (!std::strcmp(Table[i].Id, WeaponId)) return i;
	return -1;
}

void Paint(int Index, EStyle Style, unsigned char* Dest, int Size, int Stride)
{
	if (!Dest || Size <= 0 || Index < 0 || Index >= TableCount) return;
	FB B;
	Table[Index].Fn(B, Table[Index].V);
	for (FPrim& Q : B.P) Bounds(Q);
	const unsigned Col = Table[Index].Col;
	const float Acc[3] = { ((Col >> 16) & 255) / 255.f, ((Col >> 8) & 255) / 255.f, (Col & 255) / 255.f };
	const float Ink[3] = { 0.035f, 0.05f, 0.065f };
	const int N = int(B.P.size());
	std::vector<float> D(N);
	const float Px = 64.f / Size;
	// line widths never fall under about a pixel, so the 32 px tiles stay readable
	const float Ow = Max(1.5f, Px * 1.05f), Lw = Max(0.85f, Px * 0.72f), Iw = Px <= 0.6f ? 0.85f : 0.f;
	auto Cov = [Px](float Dist) { return Clamp01(0.5f - Dist / Px); };
	for (int y = 0; y < Size; ++y)
		for (int x = 0; x < Size; ++x)
		{
			const float X = (x + 0.5f) * Px, Y = (y + 0.5f) * Px;
			float Du = 1e9f;
			for (int i = 0; i < N; ++i) { D[i] = Dist(B.P[i], X, Y); if (!B.P[i].bLight) Du = Min(Du, D[i]); }
			float R = 0.f, G = 0.f, Bl = 0.f, A = 0.f; // premultiplied
			auto Over = [&](const float* C, float Alpha) { R = C[0] * Alpha + R * (1.f - Alpha); G = C[1] * Alpha + G * (1.f - Alpha); Bl = C[2] * Alpha + Bl * (1.f - Alpha); A = Alpha + A * (1.f - Alpha); };
			if (Style == EStyle::Line)
			{
				float L = Cov(std::fabs(Du) - Lw);
				for (int i = 0; i < N; ++i) L = Max(L, (B.P[i].bLight ? 0.8f : 0.38f) * Cov(std::fabs(D[i]) - Lw * 0.6f));
				const float White[3] = { 1, 1, 1 };
				Over(White, L);
			}
			else
			{
				if (Style == EStyle::Color)
					for (int i = 0; i < N; ++i)
						if (B.P[i].Glow > 0.f)
						{
							float C[3]; MatColor(B.P[i].M, Acc, C);
							Over(C, Clamp01(0.5f * B.P[i].Glow * std::exp(-Max(D[i], 0.f) / 2.6f)) * (1.f - Cov(D[i])));
						}
				if (Style == EStyle::Color) Over(Ink, Cov(Du - Ow));
				else { const float Black[3] = { 0, 0, 0 }; Over(Black, 0.6f * Cov(Du - Ow)); }
				for (int i = 0; i < N; ++i)
				{
					const FPrim& Q = B.P[i];
					const float Alpha = Cov(D[i]);
					if (Alpha <= 0.f) continue;
					float C[3];
					const float T = Clamp01((Y - Q.Y0) / Max(Q.Y1 - Q.Y0, 0.5f));
					const bool bEmit = Q.M == Accent || Q.M == Hot || Q.M == Blue;
					if (Style == EStyle::Color) MatColor(Q.M, Acc, C); else C[0] = C[1] = C[2] = MatGrey(Q.M);
					float Shade = bEmit ? 1.06f - 0.14f * T : 1.16f - 0.36f * T;
					if (Iw > 0.f && !Q.bLight) Shade *= 0.62f + 0.38f * Clamp01(-(D[i] + Iw * 0.4f) / Iw); // a darker rim sets each part off
					for (float& V : C) V = Clamp01(V * Shade);
					Over(C, Alpha);
				}
			}
			unsigned char* O = Dest + y * Stride + x * 4;
			const float Inv = A > 1e-4f ? 1.f / A : 0.f;
			O[0] = (unsigned char)(Clamp01(R * Inv) * 255.f + 0.5f);
			O[1] = (unsigned char)(Clamp01(G * Inv) * 255.f + 0.5f);
			O[2] = (unsigned char)(Clamp01(Bl * Inv) * 255.f + 0.5f);
			O[3] = (unsigned char)(Clamp01(A) * 255.f + 0.5f);
		}
}
}
