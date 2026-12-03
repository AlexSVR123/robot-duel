// Pictures of every cockpit (Source/RobotDuel/Private/RobotCockpitShapes.h), without the engine.
//
//   Tools\Cockpit\preview.cmd          builds this with the Visual Studio C++ tools and writes Saved\Cockpit\cockpits.bmp
//   preview <RobotDuelData.json> <out.bmp> [yaw] [pitch] [damage]
//
// One tile per preset robot: the cabin frame as the pilot sees it at rest, the robot's own arms and guns
// outside it, flat ground and a robot-sized block 60 m ahead for scale. Yaw (degrees) shows the view when the
// pilot looks that far ahead of the torso; pitch looks up or down. The word "damage" as a fifth argument adds a
// canopy that has been hit three times (crack stars) and lights the threat ring for a hit from ahead on the left.
// The picture is a plain software rasteriser: it is for judging layout (what is covered, where the guns end), not
// for judging lighting.
#include "../../Source/RobotDuel/Private/RobotCockpitShapes.h"
#include "../../Source/RobotDuel/Private/RobotCoreShapes.h"

#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <memory>

namespace
{
	using RDCab::V3;

	// ---- a small JSON reader: enough for the game data file
	struct JVal
	{
		enum EKind { Null, Num, Str, Arr, Obj } Kind = Null;
		double N = 0;
		std::string S;
		std::vector<JVal> A;
		std::vector<std::pair<std::string, JVal>> O;
		const JVal* Get(const char* Key) const { for (const auto& P : O) if (P.first == Key) return &P.second; return nullptr; }
		double Number(const char* Key, double Default) const { const JVal* V = Get(Key); return V && V->Kind == Num ? V->N : Default; }
		std::string String(const char* Key) const { const JVal* V = Get(Key); return V && V->Kind == Str ? V->S : std::string(); }
	};
	struct JParser
	{
		const std::string& T;
		size_t I = 0;
		void Skip() { while (I < T.size() && (T[I] == ' ' || T[I] == '\n' || T[I] == '\r' || T[I] == '\t')) ++I; }
		std::string Text()
		{
			std::string Out;
			++I;
			while (I < T.size() && T[I] != '"')
			{
				if (T[I] == '\\' && I + 1 < T.size()) { ++I; if (T[I] == 'u') { I += 4; Out += '?'; } else Out += T[I]; }
				else Out += T[I];
				++I;
			}
			++I;
			return Out;
		}
		JVal Value()
		{
			JVal V;
			Skip();
			if (I >= T.size()) return V;
			if (T[I] == '{')
			{
				V.Kind = JVal::Obj; ++I; Skip();
				while (I < T.size() && T[I] != '}')
				{
					Skip(); std::string Key = Text(); Skip(); ++I; // colon
					V.O.emplace_back(Key, Value());
					Skip(); if (I < T.size() && T[I] == ',') ++I; Skip();
				}
				++I;
			}
			else if (T[I] == '[')
			{
				V.Kind = JVal::Arr; ++I; Skip();
				while (I < T.size() && T[I] != ']') { V.A.push_back(Value()); Skip(); if (I < T.size() && T[I] == ',') ++I; Skip(); }
				++I;
			}
			else if (T[I] == '"') { V.Kind = JVal::Str; V.S = Text(); }
			else
			{
				const size_t Start = I;
				while (I < T.size() && T[I] != ',' && T[I] != '}' && T[I] != ']' && T[I] != ' ' && T[I] != '\n' && T[I] != '\r' && T[I] != '\t') ++I;
				const std::string Word = T.substr(Start, I - Start);
				if (Word == "true") { V.Kind = JVal::Num; V.N = 1; }
				else if (Word == "false" || Word == "null") { V.Kind = Word == "null" ? JVal::Null : JVal::Num; }
				else { V.Kind = JVal::Num; V.N = std::atof(Word.c_str()); }
			}
			return V;
		}
	};

	// ---- picture
	struct FImage
	{
		int W, H;
		std::vector<unsigned char> Px; // BGRA
		std::vector<float> Depth;
		FImage(int InW, int InH) : W(InW), H(InH), Px(size_t(InW) * InH * 4, 255), Depth(size_t(InW) * InH, 1e9f) {}
		void Put(int X, int Y, const double* C)
		{
			if (X < 0 || Y < 0 || X >= W || Y >= H) return;
			unsigned char* O = &Px[(size_t(Y) * W + X) * 4];
			for (int K = 0; K < 3; ++K) O[2 - K] = (unsigned char)std::max(0.0, std::min(255.0, C[K] * 255.0));
		}
		bool Save(const char* Path) const
		{
			FILE* F = std::fopen(Path, "wb");
			if (!F) return false;
			const uint32_t Size = uint32_t(Px.size()), Off = 54;
			unsigned char Hd[54] = { 'B', 'M' };
			auto U32 = [&](int At, uint32_t V) { Hd[At] = V & 255; Hd[At + 1] = (V >> 8) & 255; Hd[At + 2] = (V >> 16) & 255; Hd[At + 3] = (V >> 24) & 255; };
			U32(2, Off + Size); U32(10, Off); U32(14, 40); U32(18, uint32_t(W)); U32(22, uint32_t(-H)); Hd[26] = 1; Hd[28] = 32; U32(34, Size);
			std::fwrite(Hd, 1, 54, F); std::fwrite(Px.data(), 1, Px.size(), F); std::fclose(F);
			return true;
		}
	};

	struct FTri { V3 P[3]; double C[3]; };

	V3 Cross(const V3& A, const V3& B) { return V3(A.Y * B.Z - A.Z * B.Y, A.Z * B.X - A.X * B.Z, A.X * B.Y - A.Y * B.X); }

	/** An oriented box as twelve triangles. Pitch and yaw in degrees, as an Unreal rotator. */
	void AddBox(std::vector<FTri>& Out, const V3& C, const V3& S, double Pitch, double Yaw, const double* Col)
	{
		const double Cp = std::cos(Pitch * RDCab::Pi / 180), Sp = std::sin(Pitch * RDCab::Pi / 180), Cy = std::cos(Yaw * RDCab::Pi / 180), Sy = std::sin(Yaw * RDCab::Pi / 180);
		const V3 Ax(Cp * Cy, Cp * Sy, Sp), Ay(-Sy, Cy, 0), Az(-Sp * Cy, -Sp * Sy, Cp);
		V3 V[8];
		for (int I = 0; I < 8; ++I)
			V[I] = C + Ax * ((I & 1 ? 0.5 : -0.5) * S.X) + Ay * ((I & 2 ? 0.5 : -0.5) * S.Y) + Az * ((I & 4 ? 0.5 : -0.5) * S.Z);
		static const int F[6][4] = { {0,1,3,2}, {4,6,7,5}, {0,4,5,1}, {2,3,7,6}, {0,2,6,4}, {1,5,7,3} };
		for (const int* Q : F)
			for (int K = 0; K < 2; ++K)
			{
				FTri T;
				T.P[0] = V[Q[0]]; T.P[1] = V[Q[K + 1]]; T.P[2] = V[Q[K + 2]];
				for (int J = 0; J < 3; ++J) T.C[J] = Col[J];
				Out.push_back(T);
			}
	}

	struct FCamera
	{
		V3 Eye;
		double Yaw = 0, Pitch = 0; // radians, relative to the torso
		/** World to view: X forward, Y right, Z up. */
		V3 ToView(const V3& P) const
		{
			const V3 D = P - Eye;
			const double Cy = std::cos(Yaw), Sy = std::sin(Yaw), Cp = std::cos(Pitch), Sp = std::sin(Pitch);
			const double X1 = D.X * Cy + D.Y * Sy, Y1 = -D.X * Sy + D.Y * Cy;
			return V3(X1 * Cp + D.Z * Sp, Y1, -X1 * Sp + D.Z * Cp);
		}
	};

	void Raster(FImage& Img, int Ox, int Oy, int Tw, int Th, const V3 Vp[3], const double* Col)
	{
		// clip against the near plane
		const double Near = 0.06;
		std::vector<V3> In(Vp, Vp + 3), Poly;
		for (size_t I = 0; I < In.size(); ++I)
		{
			const V3& A = In[I]; const V3& B = In[(I + 1) % In.size()];
			const bool Ia = A.X >= Near, Ib = B.X >= Near;
			if (Ia) Poly.push_back(A);
			if (Ia != Ib) { const double T = (Near - A.X) / (B.X - A.X); Poly.push_back(A + (B - A) * T); }
		}
		if (Poly.size() < 3) return;
		const V3 Nrm = Cross(Vp[1] - Vp[0], Vp[2] - Vp[0]);
		const double Ln = RDCab::Len(Nrm);
		// light from above and a little from behind the pilot's left shoulder; the inside of the cabin stays dim
		const double Lit = Ln > 1e-12 ? 0.55 + 0.45 * std::fabs((Nrm.Z * 0.8 + Nrm.Y * -0.3 + Nrm.X * -0.5) / Ln) : 1.0;
		std::vector<double> Sx(Poly.size()), Sy(Poly.size()), Iz(Poly.size());
		for (size_t I = 0; I < Poly.size(); ++I)
		{
			Sx[I] = (Poly[I].Y / (Poly[I].X * RDCab::TanH) * 0.5 + 0.5) * Tw;
			Sy[I] = (0.5 - Poly[I].Z / (Poly[I].X * RDCab::TanV) * 0.5) * Th;
			Iz[I] = 1.0 / Poly[I].X;
		}
		for (size_t K = 1; K + 1 < Poly.size(); ++K)
		{
			const size_t Id[3] = { 0, K, K + 1 };
			double MinX = 1e9, MaxX = -1e9, MinY = 1e9, MaxY = -1e9;
			for (size_t J : Id) { MinX = std::min(MinX, Sx[J]); MaxX = std::max(MaxX, Sx[J]); MinY = std::min(MinY, Sy[J]); MaxY = std::max(MaxY, Sy[J]); }
			const int X0 = std::max(0, int(std::floor(MinX))), X1 = std::min(Tw - 1, int(std::ceil(MaxX)));
			const int Y0 = std::max(0, int(std::floor(MinY))), Y1 = std::min(Th - 1, int(std::ceil(MaxY)));
			const double Ax = Sx[Id[0]], Ay = Sy[Id[0]], Bx = Sx[Id[1]], By = Sy[Id[1]], Cx = Sx[Id[2]], Cy = Sy[Id[2]];
			const double Area = (Bx - Ax) * (Cy - Ay) - (By - Ay) * (Cx - Ax);
			if (std::fabs(Area) < 1e-9) continue;
			for (int Y = Y0; Y <= Y1; ++Y)
				for (int X = X0; X <= X1; ++X)
				{
					const double Px = X + 0.5, Py = Y + 0.5;
					const double W0 = ((Bx - Px) * (Cy - Py) - (By - Py) * (Cx - Px)) / Area;
					const double W1 = ((Cx - Px) * (Ay - Py) - (Cy - Py) * (Ax - Px)) / Area;
					const double W2 = 1.0 - W0 - W1;
					if (W0 < 0 || W1 < 0 || W2 < 0) continue;
					const double Z = 1.0 / (W0 * Iz[Id[0]] + W1 * Iz[Id[1]] + W2 * Iz[Id[2]]);
					float& Dp = Img.Depth[size_t(Oy + Y) * Img.W + Ox + X];
					if (Z >= Dp) continue;
					Dp = float(Z);
					const double Fog = std::min(1.0, Z / 400.0);
					const double Out[3] = { Col[0] * Lit * (1 - Fog) + 0.62 * Fog, Col[1] * Lit * (1 - Fog) + 0.70 * Fog, Col[2] * Lit * (1 - Fog) + 0.80 * Fog };
					Img.Put(Ox + X, Oy + Y, Out);
				}
		}
	}

	struct FRobot
	{
		std::string Name, Chassis, Legs;
		std::map<std::string, std::string> Guns; // slot -> weapon id
	};

	double FrontOf(const std::string& Kind) // RobotPawn.cpp BuildWeapon: where the muzzle sits on the gun art (m, before scale)
	{
		if (Kind == "rocket") return 0.98;
		if (Kind == "shell") return 1.83;
		if (Kind == "rail") return 2.0;
		if (Kind == "flame") return 1.29;
		if (Kind == "beam" || Kind == "plasma" || Kind == "arc") return 1.32;
		return 1.75;
	}
}

int main(int Argc, char** Argv)
{
	if (Argc < 3) { std::printf("preview <RobotDuelData.json> <out.bmp> [yaw degrees] [pitch degrees] [damage]\n"); return 2; }
	const double LookYaw = Argc > 3 ? std::atof(Argv[3]) : 0.0, LookPitch = Argc > 4 ? std::atof(Argv[4]) : 0.0;
	const bool bDamage = Argc > 5 && std::string(Argv[5]) == "damage";
	std::string Text;
	if (FILE* F = std::fopen(Argv[1], "rb"))
	{
		char Buf[65536];
		size_t N;
		while ((N = std::fread(Buf, 1, sizeof(Buf), F)) > 0) Text.append(Buf, N);
		std::fclose(F);
	}
	if (Text.empty()) { std::printf("cannot read %s\n", Argv[1]); return 1; }
	JParser Parser{ Text };
	const JVal Data = Parser.Value();
	const JVal* Chassis = Data.Get("chassis"); const JVal* Legs = Data.Get("legs"); const JVal* Weapons = Data.Get("weapons"); const JVal* Presets = Data.Get("presets");
	if (!Chassis || !Legs || !Weapons || !Presets) { std::printf("the data file has no chassis, legs, weapons or presets\n"); return 1; }

	// one robot per frame: the first preset that uses it
	std::vector<FRobot> Robots;
	for (const auto& Ch : Chassis->O)
		for (const JVal& P : Presets->A)
		{
			const JVal* Lo = P.Get("loadout");
			if (!Lo || Lo->String("chassis") != Ch.first) continue;
			FRobot R; R.Name = P.String("name"); R.Chassis = Ch.first; R.Legs = Lo->String("legs");
			if (const JVal* W = Lo->Get("weapons")) for (const auto& G : W->O) R.Guns[G.first] = G.second.S;
			Robots.push_back(R);
			break;
		}
	// a frame no preset uses still gets a picture: two machine guns on walker legs
	for (const auto& Ch : Chassis->O)
		if (std::none_of(Robots.begin(), Robots.end(), [&](const FRobot& R) { return R.Chassis == Ch.first; }))
		{
			FRobot R; R.Name = Ch.first; R.Chassis = Ch.first; R.Legs = "walker"; R.Guns["armL"] = "mg"; R.Guns["armR"] = "mg";
			Robots.push_back(R);
		}

	const int Tw = 640, Th = 360, Pad = 6, Cols = 3, Rows = int(Robots.size() + Cols - 1) / Cols;
	FImage Img(Cols * (Tw + Pad) + Pad, Rows * (Th + Pad) + Pad);
	for (size_t I = 0; I < Img.Px.size(); I += 4) { Img.Px[I] = 24; Img.Px[I + 1] = 20; Img.Px[I + 2] = 16; }
	int Bad = 0;

	for (size_t Ri = 0; Ri < Robots.size(); ++Ri)
	{
		const FRobot& R = Robots[Ri];
		const JVal& Ch = *Chassis->Get(R.Chassis.c_str());
		const JVal* Size = Ch.Get("size");
		const JVal* Lg = Legs->Get(R.Legs.c_str());
		const double W = Size ? Size->Number("w", 2) : 2, H = Size ? Size->Number("h", 2) : 2, D = Size ? Size->Number("d", 2) : 2;
		const double As = Ch.Number("armScale", 1), Hip = Ch.Number("hip", 2.4) * (Lg ? Lg->Number("hipMult", 1) : 1);
		const bool bSculpted = RDCore::IsSculpted(R.Chassis);
		std::unique_ptr<RDCore::Model> Model;
		if (bSculpted) Model.reset(new RDCore::Model(RDCore::Build(R.Chassis)));

		// arm pivots, gun mounts and muzzles, as RobotPawn.cpp / RobotCoreArt.cpp place them (torso space, right side; left mirrored)
		V3 Pivot(0, W * 0.5 + 0.4 * As, H * 0.6), Mount = Pivot + V3(0.45 * As, 0, -0.1 * As), Shoulder(D * 0.05, W * 0.3, H + 0.35);
		double GunScale = std::max(0.75, As);
		if (bSculpted)
		{
			Pivot = V3(Model->ArmPivot.X, Model->ArmPivot.Y, Model->ArmPivot.Z);
			Mount = Pivot + V3(Model->ArmMount.X, Model->ArmMount.Y, Model->ArmMount.Z);
			Shoulder = V3(Model->ShoulderMount.X, Model->ShoulderMount.Y, Model->ShoulderMount.Z);
			GunScale = Model->GunScale;
		}
		struct FGun { V3 Mount; double Front, Scale; bool bArm; };
		std::vector<FGun> Guns;
		RDCab::Frame Frame;
		Frame.Chassis = R.Chassis; Frame.Style = Ch.String("cockpitStyle"); Frame.W = W; Frame.H = H; Frame.D = D;
		for (const auto& G : R.Guns)
		{
			const JVal* Wd = Weapons->Get(G.second.c_str());
			const double Front = FrontOf(Wd ? Wd->String("kind") : std::string()) + 0.05;
			const bool bLeft = G.first.back() == 'L', bArm = G.first.compare(0, 3, "arm") == 0;
			V3 M = bArm ? Mount : Shoulder;
			if (bLeft) M.Y = -M.Y;
			const double Sc = bArm ? GunScale : 1.0;
			Guns.push_back({ M, Front, Sc, bArm });
			if (bArm) Frame.ArmMuzzles.push_back(M + V3(Front * Sc, 0, 0));
		}
		const RDCab::Fit Fit = RDCab::MakeFit(Frame);
		const std::vector<RDCab::Piece> Cabin = RDCab::MakeCabin(Fit);

		// checks the automation test also makes
		std::string Note;
		for (const V3& M : Frame.ArmMuzzles)
		{
			double U = 0, V = 0;
			const bool bSeen = RDCab::Screen(Fit.Eye, M, U, V) && std::fabs(U) < 0.95 && std::fabs(V) < 0.95 && !RDCab::Blocked(Cabin, V3(), M - Fit.Eye);
			char Buf[96]; std::snprintf(Buf, sizeof(Buf), " gun(%.2f,%.2f)%s", U, V, bSeen ? "" : " HIDDEN");
			Note += Buf;
			if (!bSeen) ++Bad;
		}
		const double Cover = RDCab::Covered(Cabin);
		std::printf("%-10s %-15s eye(%.2f, %.2f) of body %.1f x %.1f x %.1f  cover %.0f%% %s\n", R.Chassis.c_str(), RDCab::StyleName(Fit.Style), Fit.Eye.X, Fit.Eye.Z, D, W, H, Cover * 100, Note.c_str());

		// ---- scene, in torso space
		std::vector<FTri> World, Inside;
		const double Frm[3] = { 0.085, 0.092, 0.105 }, Pnl[3] = { 0.19, 0.20, 0.23 }, Pnt[3] = { 0.16, 0.34, 0.60 }, Lmp[3] = { 0.50, 0.90, 1.0 };
		const double Gun[3] = { 0.26, 0.28, 0.31 }, Arm[3] = { 0.20, 0.42, 0.72 }, Foe[3] = { 0.70, 0.26, 0.20 };
		const double Dark[3] = { 0.05, 0.05, 0.06 }, Red[3] = { 1.0, 0.16, 0.10 }, Crk[3] = { 0.86, 0.90, 0.94 };
		const int HitFrom = RDCab::LampHit0 + RDCab::HitSegment(1.0, -1.0); // ahead on the left
		for (const RDCab::Piece& P : Cabin)
			AddBox(Inside, P.Loc, P.Size, P.Pitch, P.Yaw, P.Mat == RDCab::EMat::Panel ? Pnl : P.Mat == RDCab::EMat::Paint ? Pnt
				: P.Mat != RDCab::EMat::Lamp ? Frm : P.Lamp < RDCab::LampHit0 ? Lmp : bDamage && P.Lamp == HitFrom ? Red : Dark);
		if (bDamage)
		{
			const double Hits[3][3] = { { -0.42, 0.22, 0.12 }, { 0.30, -0.05, 0.22 }, { 0.05, 0.38, 0.34 } }; // U, V, reach
			for (int K = 0; K < 3; ++K)
				for (const RDCab::Piece& P : RDCab::MakeCrack(Fit, Hits[K][0], Hits[K][1], Hits[K][2], unsigned(Ri * 7 + K + 1)))
					AddBox(Inside, P.Loc, P.Size, P.Pitch, P.Yaw, Crk);
		}
		for (const FGun& G : Guns)
		{
			AddBox(World, G.Mount + V3(G.Front * G.Scale * 0.5, 0, 0), V3(G.Front * G.Scale, 0.30 * G.Scale, 0.32 * G.Scale), 0, 0, Gun);
			AddBox(World, G.Mount + V3(G.Front * G.Scale - 0.04, 0, 0), V3(0.08, 0.34 * G.Scale, 0.36 * G.Scale), 0, 0, Pnl);
		}
		if (bSculpted)
		{
			for (const RDCore::Piece& P : Model->Pieces)
				if (P.Zone == RDCore::EZone::Arm)
					for (int Side = 0; Side < 2; ++Side)
						for (const RDCore::Tri& T : P.K.T)
						{
							FTri Out;
							for (int J = 0; J < 3; ++J)
							{
								const V3 L(T.P[J].X + P.Loc.X, T.P[J].Y + P.Loc.Y, T.P[J].Z + P.Loc.Z);
								Out.P[J] = V3(Pivot.X + L.X, (Pivot.Y + L.Y) * (Side ? 1 : -1), Pivot.Z + L.Z);
								Out.C[J] = Arm[J];
							}
							World.push_back(Out);
						}
		}
		else
			for (double S : { -1.0, 1.0 })
				AddBox(World, V3(Pivot.X, S * Pivot.Y, Pivot.Z), V3(0.9 * As, 0.6 * As, 1.0 * As), 0, 0, Arm);
		const double GroundZ = -Hip;
		for (int Gx = -6; Gx < 40; ++Gx)
			for (int Gy = -20; Gy < 20; ++Gy)
			{
				const double Shade = ((Gx + Gy) & 1) ? 0.33 : 0.38;
				const double Col[3] = { Shade * 0.95, Shade, Shade * 0.80 };
				AddBox(World, V3(Gx * 5 + 2.5, Gy * 5 + 2.5, GroundZ - 0.05), V3(5, 5, 0.1), 0, 0, Col);
			}
		AddBox(World, V3(60, 0, GroundZ + 3.0), V3(2.5, 3.0, 6.0), 0, 0, Foe);
		AddBox(World, V3(25, -9, GroundZ + 2.0), V3(4, 4, 4), 0, 0, Pnl);

		// ---- draw: sky, world, then the cabin pitched with the view
		const int Ox = Pad + int(Ri % Cols) * (Tw + Pad), Oy = Pad + int(Ri / Cols) * (Th + Pad);
		for (int Y = 0; Y < Th; ++Y)
			for (int X = 0; X < Tw; ++X)
			{
				const double T = double(Y) / Th;
				const double Sky[3] = { 0.42 + 0.25 * T, 0.56 + 0.20 * T, 0.78 + 0.08 * T };
				Img.Put(Ox + X, Oy + Y, Sky);
			}
		FCamera Cam;
		Cam.Eye = Fit.Eye; Cam.Yaw = LookYaw * RDCab::Pi / 180; Cam.Pitch = LookPitch * RDCab::Pi / 180;
		for (const FTri& T : World)
		{
			const V3 Vp[3] = { Cam.ToView(T.P[0]), Cam.ToView(T.P[1]), Cam.ToView(T.P[2]) };
			Raster(Img, Ox, Oy, Tw, Th, Vp, T.C);
		}
		FCamera In; In.Yaw = Cam.Yaw; // the cabin turns with the torso and tilts with the view
		for (const FTri& T : Inside)
		{
			const V3 Vp[3] = { In.ToView(T.P[0]), In.ToView(T.P[1]), In.ToView(T.P[2]) };
			Raster(Img, Ox, Oy, Tw, Th, Vp, T.C);
		}
		// crosshair
		const double White[3] = { 1, 1, 1 };
		for (int K = -7; K <= 7; ++K) if (std::abs(K) > 2) { Img.Put(Ox + Tw / 2 + K, Oy + Th / 2, White); Img.Put(Ox + Tw / 2, Oy + Th / 2 + K, White); }
	}
	if (!Img.Save(Argv[2])) { std::printf("cannot write %s\n", Argv[2]); return 1; }
	std::printf("%d robots drawn to %s%s\n", int(Robots.size()), Argv[2], Bad ? "; some gun ends are hidden" : "; every arm gun ends in view");
	return Bad ? 3 : 0;
}
