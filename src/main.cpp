#include "app.hpp"
#ifdef Q2_DEVICE
#include "source.hpp"
#endif
#include <csignal>
#include <cstdlib>
#include <iostream>
#include <sys/stat.h>
#include <unistd.h>
extern "C" {
#include <libavutil/log.h>
}

namespace q2 {
#ifdef Q2_TESTING
JsonValue App::inspect() const {
    constexpr const char* pages[] = {"setup",   "login",  "home",  "lists",    "songs",  "search",
                                     "playing", "lyrics", "queue", "settings", "logout", "details"};
    constexpr const char* phases[] = {"idle", "loading", "playing", "paused", "finished", "failed"};
    JsonValue v;
    auto& s = top();
    v["page"] = pages[int(s.page)];
    v["title"] = s.title;
    v["cursor"] = s.cursor;
    v["pending"] = s.pending;
    v["error"] = s.error;
    v["qr"] = qrStatus;
    v["count"] = rows();
    v["toast"] = toast;
    v["loginError"] = loginError;
    v["phase"] = phases[int(state.phase)];
    v["playingError"] = playError;
    v["position"] = state.pos;
    v["played"] = state.played;
    v["duration"] = state.duration;
    v["queue"] = int(queue.tracks.size());
    v["index"] = queue.index;
    v["order"] = int(queue.order);
    v["rate"] = personal ? cliRate : bitrate;
    v["volume"] = audio.level.load();
    v["radio"] = queue.radio;
    v["art"] = art.size;
    v["lines"] = int(lines.size());
    v["lyricRow"] = lyricRow;
    v["scrolling"] = lyricMovedAt != 0;
    v["trial"] = bool(playing && playing->trial);
    v["first"] = s.first;
    v["text"] = keyboard.text;
    v["history"] = int(keyboard.history.size());
    v["hint"] = keyboard.hint;
    v["offset"] = s.query.offset;
    v["waiting"] = waiting;
    v["fetching"] = fetching;
    if (auto t = queue.current()) {
        v["song"] = t->id;
        v["liked"] = t->liked;
        v["recommended"] = t->recommended;
    }
    return v;
}
static void command(App& app, const string& line) {
    if (line == "quit")
        app.done = true;
    else if (line.compare(0, 5, "text ") == 0)
        app.event({'s', 0, 0, 0, line.substr(5)});
    else if (line != "state" && line != "screen")
        app.event(input(line));
    app.update();
    if (line == "screen") {
        string raw;
        for (auto c : app.frame()) {
            raw += char(c >> 16);
            raw += char(c >> 8);
            raw += char(c);
        }
        std::cout.write(raw.data(), raw.size());
    } else
        std::cout << encode(app.inspect()) << '\n';
    std::cout.flush();
}
#endif

static int run(int argc, char** argv) {
    string path = std::getenv("Q2_APP_DIR") ? std::getenv("Q2_APP_DIR") : "";
    if (path.empty()) {
        path = argv[0];
        auto pos = path.rfind('/');
        path = pos == string::npos ? "." : path.substr(0, pos);
    }
    if (char* full = realpath(path.c_str(), nullptr)) {
        path = full;
        free(full);
    }
    Paths paths{path, path + "/userdata", path + "/assets/ca.pem"};
    if (mkdir(paths.data.c_str(), 0700) && errno != EEXIST) throw Error("无法创建用户目录");
    Network net{};
    net.ca = paths.ca;
    bool headless = false;
    AudioState controls;
#ifdef Q2_TESTING
    for (int i = 1; i < argc; i++) {
        string arg = argv[i];
        if (arg == "--headless")
            headless = controls.silent = true;
        else if (arg == "--fixture" && i + 1 < argc) {
            net.fixture = argv[++i];
            string prefix = "https://127.0.0.1:";
            if (net.fixture.compare(0, prefix.size(), prefix) ||
                net.fixture.find_first_not_of("0123456789", prefix.size()) != string::npos)
                throw Error("仅允许本机模拟");
        }
    }
#else
    (void)argc;
#endif
#ifdef Q2_DEVICE
    if (argc == 2 && string(argv[1]) == "--source") return serveSource(paths, net);
    if (std::getenv("Q2_POPUP") || std::getenv("Q2_URI")) return attachScreen(paths);
#endif
    Platform platform(headless);
    App app(paths, net, controls);
    while (!app.done) {
        if (app.update()) platform.present(app.frame());
        auto ev = platform.wait(30);
#ifdef Q2_TESTING
        if (ev.type == '!') {
            command(app, ev.text);
            continue;
        }
#endif
        app.event(ev);
    }
    return 0;
}
} // namespace q2
int main(int argc, char** argv) {
    umask(0077);
    std::signal(SIGPIPE, SIG_IGN);
    av_log_set_level(AV_LOG_QUIET);
    if (curl_global_init(CURL_GLOBAL_ALL) != CURLE_OK) return 1;
    int rc = 1;
    try {
        rc = q2::run(argc, argv);
    } catch (const q2::Error& e) {
        std::cerr << "Q2 Netease: " << e.what() << "\n";
    } catch (const std::exception&) {
        std::cerr << "Q2 Netease: 无法启动\n";
    }
    curl_global_cleanup();
    return rc;
}
