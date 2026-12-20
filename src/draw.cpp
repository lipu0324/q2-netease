#include "draw.hpp"
#include <algorithm>
#include <cmath>
#include <qrcodegen.hpp>
#include FT_OUTLINE_H
namespace q2 {
Canvas::Canvas(const string& path) {
    if (FT_Init_FreeType(&lib)) throw Error("字体引擎初始化失败");
    if (FT_New_Face(lib, path.c_str(), 0, &face)) {
        FT_Done_FreeType(lib);
        throw Error("缺少中文字体");
    }
    base = backdrop({});
    clear();
}
Canvas::~Canvas() {
    FT_Done_Face(face);
    FT_Done_FreeType(lib);
}
void Canvas::clear(std::shared_ptr<const Backdrop> light) {
    scene = light ? std::move(light) : base;
    pixels = scene->image;
}
void Canvas::dot(int x, int y, Color c, int a) {
    if (unsigned(x) >= Width || unsigned(y) >= Height || a <= 0) return;
    auto& dst = pixels[y * Width + x];
    if (a >= 255) {
        dst = c | 0xff000000;
        return;
    }
    unsigned b = 256 - a;
    dst = 0xff000000 | ((((c & 0xff00ff) * a + (dst & 0xff00ff) * b) >> 8) & 0xff00ff) |
          ((((c & 0xff00) * a + (dst & 0xff00) * b) >> 8) & 0xff00);
}
void Canvas::rect(int x, int y, int w, int h, Color c, int radius, int opacity) {
    if (w <= 0 || h <= 0) return;
    auto r = std::min({radius, w / 2, h / 2});
    for (int j = std::max(0, -y); j < std::min(h, Height - y); ++j) {
        int inset = 0;
        int d = std::min(j, h - 1 - j);
        if (d < r) {
            float dy = float(r) - d - .5f;
            float edge = r - std::sqrt(float(r * r) - dy * dy);
            inset = int(std::ceil(edge));
            dot(x + inset - 1, y + j, c, int((inset - edge) * opacity));
            dot(x + w - inset, y + j, c, int((inset - edge) * opacity));
        }
        int left = std::max(0, x + inset), right = std::min(Width, x + w - inset);
        if (opacity < 255) {
            for (int i = left; i < right; ++i)
                dot(i, y + j, c, opacity);
        } else if (right > left)
            std::fill_n(pixels.data() + (y + j) * Width + left, right - left, c | 0xff000000);
    }
}
void Canvas::disk(int x, int y, int r, Color c) {
    rect(x - r, y - r, 2 * r + 1, 2 * r + 1, c, r);
}
void Canvas::ring(int x, int y, int radius, Color color, int thickness) {
    for (int j = -radius; j <= radius; ++j)
        for (int i = -radius; i <= radius; ++i) {
            float d = std::sqrt(float(i * i + j * j));
            float a = std::min(radius + .5f - d, d - (radius - thickness - .5f));
            dot(x + i, y + j, color, int(255 * a));
        }
}
void Canvas::line(int x, int y, int x2, int y2, Color c, int thickness) {
    float dx = float(x2 - x), dy = float(y2 - y);
    float inv = 1.f / std::max(1.f, dx * dx + dy * dy);
    float r = (thickness + 1) * .5f;
    float shift = thickness % 2 ? 0.f : .5f;
    for (int v = std::min(y, y2) - thickness; v <= std::max(y, y2) + thickness; ++v)
        for (int u = std::min(x, x2) - thickness; u <= std::max(x, x2) + thickness; ++u) {
            float a = u - x + shift, b = v - y + shift;
            float t = std::clamp((a * dx + b * dy) * inv, 0.f, 1.f);
            a -= t * dx;
            b -= t * dy;
            dot(u, v, c, int(255 * (r - std::sqrt(a * a + b * b))));
        }
}

Canvas::Glyph& Canvas::glyph(unsigned code, int size, bool bold, int blur) {
    uint64_t k = uint64_t(blur) << 57 | uint64_t(bold) << 56 | uint64_t(size) << 32 | code;
    if (auto it = glyphs.find(k); it != glyphs.end()) return it->second;
    if (glyphs.size() > 640) glyphs.clear();
    auto& g = glyphs[k];
    FT_Set_Pixel_Sizes(face, 0, size);
    if (FT_Load_Char(face, code, FT_LOAD_NO_HINTING)) return g;
    auto f = face->glyph;
    if (bold && f->format == FT_GLYPH_FORMAT_OUTLINE)
        FT_Outline_Embolden(&f->outline, (size >= 19 ? 3 : 2) * size);
    if (FT_Render_Glyph(f, FT_RENDER_MODE_NORMAL)) return g;
    g.advance = int(f->advance.x + 32) >> 6;
    g.top = f->bitmap_top;
    g.left = f->bitmap_left;
    g.w = f->bitmap.width;
    g.h = f->bitmap.rows;
    g.mask.resize(g.w * g.h);
    for (int j = 0; j < g.h && g.w; j++)
        std::copy_n(f->bitmap.buffer + j * f->bitmap.pitch, g.w, g.mask.data() + j * g.w);
    // Cache softened glyphs once. Scrolling never blurs a full screen.
    if (blur && g.w && g.h) {
        const int w = g.w + blur * 2, h = g.h + blur * 2;
        vector<unsigned char> mask(w * h), tmp(w * h);
        for (int j = 0; j < g.h; ++j)
            std::copy_n(g.mask.data() + j * g.w, g.w, mask.data() + (j + blur) * w + blur);
        for (int n = 0; n < blur; n++) {
            for (int j = 0; j < h; ++j)
                for (int i = 0; i < w; ++i) {
                    int m = j * w + i;
                    tmp[m] =
                        (2 * mask[m] + (i ? mask[m - 1] : 0) + (i + 1 < w ? mask[m + 1] : 0) + 2) / 4;
                }
            for (int m = 0; m < w * h; ++m)
                mask[m] =
                    (2 * tmp[m] + (m >= w ? tmp[m - w] : 0) + (m + w < w * h ? tmp[m + w] : 0) + 2) / 4;
        }
        g.left -= blur;
        g.top += blur;
        g.w = w;
        g.h = h;
        g.mask = std::move(mask);
    }
    return g;
}
namespace {
unsigned decodeCodepoint(const string& s, size_t& at) {
    unsigned code = uint8_t(s[at++]);
    int count = code < 128 ? 0 : code < 224 ? 1 : code < 240 ? 2 : 3;
    if (count) code &= (1u << (6 - count)) - 1;
    for (int i = 0; i < count; i++) {
        if (at >= s.size() || (s[at] & 0xc0) != 0x80) {
            code = 0xfffd;
            break;
        }
        code = 64 * code + (s[at++] & 63);
    }
    return code;
}
} // namespace
size_t Canvas::fit(const string& s, int width, int size, bool bold) {
    for (size_t at = 0; at < s.size();) {
        size_t before = at;
        width -= glyph(decodeCodepoint(s, at), size, bold).advance;
        if (width < 0) return before;
    }
    return s.size();
}
void Canvas::text(int x, int y, int width, const string& s, int size, Color color, Align align,
                  bool bold, int opacity, int blur) {
    vector<unsigned> codes;
    int len = 0;
    for (size_t at = 0; at < s.size();) {
        unsigned code = decodeCodepoint(s, at);
        int advance = glyph(code, size, bold).advance;
        if (len + advance > width) {
            auto ellipsis = glyph(0x2026, size, bold).advance;
            while (!codes.empty() && len + ellipsis > width) {
                len -= glyph(codes.back(), size, bold).advance;
                codes.pop_back();
            }
            if (ellipsis <= width) {
                codes.push_back(0x2026);
                len += ellipsis;
            }
            break;
        }
        codes.push_back(code);
        len += advance;
    }
    if (align == Align::Center) x += (width - len) / 2;
    if (align == Align::Right) x += width - len;
    for (auto code : codes) {
        auto& g = glyph(code, size, bold, blur);
        for (int j = 0; j < g.h; j++)
            for (int i = 0; i < g.w; i++)
                dot(x + i + g.left, y + size * 37 / 100 + j - g.top, color,
                    g.mask[j * g.w + i] * opacity / 255);
        x += g.advance;
    }
}
void Canvas::center(int y, const string& s, int size, Color color, int width, bool bold) {
    text((Width - width) / 2, y, width, s, size, color, Align::Center, bold);
}
// Coverage of a round corner, measured at the pixel centre in 1/256 units.
int Canvas::coverage(int dx, int dy, int radius) {
    if (dx < 0 || dy < 0) return 0;
    if (dx >= radius || dy >= radius) return 256;
    float a = radius - dx - .5f, b = radius - dy - .5f;
    return std::clamp(int(256 * (radius + .5f - std::sqrt(a * a + b * b))), 0, 256);
}
void Canvas::picture(const Image& image, int x, int y, int w, int h, int radius, bool shade) {
    if (image.size <= 0 || image.size > Width ||
        image.pixels.size() != size_t(image.size) * image.size || w <= 0 || h <= 0)
        return;
    int side = std::max(w, h);
    int r = std::clamp(radius, 0, std::min(w, h) / 2);
    for (int j = 0; j < h; ++j) {
        int srcY = ((side - h) * (shade ? 44 : 50) / 100 + j) * image.size / side;
        int d = std::min(j, h - 1 - j);
        for (int i = 0; i < w; ++i) {
            int dx = std::min(i, w - 1 - i);
            int a = coverage(dx, d, r);
            if (!a) continue;
            int srcX = ((side - w) / 2 + i) * image.size / side;
            Color c = image.pixels[size_t(srcY) * image.size + srcX];
            dot(x + i, y + j, c, a);
            if (shade) {
                int dim = 10 + 119 * j * j / (h * h) + 103 * (w - i) * (w - i) / (w * w);
                dot(x + i, y + j, 0x080711, a * dim / 255);
            }
            if (d == 0 || dx == 0 || (dx < r && d < r)) {
                int border = a - coverage(dx - 1, d - 1, r - 1);
                dot(x + i, y + j, white, border * (18 + 43 * (h - j) / h) / 256);
            }
        }
    }
}
void Canvas::artwork(const Image& image) {
    if (image.size != Height || image.pixels.size() != Height * Height) {
        cover({}, (Width - Height) / 2, 0, Height);
        return;
    }
    // Leave only the two margins of the blurred artwork. Copy the entire
    // square, including corner pixels that may carry cover lettering.
    for (int row = 0; row < Height; ++row) {
        auto* to = pixels.data() + row * Width + (Width - Height) / 2;
        auto* from = image.pixels.data() + row * Height;
        for (int x = 0; x < Height; ++x)
            to[x] = 0xff000000u | from[x];
    }
}
void Canvas::cover(const Image& image, int x, int y, int size) {
    int corner = std::min(10, size / 5);
    if (size > 60) {
        for (int i = 4; i > 0; --i)
            rect(x - 2 * i, y + 6 - 2 * i, size + 4 * i, size + 4 * i, 0x040510, corner + 2 * i, 15);
    }
    if (image.size > 0) {
        picture(image, x, y, size, size, corner);
        return;
    }
    glass(x, y, size, size, corner, Finish::Smoke);
    int r = size * 2 / 5;
    x += size / 2;
    y += size / 2;
    disk(x, y, r, 0x0d0c19);
    for (int i = r; i > r * 2 / 5; i -= 4)
        ring(x, y, i, i == r ? 0x67677d : 0x302d42, 1);
    disk(x, y, size / 6, red);
    disk(x, y, std::max(size / 42, 1), bg);
}
void Canvas::qr(const string& url) {
    using qrcodegen::QrCode;
    auto q = QrCode::encodeText(url.c_str(), QrCode::Ecc::MEDIUM);
    int unit = 202 / (q.getSize() + 8), extent = q.getSize() * unit;
    rect(83, 53, 208, 208, white, 10);
    for (int y = 0; y < q.getSize(); y++)
        for (int x = 0; x < q.getSize(); x++)
            if (q.getModule(x, y))
                rect((Width - extent) / 2 + x * unit, 157 - extent / 2 + y * unit, unit, unit, 0);
}
void Canvas::icon(Icon kind, int x, int y, Color color) {
    auto l = [&](int a, int b, int c, int d, int w = 2) { line(x + a, y + b, x + c, y + d, color, w); };
    auto box = [&](int a, int b, int w, int h, int r = 1) { rect(x + a, y + b, w, h, color, r); };
    auto tri = [&](int sign, int at, int size) {
        for (int j = -size; j <= size; ++j) {
            int length = 3 * (size - abs(j)) + 1;
            for (int i = 0; i <= length / 2; ++i) {
                int alpha = std::clamp(128 * (length - 2 * i + 1), 0, 255);
                if (abs(j) == size) alpha = 93;
                dot(x + at + (sign > 0 ? i : -1 - i), y + j, color, alpha);
            }
        }
    };
    switch (kind) {
    case Icon::More:
        l(-3, -6, 3, 0);
        l(3, 0, -3, 6);
        break;
    case Icon::Back:
        l(4, -8, -4, 0);
        l(-4, 0, 4, 8);
        break;
    case Icon::Search:
        ring(x - 2, y - 2, 8, color);
        l(4, 4, 9, 9, 3);
        break;
    case Icon::Heart:
    case Icon::Liked: {
        constexpr int r = 12;
        for (int j = -r; j <= r; ++j)
            for (int i = -r; i <= r; ++i) {
                float u = float(std::abs(i)), v = float(j);
                // Two circular lobes, tangent to the diagonals at the sides.
                float dx = u - 4.28f, dy = v + 2.54f;
                float d = dy >= 0 && dy > dx ? (u + v - 10.25f) * .7071f
                                             : std::sqrt(dx * dx + dy * dy) - 6.02f;
                if (kind == Icon::Heart) d = std::abs(d + 1.f) - 1.f;
                dot(x + i, y + j, color, int(255 * (.5f - d)));
            }
        break;
    }
    case Icon::Play:
        tri(1, -5, 9);
        break;
    case Icon::Pause:
        box(-6, -8, 4, 17);
        box(3, -8, 4, 17);
        break;
    case Icon::Queue:
        l(-9, -6, 8, -6);
        l(-9, 0, 0, 0);
        l(-9, 6, -2, 6);
        tri(1, 4, 4);
        break;
    case Icon::Plus:
        l(-7, 0, 7, 0);
        l(0, -7, 0, 7);
        break;
    case Icon::Cross:
        l(-5, -5, 5, 5);
        l(5, -5, -5, 5);
        break;
    case Icon::Arrow:
        l(-6, 0, 6, 0);
        l(1, -5, 6, 0);
        l(1, 5, 6, 0);
        break;
    case Icon::Fm:
        l(-6, -5, 6, -10);
        box(-9, -5, 19, 13, 4);
        disk(x - 3, y + 1, 3, 0x394059);
        disk(x + 5, y + 2, 1, 0x394059);
        break;
    case Icon::Refresh:
    case Icon::Power:
        for (int j = -9; j <= 9; ++j)
            for (int i = -9; i <= 9; ++i) {
                bool gap = kind == Icon::Power ? j < 0 && std::abs(i) < 4 : i > 0 && j >= -3 && j < 2;
                if (gap) continue;
                float d = std::abs(std::sqrt(float(i * i + j * j)) - 8.f);
                dot(x + i, y + j, color, int(255 * (1.5f - d)));
            }
        if (kind == Icon::Power)
            l(0, -10, 0, 0);
        else {
            l(9, -8, 8, -3);
            l(8, -3, 3, -4);
        }
        break;
    case Icon::Repeat:
    case Icon::One:
        l(-9, 2, -9, -5);
        l(-9, -5, 8, -5);
        l(8, -5, 4, -9);
        l(9, -1, 9, 6);
        l(9, 6, -8, 6);
        l(-8, 6, -4, 10);
        if (kind == Icon::One) text(x - 5, y, 11, "1", 10, color, Align::Center);
        break;
    case Icon::Pulse:
        l(-10, 0, -6, 0);
        l(-6, 0, -3, -8);
        l(-3, -8, 1, 8);
        l(1, 8, 5, -4);
        l(5, -4, 7, 0);
        l(7, 0, 10, 0);
        break;
    case Icon::Shuffle:
        l(-8, 6, -4, 6);
        l(-4, 6, 5, -6);
        l(5, -6, 10, -6);
        l(7, -9, 10, -6);
        l(-8, -6, -4, -6);
        l(-4, -6, -1, -3);
        l(3, 3, 5, 6);
        l(5, 6, 10, 6);
        l(7, 9, 10, 6);
        break;
    case Icon::Ordered:
        for (int i = -1; i <= 1; ++i)
            box(-9, 6 * i - 1, 13, 2);
        tri(1, 6, 4);
        break;
    case Icon::Folder:
        l(-9, -6, -3, -6);
        l(-3, -6, 0, -3);
        l(0, -3, 9, -3);
        l(-9, -6, -9, 7);
        l(-9, 7, 9, 7);
        l(9, 7, 9, -3);
        l(-9, 0, 9, 0);
        break;
    case Icon::Star:
        l(0, -9, 3, -3);
        l(3, -3, 10, -2);
        l(10, -2, 5, 3);
        l(5, 3, 6, 9);
        l(6, 9, 0, 6);
        l(0, 6, -6, 9);
        l(-6, 9, -5, 3);
        l(-5, 3, -10, -2);
        l(-10, -2, -3, -3);
        l(-3, -3, 0, -9);
        break;
    case Icon::Album:
        ring(x, y, 9, color);
        ring(x, y, 3, color);
        break;
    case Icon::Clock:
        ring(x, y, 9, color);
        l(0, 0, 0, -5);
        l(0, 0, 4, 2);
        break;
    case Icon::Equalizer:
        for (int j = -1; j <= 1; j++) {
            l(-8, j * 6, 8, j * 6);
            box((j ? -3 : 4) - 1, j * 6 - 3, 3, 6);
        }
        break;
    case Icon::Note:
        disk(x - 4, y + 6, 4, color);
        box(-1, -8, 2, 14);
        l(0, -8, 7, -5, 3);
        break;
    case Icon::Wave:
        for (int i = -2; i <= 2; i++) {
            int h = i == -1 ? 18 : i == 1 ? 14 : i == 0 ? 10 : 7;
            box(i * 4 - 1, -h / 2, 3, h);
        }
        break;
    case Icon::Person:
        disk(x, y - 5, 5, color);
        box(-8, 2, 16, 8, 4);
        break;
    case Icon::Trash:
        box(-6, -4, 12, 13, 2);
        box(-9, -8, 18, 2);
        box(-3, -11, 6, 3);
        break;
    }
}
} // namespace q2
