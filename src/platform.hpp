#pragma once
#include "core.hpp"
#include <array>
#include <memory>
namespace q2 {
constexpr int Width = 375, Height = 320;
using Frame = std::array<uint32_t, Width * Height>;
enum class Key { Back = 170, Play = 171, Center = 218, Prev = 222, Next = 223 };
struct Event {
    char type = 0, action = 0;
    int x = 0, y = 0;
    string text;
};
Event input(const string& msg);
// The firmware controls the physical backlight and restores its own level.
class Backlight {
    bool low = false;

  public:
    ~Backlight();
    void dim(bool simulated);
    bool wake(bool simulated);
};
class Platform {
    struct Impl;
    std::unique_ptr<Impl> impl;

  public:
    explicit Platform(bool headless, bool sourceMode = false);
    ~Platform();
    void present(const Frame& pixels);
    Event wait(int ms);
};
} // namespace q2
