// Contact sheet of the HUD robot pictures (Source/RobotDuel/Private/RobotBodyIconArt.cpp), without the engine.
//
//   Tools\Icons\body_preview.cmd       builds this with the Visual Studio C++ tools and writes Saved\Icons\bodies.bmp
//
// The first rows show every frame on its usual legs, large and at the HUD's 1080p size, tinted the way the HUD tints
// the parts by health. The last rows show frames on every leg type and with every gun family.
#include "../../Source/RobotDuel/Private/RobotBodyIconArt.cpp"

#include <cstdio>
#include <cstdint>

namespace
{
	using namespace RobotBodyIcon;

	struct FFrame { const char* Id; const char* Cockpit; float W, H, D, Hip, Arm; int Cols, Rows; int ShL, ShR; };
	// Content/Data/RobotDuelData.json, chassis
	const FFrame Frames[] = {
		{ "scout", "nose", 1.8f, 1.6f, 1.5f, 2.3f, 1.f, 2, 2, 0, 0 },
		{ "panther", "cat", 1.5f, 1.1f, 2.7f, 1.7f, 0.7f, 2, 2, 0, 0 },
		{ "brawler", "top", 2.4f, 2.f, 1.9f, 2.5f, 1.f, 3, 2, 0, 1 },
		{ "juggernaut", "collar", 3.1f, 2.4f, 2.3f, 2.7f, 1.f, 3, 3, 1, 1 },
		{ "raider", "nose", 2.1f, 1.75f, 1.7f, 2.4f, 1.f, 2, 2, 1, 0 },
		{ "titan", "collar", 3.6f, 2.7f, 2.6f, 2.9f, 1.f, 4, 3, 1, 1 },
		{ "specter", "nose", 1.9f, 1.65f, 1.65f, 2.35f, 1.f, 2, 2, 0, 0 },
		{ "hornet", "top", 2.f, 1.7f, 1.6f, 2.35f, 1.f, 2, 2, 0, 1 },
		{ "warden", "collar", 2.7f, 2.2f, 2.1f, 2.6f, 1.f, 3, 2, 1, 0 },
		{ "corvid", "nose", 2.f, 1.5f, 2.2f, 2.35f, 0.9f, 2, 2, 0, 1 },
		{ "anvil", "collar", 3.f, 2.35f, 2.4f, 2.7f, 1.15f, 3, 3, 1, 1 },
		{ "heron", "top", 2.1f, 2.2f, 1.8f, 2.6f, 1.05f, 2, 3, 1, 0 },
		{ "aegis", "collar", 3.05f, 2.3f, 2.4f, 2.6f, 1.08f, 3, 2, 1, 1 },
	};
	struct FLegs { const char* Id; float HipMult; };
	const FLegs Legs[] = { { "walker", 1.f }, { "tracks", 0.62f }, { "strider", 1.12f }, { "paws", 1.f }, { "hover", 0.8f } };

	FSpec Spec(const FFrame& F, const FLegs& L, int GunSeed)
	{
		FSpec S;
		S.Chassis = F.Id; S.Legs = L.Id; S.CockpitStyle = F.Cockpit;
		S.W = F.W; S.H = F.H; S.D = F.D; S.Hip = F.Hip * L.HipMult; S.ArmScale = F.Arm; S.PlateCols = F.Cols; S.PlateRows = F.Rows;
		const EGun All[] = { EGun::Bullet, EGun::Shell, EGun::Rocket, EGun::Rail, EGun::Energy, EGun::Flame };
		S.Guns[0] = All[GunSeed % 6]; S.Guns[1] = All[(GunSeed + 1) % 6];
		if (F.ShL) S.Guns[2] = All[(GunSeed + 2) % 6];
		if (F.ShR) S.Guns[3] = All[(GunSeed + 3) % 6];
		return S;
	}

	float ToLinear(float C) { return C <= 0.04045f ? C / 12.92f : std::pow((C + 0.055f) / 1.055f, 2.4f); }
	float ToSrgb(float C) { C = C < 0.f ? 0.f : C > 1.f ? 1.f : C; return C <= 0.0031308f ? C * 12.92f : 1.055f * std::pow(C, 1.f / 2.4f) - 0.055f; }

	/** ARobotDuelHUD::HpColor */
	void HpColor(float F, float* Out)
	{
		if (F <= 0.f) { Out[0] = 0.08f; Out[1] = 0.1f; Out[2] = 0.11f; return; }
		// LerpUsingHSV between (0.85, 0.2, 0.15) and (0.3, 0.78, 0.45)
		const float H0 = 4.3f, S0 = 0.824f, V0 = 0.85f, H1 = 138.8f, S1 = 0.615f, V1 = 0.78f;
		const float H = H0 + (H1 - H0) * F, S = S0 + (S1 - S0) * F, V = V0 + (V1 - V0) * F;
		const float C = V * S, Hp = H / 60.f, X = C * (1.f - std::fabs(std::fmod(Hp, 2.f) - 1.f)), M = V - C;
		float R = 0, G = 0, B = 0;
		if (Hp < 1) { R = C; G = X; } else if (Hp < 2) { R = X; G = C; } else if (Hp < 3) { G = C; B = X; } else { G = X; B = C; }
		Out[0] = R + M; Out[1] = G + M; Out[2] = B + M;
	}

	struct FSheet
	{
		int W, H;
		std::vector<float> Px; // linear RGB
		FSheet(int InW, int InH) : W(InW), H(InH), Px(size_t(InW) * InH * 3)
		{
			for (int i = 0; i < W * H; ++i) { Px[i * 3] = 0.025f; Px[i * 3 + 1] = 0.035f; Px[i * 3 + 2] = 0.045f; }
		}
		/** One tile of the atlas, tinted (linear) and blended like a translucent canvas tile. */
		void Blit(int X, int Y, const std::vector<unsigned char>& Atlas, int Size, int Tile, const float* Tint, float Alpha)
		{
			const int Stride = Size * Grid * 4;
			for (int y = 0; y < Size; ++y)
				for (int x = 0; x < Size; ++x)
				{
					const unsigned char* I = &Atlas[size_t((Tile / Grid) * Size + y) * Stride + size_t((Tile % Grid) * Size + x) * 4];
					float* O = &Px[(size_t(Y + y) * W + X + x) * 3];
					const float A = I[3] / 255.f * Alpha;
					for (int c = 0; c < 3; ++c) O[c] = ToLinear(I[c] / 255.f) * Tint[c] * A + O[c] * (1.f - A);
				}
		}
		void Frame(int X0, int Y0, int X1, int Y1, const float* C)
		{
			for (int x = X0; x < X1; ++x) for (int c = 0; c < 3; ++c) { Px[(size_t(Y0) * W + x) * 3 + c] = C[c]; Px[(size_t(Y1 - 1) * W + x) * 3 + c] = C[c]; }
			for (int y = Y0; y < Y1; ++y) for (int c = 0; c < 3; ++c) { Px[(size_t(y) * W + X0) * 3 + c] = C[c]; Px[(size_t(y) * W + X1 - 1) * 3 + c] = C[c]; }
		}
		bool Save(const char* Path) const
		{
			FILE* F = std::fopen(Path, "wb");
			if (!F) return false;
			std::vector<unsigned char> Out(size_t(W) * H * 4);
			for (int i = 0; i < W * H; ++i) { for (int c = 0; c < 3; ++c) Out[i * 4 + 2 - c] = (unsigned char)(ToSrgb(Px[i * 3 + c]) * 255.f + 0.5f); Out[i * 4 + 3] = 255; }
			const uint32_t Size = uint32_t(Out.size()), Off = 54;
			unsigned char Hd[54] = { 'B', 'M' };
			auto U32 = [&](int At, uint32_t V) { Hd[At] = V & 255; Hd[At + 1] = (V >> 8) & 255; Hd[At + 2] = (V >> 16) & 255; Hd[At + 3] = (V >> 24) & 255; };
			U32(2, Off + Size); U32(10, Off); U32(14, 40); U32(18, uint32_t(W)); U32(22, uint32_t(-H)); Hd[26] = 1; Hd[28] = 32; U32(34, Size);
			std::fwrite(Hd, 1, 54, F); std::fwrite(Out.data(), 1, Out.size(), F); std::fclose(F);
			return true;
		}
	};

	/** Paints one robot the way the HUD does: parts by health, plate rims, ink. Mode picks the health picture. */
	void Draw(FSheet& Sheet, int X, int Y, int Size, const FSpec& S, int Mode, bool bBoxes)
	{
		std::vector<unsigned char> Atlas(size_t(Size) * Grid * Size * Grid * 4);
		const FIcon Icon = Paint(S, Size, Atlas.data(), Size * Grid * 4);
		const float Healthy[PartCount] = { 1, 1, 1, 1, 1, 1, 1, 1, 1, 1 };
		const float Hurt[PartCount] = { 0.75f, 0.45f, 0.f, 0.9f, 0.2f, 0.65f, 0.f, 1.f, 0.5f, 1.f };
		const float* Hp = Mode == 0 ? Healthy : Hurt;
		for (int P = 0; P < PartCount; ++P)
		{
			float Tint[3];
			HpColor(Hp[P], Tint);
			if (Hp[P] <= 0.f) { Tint[0] = 0.06f; Tint[1] = 0.07f; Tint[2] = 0.08f; }
			Sheet.Blit(X, Y, Atlas, Size, P, Tint, Hp[P] <= 0.f ? 0.9f : 1.f);
			const float Steel[3] = { 0.75f, 0.8f, 0.85f };
			if (Hp[P] > 0.f && P < GunArmL) Sheet.Blit(X, Y, Atlas, Size, PartCount + P, Steel, Mode == 0 ? 0.8f : 0.25f + 0.6f * Hp[P]);
		}
		const float White[3] = { 1, 1, 1 };
		Sheet.Blit(X, Y, Atlas, Size, InkTile, White, 1.f);
		if (bBoxes)
			for (int P = 0; P < LegR + 1; ++P)
			{
				const FPartInfo& I = Icon.Parts[P];
				if (!I.bVisible || I.LabelW <= 0.f) continue;
				const float Mark[3] = { 1.f, 1.f, 1.f };
				Sheet.Frame(X + int((I.LabelX - I.LabelW * 0.5f) * Size), Y + int((I.LabelY - I.LabelH * 0.5f) * Size), X + int((I.LabelX + I.LabelW * 0.5f) * Size), Y + int((I.LabelY + I.LabelH * 0.5f) * Size), Mark);
			}
	}
}

int main(int Argc, char** Argv)
{
	const char* Out = Argc > 1 ? Argv[1] : "bodies.bmp";
	const int Big = Argc > 2 ? std::atoi(Argv[2]) : 256, Small = 110, Pad = 10, Cols = 7;
	const int NFrames = int(sizeof(Frames) / sizeof(Frames[0])), NLegs = int(sizeof(Legs) / sizeof(Legs[0]));
	const int RowH = Big * 2 + Small + Pad * 4, Rows = (NFrames + Cols - 1) / Cols;
	FSheet Sheet(Cols * (Big + Pad) + Pad, Rows * RowH + 2 * (Big + Pad) + Pad);
	for (int i = 0; i < NFrames; ++i)
	{
		const int X = Pad + (i % Cols) * (Big + Pad), Y = Pad + (i / Cols) * RowH;
		const FLegs& L = Legs[std::strcmp(Frames[i].Id, "panther") == 0 ? 3 : 0];
		const FSpec S = Spec(Frames[i], L, i);
		Draw(Sheet, X, Y, Big, S, 0, false);
		Draw(Sheet, X, Y + Big + Pad, Big, S, 1, false);
		Draw(Sheet, X + (Big - Small) / 2 - Small / 2 - 4, Y + 2 * (Big + Pad), Small, S, 0, false);
		Draw(Sheet, X + (Big - Small) / 2 + Small / 2 + 4, Y + 2 * (Big + Pad), Small, S, 1, false);
	}
	// leg types and gun families
	const int LegY = Pad + Rows * RowH;
	for (int i = 0; i < NLegs; ++i)
	{
		Draw(Sheet, Pad + i * (Big + Pad), LegY, Big, Spec(Frames[2], Legs[i], i + 2), 0, false);
		Draw(Sheet, Pad + i * (Big + Pad), LegY + Big + Pad, Big, Spec(Frames[10 + (i % 3)], Legs[i], i + 4), 0, false);
	}
	Draw(Sheet, Pad + 5 * (Big + Pad), LegY, Big, Spec(Frames[5], Legs[1], 1), 0, false);
	Draw(Sheet, Pad + 6 * (Big + Pad), LegY, Big, Spec(Frames[1], Legs[3], 3), 0, false);
	Draw(Sheet, Pad + 5 * (Big + Pad), LegY + Big + Pad, Big, Spec(Frames[9], Legs[2], 0), 0, false);
	Draw(Sheet, Pad + 6 * (Big + Pad), LegY + Big + Pad, Big, Spec(Frames[0], Legs[4], 5), 0, false);
	if (!Sheet.Save(Out)) { std::printf("cannot write %s\n", Out); return 1; }
	std::printf("%s: %d frames\n", Out, NFrames);
	return 0;
}
