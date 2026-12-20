#include "platform.hpp"
#include <algorithm>
#include <csignal>
#include <cstring>
#include <iostream>
#include <poll.h>
#include <sstream>
#include <unistd.h>
#ifdef Q2_DEVICE
#include <fcntl.h>
#include <linux/fb.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>
#else
#include <SDL2/SDL.h>
#endif

namespace q2 {
namespace {
volatile std::sig_atomic_t exiting = 0;
void terminate(int) {
    exiting = 1;
}
constexpr auto inputSocket = "/tmp/q2-netease.input.sock";
} // namespace
static constexpr auto dimFile = "/tmp/q2-netease.dim";
Backlight::~Backlight() {
#ifdef Q2_DEVICE
    if (low) unlink(dimFile);
#endif
}
void Backlight::dim(bool simulated) {
#ifdef Q2_DEVICE
    if (!simulated) {
        if (!firmwareHas("dim")) throw Error("此固件不支持调暗屏幕");
        writeFile(dimFile, "1");
    }
    low = !simulated;
#else
    (void)simulated;
#endif
}
bool Backlight::wake(bool simulated) {
#ifdef Q2_DEVICE
    if (low && !simulated) {
        low = false;
        return unlink(dimFile) == 0;
    }
#else
    (void)simulated;
#endif
    return false;
}
Event input(const string& msg) {
    Event ev;
    std::istringstream in(msg);
    if (!(in >> ev.type)) return {};
    switch (ev.type) {
    case 'k':
        if (!(in >> ev.action >> ev.x) || (ev.action != 'd' && ev.action != 'u')) return {};
        break;
    case 'w':
        if (!(in >> ev.x)) return {};
        ev.x = std::clamp(ev.x, -400, 400);
        break;
    case 'v':
        if (!(in >> ev.x)) return {};
        in >> ev.text;
        break;
    case 't':
        if (!(in >> ev.action >> ev.x >> ev.y) || ev.x < 0 || ev.y < 0 || ev.x >= Width ||
            ev.y >= Height)
            return {};
        break;
    default:
        return {};
    }
    return ev;
}

struct Platform::Impl {
    bool headless = false;
#ifdef Q2_DEVICE
    int fb = -1, sock = -1;
    fb_var_screeninfo view{};
    uint32_t* mem = nullptr;
    unsigned stride = 0, original = 0, bytes = 0;
    ~Impl() {
        if (mem) {
            view.yoffset = original;
            ioctl(fb, FBIOPAN_DISPLAY, &view);
            munmap(mem, bytes);
        }
        if (fb >= 0) close(fb);
        if (sock >= 0) {
            close(sock);
            unlink(inputSocket);
        }
    }
#else
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    SDL_Texture* texture = nullptr;
    ~Impl() {
        if (texture) SDL_DestroyTexture(texture);
        if (renderer) SDL_DestroyRenderer(renderer);
        if (window) SDL_DestroyWindow(window);
        if (!headless) SDL_Quit();
    }
#endif
};
Platform::~Platform() = default;
Platform::Platform(bool headless, bool sourceMode) : impl(std::make_unique<Impl>()) {
    auto& p = *impl;
    if (!sourceMode) {
        std::signal(SIGINT, terminate);
        std::signal(SIGTERM, terminate);
    }
    std::signal(SIGPIPE, SIG_IGN);
    p.headless = headless;
    if (headless) return;
#ifdef Q2_DEVICE
    fb_fix_screeninfo fixed{};
    p.fb = open("/dev/fb0", O_CLOEXEC | O_RDWR);
    auto& v = p.view;
    if (p.fb < 0 || ioctl(p.fb, FBIOGET_VSCREENINFO, &v) != 0 ||
        ioctl(p.fb, FBIOGET_FSCREENINFO, &fixed) != 0 || v.xres != Height || v.yres != Width ||
        v.bits_per_pixel != 32 || v.red.offset != 16 || v.yres_virtual < 2 * Width ||
        fixed.line_length < 4 * Height || fixed.line_length % 4 ||
        uint64_t(fixed.line_length) * 2 * Width > fixed.smem_len)
        throw Error("不支持的屏幕格式");
    p.stride = fixed.line_length / 4;
    p.original = v.yoffset;
    p.bytes = fixed.smem_len;
    void* mapped = mmap(nullptr, p.bytes, PROT_READ | PROT_WRITE, MAP_SHARED, p.fb, 0);
    if (mapped == MAP_FAILED) throw Error("无法映射屏幕");
    p.mem = static_cast<uint32_t*>(mapped);
    p.sock = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    strcpy(addr.sun_path, inputSocket);
    unlink(inputSocket);
    if (p.sock < 0 || bind(p.sock, reinterpret_cast<sockaddr*>(&addr), sizeof addr))
        throw Error("无法接收按键");
#else
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO) < 0) throw Error(SDL_GetError());
    p.window = SDL_CreateWindow("Q2 · 网易云音乐", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                Width * 2, Height * 2, SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE);
    if (!p.window) throw Error(SDL_GetError());
    p.renderer = SDL_CreateRenderer(p.window, -1, SDL_RENDERER_SOFTWARE);
    if (!p.renderer) throw Error(SDL_GetError());
    SDL_RenderSetLogicalSize(p.renderer, Width, Height);
    p.texture = SDL_CreateTexture(p.renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING,
                                  Width, Height);
    if (!p.texture) throw Error(SDL_GetError());
    SDL_StartTextInput();
#endif
}

void Platform::present(const Frame& pixels) {
    auto& p = *impl;
    if (p.headless) return;
#ifdef Q2_DEVICE
    auto offset = p.view.yoffset ? 0 : Width;
    for (int x = 0; x < Width; x++) {
        auto row = p.mem + (offset + x) * p.stride;
        for (int y = 0; y < Height; y++)
            row[Height - y - 1] = pixels[y * Width + x];
    }
    p.view.yoffset = offset;
    if (ioctl(p.fb, FBIOPAN_DISPLAY, &p.view)) throw Error("屏幕翻页失败");
#else
    SDL_UpdateTexture(p.texture, nullptr, pixels.data(), Width * 4);
    SDL_RenderClear(p.renderer);
    SDL_RenderCopy(p.renderer, p.texture, nullptr, nullptr);
    SDL_RenderPresent(p.renderer);
#endif
}
Event Platform::wait(int ms) {
    auto& p = *impl;
    if (exiting) return {'q', 0, 0, 0, {}};
#ifdef Q2_TESTING
    if (p.headless) {
        pollfd fd{STDIN_FILENO, POLLIN, 0};
        if (poll(&fd, 1, ms) <= 0) return {};
        string line;
        if (!std::getline(std::cin, line)) return {'q', 0, 0, 0, {}};
        return {'!', 0, 0, 0, line};
    }
#endif
#ifdef Q2_DEVICE
    pollfd fd{p.sock, POLLIN, 0};
    if (poll(&fd, 1, ms) > 0) {
        char buf[128];
        auto n = recv(p.sock, buf, sizeof buf, 0);
        if (n > 0 && n < ssize_t(sizeof buf)) return input(string(buf, n));
    }
#else
    SDL_Event e;
    if (SDL_WaitEventTimeout(&e, ms)) {
        switch (e.type) {
        case SDL_QUIT:
            return {'q', 0, 0, 0, {}};
        case SDL_WINDOWEVENT:
            return {'r', 0, 0, 0, {}};
        case SDL_TEXTINPUT:
            return {'s', 0, 0, 0, e.text.text};
        case SDL_MOUSEBUTTONDOWN:
        case SDL_MOUSEBUTTONUP:
            return {'t', e.type == SDL_MOUSEBUTTONDOWN ? 'd' : 'u', e.button.x, e.button.y, {}};
        case SDL_MOUSEMOTION:
            if (e.motion.state & SDL_BUTTON_LMASK) return {'t', 'm', e.motion.x, e.motion.y, {}};
            break;
        case SDL_MOUSEWHEEL:
            return {'w', 0, std::clamp(e.wheel.y, -10, 10) * 8, 0, {}};
        case SDL_KEYDOWN:
        case SDL_KEYUP: {
            char action = e.type == SDL_KEYDOWN ? 'd' : 'u';
            auto key = [&](Key k) { return Event{'k', action, int(k), 0, {}}; };
            switch (e.key.keysym.sym) {
            case SDLK_ESCAPE:
                return key(Key::Back);
            case SDLK_RETURN:
                return key(Key::Center);
            case SDLK_LEFT:
                return key(Key::Prev);
            case SDLK_RIGHT:
                return key(Key::Next);
            case SDLK_SPACE:
                return key(Key::Play);
            case SDLK_BACKSPACE:
                if (action == 'd') return {'b', 0, 0, 0, {}};
                break;
            case SDLK_UP:
            case SDLK_DOWN:
                if (action == 'd') return {'w', 0, e.key.keysym.sym == SDLK_UP ? 8 : -8, 0, {}};
                break;
            }
            break;
        }
        }
    }
#endif
    return {};
}
} // namespace q2
