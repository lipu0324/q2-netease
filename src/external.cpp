#include "bridge.hpp"
#include "player.hpp"
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

namespace q2 {
namespace {
// mpv keeps its usual CLI server. Our second IPC connection is also a
// lifetime handle: mpv exits if the Q2 closes the connection.
struct Control {
    int fd = -1;
    bool loaded = false, ended = false, eof = false, failed = false, closed = false;
    string incoming;
    ~Control() {
        if (fd >= 0) close(fd);
    }
    void command(std::initializer_list<JsonValue> args) {
        JsonValue request;
        for (const auto& a : args)
            request["command"].append(a);
        auto bytes = encode(request) + "\n";
        if (send(fd, bytes.data(), bytes.size(), MSG_NOSIGNAL) != ssize_t(bytes.size())) closed = true;
    }
    void readEvents(int& duration) {
        char block[4096];
        ssize_t n = recv(fd, block, sizeof block, MSG_DONTWAIT);
        if (n < 0 && (errno == EAGAIN || errno == EINTR)) return;
        if (n <= 0) {
            closed = true;
            return;
        }
        incoming.append(block, size_t(n));
        if (incoming.size() > 32768) throw Error("播放器消息过长");
        for (;;) {
            auto i = incoming.find('\n');
            if (i == string::npos) break;
            auto packet = incoming.substr(0, i);
            incoming.erase(0, i + 1);
            if (packet.empty()) continue;
            const auto msg = parse(packet);
            if (!msg.isObject()) continue;
            string event = value(msg["event"]);
            if (event == "file-loaded") {
                loaded = true;
            } else if (event == "end-file") {
                ended = true;
                auto reason = value(msg["reason"]);
                eof = reason == "eof";
                failed = reason == "error";
            } else if (event == "property-change" && value(msg["name"]) == "duration" &&
                       msg["data"].isNumeric()) {
                double sec = msg["data"].asDouble();
                if (sec > 0 && sec < 86400) {
                    loaded = true;
                    duration = int(sec * 1000);
                }
            }
        }
    }
};
} // namespace
void Player::external(unsigned ticket, const Stream& media, int offset) {
    auto cancelled = [this, ticket] { return stamp != ticket; };
    const auto& b = *media.bridge;
    Control ctrl;
    auto deadline = now() + 35000;
    while (!cancelled()) {
        ctrl.fd = accept4(b.server, nullptr, nullptr, SOCK_CLOEXEC | SOCK_NONBLOCK);
        if (ctrl.fd >= 0) break;
        if ((errno != EAGAIN && errno != EINTR) || now() >= deadline) throw Error("未能启动官方播放器");
        pollfd conn{b.server, POLLIN, 0};
        poll(&conn, 1, 30);
    }
    if (cancelled()) return;
    ctrl.command({"observe_property", 1, "duration"});
    Output out(state, cancelled);
    int64_t played = 0, frames = 0;
    int base = 0, duration = 0;
    bool halt = false, hadWriter = false;
    int16_t samples[2048];
    size_t pending = 0;
    deadline = now() + 25000;
    // The CLI may start an idle mpv and issue loadfile much later.
    int target = offset > 0 ? offset : -1;
    bool seeking = false;
    while (!cancelled()) {
        bool pauseNow = false;
        {
            std::lock_guard<std::mutex> guard(lock);
            if (cancelled()) return;
            pauseNow = paused;
            if (jump >= 0) {
                target = jump;
                // Keep a paused seek even if the daemon went away. On
                // resume the retry will open the song at this position.
                if (pauseNow) info.pos = target;
                jump = -1;
            }
            if (pauseNow)
                info.phase = Phase::Paused;
            else if (halt)
                info.phase = Phase::Loading;
        }
        if (pauseNow && !halt) out.suspend();
        if (halt != pauseNow && !ctrl.closed && !ctrl.ended)
            ctrl.command({"set_property", "pause", pauseNow});
        halt = pauseNow;
        if (target >= 0 && ctrl.loaded && !ctrl.closed && !ctrl.ended) {
            // Keep mpv from filling the small PCM FIFO while it resets the decoder.
            if (!halt) ctrl.command({"set_property", "pause", true});
            ctrl.command({"seek", target / 1000.0, "absolute+exact"});
            out.clear();
            pending = 0;
            // Drain only the pre-seek bytes already in flight.
            for (int i = 0; i < 4 && read(b.pcm, samples, sizeof samples) > 0; ++i) {
            }
            if (!halt) ctrl.command({"set_property", "pause", false});
            base = target;
            frames = 0;
            seeking = true;
            deadline = now() + 3500;
            std::lock_guard<std::mutex> guard(lock);
            if (!cancelled()) info.pos = target;
            target = -1;
        }
        // A daemon disconnect, stop or quit is not the end of this track.
        // While paused, wait for resume before attempting reconnection.
        if (!halt && !ctrl.eof && (ctrl.closed || ctrl.ended)) {
            if (ctrl.failed && !played) throw Error("官方播放器无法播放此曲");
            throw Error("连接中断，点播放重试");
        }
        if (halt) deadline = now() + (seeking ? 3500 : 25000);
        if (now() > deadline) throw Error("音频连接超时，点播放重试");
        pollfd io[] = {{ctrl.closed ? -1 : ctrl.fd, POLLIN, 0}, {halt ? -1 : b.pcm, POLLIN, 0}};
        int rc = poll(io, 2, 30);
        if (rc < 0 && errno == EINTR) continue;
        if (rc < 0) throw Error("音频通道不可用");
        if (io[0].revents) ctrl.readEvents(duration);
        if (halt) continue;
        if (io[1].revents & POLLIN) {
            auto bytes = reinterpret_cast<char*>(samples);
            auto n = read(b.pcm, bytes + pending, sizeof(samples) - pending);
            if (n < 0 && (errno == EINTR || errno == EAGAIN)) continue;
            if (n < 0) throw Error("音频读取失败");
            if (n > 0) {
                hadWriter = ctrl.loaded = true;
                if (target >= 0) continue;
                pending += size_t(n);
                int chunk = int(pending / 4);
                if (chunk) {
                    out.write(samples, chunk);
                    frames += chunk;
                    played += chunk;
                    pending -= size_t(chunk) * 4;
                    memmove(bytes, bytes + chunk * 4, pending);
                    // A few buffered chunks can arrive even when mpv stalled
                    // on seek. Reconnect at the saved offset if it stays silent.
                    if (frames >= sampleRate / 4) seeking = false;
                    deadline = now() + (seeking ? 3500 : 25000);
                    std::lock_guard<std::mutex> guard(lock);
                    if (cancelled()) return;
                    info.phase = Phase::Playing;
                    if (duration) info.duration = duration;
                    info.pos = base + int(frames * 1000 / sampleRate);
                    info.played = int(played * 1000 / sampleRate);
                }
                continue;
            }
        }
        if (ctrl.eof) break;
        if (hadWriter && (io[1].revents & POLLHUP)) {
            pollfd event{ctrl.fd, POLLIN, 0};
            if (poll(&event, 1, 30) > 0) ctrl.readEvents(duration);
        }
    }
    if (!cancelled()) {
        if (!played) throw Error("无可播放音频");
        out.drain();
    }
}
} // namespace q2
