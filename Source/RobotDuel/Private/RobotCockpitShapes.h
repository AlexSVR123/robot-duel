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

	/** Lamps on the console. Gun lamps sit on the side their gun is on. The threat compass is an upright panel
	 *  round the caution lamp: the lamp on the side a hit came from lights, the top one is "ahead". */
	enum ELamp { LampNone = -1, LampArmL = 0, LampArmR = 1, LampShoulderL = 2, LampShoulderR = 3, LampCaution = 4, LampHeat0 = 8, HeatSegments = 8,
		LampHit0 = 16, HitSegments = 8, LampGuide = 32, LampThermal = 33, LampService = 34 };

	inline V3 GuideColour(const std::string& Hull)
	{
		if (Hull == "panther" || Hull == "juggernaut" || Hull == "anvil") return V3(0.72, 0.30, 0.075);
		if (Hull == "raider" || Hull == "corvid") return V3(0.40, 0.48, 0.16);
		if (Hull == "hornet") return V3(0.25, 0.62, 0.33);
		if (Hull == "warden") return V3(0.38, 0.60, 0.57);
		if (Hull == "specter") return V3(0.34, 0.37, 0.58);
		if (Hull == "titan") return V3(0.34, 0.48, 0.64);
		return V3(0.13, 0.49, 0.60);
	}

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
		/** Keep the actual hull, not only the window family: a Hornet is not a shortened Brawler cabin. */
		std::string Chassis;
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
		/** Optional vertical windscreen separator: screen U and physical width in metres. Zero width = one pane. */
		double DividerU = 0.0, DividerWidth = 0.0;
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
		O.Chassis = F.Chassis;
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

		// These are the cockpit's structural proportions, not a random skin. The families above describe the
		// exterior canopy; the frame below describes the room built into that particular hull. Gun placement is
		// still solved from the real arm mounts below, so a heavier brow never steals a weapon's sightline.
		if (F.Chassis == "scout") { O.Depth = 0.73; O.BrowV = 0.88; O.ConsoleU = 0.29; O.Pillar = 0.042; O.SideBrow = 0.38; }
		else if (F.Chassis == "panther") { O.Depth = 0.76; O.BrowV = 0.55; O.SillV = -0.67; O.ConsoleU = 0.36; O.PillarLean = 0.20; }
		else if (F.Chassis == "brawler") { O.Depth = 0.84; O.BrowV = 0.70; O.ConsoleU = 0.43; O.Pillar = 0.085; O.PillarLean = 0.08; }
		else if (F.Chassis == "juggernaut") { O.Depth = 1.02; O.BrowV = 0.56; O.SillV = -0.61; O.ConsoleU = 0.45; O.Pillar = 0.14; }
		else if (F.Chassis == "raider") { O.Depth = 0.82; O.BrowV = 0.74; O.SillV = -0.75; O.ConsoleU = 0.31; O.PillarLean = 0.15; }
		else if (F.Chassis == "titan") { O.Depth = 1.16; O.BrowV = 0.68; O.SillV = -0.72; O.ConsoleU = 0.48; O.PillarU = 0.92; O.Pillar = 0.12; O.SideBrow = 0.27; O.DividerU = 0.39; O.DividerWidth = 0.034; }
		else if (F.Chassis == "specter") { O.Depth = 0.77; O.BrowV = 0.82; O.ConsoleU = 0.28; O.PillarLean = 0.12; O.SideBrow = 0.25; }
		else if (F.Chassis == "hornet") { O.Depth = 0.74; O.BrowV = 0.81; O.SillV = -0.76; O.ConsoleU = 0.32; O.Pillar = 0.054; O.SideBrow = 0.34; }
		else if (F.Chassis == "warden") { O.Depth = 0.98; O.BrowV = 0.72; O.SillV = -0.69; O.ConsoleU = 0.39; O.Pillar = 0.10; O.SideBrow = 0.26; }
		else if (F.Chassis == "corvid") { O.Depth = 0.79; O.BrowV = 0.78; O.SillV = -0.78; O.ConsoleU = 0.27; O.PillarLean = 0.17; }
		else if (F.Chassis == "anvil") { O.Depth = 1.04; O.BrowV = 0.66; O.SillV = -0.65; O.ConsoleU = 0.46; O.PillarLean = 0.09; O.SideBrow = 0.22; }
		else if (F.Chassis == "heron") { O.Depth = 0.88; O.BrowV = 0.91; O.SillV = -0.79; O.ConsoleU = 0.26; O.Pillar = 0.05; O.SideBrow = 0.40; }
		else if (F.Chassis == "aegis") { O.Depth = 0.96; O.BrowV = 0.65; O.SillV = -0.68; O.ConsoleU = 0.41; O.PillarLean = 0.08; }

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

		// Instrument architecture follows the hull's job. A command bridge has split stations; a marksman
		// has an offset optical binnacle; the EW/support frames use their side racks. Lamp IDs still mean
		// the same weapon/heat/threat on every robot, but they are fitted into real housings, not one reused bar.
		const bool Scout = F.Chassis == "scout", Titan = F.Chassis == "titan", Heron = F.Chassis == "heron";
		const bool Hornet = F.Chassis == "hornet", Warden = F.Chassis == "warden";
		const bool Panther = F.Chassis == "panther", Aegis = F.Chassis == "aegis", Corvid = F.Chassis == "corvid";
		const bool Specter = F.Chassis == "specter", Anvil = F.Chassis == "anvil", Juggernaut = F.Chassis == "juggernaut";
		const bool Raider = F.Chassis == "raider";
		const double FaceD = D * (Heron ? 0.86 : Scout ? 0.90 : Titan ? 0.82 : 0.88);
		double LeftU = -0.29, RightU = 0.29, RingU = 0, RingV = -0.90, WeaponV = -0.81;
		double RingRU = 0.065, RingRV = 0.080;
		if (Scout) { LeftU = -0.33; RightU = 0.12; RingU = -0.10; RingV = -0.88; RingRU = 0.052; RingRV = 0.068; }
		else if (Titan) { LeftU = -0.43; RightU = 0.43; RingV = -0.90; RingRU = 0.090; RingRV = 0.105; }
		else if (Heron) { LeftU = -0.47; RightU = 0.16; RingU = -0.25; RingV = -0.89; RingRU = 0.058; }
		else if (Hornet) { LeftU = -0.46; RightU = 0.05; RingU = -0.20; RingV = -0.90; }
		else if (Warden) { LeftU = -0.13; RightU = 0.45; RingU = 0.16; RingV = -0.89; }
		else if (Panther) { LeftU = -0.38; RightU = 0.38; RingV = -0.99; WeaponV = -0.87; }
		else if (Aegis) { LeftU = -0.34; RightU = 0.34; RingV = -1.03; WeaponV = -0.78; }
		else if (Corvid) { LeftU = -0.34; RightU = 0.34; RingV = -0.97; WeaponV = -0.86; }
		else if (Specter) { LeftU = -0.27; RightU = 0.27; RingV = -1.02; WeaponV = -0.80; }
		else if (Anvil) { LeftU = -0.33; RightU = 0.33; RingV = -0.84; WeaponV = -0.92; }
		else if (Juggernaut) { LeftU = -0.30; RightU = 0.30; RingV = -0.99; }
		else if (Raider) { LeftU = -0.33; RightU = 0.33; RingV = -0.94; WeaponV = -0.86; }

		auto Instrument = [&B, FaceD](double U0, double U1, double V0, double V1, bool bRecessed = false)
		{
			B.Rect(U0 - 0.022, U1 + 0.022, V0 - 0.026, V1 + 0.026, FaceD + 0.015, bRecessed ? 0.11 : 0.065, EMat::Frame);
			B.Rect(U0, U1, V0, V1, FaceD - 0.024, 0.012, EMat::Panel);
			B.Rect(U0, U1, V1 - 0.012, V1 + 0.004, FaceD - 0.035, 0.012, EMat::Paint);
		};
		auto Lamp = [&B](int Id, double U, double V, double AtD, double W = 0.034, double H = 0.028)
		{
			B.Box(Builder::At(U, V, AtD), V3(0.012, W * AtD * TanH, H * AtD * TanV), EMat::Lamp, Id);
		};
		// Two weapon stations carry their own arm and shoulder indicators. A broad low plinth supports the
		// heavy stations; light hulls leave open space between separately mounted binnacles.
		if (Titan || Anvil || Juggernaut || Warden)
		{
			const double HalfU = Titan ? 0.68 : Warden ? 0.57 : 0.48;
			B.Rect(-HalfU, HalfU, -1.55, -1.09, FaceD + 0.07, 0.25, EMat::Frame);
			B.Rect(-HalfU, HalfU, -1.12, -1.09, FaceD - 0.063, 0.016, EMat::Paint);
		}
		for (double U : { LeftU, RightU }) Instrument(U - 0.083, U + 0.083, WeaponV - 0.18, WeaponV + 0.075, Titan || Aegis || Juggernaut);
		Lamp(LampArmL, LeftU, WeaponV, FaceD - 0.038, 0.070, 0.045);
		Lamp(LampArmR, RightU, WeaponV, FaceD - 0.038, 0.070, 0.045);
		Lamp(LampShoulderL, LeftU, WeaponV - 0.105, FaceD - 0.038, 0.048, 0.038);
		Lamp(LampShoulderR, RightU, WeaponV - 0.105, FaceD - 0.038, 0.048, 0.038);
		Instrument(RingU - RingRU - 0.027, RingU + RingRU + 0.027, RingV - RingRV - 0.035, RingV + RingRV + 0.035, Anvil || Heron);
		Lamp(LampCaution, RingU, RingV, FaceD - 0.038, 0.022, 0.028);
		// A vertical compass display: fire ahead lights the top, fire from behind the bottom. It has the same
		// left/right mapping as the old flat compass, with a separate physical bezel around every segment.
		for (int I = 0; I < HitSegments; ++I)
		{
			const double A = I * 2.0 * Pi / double(HitSegments);
			Lamp(LampHit0 + I, RingU + std::sin(A) * RingRU, RingV + std::cos(A) * RingRV, FaceD - 0.038, 0.018, 0.024);
		}
		if (Hornet || Warden)
		{
			const double U = Hornet ? 0.947 : -0.925;
			for (int I = 0; I < HeatSegments; ++I) Lamp(LampHeat0 + I, U, -0.51 + I * 0.085, D - 0.087, 0.075, 0.040);
		}
		else if (Scout || Heron || Juggernaut)
		{
			const double U = Scout ? 0.32 : Heron ? -0.05 : -0.49;
			Instrument(U - 0.046, U + 0.046, -1.06, -0.64, Juggernaut);
			for (int I = 0; I < HeatSegments; ++I) Lamp(LampHeat0 + I, U, -1.02 + I * 0.046, FaceD - 0.038, 0.046, 0.022);
		}
		else if (Titan || Panther || Aegis || Corvid)
		{
			const double V = Aegis ? -0.64 : Titan ? -0.65 : -0.70;
			for (double U : { LeftU, RightU }) Instrument(U - 0.13, U + 0.13, V - 0.035, V + 0.035);
			for (int I = 0; I < HeatSegments; ++I)
			{
				const double U = (I < 4 ? LeftU : RightU) + ((I % 4) - 1.5) * 0.055;
				Lamp(LampHeat0 + I, U, V, FaceD - 0.038, 0.027, 0.028);
			}
		}
		else
		{
			const double V = Anvil ? -0.63 : Specter ? -0.64 : -0.66;
			Instrument(-0.20, 0.20, V - 0.035, V + 0.035, Anvil);
			for (int I = 0; I < HeatSegments; ++I) Lamp(LampHeat0 + I, (I - 3.5) * 0.048, V, FaceD - 0.038, 0.025, 0.028);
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

		// Recognisable structure in the normal forward view. All instruments stay outside the central target
		// aperture and the two gun windows; fittings on these pieces are finished by MakeShell.
		auto Brace = [&B, D](double U0, double V0, double U1, double V1, double T, EMat M = EMat::Frame)
		{
			B.Strut(Builder::At(U0, V0, D - 0.025), Builder::At(U1, V1, D - 0.025), T, T * 1.15, M);
		};
		if (F.Chassis == "scout")
		{
			// An open reconnaissance roll cage, with a tiny pair of navigation binnacles at its feet.
			for (double S : { -1.0, 1.0 })
			{
				Brace(S * 0.62, 0.88, S * 0.94, 0.42, 0.024, EMat::Panel);
				B.Rect(S * 0.32, S * 0.48, -0.91, -0.73, D - 0.10, 0.04, EMat::Panel);
			}
		}
		else if (F.Chassis == "panther")
		{
			// A swept predator brow, its two optical receivers tucked above the wide, low visor.
			for (double S : { -1.0, 1.0 })
			{
				Brace(S * 0.28, 0.56, S * 0.84, 0.49, 0.034, EMat::Paint);
				B.Rect(S * 0.55, S * 0.75, 0.56, 0.67, D - 0.055, 0.045, EMat::Panel);
			}
		}
		else if (F.Chassis == "brawler")
		{
			// A welded fighting cupola: squared corner knees and a rugged two-part instrument coaming.
			for (double S : { -1.0, 1.0 })
			{
				B.Rect(S * 0.74, S * 0.91, 0.44, 0.72, D - 0.04, 0.10, EMat::Paint);
				Brace(S * 0.44, -0.75, S * 0.25, -0.65, 0.035, EMat::Panel);
			}
		}
		else if (F.Chassis == "juggernaut")
		{
			// The external armoured collar continues inward as three blast-shutter cassettes.
			for (double U : { -0.53, 0.0, 0.53 })
			{
				B.Rect(U - 0.18, U + 0.18, 0.51, 0.64, D - 0.07, 0.12, EMat::Panel);
				B.Rect(U - 0.16, U + 0.16, 0.515, 0.54, D - 0.137, 0.012, EMat::Paint);
			}
			// Replaceable blast screen outside the glazing: the central firing lane remains open, while
			// outboard angled slats visibly protect the two corner windows instead of darkening all glass.
			const double GuardD = D + 0.18;
			for (double S : { -1.0, 1.0 })
			{
				B.Strut(Builder::At(S * 0.88, -0.84, GuardD), Builder::At(S * 0.94, 0.50, GuardD), 0.045, 0.055, EMat::Paint);
				const double Levels[] = { -0.12, 0.18, 0.46 }, Starts[] = { 0.84, 0.68, 0.54 };
				for (int I = 0; I < 3; ++I)
					B.Strut(Builder::At(S * Starts[I], Levels[I], GuardD), Builder::At(S * 0.98, Levels[I] + 0.045, GuardD), 0.024, 0.045, EMat::Panel);
			}
		}
		else if (F.Chassis == "raider")
		{
			// Forward-raked canopy rails and a tactical instrument hood, unlike the Scout's open hoop.
			for (double S : { -1.0, 1.0 })
			{
				Brace(S * 0.54, 0.75, S * 0.94, 0.28, 0.043, EMat::Paint);
				B.Rect(S * 0.30, S * 0.52, -0.96, -0.77, D - 0.06, 0.06, EMat::Panel);
			}
		}
		else if (F.Chassis == "titan")
		{
			// A command bridge under a double transverse roof beam, with two separate observation blocks.
			B.Rect(-0.90, 0.90, 0.63, 0.70, D - 0.05, 0.09, EMat::Paint);
			for (double S : { -1.0, 1.0 })
			{
				B.Rect(S * 0.24, S * 0.42, 0.55, 0.65, D - 0.11, 0.09, EMat::Panel);
				B.Rect(S * 0.30, S * 0.47, -0.86, -0.73, D - 0.13, 0.08, EMat::Panel);
			}
			// Two physically separate panes. The pilot occupies the larger left pane: the mullion is well
			// right of the aiming aperture, and each arm gun remains in its own lower corner window.
			B.Strut(Builder::At(F.DividerU, F.RailV - 0.08, D), Builder::At(F.DividerU, F.BrowV + 0.04, D), 0.075, F.DividerWidth, EMat::Frame);
			B.Rect(F.DividerU - 0.010, F.DividerU + 0.010, F.RailV, F.BrowV, D - 0.041, 0.012, EMat::Paint);
		}
		else if (F.Chassis == "specter")
		{
			// Stealth hull facets carry through the glazing and split the low instrument deck into diamonds.
			for (double S : { -1.0, 1.0 })
			{
				Brace(S * 0.35, 0.84, S * 0.77, 0.57, 0.025, EMat::Paint);
				Brace(S * 0.28, -0.73, S * 0.51, -0.94, 0.042, EMat::Panel);
			}
		}
		else if (F.Chassis == "hornet")
		{
			// Electronic warfare: an asymmetric receiver rack and its guarded aerial-feed trunk.
			B.Rect(0.86, 1.04, -0.65, 0.30, D - 0.025, 0.08, EMat::Panel);
			for (double V : { -0.50, -0.28, -0.06, 0.16 }) B.Rect(0.87, 1.02, V, V + 0.025, D - 0.07, 0.012, EMat::Paint);
			Brace(-0.72, 0.82, -0.93, 0.48, 0.027, EMat::Panel);
		}
		else if (F.Chassis == "warden")
		{
			// The support frame exposes a shielded service rack on the left and a broad repair-status coaming.
			B.Rect(-1.02, -0.83, -0.56, 0.28, D - 0.03, 0.09, EMat::Panel);
			for (double V : { -0.42, -0.18, 0.06 }) B.Rect(-1.0, -0.85, V, V + 0.035, D - 0.08, 0.018, EMat::Paint);
			B.Rect(-0.35, 0.35, -0.82, -0.70, D - 0.08, 0.045, EMat::Panel);
			// A stand-off armoured rim protects a broad single rescue/support window, with a distinct
			// squared inner edge and a rain gutter rather than the heavy frames' tiny firing slit.
			B.Rect(-0.86, 0.86, F.BrowV - 0.06, F.BrowV + 0.05, D + 0.10, 0.10, EMat::Paint);
			for (double S : { -1.0, 1.0 }) B.Rect(S * 0.84, S * 0.92, -0.58, F.BrowV, D + 0.10, 0.10, EMat::Paint);
		}
		else if (F.Chassis == "corvid")
		{
			// Raked prow cheeks form a V below the view, with a narrow overhead canopy spine.
			for (double S : { -1.0, 1.0 }) Brace(S * 0.46, -0.94, S * 0.24, -0.79, 0.045, EMat::Paint);
			B.Rect(-0.045, 0.045, 0.68, 0.88, D - 0.06, 0.07, EMat::Panel);
		}
		else if (F.Chassis == "anvil")
		{
			// The rounded carapace is supported by a segmented inner arch, not a flat tank slit.
			const double Us[] = { -0.91, -0.64, -0.30, 0.30, 0.64, 0.91 };
			const double Vs[] = { 0.40, 0.61, 0.67, 0.67, 0.61, 0.40 };
			for (int I = 0; I < 5; ++I) Brace(Us[I], Vs[I], Us[I + 1], Vs[I + 1], 0.055, EMat::Paint);
		}
		else if (F.Chassis == "heron")
		{
			// A tall precision-optics bay, with a narrow overhead sight and long diagonal canopy stays.
			B.Rect(-0.11, 0.11, 0.73, 0.94, D - 0.07, 0.11, EMat::Panel);
			for (double S : { -1.0, 1.0 }) Brace(S * 0.62, 0.92, S * 0.95, 0.31, 0.022, EMat::Panel);
		}
		else if (F.Chassis == "aegis")
		{
			// Split sensor head: layered upper cheek guards and isolated left/right optical housings.
			for (double S : { -1.0, 1.0 })
			{
				Brace(S * 0.50, 0.66, S * 0.88, 0.37, 0.060, EMat::Paint);
				B.Rect(S * 0.18, S * 0.37, 0.57, 0.68, D - 0.08, 0.07, EMat::Panel);
			}
			// Three overlapping, offset armour lips in front of the sensor glazing make the protected
			// head read as layered armour from the seat as well as from outside.
			for (int I = 0; I < 3; ++I)
				B.Rect(-0.79 + I * 0.035, 0.79 - I * 0.035, 0.53 + I * 0.055, 0.61 + I * 0.055, D + 0.09 + I * 0.085, 0.065, EMat::Paint);
		}

		// Shielded light channels are built into each cabin's structure. The metal channel and end caps
		// stand proud of the diffuser; the light faces the pilot, with no luminous sheet over the glazing.
		auto Strip = [&B](double U0, double V0, double U1, double V1, double AtD, int Role, int Segments)
		{
			const V3 A = Builder::At(U0, V0, AtD), Z = Builder::At(U1, V1, AtD);
			B.Strut(A, Z, 0.023, 0.028, EMat::Frame);
			for (int I = 0; I < Segments; ++I)
			{
				const double T0 = (I + 0.10) / Segments, T1 = (I + 0.90) / Segments;
				const V3 P0 = A + (Z - A) * T0 + V3(-0.021, 0, 0), P1 = A + (Z - A) * T1 + V3(-0.021, 0, 0);
				const size_t Before = B.Out.size();
				B.Strut(P0, P1, 0.006, 0.011, EMat::Lamp);
				if (B.Out.size() > Before) B.Out.back().Lamp = Role;
			}
		};
		if (Scout)
		{
			Strip(-0.78, 0.92, -0.42, 0.92, D - 0.055, LampGuide, 2);
			Strip(0.42, 0.92, 0.78, 0.92, D - 0.055, LampGuide, 2);
		}
		else if (Panther)
			for (double S : { -1.0, 1.0 }) Strip(S * 0.29, 0.58, S * 0.79, 0.51, D - 0.060, LampGuide, 4);
		else if (F.Chassis == "brawler")
		{
			for (double S : { -1.0, 1.0 }) Strip(S * 0.77, 0.49, S * 0.77, 0.68, D - 0.105, LampGuide, 2);
			Strip(-0.43, -1.13, 0.43, -1.13, FaceD - 0.065, LampGuide, 3);
		}
		else if (Juggernaut)
			for (double U : { -0.53, 0.0, 0.53 }) Strip(U - 0.13, 0.55, U + 0.13, 0.55, D - 0.145, LampGuide, 2);
		else if (Raider)
			for (double S : { -1.0, 1.0 }) Strip(S * 0.57, 0.75, S * 0.88, 0.39, D - 0.065, LampGuide, 3);
		else if (Titan)
		{
			Strip(-0.82, 0.69, 0.24, 0.69, D - 0.105, LampGuide, 4);
			Strip(0.49, 0.69, 0.83, 0.69, D - 0.105, LampGuide, 2);
			Strip(F.DividerU, -0.65, F.DividerU, 0.22, D - 0.062, LampGuide, 3);
		}
		else if (Specter)
			for (double S : { -1.0, 1.0 }) Strip(S * 0.39, 0.84, S * 0.73, 0.62, D - 0.062, LampGuide, 3);
		else if (Hornet)
		{
			Strip(1.015, -0.56, 1.015, 0.25, D - 0.090, LampGuide, 5);
			Strip(-0.88, 0.67, -0.75, 0.84, D - 0.055, LampGuide, 2);
		}
		else if (Warden)
		{
			Strip(-0.97, -0.51, -0.97, 0.19, D - 0.095, LampGuide, 4);
			Strip(-0.69, 0.76, 0.69, 0.76, D - 0.045, LampGuide, 3);
		}
		else if (Corvid)
			for (double S : { -1.0, 1.0 }) Strip(S * 0.25, -0.83, S * 0.45, -0.97, D - 0.065, LampGuide, 3);
		else if (Anvil)
		{
			Strip(-0.85, 0.47, -0.61, 0.64, D - 0.070, LampGuide, 2);
			Strip(-0.56, 0.67, 0.56, 0.67, D - 0.070, LampGuide, 4);
			Strip(0.61, 0.64, 0.85, 0.47, D - 0.070, LampGuide, 2);
		}
		else if (Heron)
		{
			Strip(-0.105, 0.77, -0.105, 0.91, D - 0.135, LampGuide, 2);
			Strip(-0.77, 0.94, -0.37, 0.94, D - 0.060, LampGuide, 3);
			Strip(0.43, 0.94, 0.68, 0.94, D - 0.060, LampGuide, 1);
		}
		else if (Aegis)
			for (double S : { -1.0, 1.0 })
			{
				Strip(S * 0.51, 0.66, S * 0.80, 0.44, D - 0.075, LampGuide, 3);
				Strip(S * 0.20, 0.61, S * 0.34, 0.61, D - 0.125, LampGuide, 1);
			}
		else Strip(-0.65, F.BrowV + 0.04, 0.65, F.BrowV + 0.04, D - 0.055, LampGuide, 4);
		// Low service channels light the console and controls. Heat is a continuous amber warning, separate
		// from the precise segmented heat instrument; damage lights only the two protected egress markers.
		const double HeatU = Hornet ? -0.70 : Warden ? 0.73 : Heron ? -0.62 : Titan ? 0.60 : -0.58;
		Strip(HeatU, -1.16, HeatU, -0.98, FaceD - 0.040, LampThermal, 2);
		for (double S : { -1.0, 1.0 }) Strip(S * 0.82, -1.18, S * 0.94, -1.18, D - 0.055, LampService, 1);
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
		double Y0 = G.U0 * G.Depth * TanH, Y1 = G.U1 * G.Depth * TanH;
		const double Z0 = G.V0 * G.Depth * TanV, Z1 = G.V1 * G.Depth * TanV;
		if (F.DividerWidth > 0)
		{
			const double Split = F.DividerU * G.Depth * TanH, Half = F.DividerWidth * G.Depth / F.Depth * 0.5;
			if (U < F.DividerU) Y1 = std::min(Y1, Split - Half);
			else Y0 = std::max(Y0, Split + Half);
		}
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
