// Contact sheet of the code-painted weapon icons (Source/RobotDuel/Private/RobotWeaponIconArt.cpp), without the engine.
//
//   Tools\Icons\preview.cmd            builds this with the Visual Studio C++ tools and writes Saved\Icons\icons.bmp
//
// The sheet shows every icon at 128 px in colour, then the 32 px HUD size, the tintable mono style and the outline
// style used for guns the player has not built yet.
#include "../../Source/RobotDuel/Private/RobotWeaponIconArt.cpp"

#include <cstdio>
#include <cstdint>

namespace
{
	struct FSheet
	{
		int W, H;
		std::vector<unsigned char> Px; // BGRA
		FSheet(int InW, int InH) : W(InW), H(InH), Px(size_t(InW) * InH * 4)
		{
			for (int i = 0; i < W * H; ++i) { Px[i * 4] = 30; Px[i * 4 + 1] = 23; Px[i * 4 + 2] = 17; Px[i * 4 + 3] = 255; }
		}
		void Tile(int X, int Y, int S, const unsigned char* Back)
		{
			for (int y = 0; y < S; ++y) for (int x = 0; x < S; ++x) { unsigned char* O = &Px[(size_t(Y + y) * W + X + x) * 4]; O[0] = Back[2]; O[1] = Back[1]; O[2] = Back[0]; }
		}
		void Blit(int X, int Y, int S, const std::vector<unsigned char>& Src, const float* Tint)
		{
			for (int y = 0; y < S; ++y)
				for (int x = 0; x < S; ++x)
				{
					const unsigned char* I = &Src[(size_t(y) * S + x) * 4];
					unsigned char* O = &Px[(size_t(Y + y) * W + X + x) * 4];
					const float A = I[3] / 255.f;
					for (int c = 0; c < 3; ++c) O[2 - c] = (unsigned char)(I[c] * Tint[c] * A + O[2 - c] * (1.f - A));
				}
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
}

int main(int Argc, char** Argv)
{
	using namespace RobotIconArt;
	const char* Out = Argc > 1 ? Argv[1] : "icons.bmp";
	const int Cols = 9, N = Count(), Rows = (N + Cols - 1) / Cols, Big = 128, Pad = 8, Small = 32;
	const int RowH = Big + Pad + Small + Pad + 2 * (64 + Pad);
	FSheet Sheet(Cols * (Big + Pad) + Pad, Rows * RowH + Pad);
	const unsigned char Back[3] = { 20, 28, 36 };
	const float White[3] = { 1, 1, 1 }, Green[3] = { 0.32f, 0.95f, 0.48f }, Dim[3] = { 0.45f, 0.58f, 0.68f };
	std::vector<unsigned char> Buf(size_t(Big) * Big * 4);
	for (int i = 0; i < N; ++i)
	{
		const int X = Pad + (i % Cols) * (Big + Pad), Y = Pad + (i / Cols) * RowH;
		Sheet.Tile(X, Y, Big, Back);
		Paint(i, EStyle::Color, Buf.data(), Big, Big * 4); Sheet.Blit(X, Y, Big, Buf, White);
		int Sx = X;
		for (int S : { 32, 24, 48 })
		{
			Sheet.Tile(Sx, Y + Big + Pad, S, Back);
			std::vector<unsigned char> T(size_t(S) * S * 4); Paint(i, EStyle::Color, T.data(), S, S * 4); Sheet.Blit(Sx, Y + Big + Pad, S, T, White);
			Sx += S + 4;
		}
		std::vector<unsigned char> M(64 * 64 * 4);
		Sheet.Tile(X, Y + Big + Small + 2 * Pad + 16, 64, Back); Paint(i, EStyle::Mono, M.data(), 64, 256); Sheet.Blit(X, Y + Big + Small + 2 * Pad + 16, 64, M, Green);
		Sheet.Tile(X + 64, Y + Big + Small + 2 * Pad + 16, 64, Back); Paint(i, EStyle::Line, M.data(), 64, 256); Sheet.Blit(X + 64, Y + Big + Small + 2 * Pad + 16, 64, M, Dim);
		std::printf("%2d %s\n", i, Id(i));
	}
	if (!Sheet.Save(Out)) { std::printf("cannot write %s\n", Out); return 1; }
	std::printf("wrote %s (%d x %d)\n", Out, Sheet.W, Sheet.H);
	return 0;
}
