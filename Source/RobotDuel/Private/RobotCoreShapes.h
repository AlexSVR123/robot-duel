// Sculpted robot cores: a small hard-surface modelling kit and three hand-designed frames
// (Corvid striker, Anvil assault, Heron marksman).
//
// Plain C++ (std only, no engine types) on purpose: the same code is compiled outside Unreal to
// render preview images of the designs. RobotCoreArt.cpp turns each piece into a runtime UStaticMesh.
//
// Space: metres, X forward, Y right, Z up, origin at the torso pivot (hip height, torso centre).
// Arm pieces are in arm space: origin at the shoulder pivot of the RIGHT arm; the left arm is mirrored.
#pragma once

#include <vector>
#include <string>
#include <cmath>
#include <algorithm>
#include <utility>

namespace RDCore
{
	// ------------------------------------------------------------------ math

	struct V3
	{
		double X = 0, Y = 0, Z = 0;
		V3() {}
		V3(double InX, double InY, double InZ) : X(InX), Y(InY), Z(InZ) {}
	};
	inline V3 operator+(const V3& A, const V3& B) { return V3(A.X + B.X, A.Y + B.Y, A.Z + B.Z); }
	inline V3 operator-(const V3& A, const V3& B) { return V3(A.X - B.X, A.Y - B.Y, A.Z - B.Z); }
	inline V3 operator-(const V3& A) { return V3(-A.X, -A.Y, -A.Z); }
	inline V3 operator*(const V3& A, double S) { return V3(A.X * S, A.Y * S, A.Z * S); }
	inline V3 operator*(double S, const V3& A) { return V3(A.X * S, A.Y * S, A.Z * S); }
	inline V3 operator/(const V3& A, double S) { return V3(A.X / S, A.Y / S, A.Z / S); }
	inline double Dot(const V3& A, const V3& B) { return A.X * B.X + A.Y * B.Y + A.Z * B.Z; }
	inline V3 Cross(const V3& A, const V3& B) { return V3(A.Y * B.Z - A.Z * B.Y, A.Z * B.X - A.X * B.Z, A.X * B.Y - A.Y * B.X); }
	inline double Len(const V3& A) { return std::sqrt(Dot(A, A)); }
	inline V3 Norm(const V3& A) { const double L = Len(A); return L > 1e-12 ? A / L : V3(0, 0, 1); }
	inline V3 Lerp(const V3& A, const V3& B, double T) { return A + (B - A) * T; }
	inline V3 MirY(const V3& A) { return V3(A.X, -A.Y, A.Z); }
	constexpr double RdDeg = 3.14159265358979323846 / 180.0;
	constexpr double RdTau = 6.28318530717958647692;

	/** A placement: origin plus three orthonormal axes. Shapes are authored in a frame's local space. */
	struct Frame
	{
		V3 O, AX = V3(1, 0, 0), AY = V3(0, 1, 0), AZ = V3(0, 0, 1);
		V3 P(const V3& L) const { return O + AX * L.X + AY * L.Y + AZ * L.Z; }
		V3 D(const V3& L) const { return AX * L.X + AY * L.Y + AZ * L.Z; }
		Frame operator*(const Frame& C) const { Frame F; F.O = P(C.O); F.AX = D(C.AX); F.AY = D(C.AY); F.AZ = D(C.AZ); return F; }
		static Frame At(const V3& Origin) { Frame F; F.O = Origin; return F; }
		static Frame At(double InX, double InY, double InZ) { return At(V3(InX, InY, InZ)); }
		/** About Z, +X turns toward +Y. */
		static Frame Yaw(double Deg) { const double C = std::cos(Deg * RdDeg), S = std::sin(Deg * RdDeg); Frame F; F.AX = V3(C, S, 0); F.AY = V3(-S, C, 0); return F; }
		/** About Y, +X tips up toward +Z (nose up). */
		static Frame Pitch(double Deg) { const double C = std::cos(Deg * RdDeg), S = std::sin(Deg * RdDeg); Frame F; F.AX = V3(C, 0, S); F.AZ = V3(-S, 0, C); return F; }
		/** About X, +Y tips up toward +Z. */
		static Frame Roll(double Deg) { const double C = std::cos(Deg * RdDeg), S = std::sin(Deg * RdDeg); Frame F; F.AY = V3(0, C, S); F.AZ = V3(0, -S, C); return F; }
		/** X along Dir, Z as close to UpHint as possible. */
		static Frame Look(const V3& Origin, const V3& Dir, const V3& UpHint)
		{
			Frame F; F.O = Origin; F.AX = Norm(Dir);
			V3 Up = UpHint;
			if (std::fabs(Dot(Norm(Up), F.AX)) > 0.97) Up = std::fabs(F.AX.Z) > 0.9 ? V3(1, 0, 0) : V3(0, 0, 1);
			F.AY = Norm(Cross(Up, F.AX));
			F.AZ = Cross(F.AX, F.AY);
			return F;
		}
	};

	struct Tri { V3 P[3]; V3 N[3]; };
	using Ring = std::vector<V3>;

	/** Chamfered cross-section at X: half width W, bottom ZB, top ZT, chamfers CB / CT, a raised top ridge and a lowered keel. */
	inline Ring Sec(double InX, double W, double ZB, double ZT, double CB, double CT, double Ridge = 0, double Keel = 0, double Y0 = 0)
	{
		const double Hh = (ZT - ZB) * 0.48;
		CB = (std::max)(1e-4, (std::min)(CB, (std::min)(W * 0.95, Hh)));
		CT = (std::max)(1e-4, (std::min)(CT, (std::min)(W * 0.95, Hh)));
		return {
			V3(InX, Y0, ZT + Ridge), V3(InX, Y0 + W - CT, ZT), V3(InX, Y0 + W, ZT - CT), V3(InX, Y0 + W, ZB + CB), V3(InX, Y0 + W - CB, ZB),
			V3(InX, Y0, ZB - Keel), V3(InX, Y0 - W + CB, ZB), V3(InX, Y0 - W, ZB + CB), V3(InX, Y0 - W, ZT - CT), V3(InX, Y0 - W + CT, ZT) };
	}

	/** Like Sec, but the top half width WT and bottom half width WB differ: broad shoulders over a narrow waist. */
	inline Ring SecT(double InX, double WT, double WB, double ZB, double ZT, double CB, double CT, double Ridge = 0, double Keel = 0)
	{
		const double Hh = (ZT - ZB) * 0.48;
		CB = (std::max)(1e-4, (std::min)(CB, (std::min)(WB * 0.95, Hh)));
		CT = (std::max)(1e-4, (std::min)(CT, (std::min)(WT * 0.95, Hh)));
		return {
			V3(InX, 0, ZT + Ridge), V3(InX, WT - CT, ZT), V3(InX, WT, ZT - CT), V3(InX, WB, ZB + CB), V3(InX, WB - CB, ZB),
			V3(InX, 0, ZB - Keel), V3(InX, -WB + CB, ZB), V3(InX, -WB, ZB + CB), V3(InX, -WT, ZT - CT), V3(InX, -WT + CT, ZT) };
	}

	/** Rounded (superellipse) cross-section at X. E = 2 is an ellipse, higher is boxier. Bulge lifts the top centre. */
	inline Ring SecE(double InX, double W, double ZB, double ZT, double E = 3.0, int N = 20, double Y0 = 0, double Bulge = 0)
	{
		Ring R;
		const double Zc = (ZB + ZT) * 0.5, Hz = (ZT - ZB) * 0.5;
		for (int I = 0; I < N; ++I)
		{
			const double A = RdTau * 0.25 - RdTau * double(I) / double(N);
			const double C = std::cos(A), S = std::sin(A);
			const double Cy = (C < 0 ? -1.0 : 1.0) * std::pow(std::fabs(C), 2.0 / E);
			const double Sz = (S < 0 ? -1.0 : 1.0) * std::pow(std::fabs(S), 2.0 / E);
			const double Lift = S > 0 ? Bulge * std::pow(std::fabs(C) < 1 ? 1 - std::fabs(Cy) : 0.0, 1.5) : 0.0;
			R.push_back(V3(InX, Y0 + W * Cy, Zc + Hz * Sz + Lift));
		}
		return R;
	}

	// ------------------------------------------------------------------ kit: a bag of triangles

	struct Kit
	{
		std::vector<Tri> T;
		/** Axis-aligned boxes (min, max) for hit collision, one per solid shape. */
		std::vector<std::pair<V3, V3>> Boxes;
		/** Placement of the next shapes. */
		Frame F;
		/** Small greebles skip collision. */
		bool bCollide = true;

		size_t Mark() const { return T.size(); }
		void Seal(size_t From)
		{
			if (!bCollide || From >= T.size()) return;
			V3 Lo(1e9, 1e9, 1e9), Hi(-1e9, -1e9, -1e9);
			for (size_t I = From; I < T.size(); ++I)
				for (const V3& P : T[I].P)
				{
					Lo = V3((std::min)(Lo.X, P.X), (std::min)(Lo.Y, P.Y), (std::min)(Lo.Z, P.Z));
					Hi = V3((std::max)(Hi.X, P.X), (std::max)(Hi.Y, P.Y), (std::max)(Hi.Z, P.Z));
				}
			Boxes.push_back(std::make_pair(Lo, Hi));
		}
		void Append(const Kit& O)
		{
			T.insert(T.end(), O.T.begin(), O.T.end());
			Boxes.insert(Boxes.end(), O.Boxes.begin(), O.Boxes.end());
		}
		Kit Mirrored() const
		{
			Kit K;
			for (const Tri& Tr : T) { Tri M; for (int I = 0; I < 3; ++I) { M.P[I] = MirY(Tr.P[I]); M.N[I] = MirY(Tr.N[I]); } K.T.push_back(M); }
			for (const std::pair<V3, V3>& B : Boxes) K.Boxes.push_back(std::make_pair(V3(B.first.X, -B.second.Y, B.first.Z), V3(B.second.X, -B.first.Y, B.second.Z)));
			return K;
		}

		void Emit(const V3& A, const V3& B, const V3& C, const V3& NA, const V3& NB, const V3& NC)
		{
			Tri Tr; Tr.P[0] = A; Tr.P[1] = B; Tr.P[2] = C; Tr.N[0] = NA; Tr.N[1] = NB; Tr.N[2] = NC;
			T.push_back(Tr);
		}
		/** Flat quad (points already in kit space); the normal faces away from Inside. */
		void Face(const V3& A, const V3& B, const V3& C, const V3& D, const V3& Inside)
		{
			V3 N = Cross(C - A, D - B);
			const double L = Len(N);
			if (L < 1e-10) return;
			N = N / L;
			if (Dot(N, (A + B + C + D) * 0.25 - Inside) < 0) N = -N;
			Emit(A, B, C, N, N, N);
			Emit(A, C, D, N, N, N);
		}
		void FaceS(const V3& A, const V3& B, const V3& C, const V3& D, const V3& NA, const V3& NB, const V3& NC, const V3& ND)
		{
			if (Len(Cross(C - A, D - B)) < 1e-10) return;
			Emit(A, B, C, NA, NB, NC);
			Emit(A, C, D, NA, NC, ND);
		}
		static V3 Centroid(const Ring& R) { V3 C; for (const V3& P : R) C = C + P; return R.empty() ? C : C / double(R.size()); }
		void Cap(const Ring& R, const V3& Inside)
		{
			const V3 C = Centroid(R);
			V3 N;
			for (size_t I = 0; I < R.size(); ++I) N = N + Cross(R[I] - C, R[(I + 1) % R.size()] - C);
			if (Len(N) < 1e-12) return;
			N = Norm(N);
			if (Dot(N, C - Inside) < 0) N = -N;
			for (size_t I = 0; I < R.size(); ++I) Emit(C, R[I], R[(I + 1) % R.size()], N, N, N);
		}

		/** Skin a series of rings (same point count). Smooth = round shading (normals point away from each ring's centre). */
		void Loft(const std::vector<Ring>& InRings, bool bCapA, bool bCapB, bool bSmooth = false)
		{
			if (InRings.size() < 2) return;
			const size_t M0 = Mark();
			std::vector<Ring> R;
			for (const Ring& In : InRings) { Ring W; for (const V3& P : In) W.push_back(F.P(P)); R.push_back(W); }
			for (size_t K = 0; K + 1 < R.size(); ++K)
			{
				const V3 CA = Centroid(R[K]), CB = Centroid(R[K + 1]), Mid = (CA + CB) * 0.5;
				const V3 Axis = Norm(CB - CA);
				const size_t N = R[K].size();
				for (size_t I = 0; I < N; ++I)
				{
					const size_t J = (I + 1) % N;
					const V3 &A = R[K][I], &B = R[K][J], &C = R[K + 1][J], &D = R[K + 1][I];
					if (!bSmooth) { Face(A, B, C, D, Mid); continue; }
					auto Radial = [&Axis](const V3& P, const V3& Cen) { const V3 Dv = P - Cen; return Norm(Dv - Axis * Dot(Dv, Axis)); };
					FaceS(A, B, C, D, Radial(A, CA), Radial(B, CA), Radial(C, CB), Radial(D, CB));
				}
			}
			if (bCapA) Cap(R.front(), Centroid(R[1]));
			if (bCapB) Cap(R.back(), Centroid(R[R.size() - 2]));
			Seal(M0);
		}

		/** Chamfered box at C with half extents H. The +X end can taper (FW, FH) and shift up (FDZ): wedges, armour slabs. */
		void Block(const V3& C, const V3& H, double Bev, double FW = 1, double FH = 1, double FDZ = 0)
		{
			Bev = (std::min)(Bev, (std::min)(H.X, (std::min)(H.Y, H.Z)) * 0.9);
			auto S = [&](double Dx, double Inset, double Tt)
			{
				const double Sw = 1 + (FW - 1) * Tt, Sh = 1 + (FH - 1) * Tt, Dz = FDZ * Tt;
				const double W = H.Y * Sw - Inset, Hz = H.Z * Sh - Inset;
				return Sec(C.X + Dx, W, C.Z + Dz - Hz, C.Z + Dz + Hz, (std::max)(1e-4, Bev - Inset), (std::max)(1e-4, Bev - Inset), 0, 0, C.Y);
			};
			const double Tb = Bev / (2 * H.X);
			Loft({ S(-H.X, Bev, 0), S(-H.X + Bev, 0, Tb), S(H.X - Bev, 0, 1 - Tb), S(H.X, Bev, 1) }, true, true);
		}

		/** Round bar from A to B (radii RA, RB). */
		void Tube(const V3& A, const V3& B, double RA, double RB, int Sides = 12, bool bCaps = true, bool bSmooth = true)
		{
			const V3 Ax = B - A;
			const double L = Len(Ax);
			if (L < 1e-6) return;
			const Frame Save = F;
			F = Save * Frame::Look(A, Ax, V3(0, 0, 1));
			Ring R0, R1;
			for (int I = 0; I < Sides; ++I)
			{
				const double An = RdTau * double(I) / double(Sides) + RdTau * 0.5 / double(Sides);
				R0.push_back(V3(0, RA * std::cos(An), RA * std::sin(An)));
				R1.push_back(V3(L, RB * std::cos(An), RB * std::sin(An)));
			}
			Loft({ R0, R1 }, bCaps, bCaps, bSmooth);
			F = Save;
		}

		/** Smooth ellipsoid at C with radii R (lens domes, joint balls). */
		void Ellipsoid(const V3& C, const V3& R, int Seg = 14, int Bands = 8)
		{
			const size_t M0 = Mark();
			auto Pt = [&](int I, int J, V3& OutN)
			{
				const double U = 3.14159265358979 * double(I) / double(Bands), Vv = RdTau * double(J) / double(Seg);
				const V3 L(R.X * std::cos(U), R.Y * std::sin(U) * std::cos(Vv), R.Z * std::sin(U) * std::sin(Vv));
				OutN = Norm(F.D(Norm(V3(L.X / (R.X * R.X), L.Y / (R.Y * R.Y), L.Z / (R.Z * R.Z)))));
				return F.P(C + L);
			};
			for (int I = 0; I < Bands; ++I)
				for (int J = 0; J < Seg; ++J)
				{
					V3 NA, NB, NC, ND;
					const V3 A = Pt(I, J, NA), B = Pt(I, J + 1, NB), Cc = Pt(I + 1, J + 1, NC), D = Pt(I + 1, J, ND);
					Emit(A, B, Cc, NA, NB, NC);
					Emit(A, Cc, D, NA, NC, ND);
				}
			Seal(M0);
		}

		/** A flat polygon in the local XZ plane, thickness from Y0 to Y1, edges bevelled (fins, blades, crests). */
		void Fin(const std::vector<std::pair<double, double>>& XZ, double Y0, double Y1, double Bev)
		{
			double Cx = 0, Cz = 0, Rad = 0;
			for (const std::pair<double, double>& P : XZ) { Cx += P.first; Cz += P.second; }
			Cx /= double(XZ.size()); Cz /= double(XZ.size());
			for (const std::pair<double, double>& P : XZ) Rad += std::sqrt((P.first - Cx) * (P.first - Cx) + (P.second - Cz) * (P.second - Cz));
			Rad /= double(XZ.size());
			const double K = Rad > 1e-6 ? Bev / Rad : 0;
			Bev = (std::min)(Bev, (Y1 - Y0) * 0.45);
			auto R = [&](double Y, double Inset)
			{
				Ring Out;
				for (const std::pair<double, double>& P : XZ) Out.push_back(V3(Cx + (P.first - Cx) * (1 - Inset), Y, Cz + (P.second - Cz) * (1 - Inset)));
				return Out;
			};
			Loft({ R(Y0, K), R(Y0 + Bev, 0), R(Y1 - Bev, 0), R(Y1, K) }, true, true);
		}

		/** Hydraulic line through points. */
		void Hose(const std::vector<V3>& Pts, double R, int Sides = 8)
		{
			const bool bWas = bCollide; bCollide = false;
			for (size_t I = 0; I + 1 < Pts.size(); ++I)
			{
				const V3 D = Norm(Pts[I + 1] - Pts[I]) * (R * 0.6);
				Tube(Pts[I] - (I ? D : V3()), Pts[I + 1] + D, R, R, Sides, I == 0 || I + 2 == Pts.size(), true);
			}
			bCollide = bWas;
		}

		/** Nearest hit of a ray (kit space) on this kit's triangles. */
		bool Ray(const V3& O, const V3& Dir, V3& OutP, V3& OutN) const
		{
			double Best = 1e18;
			const V3 D = Norm(Dir);
			for (const Tri& Tr : T)
			{
				const V3 E1 = Tr.P[1] - Tr.P[0], E2 = Tr.P[2] - Tr.P[0];
				const V3 Pv = Cross(D, E2);
				const double Det = Dot(E1, Pv);
				if (std::fabs(Det) < 1e-12) continue;
				const double Inv = 1.0 / Det;
				const V3 Tv = O - Tr.P[0];
				const double U = Dot(Tv, Pv) * Inv;
				if (U < 0 || U > 1) continue;
				const V3 Q = Cross(Tv, E1);
				const double Vv = Dot(D, Q) * Inv;
				if (Vv < 0 || U + Vv > 1) continue;
				const double Dist = Dot(E2, Q) * Inv;
				if (Dist > 1e-5 && Dist < Best)
				{
					Best = Dist;
					OutP = O + D * Dist;
					V3 N = Norm(Cross(E1, E2));
					if (Dot(N, D) > 0) N = -N;
					OutN = N;
				}
			}
			return Best < 1e17;
		}
	};

	// ------------------------------------------------------------------ model

	enum class EZone { Torso, Cockpit, Arm };
	/** Paint = team colour armour, Dark = under-structure, Steel = joints / pistons, Accent = markings, Glow = lights, Glass = canopy, Plate = breakable armour tile. */
	enum class ELayer { Paint, Dark, Steel, Accent, Glow, Glass, Plate };

	struct Piece
	{
		std::string Key;
		EZone Zone = EZone::Torso;
		ELayer Layer = ELayer::Paint;
		bool bFront = false;
		/** Component location (parent space). The kit is in parent space too; the baker subtracts Loc. */
		V3 Loc;
		Kit K;
	};

	struct Model
	{
		std::string Id;
		/** Torso pieces (Torso and Cockpit zones) and the RIGHT arm's pieces (arm space). */
		std::vector<Piece> Pieces;
		/** Right shoulder pivot (torso space); left = mirrored. */
		V3 ArmPivot;
		/** Arm gun mount (arm space, right arm); left = mirrored. */
		V3 ArmMount;
		/** Right shoulder-gun mount (torso space); left = mirrored. */
		V3 ShoulderMount;
		double GunScale = 1;

		/** Reserved up front: designs hold references to layers while adding more pieces. */
		Model() { Pieces.reserve(128); }

		Kit& Layer(EZone Z, ELayer L, const std::string& Key)
		{
			for (Piece& P : Pieces) if (P.Key == Key) return P.K;
			Piece P; P.Key = Key; P.Zone = Z; P.Layer = L;
			Pieces.push_back(P);
			return Pieces.back().K;
		}
		Kit* Find(const std::string& Key) { for (Piece& P : Pieces) if (P.Key == Key) return &P.K; return nullptr; }
	};

	// ------------------------------------------------------------------ detail vocabulary

	/** A frame sitting on a surface: X out of the surface, Z as close to Up as it gets. */
	inline bool OnSurface(const Kit& Hull, const V3& From, const V3& Dir, Frame& Out, const V3& Up = V3(0, 0, 1))
	{
		V3 P, N;
		if (!Hull.Ray(From, Dir, P, N)) return false;
		Out = Frame::Look(P, N, Up);
		return true;
	}

	/** Breakable armour tile: bevelled slab, a raised rib and four bolts, all in tile colour. */
	inline void ArmorTile(Model& M, EZone Z, const std::string& Key, bool bFront, const Frame& At, double W, double H, double Th, double Rib = 1.0)
	{
		Piece P; P.Key = Key; P.Zone = Z; P.Layer = ELayer::Plate; P.bFront = bFront; P.Loc = At.O;
		Kit& K = P.K;
		K.F = At;
		const double Bev = (std::min)(Th * 0.45, 0.035);
		K.Block(V3(Th * 0.5 - 0.02, 0, 0), V3(Th * 0.5, W * 0.5, H * 0.5), Bev, 1 - 0.08 / W, 1 - 0.08 / H);
		if (Rib > 0)
			K.Block(V3(Th + 0.005, 0, 0), V3(0.018, W * 0.5 * 0.62 * Rib, H * 0.5 * 0.7), 0.012, 0.85, 0.9);
		K.bCollide = false;
		for (int I = 0; I < 4; ++I)
		{
			const double By = (I & 1 ? 1 : -1) * (W * 0.5 - 0.06), Bz = (I & 2 ? 1 : -1) * (H * 0.5 - 0.06);
			if (W < 0.2 || H < 0.2) break;
			K.Tube(V3(Th - 0.03, By, Bz), V3(Th + 0.006, By, Bz), 0.022, 0.018, 6, true, false);
		}
		M.Pieces.push_back(P);
	}

	/** Tile pressed onto a hull by a ray. */
	inline void TileOn(Model& M, const Kit& Hull, EZone Z, const std::string& Key, bool bFront, const V3& From, const V3& Dir,
		double W, double H, double Th, const V3& Up = V3(0, 0, 1), double Rib = 1.0)
	{
		Frame At;
		if (!OnSurface(Hull, From, Dir, At, Up)) return;
		// average the normal over the tile's footprint so a plate spanning several facets sits flat, not on one facet
		V3 Sum = At.AX;
		for (int I = 0; I < 4; ++I)
		{
			const V3 Off = At.AY * ((I & 1 ? 1 : -1) * W * 0.35) + At.AZ * ((I & 2 ? 1 : -1) * H * 0.35);
			V3 P, N;
			if (Hull.Ray(From + Off, Dir, P, N)) Sum = Sum + N;
		}
		At = Frame::Look(At.O, Sum, Up);
		ArmorTile(M, Z, Key, bFront, At, W, H, Th, Rib);
	}

	/** Recessed vent: dark housing, angled steel slats, a glow behind them. Frame X = out of the surface. */
	inline void Vent(Kit& Dark, Kit& Steel, Kit& Glow, const Frame& At, double W, double H, int Slats, double Lift = 0.02)
	{
		Dark.F = At; Steel.F = At; Glow.F = At;
		Dark.Block(V3(Lift * 0.5, 0, 0), V3(0.03 + Lift * 0.5, W * 0.5, H * 0.5), 0.02, 0.92, 0.9);
		Glow.bCollide = false; Steel.bCollide = false;
		Glow.Block(V3(Lift + 0.031, 0, 0), V3(0.004, W * 0.4, H * 0.38), 0.002);
		for (int I = 0; I < Slats; ++I)
		{
			const double Z = -H * 0.36 + H * 0.72 * (Slats > 1 ? double(I) / double(Slats - 1) : 0.5);
			Steel.F = At * Frame::At(Lift + 0.045, 0, Z) * Frame::Pitch(-28);
			Steel.Block(V3(0, 0, 0), V3(0.012, W * 0.43, H * 0.5 / (Slats + 1)), 0.006);
		}
		Steel.F = Frame(); Dark.F = Frame(); Glow.F = Frame();
		Glow.bCollide = true; Steel.bCollide = true;
	}

	/** Exhaust nozzle along Dir with a dark rim and a glowing throat. */
	inline void Nozzle(Kit& Steel, Kit& Dark, Kit& Glow, const V3& Base, const V3& Dir, double R, double L)
	{
		const V3 D = Norm(Dir);
		Steel.Tube(Base, Base + D * L, R * 0.85, R, 12);
		Dark.bCollide = false; Glow.bCollide = false;
		Dark.Tube(Base + D * (L * 0.86), Base + D * (L * 1.04), R * 1.12, R * 1.08, 12, true);
		Glow.Tube(Base + D * (L * 1.0), Base + D * (L * 1.05), R * 0.8, R * 0.8, 12, true);
		Dark.bCollide = true; Glow.bCollide = true;
	}

	/** Thin conforming stripe along a hull: samples X0..X1 at a fixed Y by casting rays straight down. */
	inline void Stripe(Kit& Into, const Kit& Hull, double X0, double X1, double Y, double ZTop, double Width, int Steps = 8)
	{
		const bool bWas = Into.bCollide; Into.bCollide = false;
		for (int I = 0; I < Steps; ++I)
		{
			const double Xa = X0 + (X1 - X0) * double(I) / Steps, Xb = X0 + (X1 - X0) * double(I + 1) / Steps;
			V3 Pa, Na, Pb, Nb;
			if (!Hull.Ray(V3(Xa, Y, ZTop), V3(0, 0, -1), Pa, Na) || !Hull.Ray(V3(Xb, Y, ZTop), V3(0, 0, -1), Pb, Nb)) continue;
			const V3 N = Norm(Na + Nb);
			Into.F = Frame::Look((Pa + Pb) * 0.5 + N * 0.006, N, Pb - Pa);
			Into.Block(V3(0, 0, 0), V3(0.006, Width * 0.5, Len(Pb - Pa) * 0.5 + 0.004), 0.003);
		}
		Into.F = Frame();
		Into.bCollide = bWas;
	}

	/** Row of hex bolts along a surface (rays from inside along Dir). */
	inline void BoltRow(Kit& Into, const Kit& Hull, const V3& From0, const V3& From1, const V3& Dir, int N, double R = 0.022)
	{
		const bool bWas = Into.bCollide; Into.bCollide = false;
		for (int I = 0; I < N; ++I)
		{
			V3 P, Nn;
			const V3 From = Lerp(From0, From1, N > 1 ? double(I) / double(N - 1) : 0.5);
			if (Hull.Ray(From, Dir, P, Nn)) Into.Tube(P - Nn * 0.01, P + Nn * 0.018, R, R * 0.85, 6, true, false);
		}
		Into.bCollide = bWas;
	}

	/** Scale the arm (pieces, collision, mount) about the shoulder pivot. */
	inline void ScaleArm(Model& M, double S)
	{
		for (Piece& P : M.Pieces)
		{
			if (P.Zone != EZone::Arm) continue;
			P.Loc = P.Loc * S;
			for (Tri& Tr : P.K.T) for (V3& V : Tr.P) V = V * S;
			for (std::pair<V3, V3>& B : P.K.Boxes) { B.first = B.first * S; B.second = B.second * S; }
		}
		M.ArmMount = M.ArmMount * S;
		M.GunScale *= S;
	}

	// ================================================================== CORVID: forward-swept striker

	inline Model BuildCorvid()
	{
		Model M; M.Id = "corvid";
		const EZone T = EZone::Torso, C = EZone::Cockpit, A = EZone::Arm;

		// main hull: a long faceted wedge that narrows to a raked prow
		Kit& Hull = M.Layer(T, ELayer::Paint, "hull");
		Hull.Loft({
			SecT(-1.00, 0.44, 0.30, 0.58, 1.02, 0.08, 0.14, 0.03),
			SecT(-0.80, 0.76, 0.48, 0.44, 1.30, 0.14, 0.24, 0.06),
			SecT(-0.32, 0.98, 0.60, 0.36, 1.46, 0.18, 0.30, 0.09),
			SecT( 0.22, 0.94, 0.56, 0.36, 1.40, 0.18, 0.32, 0.11),
			SecT( 0.68, 0.60, 0.40, 0.44, 1.08, 0.14, 0.26, 0.08, 0.05),
			SecT( 1.06, 0.24, 0.17, 0.56, 0.82, 0.06, 0.09, 0.03, 0.02) }, true, true);

		Kit& Dark = M.Layer(T, ELayer::Dark, "frame");
		Kit& Steel = M.Layer(T, ELayer::Steel, "joints");
		Kit& Accent = M.Layer(T, ELayer::Accent, "marks");
		Kit& Glow = M.Layer(T, ELayer::Glow, "lights");

		// exposed waist and pelvis under the hull
		Dark.Block(V3(-0.02, 0, 0.17), V3(0.40, 0.60, 0.17), 0.06, 0.85, 0.9);
		Dark.Tube(V3(-0.08, 0, 0.12), V3(-0.08, 0, 0.56), 0.36, 0.30, 10);
		Steel.Tube(V3(-0.08, 0, 0.30), V3(-0.08, 0, 0.36), 0.40, 0.40, 14);
		Steel.Tube(V3(-0.08, 0, 0.44), V3(-0.08, 0, 0.48), 0.36, 0.36, 14);
		for (int S = -1; S <= 1; S += 2)
		{
			Steel.Tube(V3(0, S * 0.44, 0.10), V3(0, S * 0.80, 0.10), 0.17, 0.17, 12);
			Dark.Tube(V3(0, S * 0.80, 0.10), V3(0, S * 0.86, 0.10), 0.12, 0.10, 10);
			Dark.Hose({ V3(0.32, S * 0.34, 0.42), V3(0.34, S * 0.44, 0.28), V3(0.18, S * 0.52, 0.16), V3(0.02, S * 0.56, 0.12) }, 0.028);
			Dark.Hose({ V3(-0.42, S * 0.30, 0.48), V3(-0.40, S * 0.42, 0.30), V3(-0.18, S * 0.50, 0.14) }, 0.024);
		}
		// belly keel plate
		Dark.Block(V3(0.38, 0, 0.40), V3(0.34, 0.30, 0.05), 0.03, 0.6, 1, 0.08);

		// cockpit pod rising out of the prow, with a raked canopy
		Kit& Pod = M.Layer(C, ELayer::Dark, "pod");
		Pod.Loft({
			Sec(0.02, 0.30, 1.16, 1.54, 0.05, 0.12, 0.02),
			Sec(0.48, 0.30, 1.04, 1.44, 0.05, 0.12, 0.02),
			Sec(0.88, 0.20, 0.80, 1.10, 0.04, 0.08),
			Sec(1.10, 0.11, 0.70, 0.86, 0.03, 0.05) }, true, true);
		Kit& Glass = M.Layer(C, ELayer::Glass, "canopy");
		Glass.Loft({
			Sec(0.30, 0.235, 1.38, 1.49, 0.02, 0.07, 0.015),
			Sec(0.64, 0.205, 1.22, 1.36, 0.02, 0.07, 0.015),
			Sec(0.95, 0.125, 0.94, 1.05, 0.02, 0.04) }, true, true);
		Kit& PodTrim = M.Layer(C, ELayer::Paint, "podTrim");
		for (int S = -1; S <= 1; S += 2)
		{
			PodTrim.F = Frame::At(0.36, S * 0.315, 1.30) * Frame::Yaw(S * -4.0);
			PodTrim.Block(V3(0, 0, 0), V3(0.36, 0.03, 0.10), 0.02, 0.6, 0.7, -0.06);
			PodTrim.F = Frame();
			// sensor lenses on the cheeks of the prow
			Glow.bCollide = false;
			for (int I = 0; I < 3; ++I) Glow.Ellipsoid(V3(0.80 + I * 0.07, S * (0.36 - I * 0.05), 0.68 - I * 0.025), V3(0.022, 0.026, 0.026), 8, 5);
			Glow.bCollide = true;
		}
		PodTrim.Block(V3(-0.02, 0, 1.47), V3(0.10, 0.22, 0.07), 0.03, 0.9, 0.7);

		// side intakes, dorsal radiator fins, thrusters, antenna
		for (int S = -1; S <= 1; S += 2)
		{
			Frame At;
			if (OnSurface(Hull, V3(0.42, 0, 0.82), V3(0, S, 0), At)) Vent(Dark, Steel, Glow, At, 0.30, 0.26, 4);
			if (OnSurface(Hull, V3(-0.55, 0, 0.92), V3(0, S, 0), At)) Vent(Dark, Steel, Glow, At, 0.26, 0.20, 3);
			Dark.F = Frame::At(0, S * 0.42, 0) * Frame::Roll(S * -14.0);
			Dark.Fin({ { -0.10, 1.32 }, { -0.62, 1.38 }, { -1.08, 1.82 }, { -0.98, 1.88 }, { -0.62, 1.64 }, { -0.22, 1.50 } }, -0.03, 0.03, 0.015);
			Accent.F = Dark.F;
			Accent.bCollide = false;
			Accent.Fin({ { -0.86, 1.72 }, { -1.06, 1.84 }, { -0.99, 1.885 }, { -0.80, 1.77 } }, -0.034, 0.034, 0.01);
			Accent.bCollide = true;
			Accent.F = Frame(); Dark.F = Frame();
			Nozzle(Steel, Dark, Glow, V3(-0.86, S * 0.26, 0.76), V3(-1, S * 0.08, -0.22), 0.13, 0.30);
			Stripe(Accent, Hull, -0.25, 0.62, S * 0.26, 2.0, 0.05, 6);
			BoltRow(Steel, Hull, V3(-0.70, S * 0.5, 1.1), V3(0.15, S * 0.5, 1.15), V3(0, S, 0), 6);
		}
		Steel.bCollide = false;
		Steel.Tube(V3(-0.52, -0.40, 1.40), V3(-0.80, -0.48, 2.20), 0.016, 0.009, 6);
		Glow.Ellipsoid(V3(-0.80, -0.48, 2.21), V3(0.025, 0.025, 0.025), 8, 5);
		Steel.bCollide = true;

		// shoulder sockets
		M.ArmPivot = V3(0.02, 1.22, 0.92);
		Steel.Tube(V3(0.02, 0.78, 0.92), V3(0.02, 0.98, 0.92), 0.21, 0.19, 14);
		Dark.Tube(V3(0.02, 0.70, 0.92), V3(0.02, 0.80, 0.92), 0.26, 0.26, 14);
		M.Layer(T, ELayer::Steel, "joints").Tube(V3(0.02, -0.98, 0.92), V3(0.02, -0.78, 0.92), 0.19, 0.21, 14);
		Dark.Tube(V3(0.02, -0.80, 0.92), V3(0.02, -0.70, 0.92), 0.26, 0.26, 14);
		M.ShoulderMount = V3(-0.30, 0.52, 1.78);
		Dark.Block(V3(-0.30, 0.52, 1.52), V3(0.16, 0.12, 0.16), 0.04, 0.8, 0.8);
		Steel.Tube(V3(-0.30, 0.52, 1.62), V3(-0.30, 0.52, 1.70), 0.15, 0.15, 14);

		// breakable armour tiles: 4 front cheek plates, 2x2 per flank, 4 back, 2 roof, 2 pelvis, 2 cockpit
		const Kit HullCopy = Hull;
		for (int S = -1; S <= 1; S += 2)
			for (int R = 0; R < 2; ++R)
				TileOn(M, HullCopy, T, "tFront" + std::to_string(S) + std::to_string(R), true, V3(0.2, S * 0.40, 0.62 + R * 0.30), V3(1, S * 0.35, 0), 0.34, 0.26, 0.07);
		for (int S = -1; S <= 1; S += 2)
			for (int I = 0; I < 2; ++I)
				for (int R = 0; R < 2; ++R)
					TileOn(M, HullCopy, T, "tFlank" + std::to_string(S) + std::to_string(I) + std::to_string(R), false,
						V3(-0.62 + I * 0.48, 0, 0.62 + R * 0.40), V3(0, S, 0), 0.40, 0.30, 0.06);
		for (int I = 0; I < 2; ++I)
			for (int R = 0; R < 2; ++R)
				TileOn(M, HullCopy, T, "tBack" + std::to_string(I) + std::to_string(R), false, V3(0, (I ? 1 : -1) * 0.18, 0.70 + R * 0.24), V3(-1, 0, 0), 0.30, 0.20, 0.06);
		for (int I = 0; I < 2; ++I)
			TileOn(M, HullCopy, T, "tRoof" + std::to_string(I), false, V3(-0.62 + I * 0.30, 0, 1.0), V3(0, 0, 1), 0.26, 0.40, 0.05, V3(1, 0, 0));
		for (int S = -1; S <= 1; S += 2)
		{
			Frame At = Frame::Look(V3(0.40, S * 0.34, 0.20), V3(1, S * 0.3, -0.2), V3(0, 0, 1));
			ArmorTile(M, T, "tPelvis" + std::to_string(S), false, At, 0.26, 0.22, 0.05);
			const Kit PodCopy = *M.Find("pod");
			TileOn(M, PodCopy, C, "tPod" + std::to_string(S), false, V3(0.30, 0, 1.26), V3(0, S, 0), 0.40, 0.18, 0.04);
		}

		// ---- right arm (arm space): shoulder ball, swept pauldron, slim gun housing ----
		Kit& AShell = M.Layer(A, ELayer::Paint, "armShell");
		AShell.Loft({
			SecE(0.36, 0.17, 0.06, 0.30, 3.0, 18, 0.06),
			SecE(0.10, 0.25, -0.04, 0.42, 3.0, 18, 0.08, 0.04),
			SecE(-0.30, 0.22, 0.00, 0.36, 3.0, 18, 0.07, 0.03),
			SecE(-0.52, 0.12, 0.10, 0.26, 3.0, 18, 0.05) }, true, true, true);
		Kit& ADark = M.Layer(A, ELayer::Dark, "armFrame");
		Kit& ASteel = M.Layer(A, ELayer::Steel, "armJoint");
		Kit& AAcc = M.Layer(A, ELayer::Accent, "armMarks");
		ASteel.Tube(V3(0, -0.14, 0), V3(0, 0.14, 0), 0.19, 0.19, 14);
		ADark.Block(V3(0.16, 0.02, -0.24), V3(0.40, 0.15, 0.15), 0.04, 0.82, 0.78);
		AShell.Block(V3(0.12, 0.08, -0.10), V3(0.34, 0.12, 0.05), 0.03, 0.7, 0.8, -0.02);
		ASteel.Tube(V3(-0.22, 0.14, -0.04), V3(0.14, 0.15, -0.22), 0.035, 0.035, 8);
		ADark.Tube(V3(-0.24, 0.14, -0.03), V3(-0.06, 0.145, -0.12), 0.055, 0.055, 8);
		AAcc.bCollide = false;
		AAcc.Block(V3(-0.05, 0.10, 0.43), V3(0.30, 0.04, 0.008), 0.004, 0.5);
		AAcc.bCollide = true;
		ADark.Hose({ V3(-0.10, 0.0, -0.10), V3(-0.04, -0.08, -0.26), V3(0.20, -0.09, -0.34) }, 0.022);
		M.ArmMount = V3(0.48, 0.02, -0.25);
		M.GunScale = 0.9;
		// arm tiles: outer, top, back, under
		Kit ArmHull = AShell; ArmHull.Append(ADark);
		TileOn(M, ArmHull, A, "taOut", false, V3(0.0, 0, 0.12), V3(0, 1, 0), 0.40, 0.24, 0.05);
		TileOn(M, ArmHull, A, "taTop", false, V3(0.0, 0.08, 0.1), V3(0, 0, 1), 0.36, 0.22, 0.04, V3(1, 0, 0));
		TileOn(M, ArmHull, A, "taBack", false, V3(0.0, 0.06, 0.15), V3(-1, 0, 0), 0.22, 0.18, 0.04);
		TileOn(M, ArmHull, A, "taUnder", false, V3(0.16, 0.02, -0.24), V3(0, 0, -1), 0.40, 0.16, 0.04, V3(1, 0, 0), 0.0);
		ScaleArm(M, 1.35);
		return M;
	}

	// ================================================================== ANVIL: hunched heavy assault

	inline Model BuildAnvil()
	{
		Model M; M.Id = "anvil";
		const EZone T = EZone::Torso, C = EZone::Cockpit, A = EZone::Arm;

		// hump-backed carapace: rounded sections, smooth shaded
		Kit& Hull = M.Layer(T, ELayer::Paint, "hull");
		Hull.Loft({
			SecE(-1.18, 0.95, 0.50, 1.72, 3.2, 24, 0, 0.04),
			SecE(-0.82, 1.32, 0.30, 2.18, 3.4, 24, 0, 0.10),
			SecE(-0.20, 1.50, 0.20, 2.36, 3.6, 24, 0, 0.14),
			SecE( 0.48, 1.42, 0.20, 2.14, 3.6, 24, 0, 0.10),
			SecE( 0.98, 1.18, 0.28, 1.66, 3.2, 24, 0, 0.05),
			SecE( 1.16, 0.98, 0.38, 1.36, 3.0, 24) }, true, true, true);

		Kit& Dark = M.Layer(T, ELayer::Dark, "frame");
		Kit& Steel = M.Layer(T, ELayer::Steel, "joints");
		Kit& Accent = M.Layer(T, ELayer::Accent, "marks");
		Kit& Glow = M.Layer(T, ELayer::Glow, "lights");
		Kit& Armour = M.Layer(T, ELayer::Paint, "ram");

		// pelvis and hip drums
		Dark.Block(V3(0.0, 0, 0.18), V3(0.62, 0.95, 0.20), 0.08, 0.85, 0.9);
		for (int S = -1; S <= 1; S += 2)
		{
			Steel.Tube(V3(0, S * 0.66, 0.14), V3(0, S * 1.14, 0.14), 0.24, 0.24, 14);
			Dark.Tube(V3(0, S * 1.14, 0.14), V3(0, S * 1.22, 0.14), 0.18, 0.15, 12);
		}

		// chest ram: a heavy wedge on the lower front, with a chin guard
		Armour.Block(V3(1.06, 0, 0.66), V3(0.20, 0.82, 0.34), 0.08, 0.78, 0.82, -0.04);
		Armour.Block(V3(1.20, 0, 0.36), V3(0.10, 0.56, 0.09), 0.04, 0.7, 0.8, -0.02);
		Accent.bCollide = false;
		for (int S = -1; S <= 1; S += 2)
		{
			Accent.F = Frame::At(1.27, S * 0.42, 0.66) * Frame::Pitch(8);
			for (int I = 0; I < 3; ++I) Accent.Block(V3(0, S * I * 0.09, -0.04 * I), V3(0.006, 0.025, 0.20), 0.003);
		}
		Accent.F = Frame();
		Accent.bCollide = true;

		// recessed head under a heavy brow
		Kit& Head = M.Layer(C, ELayer::Dark, "head");
		Head.Loft({
			Sec(0.80, 0.46, 1.08, 1.62, 0.08, 0.16, 0.02),
			Sec(1.30, 0.42, 1.12, 1.56, 0.08, 0.16, 0.02),
			Sec(1.48, 0.32, 1.18, 1.46, 0.06, 0.10) }, true, true);
		Kit& Visor = M.Layer(C, ELayer::Glass, "visor");
		Visor.F = Frame::At(1.47, 0, 1.33) * Frame::Pitch(-12);
		Visor.Block(V3(0, 0, 0), V3(0.025, 0.30, 0.045), 0.015, 0.9, 0.8);
		Visor.F = Frame();
		Kit& Cheek = M.Layer(C, ELayer::Steel, "headJoint");
		for (int S = -1; S <= 1; S += 2)
		{
			Cheek.Tube(V3(1.18, S * 0.42, 1.30), V3(1.18, S * 0.52, 1.30), 0.09, 0.08, 10);
			Glow.bCollide = false;
			Glow.Ellipsoid(V3(1.46, S * 0.22, 1.22), V3(0.02, 0.03, 0.03), 8, 5);
			Glow.bCollide = true;
		}
		Armour.F = Frame::At(1.30, 0, 1.70) * Frame::Pitch(-10);
		Armour.Block(V3(0, 0, 0), V3(0.26, 0.62, 0.08), 0.05, 0.8, 0.7, -0.03);
		Armour.F = Frame();

		// dorsal spine, reactor drum and exhaust stacks
		for (int I = 0; I < 6; ++I)
		{
			const double X = -0.86 + I * 0.30;
			V3 P, N;
			if (Hull.Ray(V3(X, 0, 1.0), V3(0, 0, 1), P, N))
			{
				Dark.F = Frame::Look(P, N, V3(1, 0, 0));
				Dark.Block(V3(0.02, 0, 0), V3(0.06, 0.12, 0.11), 0.03, 0.7, 0.8);
				Dark.F = Frame();
			}
		}
		Steel.Tube(V3(-1.22, -0.62, 1.10), V3(-1.22, 0.62, 1.10), 0.40, 0.40, 18);
		Dark.bCollide = false;
		for (int I = 0; I < 5; ++I)
		{
			const double Y = -0.50 + I * 0.25;
			Dark.Tube(V3(-1.22, Y - 0.035, 1.10), V3(-1.22, Y + 0.035, 1.10), 0.46, 0.46, 18);
		}
		Dark.bCollide = true;
		Glow.bCollide = false;
		for (int I = 0; I < 4; ++I)
		{
			const double Y = -0.375 + I * 0.25;
			Glow.Tube(V3(-1.22, Y - 0.05, 1.10), V3(-1.22, Y + 0.05, 1.10), 0.405, 0.405, 18, false);
		}
		Glow.bCollide = true;
		for (int S = -1; S <= 1; S += 2)
		{
			Nozzle(Steel, Dark, Glow, V3(-0.78, S * 0.72, 1.85), V3(-0.35, S * 0.05, 1), 0.13, 0.62);
			Dark.Hose({ V3(-0.95, S * 0.45, 1.45), V3(-1.10, S * 0.55, 1.62), V3(-1.02, S * 0.66, 1.98) }, 0.035);
			Frame At;
			if (OnSurface(Hull, V3(0.9, S * 0.25, 1.05), V3(1, S * 0.6, 0.2), At)) Vent(Dark, Steel, Glow, At, 0.26, 0.40, 5);
			if (OnSurface(Hull, V3(-0.50, 0, 1.0), V3(0, S, 0.15), At)) Vent(Dark, Steel, Glow, At, 0.42, 0.28, 4);
			Stripe(Accent, Hull, -0.6, 0.6, S * 0.30, 3.0, 0.06, 6);
			BoltRow(Steel, Hull, V3(-0.95, S * 0.5, 0.95), V3(0.70, S * 0.5, 0.95), V3(0, S, 0), 9, 0.026);
		}

		// shoulder sockets and the shoulder gun pylons on the carapace
		M.ArmPivot = V3(0.10, 1.88, 1.38);
		for (int S = -1; S <= 1; S += 2)
		{
			Steel.Tube(V3(0.10, S * 1.28, 1.38), V3(0.10, S * 1.56, 1.38), 0.30, 0.28, 16);
			Dark.Tube(V3(0.10, S * 1.18, 1.38), V3(0.10, S * 1.32, 1.38), 0.38, 0.38, 16);
		}
		M.ShoulderMount = V3(-0.22, 0.78, 2.56);
		for (int S = -1; S <= 1; S += 2)
		{
			Dark.Block(V3(-0.22, S * 0.78, 2.24), V3(0.24, 0.18, 0.18), 0.05, 0.8, 0.8);
			Steel.Tube(V3(-0.22, S * 0.78, 2.36), V3(-0.22, S * 0.78, 2.46), 0.20, 0.20, 16);
		}

		// tiles: 3x3 chest grid, 2x2 per flank, 4 back, 2 roof, 2 pelvis, 2 head
		const Kit HullCopy = Hull;
		for (int Cc = 0; Cc < 3; ++Cc)
			for (int R = 0; R < 3; ++R)
				TileOn(M, HullCopy, T, "tFront" + std::to_string(Cc) + std::to_string(R), true,
					V3(0.0, (Cc - 1) * 0.56, 1.00 + R * 0.34), V3(1, 0, 0.1 * (R - 1)), 0.50, 0.30, 0.10);
		for (int S = -1; S <= 1; S += 2)
			for (int I = 0; I < 2; ++I)
				for (int R = 0; R < 2; ++R)
					TileOn(M, HullCopy, T, "tFlank" + std::to_string(S) + std::to_string(I) + std::to_string(R), false,
						V3(-0.15 + I * 0.62, 0, 0.62 + R * 0.62), V3(0, S, 0), 0.56, 0.50, 0.09);
		for (int I = 0; I < 2; ++I)
			for (int R = 0; R < 2; ++R)
				TileOn(M, HullCopy, T, "tBack" + std::to_string(I) + std::to_string(R), false, V3(0, (I ? 1 : -1) * 0.48, 1.62 + R * 0.30), V3(-1, 0, 0.3), 0.50, 0.28, 0.08);
		for (int I = 0; I < 2; ++I)
			TileOn(M, HullCopy, T, "tRoof" + std::to_string(I), false, V3(0.22, (I ? 1 : -1) * 0.40, 1.5), V3(0, 0, 1), 0.60, 0.46, 0.08, V3(1, 0, 0));
		for (int S = -1; S <= 1; S += 2)
		{
			Frame At = Frame::Look(V3(0.64, S * 0.62, 0.20), V3(1, S * 0.25, -0.1), V3(0, 0, 1));
			ArmorTile(M, T, "tPelvis" + std::to_string(S), false, At, 0.42, 0.28, 0.07);
			const Kit HeadCopy = *M.Find("head");
			TileOn(M, HeadCopy, C, "tHead" + std::to_string(S), false, V3(1.1, 0, 1.36), V3(0, S, 0), 0.40, 0.30, 0.05);
		}

		// ---- right arm: layered pauldron (three lames), heavy forearm with pistons ----
		Kit& ALames = M.Layer(A, ELayer::Paint, "armShell");
		for (int I = 0; I < 3; ++I)
		{
			const double Dz = -I * 0.17, Wd = 0.42 - I * 0.03, Yo = 0.10 + I * 0.05;
			ALames.Loft({
				SecE(0.46 - I * 0.04, Wd * 0.75, 0.10 + Dz, 0.44 + Dz, 3.0, 20, Yo),
				SecE(0.10, Wd, 0.02 + Dz, 0.58 + Dz, 3.2, 20, Yo + 0.02, 0.05),
				SecE(-0.40 + I * 0.03, Wd * 0.85, 0.06 + Dz, 0.50 + Dz, 3.0, 20, Yo),
				SecE(-0.56 + I * 0.04, Wd * 0.45, 0.16 + Dz, 0.40 + Dz, 3.0, 20, Yo - 0.02) }, true, true, true);
		}
		Kit& ADark = M.Layer(A, ELayer::Dark, "armFrame");
		Kit& ASteel = M.Layer(A, ELayer::Steel, "armJoint");
		Kit& AAcc = M.Layer(A, ELayer::Accent, "armMarks");
		ASteel.Ellipsoid(V3(0, 0, 0), V3(0.30, 0.30, 0.30), 16, 10);
		ADark.Block(V3(0.02, 0.10, -0.40), V3(0.26, 0.26, 0.30), 0.06, 0.9, 0.9);
		ADark.Block(V3(0.30, 0.10, -0.62), V3(0.52, 0.26, 0.24), 0.06, 0.82, 0.8);
		ALames.Block(V3(0.34, 0.14, -0.44), V3(0.44, 0.24, 0.07), 0.04, 0.75, 0.85, -0.03);
		ALames.Block(V3(0.34, 0.37, -0.62), V3(0.42, 0.04, 0.20), 0.03, 0.75, 0.8);
		for (int I = -1; I <= 1; I += 2)
		{
			ASteel.Tube(V3(-0.16, 0.10 + I * 0.16, -0.20), V3(0.30, 0.10 + I * 0.17, -0.48), 0.045, 0.045, 10);
			ADark.Tube(V3(-0.18, 0.10 + I * 0.16, -0.18), V3(0.02, 0.10 + I * 0.165, -0.31), 0.075, 0.075, 10);
		}
		AAcc.bCollide = false;
		AAcc.Block(V3(0.06, 0.53, 0.30), V3(0.30, 0.008, 0.05), 0.004, 0.6);
		AAcc.Block(V3(0.36, 0.41, -0.50), V3(0.30, 0.008, 0.025), 0.004, 0.6);
		AAcc.bCollide = true;
		ADark.Hose({ V3(-0.20, -0.06, -0.10), V3(-0.12, -0.16, -0.40), V3(0.26, -0.17, -0.66) }, 0.03);
		M.ArmMount = V3(0.80, 0.10, -0.64);
		M.GunScale = 1.15;
		Kit ArmHull = ALames; ArmHull.Append(ADark);
		TileOn(M, ArmHull, A, "taOut", false, V3(0.30, 0.1, -0.62), V3(0, 1, 0), 0.60, 0.30, 0.06);
		TileOn(M, ArmHull, A, "taTop", false, V3(0.10, 0.15, 0.2), V3(0, 0, 1), 0.50, 0.34, 0.06, V3(1, 0, 0));
		TileOn(M, ArmHull, A, "taBack", false, V3(0.0, 0.15, 0.0), V3(-1, 0, 0), 0.34, 0.28, 0.06);
		TileOn(M, ArmHull, A, "taUnder", false, V3(0.30, 0.10, -0.62), V3(0, 0, -1), 0.60, 0.30, 0.05, V3(1, 0, 0), 0.0);
		ScaleArm(M, 1.2);
		return M;
	}

	// ================================================================== HERON: tall keel-chested marksman

	inline Model BuildHeron()
	{
		Model M; M.Id = "heron";
		const EZone T = EZone::Torso, C = EZone::Cockpit, A = EZone::Arm;

		// upright chest with a forward keel
		Kit& Hull = M.Layer(T, ELayer::Paint, "hull");
		Hull.Loft({
			SecT(-0.72, 0.58, 0.34, 0.84, 1.86, 0.10, 0.20, 0.02),
			SecT(-0.44, 0.92, 0.50, 0.66, 2.06, 0.16, 0.30, 0.05),
			SecT( 0.08, 1.00, 0.48, 0.62, 2.12, 0.18, 0.36, 0.10, 0.20),
			SecT( 0.52, 0.60, 0.28, 0.76, 1.96, 0.14, 0.30, 0.06, 0.14),
			SecT( 0.80, 0.13, 0.07, 0.92, 1.72, 0.04, 0.08, 0.02, 0.06) }, true, true);

		Kit& Dark = M.Layer(T, ELayer::Dark, "frame");
		Kit& Steel = M.Layer(T, ELayer::Steel, "joints");
		Kit& Accent = M.Layer(T, ELayer::Accent, "marks");
		Kit& Glow = M.Layer(T, ELayer::Glow, "lights");
		Kit& Trim = M.Layer(T, ELayer::Paint, "trim");

		// slim waist: pelvis, stacked abdominal rings, exposed spine
		Dark.Block(V3(0.0, 0, 0.16), V3(0.36, 0.78, 0.16), 0.06, 0.85, 0.85);
		for (int I = 0; I < 4; ++I)
		{
			const double Z = 0.30 + I * 0.14, R = 0.34 + I * 0.03;
			(I % 2 ? Steel : Dark).Tube(V3(-0.04, 0, Z), V3(-0.04, 0, Z + 0.12), R, R + 0.02, 12);
		}
		Steel.Tube(V3(-0.40, 0, 0.22), V3(-0.46, 0, 0.92), 0.06, 0.06, 8);
		for (int I = 0; I < 4; ++I) Dark.Block(V3(-0.44 - I * 0.012, 0, 0.32 + I * 0.17), V3(0.06, 0.09, 0.05), 0.02);
		for (int S = -1; S <= 1; S += 2)
		{
			Steel.Tube(V3(0, S * 0.50, 0.10), V3(0, S * 0.86, 0.10), 0.17, 0.17, 12);
			Dark.Hose({ V3(0.30, S * 0.40, 0.80), V3(0.26, S * 0.42, 0.50), V3(0.10, S * 0.46, 0.24), V3(0.0, S * 0.52, 0.12) }, 0.026);
		}

		// neck and sensor head with a mono-eye rail
		Steel.Tube(V3(0.10, 0, 2.00), V3(0.30, 0, 2.24), 0.12, 0.10, 10);
		Dark.Block(V3(0.18, 0, 2.16), V3(0.20, 0.22, 0.06), 0.03, 0.8, 0.8);
		Kit& Head = M.Layer(C, ELayer::Dark, "head");
		Head.Loft({
			Sec(0.04, 0.20, 2.14, 2.38, 0.05, 0.08, 0.02),
			Sec(0.46, 0.26, 2.12, 2.46, 0.06, 0.10, 0.03),
			Sec(0.74, 0.22, 2.16, 2.40, 0.06, 0.08, 0.02),
			Sec(0.86, 0.12, 2.21, 2.34, 0.03, 0.04) }, true, true);
		Kit& Eye = M.Layer(C, ELayer::Glass, "eye");
		Eye.F = Frame::At(0.80, 0, 2.295) * Frame::Yaw(0);
		Eye.Block(V3(0, 0, 0), V3(0.05, 0.20, 0.028), 0.018, 0.6, 0.8);
		Eye.F = Frame();
		Kit& HeadTrim = M.Layer(C, ELayer::Paint, "headTrim");
		for (int S = -1; S <= 1; S += 2)
		{
			HeadTrim.F = Frame::At(0.36, S * 0.27, 2.30) * Frame::Roll(S * 8.0);
			HeadTrim.Fin({ { 0.40, -0.06 }, { 0.30, 0.10 }, { -0.36, 0.16 }, { -0.46, 0.04 }, { -0.20, -0.10 } }, -0.025, 0.025, 0.012);
			HeadTrim.F = Frame();
			Steel.bCollide = false;
			Steel.Tube(V3(-0.08, S * 0.16, 2.34), V3(-0.30, S * 0.24, 2.92), 0.014, 0.008, 6);
			Steel.bCollide = true;
		}
		HeadTrim.Block(V3(0.32, 0, 2.47), V3(0.34, 0.10, 0.03), 0.02, 0.6, 0.8);

		// chest details: keel ridge armour, collar, upper vents
		Trim.F = Frame::At(0.58, 0, 1.42) * Frame::Pitch(4);
		Trim.Block(V3(0, 0, 0), V3(0.24, 0.10, 0.48), 0.05, 0.4, 0.9);
		Trim.F = Frame();
		Trim.Block(V3(-0.05, 0, 2.08), V3(0.32, 0.40, 0.08), 0.05, 0.85, 0.8);
		for (int S = -1; S <= 1; S += 2)
		{
			Frame At;
			if (OnSurface(Hull, V3(0.1, S * 0.2, 1.78), V3(1, S * 0.7, 0), At)) Vent(Dark, Steel, Glow, At, 0.22, 0.30, 4);
			Stripe(Accent, Hull, -0.36, 0.52, S * 0.62, 3.0, 0.05, 6);
			BoltRow(Steel, Hull, V3(-0.50, S * 0.4, 1.2), V3(0.35, S * 0.4, 1.2), V3(0, S, 0), 6);
		}

		// radiator pack on the back: dark frame, steel blades, glow between them
		Dark.Block(V3(-0.80, 0, 1.45), V3(0.16, 0.36, 0.52), 0.05, 0.9, 0.9);
		Steel.bCollide = false; Glow.bCollide = false;
		for (int I = 0; I < 6; ++I)
		{
			const double Y = -0.30 + I * 0.12;
			Steel.Block(V3(-0.98, Y, 1.47), V3(0.07, 0.012, 0.48), 0.006, 0.7);
			if (I < 5) Glow.Block(V3(-0.95, Y + 0.06, 1.47), V3(0.02, 0.04, 0.42), 0.004);
		}
		Steel.bCollide = true; Glow.bCollide = true;
		for (int S = -1; S <= 1; S += 2)
			Nozzle(Steel, Dark, Glow, V3(-0.84, S * 0.24, 0.92), V3(-0.45, S * 0.1, -1), 0.09, 0.22);

		// swept shoulder crests rising above the shoulders
		M.ArmPivot = V3(-0.02, 1.30, 1.62);
		for (int S = -1; S <= 1; S += 2)
		{
			Steel.Tube(V3(-0.02, S * 0.84, 1.62), V3(-0.02, S * 1.04, 1.62), 0.20, 0.18, 14);
			Dark.Tube(V3(-0.02, S * 0.76, 1.62), V3(-0.02, S * 0.86, 1.62), 0.26, 0.26, 14);
			Trim.F = Frame::At(0, S * 0.74, 0) * Frame::Roll(S * -10.0);
			Trim.Fin({ { 0.28, 1.86 }, { 0.10, 2.10 }, { -0.42, 2.62 }, { -0.52, 2.58 }, { -0.36, 2.10 }, { -0.10, 1.84 } }, -0.04, 0.04, 0.018);
			Accent.F = Trim.F;
			Accent.bCollide = false;
			Accent.Fin({ { -0.30, 2.40 }, { -0.42, 2.62 }, { -0.52, 2.58 }, { -0.38, 2.36 } }, -0.044, 0.044, 0.01);
			Accent.bCollide = true;
			Accent.F = Frame(); Trim.F = Frame();
		}
		M.ShoulderMount = V3(-0.30, 0.46, 2.40);
		for (int S = -1; S <= 1; S += 2)
		{
			Dark.Block(V3(-0.30, S * 0.46, 2.18), V3(0.16, 0.12, 0.10), 0.04, 0.8, 0.8);
			Steel.Tube(V3(-0.30, S * 0.46, 2.26), V3(-0.30, S * 0.46, 2.32), 0.14, 0.14, 14);
		}

		// tiles: 2x3 on the keel faces, 2x2 per flank, 4 back, 2 roof, 2 pelvis, 2 head
		const Kit HullCopy = Hull;
		for (int S = -1; S <= 1; S += 2)
			for (int R = 0; R < 3; ++R)
				TileOn(M, HullCopy, T, "tFront" + std::to_string(S) + std::to_string(R), true,
					V3(0.1, S * 0.24, 0.98 + R * 0.30), V3(1, S * 0.55, 0), 0.30, 0.26, 0.08);
		for (int S = -1; S <= 1; S += 2)
			for (int I = 0; I < 2; ++I)
				for (int R = 0; R < 2; ++R)
					TileOn(M, HullCopy, T, "tFlank" + std::to_string(S) + std::to_string(I) + std::to_string(R), false,
						V3(-0.40 + I * 0.44, 0, 1.02 + R * 0.44), V3(0, S, 0), 0.36, 0.38, 0.07);
		for (int I = 0; I < 2; ++I)
			for (int R = 0; R < 2; ++R)
				TileOn(M, HullCopy, T, "tBack" + std::to_string(I) + std::to_string(R), false, V3(0, (I ? 1 : -1) * 0.48, 1.12 + R * 0.56), V3(-1, 0, 0), 0.20, 0.40, 0.06);
		for (int I = 0; I < 2; ++I)
			TileOn(M, HullCopy, T, "tRoof" + std::to_string(I), false, V3(-0.20, (I ? 1 : -1) * 0.56, 1.6), V3(0, 0, 1), 0.40, 0.30, 0.05, V3(1, 0, 0));
		for (int S = -1; S <= 1; S += 2)
		{
			Frame At = Frame::Look(V3(0.38, S * 0.50, 0.20), V3(1, S * 0.3, -0.15), V3(0, 0, 1));
			ArmorTile(M, T, "tPelvis" + std::to_string(S), false, At, 0.30, 0.24, 0.05);
			const Kit HeadCopy = *M.Find("head");
			TileOn(M, HeadCopy, C, "tHead" + std::to_string(S), false, V3(0.40, 0, 2.29), V3(0, S, 0), 0.40, 0.16, 0.035);
		}

		// ---- right arm: angular upper housing, long shrouded forearm ----
		Kit& AShell = M.Layer(A, ELayer::Paint, "armShell");
		AShell.Loft({
			Sec(0.30, 0.15, 0.02, 0.30, 0.04, 0.10, 0.02, 0, 0.06),
			Sec(0.00, 0.20, -0.08, 0.40, 0.05, 0.14, 0.04, 0, 0.08),
			Sec(-0.34, 0.16, -0.04, 0.34, 0.05, 0.12, 0.03, 0, 0.06),
			Sec(-0.48, 0.08, 0.06, 0.24, 0.03, 0.05, 0, 0, 0.04) }, true, true);
		Kit& ADark = M.Layer(A, ELayer::Dark, "armFrame");
		Kit& ASteel = M.Layer(A, ELayer::Steel, "armJoint");
		Kit& AAcc = M.Layer(A, ELayer::Accent, "armMarks");
		ASteel.Tube(V3(0, -0.13, 0), V3(0, 0.13, 0), 0.18, 0.18, 14);
		ADark.Block(V3(0.04, 0.04, -0.30), V3(0.16, 0.14, 0.20), 0.04, 0.9, 0.9);
		ADark.Block(V3(0.36, 0.04, -0.44), V3(0.48, 0.13, 0.13), 0.04, 0.8, 0.8);
		AShell.Block(V3(0.40, 0.04, -0.31), V3(0.44, 0.15, 0.04), 0.03, 0.6, 0.8, -0.03);
		AShell.Block(V3(0.40, 0.19, -0.44), V3(0.42, 0.03, 0.12), 0.02, 0.6, 0.8);
		ASteel.Tube(V3(-0.10, 0.17, -0.08), V3(0.26, 0.18, -0.36), 0.03, 0.03, 8);
		AAcc.bCollide = false;
		AAcc.Block(V3(0.40, 0.225, -0.44), V3(0.30, 0.006, 0.02), 0.003, 0.5);
		AAcc.Block(V3(0.00, 0.10, 0.452), V3(0.24, 0.05, 0.006), 0.003, 0.6);
		AAcc.bCollide = true;
		ADark.Hose({ V3(-0.12, -0.04, -0.12), V3(-0.02, -0.12, -0.34), V3(0.30, -0.12, -0.50) }, 0.022);
		M.ArmMount = V3(0.80, 0.04, -0.46);
		M.GunScale = 1.0;
		Kit ArmHull = AShell; ArmHull.Append(ADark);
		TileOn(M, ArmHull, A, "taOut", false, V3(0.0, 0.0, 0.14), V3(0, 1, 0), 0.40, 0.26, 0.05);
		TileOn(M, ArmHull, A, "taTop", false, V3(0.0, 0.08, 0.1), V3(0, 0, 1), 0.34, 0.20, 0.04, V3(1, 0, 0));
		TileOn(M, ArmHull, A, "taBack", false, V3(0.0, 0.08, 0.15), V3(-1, 0, 0), 0.20, 0.20, 0.04);
		TileOn(M, ArmHull, A, "taUnder", false, V3(0.36, 0.04, -0.44), V3(0, 0, -1), 0.60, 0.16, 0.04, V3(1, 0, 0), 0.0);
		ScaleArm(M, 1.3);
		return M;
	}

	// ================================================================== AEGIS: layered assault chassis
	inline Model BuildAegis()
	{
		Model M;M.Id="aegis";const EZone T=EZone::Torso,C=EZone::Cockpit,A=EZone::Arm;
		Kit& Hull=M.Layer(T,ELayer::Paint,"hull");
		Hull.Loft({SecT(-1.12,.80,.55,.30,1.90,.14,.22,.04),SecT(-.72,1.25,.75,.17,2.17,.16,.30,.07),SecT(.12,1.35,.76,.16,2.19,.18,.30,.08),SecT(.83,1.12,.66,.32,1.94,.15,.26,.04),SecT(1.17,.68,.48,.60,1.48,.10,.20)},true,true);
		Kit& Under=M.Layer(T,ELayer::Dark,"skeleton");Kit& Steel=M.Layer(T,ELayer::Steel,"mechanisms");Kit& Accent=M.Layer(T,ELayer::Accent,"identification");Kit& Glow=M.Layer(T,ELayer::Glow,"runningLights");
		// A narrow suspended waist under an overhanging, angled breastplate.
		Under.Tube(V3(0,0,-.04),V3(0,0,.40),.57,.57,24);
		Steel.Tube(V3(0,0,.05),V3(0,0,.16),.62,.62,24);
		Under.Block(V3(-.12,0,.20),V3(.57,.91,.23),.10,.83,.85);
		for(int S:{-1,1})
		{
			Steel.Tube(V3(.32,S*.47,.18),V3(.64,S*.76,.62),.052,.04,12);
			Under.Tube(V3(.31,S*.46,.12),V3(.45,S*.60,.36),.082,.082,12);
			Under.Hose({V3(-.42,S*.48,.12),V3(-.63,S*.72,.42),V3(-.73,S*.93,.91)},.035,10);
			Kit& Breast=M.Layer(T,ELayer::Paint,"breast"+std::to_string(S));Breast.F=Frame::At(.95,S*.48,1.22)*Frame::Yaw(S*-15)*Frame::Pitch(-13);
			Breast.Block(V3(0,0,0),V3(.18,.44,.43),.07,.82,.78,-.07);Breast.F=Frame();
			Kit& Collar=M.Layer(T,ELayer::Paint,"collar"+std::to_string(S));Collar.F=Frame::At(.30,S*.72,2.08)*Frame::Yaw(S*-16);
			Collar.Block(V3(0,0,0),V3(.60,.22,.13),.07,.70,.85,-.08);Collar.F=Frame();
			// Raised, rounded pauldrons have a dark separation seam and thin trim.
			Kit& Pauldron=M.Layer(T,ELayer::Paint,"pauldron"+std::to_string(S));
			Pauldron.F=Frame::At(-.12,S*1.37,1.58)*Frame::Roll(S*-10);
			Pauldron.Loft({SecE(-.70,.27,-.08,.55,3.6,20),SecE(-.38,.43,-.16,.65,3.6,20),SecE(.34,.42,-.13,.54,3.5,20),SecE(.65,.23,-.04,.32,3.2,20)},true,true,false);Pauldron.F=Frame();
			Vent(Under,Steel,Glow,Frame::Look(V3(-.02,S*1.75,1.84),V3(0,S,0),V3(0,0,1)),.68,.27,4,.01);
			Under.Tube(V3(-.08,S*1.17,1.44),V3(-.08,S*1.78,1.44),.26,.25,20);
			Steel.Tube(V3(-.08,S*1.63,1.44),V3(-.08,S*1.75,1.44),.29,.29,20);
			Accent.bCollide=false;Accent.F=Frame::At(.30,S*1.72,1.93)*Frame::Roll(S*-8);
			Accent.Block(V3(0,0,0),V3(.25,.035,.024),.012,.65);Accent.F=Frame();Accent.bCollide=true;
			// Back-mounted heat exchangers, split exhausts and armoured piping.
			Kit& Pack=M.Layer(T,ELayer::Paint,"coolingPod"+std::to_string(S));Pack.F=Frame::At(-1.06,S*.76,1.38)*Frame::Pitch(8);
			Pack.Block(V3(0,0,0),V3(.32,.32,.65),.11,.75,.84);Pack.F=Frame();
			Vent(Under,Steel,Glow,Frame::Look(V3(-1.42,S*.76,1.48),V3(-1,0,0),V3(0,0,1)),.45,.70,7,.01);
			Nozzle(Steel,Under,Glow,V3(-1.10,S*.76,1.87),V3(-.35,0,1),.12,.27);
			Under.Hose({V3(-.83,S*.47,.66),V3(-1.12,S*.51,.81),V3(-1.22,S*.70,1.12)},.04,10);
			Vent(Under,Steel,Glow,Frame::Look(V3(-.38,S*1.25,1.03),V3(0,S,0),V3(0,0,1)),.50,.42,5);
		}
		// A protected multi-lens sensor head, recessed between the raised collar.
		Kit& Head=M.Layer(C,ELayer::Dark,"sensorHead");
		Head.Loft({SecE(.16,.25,1.90,2.52,3.1,20),SecE(.52,.35,1.90,2.56,3.2,20),SecE(.94,.30,1.96,2.44,3.0,20)},true,true,true);
		Kit& Brow=M.Layer(C,ELayer::Paint,"sensorBrow");Brow.F=Frame::At(.75,0,2.48)*Frame::Pitch(-8);Brow.Block(V3(0,0,0),V3(.40,.40,.08),.045,.62,.7,-.03);Brow.F=Frame();
		Kit& Glass=M.Layer(C,ELayer::Glass,"sensorGlass");Glass.Block(V3(.953,0,2.25),V3(.028,.25,.054),.016,.90,.80);
		Kit& LensSteel=M.Layer(C,ELayer::Steel,"opticBezels");
		for(int S:{-1,1}){LensSteel.Tube(V3(.94,S*.20,2.09),V3(1.01,S*.20,2.09),.063,.063,16);Glass.Ellipsoid(V3(1.016,S*.20,2.09),V3(.014,.045,.045),16,8);}
		// Offset comms antenna and a small recessed rangefinder give the head scale.
		LensSteel.Tube(V3(.24,-.27,2.44),V3(.13,-.32,2.83),.014,.009,8);LensSteel.Ellipsoid(V3(.13,-.32,2.83),V3(.025,.025,.028),8,5);
		Glow.bCollide=false;Glow.Block(V3(1.18,0,.93),V3(.012,.17,.027),.008,.8);Glow.bCollide=true;
		Accent.bCollide=false;Accent.Block(V3(1.145,0,.74),V3(.01,.21,.022),.006,.85);Accent.bCollide=true;
		const Kit HullCopy=Hull;
		Vent(Under,Steel,Glow,Frame::Look(V3(1.36,0,1.70),V3(1,0,.1),V3(0,0,1)),.42,.22,3,.01);
		BoltRow(Steel,HullCopy,V3(.4,-.80,1.80),V3(.4,.80,1.80),V3(1,0,0),9,.019);
		for(int S:{-1,1})Stripe(Accent,HullCopy,-.85,.45,S*.93,2.7,.07,10);
		// Independent sacrificial armour sections retain the usual damage zones.
		// Spaced frontal cartridges sit outside the sculpted breast shell. Casting
		// onto the inner hull would bury some plates behind decorative armour.
		Under.Block(V3(1.28,0,1.07),V3(.055,.73,.47),.035);
		for(int Col=0;Col<3;++Col)for(int Row=0;Row<2;++Row)
			ArmorTile(M,T,"front"+std::to_string(Col)+std::to_string(Row),true,Frame::Look(V3(1.35,(Col-1)*.47,.83+Row*.45),V3(1,(Col-1)*.05,.04),V3(0,0,1)),.40,.37,.075,.40);
		for(int S:{-1,1})for(int I=0;I<2;++I)for(int R=0;R<2;++R)
			TileOn(M,HullCopy,T,"flank"+std::to_string(S)+std::to_string(I)+std::to_string(R),false,V3(-.51+I*.62,0,.77+R*.56),V3(0,S,0),.49,.43,.065,V3(0,0,1),.45);
		for(int S:{-1,1})for(int R=0;R<2;++R)TileOn(M,HullCopy,T,"back"+std::to_string(S)+std::to_string(R),false,V3(0,S*.34,.88+R*.51),V3(-1,0,0),.46,.40,.06,V3(0,0,1),.45);
		for(int S:{-1,1})
		{
			TileOn(M,HullCopy,T,"roof"+std::to_string(S),false,V3(-.35,S*.43,1.2),V3(0,0,1),.51,.38,.05,V3(1,0,0),.4);
			ArmorTile(M,T,"pelvis"+std::to_string(S),false,Frame::Look(V3(.54,S*.61,.24),V3(1,S*.2,-.2),V3(0,0,1)),.40,.26,.05,.4);
			const Kit HeadCopy=Head;TileOn(M,HeadCopy,C,"headPlate"+std::to_string(S),false,V3(.55,0,2.18),V3(0,S,0),.34,.21,.04,V3(0,0,1),.25);
		}
		// A shoulder joint, visible piston, cabling and layered forearm around a
		// real weapon mount; mirroring builds the other independently aimed arm.
		M.ArmPivot=V3(-.08,1.83,1.44);M.ShoulderMount=V3(-.45,1.00,2.34);
		Kit& ArmPaint=M.Layer(A,ELayer::Paint,"armHousing");Kit& ArmFrame=M.Layer(A,ELayer::Dark,"armStructure");Kit& ArmSteel=M.Layer(A,ELayer::Steel,"armActuators");Kit& ArmAccent=M.Layer(A,ELayer::Accent,"armMarkings");
		ArmPaint.Loft({SecE(-.43,.22,-.18,.30,3.6,20),SecE(-.10,.31,-.24,.39,3.7,20),SecE(.32,.29,-.20,.32,3.5,20),SecE(.49,.18,-.12,.19,3.1,20)},true,true,true);
		ArmFrame.Tube(V3(0,-.18,0),V3(0,.24,0),.21,.21,20);ArmSteel.Tube(V3(0,.19,0),V3(0,.26,0),.16,.16,18);
		ArmFrame.Block(V3(.02,.02,-.43),V3(.24,.22,.25),.07,.85,.80);
		ArmPaint.Block(V3(.30,.02,-.61),V3(.52,.28,.18),.075,.72,.87,-.02);
		ArmSteel.Tube(V3(-.22,.27,-.14),V3(.34,.25,-.49),.043,.027,12);
		ArmFrame.Tube(V3(-.24,.27,-.12),V3(.01,.26,-.31),.07,.07,12);
		ArmFrame.Hose({V3(-.29,-.18,-.09),V3(-.37,-.25,-.36),V3(.04,-.25,-.62),V3(.48,-.18,-.63)},.032,10);
		ArmAccent.bCollide=false;ArmAccent.Block(V3(.24,.307,-.60),V3(.31,.009,.026),.007,.65);ArmAccent.bCollide=true;
		Kit ArmHull=ArmPaint;ArmHull.Append(ArmFrame);
		TileOn(M,ArmHull,A,"armOuter",false,V3(.02,0,.08),V3(0,1,0),.42,.35,.05,V3(0,0,1),.45);
		TileOn(M,ArmHull,A,"armTop",false,V3(.10,0,.0),V3(0,0,1),.44,.31,.05,V3(1,0,0),.4);
		TileOn(M,ArmHull,A,"armRear",false,V3(.02,0,.02),V3(-1,0,0),.34,.32,.045,V3(0,0,1),.4);
		TileOn(M,ArmHull,A,"armUnder",false,V3(.28,0,-.48),V3(0,0,-1),.62,.32,.04,V3(1,0,0),.35);
		M.ArmMount=V3(.82,.02,-.62);M.GunScale=1.08;
		return M;
	}

	inline bool IsSculpted(const std::string& Id) { return Id == "corvid" || Id == "anvil" || Id == "heron" || Id == "aegis"; }

	inline Model Build(const std::string& Id)
	{
		if (Id == "corvid") return BuildCorvid();
		if (Id == "anvil") return BuildAnvil();
		if (Id == "heron") return BuildHeron();
		if (Id == "aegis") return BuildAegis();
		return Model();
	}
}
