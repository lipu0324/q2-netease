#include "draw.hpp"
#include <algorithm>
#include <cmath>

namespace q2 {
namespace {
constexpr int W = Backdrop::w, H = Backdrop::h;
using Map = std::array<Color, W * H>;

inline Color blend(Color a, Color b, int weight) {
    unsigned u = unsigned(weight), v = 256 - u;
    return ((((a & 0xff00ff) * v + (b & 0xff00ff) * u) >> 8) & 0xff00ff) |
           ((((a & 0x00ff00) * v + (b & 0x00ff00) * u) >> 8) & 0x00ff00);
}
Color rgb(int r, int g, int b) {
    return Color(std::clamp(r, 0, 255) << 16 | std::clamp(g, 0, 255) << 8 | std::clamp(b, 0, 255));
}
// Separable Gaussian on a 75 x 64 crop. Only a new cover runs these passes.
void gaussian(Map& source, int radius, float sigma) {
    Map tmp;
    std::array<int, 16> kernel{};
    int sum = 0;
    for (int d = 0; d <= radius; ++d) {
        kernel[d] = int(.5f + 1024 * std::exp(-.5f * d * d / (sigma * sigma)));
        sum += (d ? 2 : 1) * kernel[d];
    }
    auto pass = [&](const Map& from, Map& to, int stride, int limit) {
        for (int n = 0; n < W * H; n++) {
            int center = stride == 1 ? n % W : n / W;
            int r = 0, g = 0, b = 0;
            for (int d = -radius; d <= radius; ++d) {
                auto c = from[n + stride * std::clamp(d, -center, limit - 1 - center)];
                int k = kernel[std::abs(d)];
                r += int(c >> 16 & 255) * k;
                g += int(c >> 8 & 255) * k;
                b += int(c & 255) * k;
            }
            to[n] = rgb(r / sum, g / sum, b / sum);
        }
    };
    pass(source, tmp, 1, W);
    pass(tmp, source, W, H);
}
inline Color sample(const Map& field, int x, int y) {
    int i = x / 5, j = y / 5;
    int next = std::min(i + 1, W - 1);
    const auto* a = field.data() + j * W;
    const auto* b = field.data() + std::min(j + 1, H - 1) * W;
    int fx = (x % 5) * 51;
    return blend(blend(a[i], a[next], fx), blend(b[i], b[next], fx), (y % 5) * 51);
}
Color ground(float x, float y) {
    float dx = x - .18f, dy = y + .1f;
    auto weight = std::max(0.f, 1 - dx * dx - dy * dy * 2);
    return blend(0x09090c, 0x38202b, int(174 * weight * weight));
}
Color tone(Color c, int grain) {
    int r = int(c >> 16 & 255), g = int(c >> 8 & 255), b = int(c & 255);
    // Restrict peak luminance, even for white and highly saturated artwork.
    int lum = (54 * r + 183 * g + 19 * b) >> 8;
    int gain = std::min(256, 84 * 256 / std::max(1, lum));
    return rgb((r * gain >> 8) + grain, (g * gain >> 8) + grain, (b * gain >> 8) + grain);
}
} // namespace

std::shared_ptr<const Backdrop> backdrop(const Image& art) {
    auto output = std::make_shared<Backdrop>();
    auto& field = output->frost;
    bool valid = art.size > 0 && art.size <= Width && size_t(art.size) * art.size == art.pixels.size();
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            Color c = ground(float(x) / W, float(y) / H);
            if (valid) {
                int u = (2 * x + 1) * art.size / (2 * W);
                // Bend the cover's horizon so the light falls across the sleeve.
                float a = float(x) / W, b = float(y) / H;
                float sourceY = .13f + .75f * b + .19f * std::cos(4.9f * a + 1.4f * b);
                int v = std::clamp(int(sourceY * art.size), 0, art.size - 1);
                auto pixel = art.pixels[size_t(v) * art.size + u];
                c = blend(c, pixel, 232);
            }
            field[y * W + x] = c;
        }
    }
    gaussian(field, 11, 4.2f);
    unsigned seed = 17439;
    for (int y = 0; y < Height; ++y) {
        int shade = valid ? 47 + 82 * y / Height : 0;
        for (int x = 0; x < Width; ++x) {
            Color c = blend(sample(field, x, y), 0x090911, shade + (valid ? 36 * x / Width : 0));
            seed = 1664525 * seed + 1013904223;
            auto grain = int(seed >> 30) - 1;
            output->image[y * Width + x] = 0xff000000 | tone(c, grain);
        }
    }
    // Frosted surfaces sample a second, softer version of the same art.
    gaussian(field, 15, 6.f);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            auto& c = field[y * W + x];
            c = tone(blend(c, 0x0e0e15, 65 + y * 102 / H), 0);
        }
    return output;
}
void Canvas::glass(int x, int y, int w, int h, int radius, Finish finish) {
    if (w < 2 || h < 2) return;
    int r = std::clamp(radius, 0, std::min(w, h) / 2);
    bool selected = finish == Finish::Focus, dark = finish == Finish::Smoke;
    bool warm = finish == Finish::Coral;
    Color tint = dark ? 0x080c19 : warm ? 0xfb3859 : 0xf2f5ff;
    int rim = selected ? 35 : warm ? 27 : dark ? 12 : 15;
    for (int j = std::max(0, -y); j < std::min(h, Height - y); ++j) {
        int d = std::min(j, h - 1 - j);
        int coat = (dark       ? 134
                    : warm     ? 196
                    : selected ? 28
                               : 12) +
                   (h - j) *
                       (dark       ? 18
                        : warm     ? 32
                        : selected ? 14
                                   : 13) /
                       h;
        int gleam = rim / 2 + (rim / 2 + 8) * (h - j) / h;
        Color shine = warm ? 0xffe0d6 : white;
        for (int i = std::max(0, -x); i < std::min(w, Width - x); ++i) {
            int col = x + i, row = y + j;
            int dx = std::min(i, w - 1 - i);
            int a = dx < r && d < r ? coverage(dx, d, r) : 256;
            if (!a) continue;
            auto& pixel = pixels[row * Width + col];
            Color c = blend(pixel, sample(scene->frost, col, row), 140);
            c = blend(c, tint, coat);
            if (dx == 0 || d == 0 || (dx < r && d < r)) {
                int inner = coverage(dx - 1, d - 1, r - 1);
                c = blend(c, shine, gleam * (256 - inner) / 256);
                if (a < 256) c = blend(pixel, c, a);
            } else if (j == 1)
                c = blend(c, shine, 6);
            pixel = c | 0xff000000;
        }
    }
}
} // namespace q2
