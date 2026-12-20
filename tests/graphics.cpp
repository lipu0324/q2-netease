#include "draw.hpp"
#include <algorithm>
#include <chrono>
#include <iostream>

using namespace q2;
namespace {
void require(bool ok, const char* what) {
    if (!ok) throw std::runtime_error(what);
}

int luma(Color c) {
    return int((54 * ((c >> 16) & 255) + 183 * ((c >> 8) & 255) + 19 * (c & 255)) >> 8);
}

void check(Canvas& canvas) {
    auto original = backdrop({});
    require(original->image == canvas.pixels, "default scene must be stable");
    require(backdrop({65536, {}})->image == original->image, "malformed cover fallback");
    for (Color tint : {white, 0x0u, 0xff0000u, 0xff00u, 0xffu, 0xff00ffu, 0xffff00u}) {
        auto bgArt = backdrop({16, vector<Color>(16 * 16, tint)});
        for (auto c : bgArt->image)
            require((c >> 24) == 255 && luma(c) <= 87, "cover too bright");
        canvas.clear(bgArt);
        canvas.glass(9, 46, 355, 42, 13, Finish::Focus);
        for (int y = 50; y < 84; ++y)
            for (int x = 24; x <= 330; ++x)
                require(luma(canvas.pixels[y * Width + x]) <= 115, "focused row too bright");
    }
    Image edge{150, vector<Color>(150 * 150)};
    for (int y = 0; y < 150; ++y)
        std::fill_n(edge.pixels.begin() + y * 150 + 75, 75, 0xff0000u);
    auto glass = backdrop(edge);
    auto channel = [&](int x) { return int((glass->image[125 * Width + x] >> 16) & 255); };
    require(channel(185) > channel(155) + 20 && channel(215) > channel(185) + 20,
            "blur must spread an edge");
    for (int i = 130; i < 230; i++)
        require(std::abs(channel(i) - channel(i + 1)) < 11, "blur must be smooth");
    canvas.clear(glass);
    canvas.glass(-18, -17, 70, 53, 500);
    canvas.glass(Width - 3, Height - 3, 20, 14, 7);
    canvas.glass(0, 0, 0, 0, 0);
    canvas.cover({}, 24, 10, 152);
    canvas.picture(edge, -3, Height - 50, 60, 63, 24);
    require(canvas.pixels != glass->image, "paint on a private frame");
    canvas.clear(glass);
    require(canvas.pixels == glass->image, "restore a cached background");
    canvas.clear();
    require(canvas.pixels == original->image, "drop previous cover");
    Image album{Height, vector<Color>(Height * Height)};
    for (size_t i = 0; i < album.pixels.size(); ++i)
        album.pixels[i] = Color(0xff000000u | i);
    canvas.artwork(album);
    for (int y = 0; y < Height; ++y) {
        for (int x = 0; x < Width; ++x) {
            int col = x - (Width - Height) / 2;
            auto expected = col >= 0 && col < Height ? album.pixels[y * Height + col]
                                                     : original->image[y * Width + x];
            require(canvas.pixels[y * Width + x] == expected, "unobstructed cover and side margins");
        }
    }
    require(canvas.fit("远方的风", 42, 21, true) == 6, "UTF-8 title break");
    require(canvas.fit("夏", 17, 18, true) == 0, "narrow label");
}
void benchmark(Canvas& canvas) {
    using namespace std::chrono;
    Image album{Height, vector<Color>(Height * Height, 0xff171f54)};
    auto start = steady_clock::now();
    auto scene = backdrop(album);
    auto painted = steady_clock::now();
    constexpr int count = 24;
    for (int i = 0; i < count; ++i) {
        canvas.clear(scene);
        canvas.cover(album, 16, 54, 151);
        canvas.text(16, 231, 112, "潮汐来信", 19, white, Align::Left, true);
        canvas.text(16, 255, 149, "海岸线乐队", 14, white, Align::Left, false, 183);
        canvas.glass(132, 215, 36, 36, 18);
        canvas.icon(Icon::Heart, 150, 233, ink);
        for (int j = -2; j <= 2; ++j)
            canvas.text(189, 157 + 57 * j + i, 174, "潮汐带来远方的信", j == 0 ? 21 : 17, white,
                        Align::Left, true, j == 0 ? 255 : 145, abs(j) == 2 ? 1 : 0);
    }
    auto end = steady_clock::now();
    std::cout << "graphics passed, backdrop " << sizeof(Backdrop) << " B, blur "
              << duration_cast<microseconds>(painted - start).count() << " us, mean cached paint "
              << duration_cast<microseconds>(end - painted).count() / count << " us (" << count
              << " frames)\n";
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    Canvas canvas(argv[1]);
    check(canvas);
    benchmark(canvas);
}
