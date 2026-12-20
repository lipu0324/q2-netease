#include "source.hpp"
#include "app.hpp"
#include <algorithm>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sstream>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace q2 {
namespace {
constexpr auto pidFile = "/tmp/q2-netease";
constexpr auto screenSocket = "/tmp/q2-netease.screen.sock";
constexpr auto controlSocket = "/tmp/q2-netease.sock";
constexpr auto stateFile = "/tmp/q2-netease.state";
volatile std::sig_atomic_t exiting = 0;
void terminate(int) {
    exiting = 1;
}

struct Fd {
    int fd = -1;
    Fd() = default;
    Fd(const Fd&) = delete;
    Fd& operator=(const Fd&) = delete;
    ~Fd() { reset(); }
    void reset(int next = -1) {
        if (fd >= 0) close(fd);
        fd = next;
    }
    void bindLocal(const char* path, int type) {
        reset(socket(AF_UNIX, type | SOCK_CLOEXEC | SOCK_NONBLOCK, 0));
        sockaddr_un addr{};
        addr.sun_family = AF_UNIX;
        strcpy(addr.sun_path, path);
        unlink(path);
        if (fd < 0 || bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof addr) ||
            (type == SOCK_STREAM && listen(fd, 4)))
            throw Error("无法启动音乐服务");
    }
};

string label(const string& value, size_t limit = 255) {
    auto n = std::min(limit, value.size());
    while (n && n < value.size() && (value[n] & 0xc0) == 0x80)
        --n;
    return plain(value.substr(0, n));
}
} // namespace

// The firmware tracks this short-lived screen child. The service keeps the decoder,
// queue and UI state. Closing the connection returns the framebuffer to the firmware.
int attachScreen(const Paths& paths) {
    std::signal(SIGTERM, terminate);
    std::signal(SIGINT, terminate);
    Fd client;
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    strcpy(addr.sun_path, screenSocket);
    // Wi-Fi may still be bringing up the service when the row is pressed.
    std::unique_ptr<Platform> waiting;
    const auto start = now();
    bool offline = false;
    while (!exiting) {
        client.reset(socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0));
        if (client.fd < 0) return 1;
        if (!connect(client.fd, reinterpret_cast<sockaddr*>(&addr), sizeof addr)) break;
        if (errno != ENOENT && errno != ECONNREFUSED) return 1;
        if (!waiting || (!offline && now() - start >= 2000)) {
            offline = bool(waiting);
            if (!waiting) waiting = std::make_unique<Platform>(false, true);
            auto canvas = std::make_unique<Canvas>(paths.assets() + "noto.otf");
            canvas->clear();
            canvas->center(113, "网易云音乐", 25, ink, 345, true);
            canvas->center(161, offline ? "请连接或重新连接 Wi-Fi" : "正在连接音乐服务…", 18, muted);
            canvas->center(263, "按返回键退出", 15, quiet);
            waiting->present(canvas->pixels);
        }
        auto ev = waiting->wait(offline ? 400 : 100);
        if (ev.type == 'k' && ev.x == int(Key::Back) && ev.action == 'u') return 0;
    }
    if (exiting) return 0;
    // Release input and restore the display before the service takes them.
    waiting.reset();
    if (send(client.fd, "1", 1, MSG_NOSIGNAL) != 1) return 1;
    pollfd socketEvent{client.fd, POLLIN, 0};
    while (!exiting) {
        int n = poll(&socketEvent, 1, 200);
        if (n > 0 || (n < 0 && errno != EINTR)) return 0;
    }
    shutdown(client.fd, SHUT_WR);
    poll(&socketEvent, 1, 1500);
    return 0;
}

class Source {
    const Paths& paths;
    const Network& net;
    AudioState audio;
    Fd listener, control, screen, peer;
    std::unique_ptr<App> app;
    std::unique_ptr<Platform> platform;
    string last;
    ClockMs peerUntil = 0, lastUse = now(), publishAt = 0, volumeAt = 0;

    void detach() {
        if (app) {
            app->backlight.wake(false);
            app->downX = -1;
            app->hidden = true;
        }
        platform.reset();
        screen.reset();
        lastUse = now();
    }

    void attach() {
        if (screen.fd >= 0) return;
        try {
            platform = std::make_unique<Platform>(false, true);
            if (!app)
                app = std::make_unique<App>(paths, net, audio);
            else if (app->queue.current()) {
                app->replace(Page::Home);
                app->showPlayer();
            }
            app->hidden = false;
            app->dirty = true;
            screen.reset(peer.fd);
            peer.fd = -1;
        } catch (const Error&) {
            detach();
        }
    }

    bool inUse() const {
        return platform || (app && (app->playing || app->fetching || app->waitingMore));
    }

    void command() {
        char bytes[24];
        auto len = recv(control.fd, bytes, sizeof bytes, 0);
        if (len < 1 || len >= ssize_t(sizeof bytes) || !app || !app->queue.current()) return;
        string cmd(bytes, size_t(len));
        auto& a = *app;
        if (cmd == "n" || cmd == "b")
            a.advance(cmd == "n" ? 1 : -1);
        else if (cmd == "p")
            a.toggle();
        else if (cmd == "s") {
            if (a.fetching || a.waitingMore) {
                a.waitingMore = false;
                a.stop();
            } else if (a.playing && !audio.sourcePaused)
                a.player.pause();
        } else if (cmd == "P") {
            if (audio.sourcePaused || !a.playing) a.toggle();
        } else if (cmd.size() > 1 && cmd[0] == 'S' &&
                   cmd.find_first_not_of("0123456789", 1) == string::npos) {
            a.player.seek(int(std::min(86400000L, std::strtol(cmd.c_str() + 1, nullptr, 10))));
        }
    }

    void publish() {
        const auto time = now();
        const bool active = audio.ownsOutput;
        auto track = app ? app->queue.current() : nullptr;
        const bool paused = track && audio.sourcePaused && app->playing;
        string phase = active ? "playing" : paused ? "paused" : "stopped";
        string data = "state=" + phase + "\nwifi_hold=" + (inUse() ? "1\n" : "0\n");
        string stamp = data + "/" + std::to_string(app ? app->trackId.load() : 0) + "/" +
                       std::to_string(app ? app->sourceCover : 0);
        if (stamp == last && !track) return;
        if (stamp == last && time < publishAt && (!active || audio.announced)) return;
        if (track) {
            const auto& s = app->state;
            data += "track=" + label(track->id, 63) + "\ntitle=" + label(track->title) +
                    "\nartist=" + label(track->artist) + "\nalbum=" + label(track->album) +
                    "\nduration=" + std::to_string(s.duration ? s.duration : track->duration) +
                    "\nposition=" + std::to_string(s.pos) + "\nat=" + std::to_string(time) +
                    "\ncover=" + std::to_string(app->sourceCover) + "\n";
        }
        writeFile(stateFile, data);
        if (active) audio.announced = true;
        last = stamp;
        publishAt = time + 500;
    }

    void volume() {
        if (!platform || now() < volumeAt) return;
        volumeAt = now() + 250;
        std::istringstream status(readFile("/tmp/q2-player"));
        string line;
        while (std::getline(status, line)) {
            int v;
            if (sscanf(line.c_str(), "volume=%d", &v) == 1 && v >= 0 && v <= 100) {
                audio.level = v;
                audio.volumeKnown = true;
                return;
            }
        }
        audio.volumeKnown = false;
    }

  public:
    Source(const Paths& p, const Network& n) : paths(p), net(n) { audio.source = true; }
    ~Source() {
        detach();
        app.reset();
        for (auto path : {screenSocket, controlSocket, stateFile, "/tmp/q2-netease.state.jpg",
                          "/tmp/q2-netease.player", pidFile})
            unlink(path);
    }

    void run() {
        listener.bindLocal(screenSocket, SOCK_STREAM);
        control.bindLocal(controlSocket, SOCK_DGRAM);
        publish();
        writeFile(pidFile, std::to_string(getpid()) + "\n");
        while (!exiting) {
            pollfd fds[] = {{peer.fd < 0 ? listener.fd : -1, POLLIN, 0},
                            {peer.fd, POLLIN, 0},
                            {screen.fd, POLLIN, 0},
                            {control.fd, POLLIN, 0}};
            int ready = poll(fds, 4, platform ? 0 : app ? 40 : 1000);
            if (ready < 0 && errno == EINTR) continue;
            if (ready < 0) throw Error("音乐服务连接失败");
            if (fds[2].revents) detach();
            if (fds[1].revents) {
                char readyByte;
                if (recv(peer.fd, &readyByte, 1, 0) == 1 && readyByte == '1') attach();
                peer.reset();
            }
            if (peer.fd >= 0 && now() >= peerUntil) peer.reset();
            if (fds[0].revents && peer.fd < 0) {
                peer.reset(accept4(listener.fd, nullptr, nullptr, SOCK_NONBLOCK | SOCK_CLOEXEC));
                peerUntil = now() + 1000;
            }
            if (fds[3].revents) command();
            if (exiting) break;
            if (app) {
                if (app->update(bool(platform))) platform->present(app->frame());
                volume();
                if (platform) app->event(platform->wait(30));
                if (app->hidden || app->done) {
                    if (platform) detach();
                    if (app->done || !app->queue.current()) {
                        app.reset();
                        unlink("/tmp/q2-netease.state.jpg");
                    }
                }
            }
            if (inUse()) lastUse = now();
            if (app && now() - lastUse > 30000) {
                app.reset();
                unlink("/tmp/q2-netease.state.jpg");
            }
            publish();
        }
    }
};

int serveSource(const Paths& paths, const Network& net) {
    std::signal(SIGTERM, terminate);
    std::signal(SIGINT, terminate);
    Fd lock;
    lock.reset(open("/tmp/q2-netease.lock", O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600));
    if (lock.fd < 0) return 1;
    if (flock(lock.fd, LOCK_EX | LOCK_NB)) return errno == EWOULDBLOCK ? 0 : 1;
    Source service(paths, net);
    service.run();
    return 0;
}
} // namespace q2
