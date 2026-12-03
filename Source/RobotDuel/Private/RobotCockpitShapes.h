// Cockpit view: where the pilot's eye sits in each frame and what the cabin around it looks like.
//
// Plain C++ (std only, no engine types) on purpose, like RobotCoreShapes.h: Tools/Cockpit/preview.cpp compiles
// the same code outside Unreal and draws every cabin, so a frame can be judged without starting the engine.
// RobotCockpit.cpp turns the pieces into meshes that only the pilot sees.
//
// Cabin space: metres, X forward, Y right, Z up, origin at the pilot's eye at rest.
// Shapes are laid out in screen terms: (U, V) is where a point appears in a 90 degree, 16:9 view with the
// cabin at rest, -1..1 across and -1..1 up, so "the brow starts at V 0.8" reads directly as a share of the picture.
#pragma once

#include <vector>
#include <string>
#include <cmath>
#include <algorithm>

namespace RDCab
{
	struct V3
	{
		double X = 0, Y = 0, Z = 0;
		V3() {}
		V3(double InX, double InY, double InZ) : X(InX), Y(InY), Z(InZ) {}
	};
	inline V3 operator+(const V3& A, const V3& B) { return V3(A.X + B.X, A.Y + B.Y, A.Z + B.Z); }
	inline V3 operator-(const V3& A, const V3& B) { return V3(A.X - B.X, A.Y - B.Y, A.Z - B.Z); }
	inline V3 operator*(const V3& A, double S) { return V3(A.X * S, A.Y * S, A.Z * S); }
	inline double Dot(const V3& A, const V3& B) { return A.X * B.X + A.Y * B.Y + A.Z * B.Z; }
	inline double Len(const V3& A) { return std::sqrt(Dot(A, A)); }

	constexpr double Pi = 3.14159265358979323846;

	/** Half-width and half-height of the design view at one metre (90 degrees across, 16:9). */
	constexpr double TanH = 1.0;
	constexpr double TanV = 9.0 / 16.0;
	constexpr double DesignFov = 90.0;

	enum class EStyle { Canopy, Facet, Prow, Visor, Cupola, Slit, Sensor };
	enum class EMat { Frame, Panel, Paint, Lamp, Crack };

	/** Lamps on the console. Gun lamps sit on the side their gun is on. The threat ring lies flat round the caution
	 *  lamp like a compass seen from above: the lamp on the side a hit came from lights, the far one is "ahead". */
	enum ELamp { LampNone = -1, LampArmL = 0, LampArmR = 1, LampShoulderL = 2, LampShoulderR = 3, LampCaution = 4, LampHeat0 = 8, HeatSegments = 8,
		LampHit0 = 16, HitSegments = 8 };

	/** Which lamp of the threat ring stands for a direction in cabin space (X ahead, Y right): 0 ahead, 2 right, 4 behind, 6 left. */
	inline int HitSegment(double X, double Y)
	{
		if (std::fabs(X) < 1e-9 && std::fabs(Y) < 1e-9) return 0;
		const int I = int(std::floor(std::atan2(Y, X) / (2.0 * Pi / double(HitSegments)) + 0.5));
		return ((I % HitSegments) + HitSegments) % HitSegments;
	}

	/** What the fit needs to know about a frame. Torso space: metres, origin at the torso pivot (hip height). */
	struct Frame
	{
		std::string Chassis; // scout, titan, corvid...
		std::string Style;   // cockpitStyle in the data: nose, cat, top, collar
		double W = 2, H = 2, D = 2;
		/** Muzzles of the arm guns with the arms at rest. Empty: no arm guns left. */
		std::vector<V3> ArmMuzzles;
	};

	struct Fit
	{
		EStyle Style = EStyle::Canopy;
		/** The pilot's eye in torso space. */
		V3 Eye;
		/** Eye to windscreen frame. Light frames are cramped, heavy ones roomy. */
		double Depth = 0.8;
		/** Lower edge of the brow and top of the console, as V. */
		double BrowV = 0.8, SillV = -0.7;
		/** Half-width of the console, and where the corner pillars meet the brow, as U. */
		double ConsoleU = 0.34, PillarU = 0.95;
		/** How far the foot of a pillar stands outside its head (U), and its thickness (m). */
		double PillarLean = 0.07, Pillar = 0.045;
		/** Lower edge of the two corner windows the guns show through (V). */
		double RailV = -0.98;
		/** Side windows: bottom and top (m above the eye). A slit for armoured frames. */
		double SideSill = -0.24, SideBrow = 0.34;
		/** Where the arm muzzles are put on screen (U outwards, V). */
		double GunU = 0.68, GunV = -0.42;
	};

	struct Piece
	{
		V3 Loc, Size;
		/** Degrees, as an Unreal rotator (pitch up, yaw to the right). */
		double Pitch = 0, Yaw = 0;
		EMat Mat = EMat::Frame;
		int Lamp = LampNone;
	};

	inline EStyle StyleOf(const Frame& F)
	{
		if (F.Chassis == "specter") return EStyle::Facet;
		if (F.Chassis == "corvid") return EStyle::Prow;
		if (F.Chassis == "aegis") return EStyle::Sensor;
		if (F.Style == "cat") return EStyle::Visor;
		if (F.Style == "top") return EStyle::Cupola;
		if (F.Style == "collar") return EStyle::Slit;
		return EStyle::Canopy;
	}

	inline const char* StyleName(EStyle S)
	{
		switch (S)
		{
		case EStyle::Facet: return "faceted canopy";
		case EStyle::Prow: return "prow canopy";
		case EStyle::Visor: return "low visor";
		case EStyle::Cupola: return "cupola";
		case EStyle::Slit: return "armoured slit";
		case EStyle::Sensor: return "sensor head";
		default: return "bubble canopy";
		}
	}

	/** Where a point of torso space appears from this eye: U, V of the design view. False behind the eye. */
	inline bool Screen(const V3& Eye, const V3& P, double& U, double& V)
	{
		const V3 D = P - Eye;
		if (D.X < 0.05) return false;
		U = D.Y / (D.X * TanH);
		V = D.Z / (D.X * TanV);
		return true;
	}

	/** The window shape of a frame, and an eye placed so the arm guns end in the two lower corner windows. */
	inline Fit MakeFit(const Frame& F)
	{
		Fit O;
		O.Style = StyleOf(F);
		switch (O.Style)
		{
		case EStyle::Canopy: break;
		case EStyle::Facet: O.BrowV = 0.80; O.PillarLean = 0.05; O.Pillar = 0.05; O.SideSill = -0.20; O.SideBrow = 0.30; break;
		case EStyle::Prow: O.Depth = 0.78; O.BrowV = 0.80; O.SillV = -0.72; O.ConsoleU = 0.30; O.PillarU = 0.96; O.PillarLean = 0.10; break;
		case EStyle::Visor: O.Depth = 0.72; O.BrowV = 0.60; O.SillV = -0.62; O.ConsoleU = 0.42; O.PillarU = 0.97; O.PillarLean = 0.16; O.Pillar = 0.05;
			O.RailV = -0.94; O.SideSill = -0.14; O.SideBrow = 0.20; O.GunU = 0.72; O.GunV = -0.36; break;
		case EStyle::Cupola: O.Depth = 0.86; O.BrowV = 0.74; O.SillV = -0.66; O.ConsoleU = 0.38; O.PillarU = 0.92; O.PillarLean = 0.03; O.Pillar = 0.075;
			O.RailV = -0.96; O.SideSill = -0.20; O.SideBrow = 0.30; O.GunU = 0.66; break;
		case EStyle::Slit: O.Depth = 0.95; O.BrowV = 0.58; O.SillV = -0.60; O.ConsoleU = 0.42; O.PillarU = 0.88; O.PillarLean = 0.02; O.Pillar = 0.13;
			O.RailV = -0.88; O.SideSill = 0.0; O.SideBrow = 0.16; O.GunU = 0.62; O.GunV = -0.40; break;
		case EStyle::Sensor: O.Depth = 0.90; O.BrowV = 0.64; O.SillV = -0.62; O.ConsoleU = 0.40; O.PillarU = 0.90; O.PillarLean = 0.02; O.Pillar = 0.10;
			O.RailV = -0.90; O.SideSill = -0.06; O.SideBrow = 0.20; O.GunU = 0.63; O.GunV = -0.40; break;
		}

		// the guns, mirrored onto one side. The shorter gun decides: a longer one then ends nearer the middle, never behind a pillar
		double Mx = 1e9, My = 0, Mz = 0;
		if (F.ArmMuzzles.empty()) { Mx = F.D * 0.5 + 1.3; My = F.W * 0.5 + 0.4; Mz = F.H * 0.5; }
		else
		{
			for (const V3& M : F.ArmMuzzles) { Mx = std::min(Mx, M.X); My += std::fabs(M.Y); Mz += M.Z; }
			const double N = double(F.ArmMuzzles.size());
			My /= N; Mz /= N;
		}
		// far enough back that a muzzle My to the side appears GunU from the middle, and high enough that it appears at GunV
		const double Back = My / (O.GunU * TanH);
		O.Eye.X = std::max(-F.D * 0.45, std::min(F.D * 0.5 + 0.3, Mx - Back));
		const double Dx = std::max(0.5, Mx - O.Eye.X);
		O.Eye.Z = std::max(F.H * 0.4, std::min(F.H + 0.6, Mz - O.GunV * TanV * Dx));
		// A wide frame with short guns: the eye cannot go further back than the hull allows, so the guns end further
		// out than planned. The corner pillars step aside, and thin down at the very edge, rather than hide a muzzle.
		double Outer = 0;
		for (const V3& M : F.ArmMuzzles)
		{
			double U = 0, V = 0;
			if (Screen(O.Eye, M, U, V)) Outer = std::max(Outer, std::fabs(U));
		}
		const double Clear = Outer + 0.04 + O.Pillar / (2.0 * O.Depth);
		if (Clear > O.PillarU)
		{
			O.PillarU = std::min(0.99, Clear);
			O.Pillar = std::max(0.04, std::min(O.Pillar, 2.0 * O.Depth * (O.PillarU - Outer - 0.03)));
		}
		return O;
	}

	struct Builder
	{
		std::vector<Piece>& Out;
		/** A point that appears at (U, V) when it is Depth in front of the eye. */
		static V3 At(double U, double V, double Depth) { return V3(Depth, U * Depth * TanH, V * Depth * TanV); }
		void Box(const V3& C, const V3& S, EMat M = EMat::Frame, int Lamp = LampNone, double Pitch = 0, double Yaw = 0)
		{
			Piece P; P.Loc = C; P.Size = S; P.Mat = M; P.Lamp = Lamp; P.Pitch = Pitch; P.Yaw = Yaw;
			Out.push_back(P);
		}
		/** A bar from A to B: Thick across in the plane it leans in, Wide the other way. */
		void Strut(const V3& A, const V3& B, double Thick, double Wide, EMat M = EMat::Frame)
		{
			const V3 D = B - A;
			const double L = Len(D);
			if (L < 1e-6) return;
			Box((A + B) * 0.5, V3(L, Wide, Thick), M, LampNone, std::atan2(D.Z, std::sqrt(D.X * D.X + D.Y * D.Y)) * 180.0 / Pi, std::atan2(D.Y, D.X) * 180.0 / Pi);
		}
		/** A flat panel facing the pilot that covers U0..U1, V0..V1 at one depth. */
		void Rect(double U0, double U1, double V0, double V1, double Depth, double Thick, EMat M = EMat::Frame)
		{
			const V3 A = At(U0, V0, Depth), B = At(U1, V1, Depth);
			Box(V3(Depth, (A.Y + B.Y) * 0.5, (A.Z + B.Z) * 0.5), V3(Thick, std::fabs(B.Y - A.Y), std::fabs(B.Z - A.Z)), M);
		}
	};

	/** The cabin as boxes. Nothing comes nearer than a third of a metre to the eye. */
	inline std::vector<Piece> MakeCabin(const Fit& F)
	{
		std::vector<Piece> Out;
		Out.reserve(72);
		Builder B{ Out };
		const double D = F.Depth;
		const double Roof = (F.BrowV + 0.35) * D * TanV; // underside of the roof (m above the eye)
		const double Floor = -0.82, Back = -1.25 * D;
		const double Wall = (F.PillarU + F.PillarLean + 0.06) * D; // side walls stand just outside the pillars

		// brow across the top, with a hairline of the robot's paint along its edge
		B.Rect(-1.8, 1.8, F.BrowV, F.BrowV + 1.1, D, 0.08);
		B.Rect(-F.PillarU, F.PillarU, F.BrowV - 0.016, F.BrowV + 0.004, D - 0.046, 0.012, EMat::Paint);
		// roof, floor and back wall close the room for when the torso lags behind the view
		B.Box(V3((D + Back) * 0.5, 0, Roof + 0.03), V3(D - Back, Wall * 2, 0.06));
		B.Box(V3((D + Back) * 0.5, 0, Floor - 0.03), V3(D - Back, Wall * 2, 0.06));
		B.Box(V3(Back - 0.03, 0, (Roof + Floor) * 0.5), V3(0.06, Wall * 2, Roof - Floor));

		// console in the middle: a deck the pilot looks down onto, an instrument ridge along its far edge
		const double Far = 0.88 * D, Near = 0.40 * D;
		const double Top = F.SillV * TanV * Far, Half = F.ConsoleU * Far;
		B.Box(V3((Far + Near) * 0.5, 0, Top - 0.3), V3(Far - Near, Half * 2, 0.6));
		B.Box(V3(Far - 0.02, 0, Top + 0.016), V3(0.04, Half * 1.8, 0.032), EMat::Panel);
		for (double S : { -1.0, 1.0 })
			B.Box(V3((Far + Near) * 0.5, S * (Half - 0.012), Top + 0.004), V3(Far - Near, 0.024, 0.008), EMat::Paint);
		// gun lamps on the deck, heat strip on the ridge, a caution lamp between them
		B.Box(V3(Far - 0.12, -Half * 0.66, Top + 0.008), V3(0.022, 0.044, 0.012), EMat::Lamp, LampArmL);
		B.Box(V3(Far - 0.12, Half * 0.66, Top + 0.008), V3(0.022, 0.044, 0.012), EMat::Lamp, LampArmR);
		B.Box(V3(Far - 0.12, -Half * 0.34, Top + 0.008), V3(0.022, 0.030, 0.012), EMat::Lamp, LampShoulderL);
		B.Box(V3(Far - 0.12, Half * 0.34, Top + 0.008), V3(0.022, 0.030, 0.012), EMat::Lamp, LampShoulderR);
		B.Box(V3(Far - 0.12, 0, Top + 0.008), V3(0.02, 0.02, 0.012), EMat::Lamp, LampCaution);
		for (int I = 0; I < HeatSegments; ++I)
			B.Box(V3(Far - 0.044, (I - (HeatSegments - 1) * 0.5) * Half * 0.18, Top + 0.022), V3(0.012, Half * 0.12, 0.010), EMat::Lamp, LampHeat0 + I);
		// threat ring round the caution lamp, kept clear of the shoulder gun lamps on a narrow console
		const double Ring = std::min(0.05, Half * 0.34 - 0.032);
		for (int I = 0; I < HitSegments; ++I)
		{
			const double A = I * 2.0 * Pi / double(HitSegments);
			B.Box(V3(Far - 0.12 + std::cos(A) * Ring, std::sin(A) * Ring, Top + 0.008), V3(0.014, 0.014, 0.012), EMat::Lamp, LampHit0 + I);
		}

		for (double S : { -1.0, 1.0 })
		{
			// corner pillar, the rail under the corner window, and the side wall with its window
			B.Strut(Builder::At(S * (F.PillarU + F.PillarLean), F.RailV - 0.25, D), Builder::At(S * F.PillarU, F.BrowV + 0.08, D), F.Pillar, 0.07);
			B.Rect(S * F.ConsoleU, S * 1.8, F.RailV - 0.6, F.RailV, D, 0.07);
			B.Box(V3((D + Back) * 0.5, S * Wall, (Floor + F.SideSill) * 0.5), V3(D - Back, 0.06, F.SideSill - Floor));
			B.Box(V3((D + Back) * 0.5, S * Wall, (Roof + F.SideBrow) * 0.5), V3(D - Back, 0.06, Roof - F.SideBrow));
			B.Box(V3(-0.05 * D, S * Wall, (F.SideSill + F.SideBrow) * 0.5), V3(0.08, 0.07, F.SideBrow - F.SideSill));
			B.Box(V3((Back - 0.5 * D) * 0.5, S * Wall, (F.SideSill + F.SideBrow) * 0.5), V3(-0.5 * D - Back, 0.06, F.SideBrow - F.SideSill));
		}

		switch (F.Style)
		{
		case EStyle::Facet: // angled panes: braces across the upper corners
			for (double S : { -1.0, 1.0 })
				B.Strut(Builder::At(S * 0.50, F.BrowV + 0.03, D), Builder::At(S * (F.PillarU + 0.02), 0.26, D), 0.04, 0.06);
			break;
		case EStyle::Prow: // the pointed nose of the hull runs out ahead, in the robot's paint
			for (double S : { -1.0, 1.0 })
				B.Strut(V3(D + 0.05, S * F.ConsoleU * D * 0.9, F.SillV * TanV * D - 0.05), V3(D + 1.9, 0, F.SillV * TanV * D - 0.38), 0.05, 0.12, EMat::Paint);
			B.Rect(-0.05, 0.05, F.BrowV - 0.10, F.BrowV, D, 0.06, EMat::Panel);
			break;
		case EStyle::Visor: // a long hood under a low windscreen
			B.Box(V3(D + 0.85, 0, F.SillV * TanV * D - 0.13), V3(1.6, F.ConsoleU * D * 1.5, 0.05), EMat::Paint);
			B.Strut(V3(D + 0.05, 0, F.SillV * TanV * D - 0.08), V3(D + 1.6, 0, F.SillV * TanV * D - 0.10), 0.04, 0.07);
			break;
		case EStyle::Cupola: // a ring of thick posts and a periscope block under the brow
			B.Rect(-0.10, 0.10, F.BrowV - 0.11, F.BrowV, D, 0.10, EMat::Panel);
			for (double S : { -1.0, 1.0 })
				B.Rect(S * 0.46, S * 0.50, F.BrowV - 0.05, F.BrowV, D, 0.06);
			break;
		case EStyle::Slit: // armour: teeth along the brow and the sill
			for (double U : { -0.62, -0.31, 0.31, 0.62 })
				B.Rect(U - 0.03, U + 0.03, F.BrowV - 0.07, F.BrowV, D, 0.09);
			B.Rect(-0.08, 0.08, F.BrowV - 0.09, F.BrowV, D, 0.10, EMat::Panel);
			break;
		case EStyle::Sensor: // gussets in the upper corners and a sensor housing in the middle of the brow
			for (double S : { -1.0, 1.0 })
				B.Strut(Builder::At(S * 0.60, F.BrowV + 0.03, D), Builder::At(S * (F.PillarU - 0.02), F.BrowV - 0.28, D), 0.07, 0.07);
			B.Rect(-0.14, 0.14, F.BrowV - 0.07, F.BrowV, D, 0.10, EMat::Panel);
			break;
		default: break;
		}
		return Out;
	}

	/** The pane the pilot looks through: its depth (just inside the frame) and the part of the view it fills. */
	struct Glass
	{
		double Depth = 0.7, U0 = -0.9, U1 = 0.9, V0 = -0.6, V1 = 0.7;
	};
	inline Glass GlassOf(const Fit& F)
	{
		Glass G;
		G.Depth = F.Depth - 0.07;
		G.U1 = F.PillarU - 0.05; G.U0 = -G.U1;
		G.V0 = F.SillV + 0.05; G.V1 = F.BrowV - 0.05;
		return G;
	}

	/** A star of cracks in the windscreen round the point seen at (U, V): rays that kink as they run out, some joined
	 *  by a rung, a chip in the middle. Reach is the length of the longest ray on the glass (m). Thin bars in the plane
	 *  of the glass, nothing outside the pane. The same seed always gives the same star. */
	inline std::vector<Piece> MakeCrack(const Fit& F, double U, double V, double Reach, unsigned Seed)
	{
		std::vector<Piece> Out;
		Builder B{ Out };
		const Glass G = GlassOf(F);
		unsigned State = Seed * 2654435761u + 0x9E3779B9u;
		auto Rnd = [&State]() { State = State * 1664525u + 1013904223u; return double((State >> 8) & 0xFFFFu) / 65535.0; }; // 0..1
		const double Y0 = G.U0 * G.Depth * TanH, Y1 = G.U1 * G.Depth * TanH, Z0 = G.V0 * G.Depth * TanV, Z1 = G.V1 * G.Depth * TanV;
		const double Cy = std::max(Y0 + 0.02, std::min(Y1 - 0.02, U * G.Depth * TanH)), Cz = std::max(Z0 + 0.02, std::min(Z1 - 0.02, V * G.Depth * TanV));
		Reach = std::max(0.05, std::min(0.45, Reach));
		B.Box(V3(G.Depth, Cy, Cz), V3(0.003, 0.009, 0.009), EMat::Crack);

		const int Rays = 5 + int(Rnd() * 2.99);
		const double Turn = Rnd() * 2.0 * Pi;
		std::vector<V3> Knee; // the first kink of each ray: rungs join neighbours there
		for (int R = 0; R < Rays; ++R)
		{
			double A = Turn + (R + (Rnd() - 0.5) * 0.7) * 2.0 * Pi / Rays;
			const double Long = Reach * (0.45 + 0.55 * Rnd());
			const int Parts = Long > Reach * 0.7 ? 3 : 2;
			V3 P(G.Depth, Cy, Cz);
			bool bKnee = false;
			for (int K = 0; K < Parts; ++K)
			{
				// never quite upright, so every bar keeps its width in the plane of the glass
				double Dy = std::cos(A), Dz = std::sin(A);
				if (std::fabs(Dy) < 0.08) Dy = Dy < 0 ? -0.08 : 0.08;
				V3 Q(G.Depth, P.Y + Dy * Long / Parts, P.Z + Dz * Long / Parts);
				const bool bOut = Q.Y < Y0 || Q.Y > Y1 || Q.Z < Z0 || Q.Z > Z1;
				Q.Y = std::max(Y0, std::min(Y1, Q.Y)); Q.Z = std::max(Z0, std::min(Z1, Q.Z));
				if (Len(Q - P) > 0.012) B.Strut(P, Q, 0.0042 - 0.0011 * K, 0.002, EMat::Crack);
				if (K == 0) { Knee.push_back(Q); bKnee = true; }
				P = Q;
				if (bOut) break; // the crack has run to the frame
				A += (Rnd() - 0.5) * 0.9;
			}
			if (!bKnee) Knee.push_back(P);
		}
		for (int R = 0; R < Rays; ++R)
		{
			const V3& P = Knee[R];
			const V3& Q = Knee[(R + 1) % Rays];
			const double Gap = Len(Q - P);
			if (Rnd() < 0.55 && Gap > 0.02 && Gap < Reach * 0.9 && std::fabs(Q.Y - P.Y) > 0.004) B.Strut(P, Q, 0.0022, 0.002, EMat::Crack);
		}
		return Out;
	}

	/** True when the straight line from From to To (cabin space) passes through a cabin piece. */
	inline bool Blocked(const std::vector<Piece>& Cabin, const V3& From, const V3& To)
	{
		for (const Piece& P : Cabin)
		{
			const double Cp = std::cos(P.Pitch * Pi / 180.0), Sp = std::sin(P.Pitch * Pi / 180.0);
			const double Cy = std::cos(P.Yaw * Pi / 180.0), Sy = std::sin(P.Yaw * Pi / 180.0);
			const V3 Ax[3] = { V3(Cp * Cy, Cp * Sy, Sp), V3(-Sy, Cy, 0), V3(-Sp * Cy, -Sp * Sy, Cp) };
			const double Half[3] = { P.Size.X * 0.5, P.Size.Y * 0.5, P.Size.Z * 0.5 };
			double T0 = 0, T1 = 1;
			bool bHit = true;
			for (int I = 0; I < 3 && bHit; ++I)
			{
				const double O = Dot(From - P.Loc, Ax[I]), Dd = Dot(To - From, Ax[I]);
				if (std::fabs(Dd) < 1e-9) { bHit = std::fabs(O) <= Half[I]; continue; }
				double A = (-Half[I] - O) / Dd, Bq = (Half[I] - O) / Dd;
				if (A > Bq) std::swap(A, Bq);
				T0 = std::max(T0, A); T1 = std::min(T1, Bq);
				bHit = T0 <= T1;
			}
			if (bHit) return true;
		}
		return false;
	}

	/** Share of the design view the cabin covers (0..1), sampled on a grid. */
	inline double Covered(const std::vector<Piece>& Cabin, int Nu = 48, int Nv = 27)
	{
		int Hit = 0;
		for (int I = 0; I < Nu; ++I)
			for (int J = 0; J < Nv; ++J)
				Hit += Blocked(Cabin, V3(), Builder::At((I + 0.5) / Nu * 2 - 1, (J + 0.5) / Nv * 2 - 1, 30.0)) ? 1 : 0;
		return double(Hit) / double(Nu * Nv);
	}

	/** One damped spring, stepped in slices so it behaves the same at 30 and at 240 frames a second.
	 *  X is pulled to Target at Omega rad/s; Zeta 1 = no overshoot. Drive is an extra acceleration.
	 *  A hitch longer than a fifth of a second counts as a fifth: the slices stay short enough to be stable. */
	inline void Spring(double& X, double& V, double Target, double Drive, double Omega, double Zeta, double Dt)
	{
		Dt = std::max(0.0, std::min(Dt, 0.2));
		int Steps = int(std::ceil(Dt * 240.0));
		Steps = std::max(1, std::min(Steps, 48));
		const double H = Dt / Steps;
		for (int I = 0; I < Steps; ++I)
		{
			V += (Omega * Omega * (Target - X) - 2.0 * Zeta * Omega * V + Drive) * H;
			X += V * H;
		}
	}

	/** How hard one shot of a gun rocks the cabin, 0..1. Kind and numbers as in the weapon data. */
	inline double Recoil(const std::string& Kind, double Damage, int Pellets, double Impulse)
	{
		if (Kind == "beam" || Kind == "flame" || Kind == "arc") return 0.04;
		double R = 0.06 + Impulse / 70.0 + Damage * std::max(1, Pellets) / 400.0;
		if (Kind == "rocket") R *= 0.3; // the launcher lets the blast out behind it
		if (Kind == "plasma") R *= 0.6;
		return std::max(0.03, std::min(1.0, R));
	}

	/** How hard a hit with this impulse rocks the cabin, 0..1.3. */
	inline double Jolt(double Impulse) { return std::max(0.08, std::min(1.3, 0.08 + Impulse / 55.0)); }
}
