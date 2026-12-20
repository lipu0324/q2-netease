#pragma once
#include "platform.hpp"
#include "player.hpp"
#include <ft2build.h>
#include <map>
#include <memory>
#include FT_FREETYPE_H
namespace q2 {
using Color = uint32_t;
constexpr Color bg = 0x111323, ink = 0xfffcfa, muted = 0xd3d5e2, quiet = 0xa2a6bc, red = 0xff5165,
                coral = 0xff4866, rose = 0xffa2aa, white = 0xffffff;
enum class Finish { Frost, Focus, Smoke, Coral };
struct Backdrop {
    static constexpr int w = Width / 5, h = Height / 5;
    Frame image;
    std::array<Color, w * h> frost;
};
std::shared_ptr<const Backdrop> backdrop(const Image& art);
enum class Icon {
    Back,
    More,
    Search,
    Heart,
    Liked,
    Play,
    Pause,
    Queue,
    Plus,
    Cross,
    Arrow,
    Fm,
    Repeat,
    One,
    Shuffle,
    Pulse,
    Ordered,
    Note,
    Album,
    Folder,
    Star,
    Equalizer,
    Clock,
    Power,
    Wave,
    Refresh,
    Person,
    Trash
};
enum class Align { Left, Center, Right };
class Canvas {
    struct Glyph {
        int advance = 0, left = 0, top = 0, w = 0, h = 0;
        vector<unsigned char> mask;
    };
    FT_Library lib = nullptr;
    FT_Face face = nullptr;
    std::map<uint64_t, Glyph> glyphs;
    std::shared_ptr<const Backdrop> base, scene;
    Glyph& glyph(unsigned code, int size, bool bold, int blur = 0);
    static int coverage(int dx, int dy, int radius);
    void dot(int x, int y, Color c, int alpha = 255);

  public:
    Frame pixels{};
    explicit Canvas(const string& path);
    ~Canvas();
    void clear(std::shared_ptr<const Backdrop> light = {});
    void glass(int x, int y, int w, int h, int radius, Finish style = Finish::Frost);
    void rect(int x, int y, int w, int h, Color color, int radius = 0, int opacity = 255);
    void disk(int x, int y, int radius, Color color);
    void ring(int x, int y, int radius, Color color, int thickness = 2);
    void line(int x, int y, int x2, int y2, Color color, int thickness = 2);
    void icon(Icon icon, int x, int y, Color color);
    void text(int x, int y, int width, const string& s, int size, Color color, Align align = Align::Left,
              bool bold = false, int opacity = 255, int blur = 0);
    size_t fit(const string& text, int width, int size, bool bold);
    void center(int y, const string& s, int size, Color color, int width = 345, bool bold = false);
    void artwork(const Image& image);
    void cover(const Image& image, int x, int y, int size);
    void picture(const Image& image, int x, int y, int w, int h, int radius, bool shade = false);
    void qr(const string& url);
};
} // namespace q2
