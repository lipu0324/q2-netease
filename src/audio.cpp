#include "audio.hpp"
#include <algorithm>
#include <chrono>
#include <cstring>
#include <sstream>
#include <thread>
#ifdef Q2_DEVICE
#include <alsa/asoundlib.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <unistd.h>
#else
#include <SDL2/SDL.h>
#endif

namespace q2 {
using namespace std::chrono_literals;
static constexpr auto volumeFile = "/tmp/q2-netease.volume";
static constexpr auto audioFile = "/tmp/q2-netease.audio";
static int softGain(const string& arg) {
    return arg.empty() || arg.front() == 'h' ? -1 : std::clamp(number(arg), 0, 100);
}
void AudioState::feedback(int volume, const string& arg) {
    level = std::clamp(volume, 0, 100);
    gain = softGain(arg);
    volumeKnown = true;
}
void AudioState::change(int delta) {
    int v = std::clamp(level.load() + delta, 0, 100);
#ifdef Q2_DEVICE
    if (source) {
        if (!volumeKnown) throw Error("等待设备音量");
        static ClockMs seq = now();
        writeFile("/tmp/q2-netease.player",
                  std::to_string(++seq) + "\nvolume " + std::to_string(v) + "\n");
    } else if (!silent) {
        if (!firmwareHas("volume")) throw Error("此固件不支持应用调音量");
        if (!ownsOutput || !volumeKnown) throw Error("等待设备音量");
        writeFile(volumeFile, std::to_string(v));
    }
#endif
    level = v;
}

#ifdef Q2_DEVICE
static void dac(unsigned long op, int setting) {
    int fd = open("/dev/shanling_dac", O_CLOEXEC | O_RDWR);
    if (fd >= 0) {
        ioctl(fd, op, &setting);
        close(fd);
    }
}
static string usbCard() {
    std::istringstream in(readFile("/proc/asound/cards"));
    string line;
    while (std::getline(in, line)) {
        int card;
        if (line.find(": USB-Audio - ") != string::npos && sscanf(line.c_str(), "%d", &card) == 1)
            return "plughw:" + std::to_string(card) + ",0";
    }
    throw Error("USB 声卡未连接");
}
static bool enabled(const char* path) {
    int value = 0;
    int fd = open(path, O_CLOEXEC | O_RDONLY);
    if (fd >= 0) {
        if (read(fd, &value, sizeof value) != sizeof value) value = 0;
        close(fd);
    }
    return value > 0;
}
#endif

Output::Output(AudioState& controls, Cancel cancel) : state(controls), stop(std::move(cancel)) {
    try {
        if (!state.dump.empty()) {
            capture = fopen(state.dump.c_str(), "ab");
            if (!capture) throw Error("无法写入模拟音频");
        }
        if (!state.silent && !state.source) acquire();
    } catch (...) {
        release();
        throw;
    }
}
Output::~Output() {
    release();
}
void Output::acquire() {
#ifdef Q2_DEVICE
    if (state.source) {
        // The firmware polls .state every 500 ms and evicts the old PCM owner.
        state.ownsOutput = true;
        const auto timeout = now() + 3500;
        ClockMs ready = 0;
        while (!stop() && !state.sourcePaused && now() < timeout) {
            if (state.announced && !ready) ready = now() + 550;
            if (ready && now() >= ready) {
                std::istringstream out(readFile("/tmp/q2-netease.out", 64));
                string device, arg;
                if (out >> device >> arg) {
                    openDevice(device, arg);
                    return;
                }
            }
            std::this_thread::sleep_for(20ms);
        }
        if (!stop() && !state.sourcePaused) throw Error("未收到系统音频输出");
        return;
    }
    if (!firmwareHas("audio2")) throw Error("请升级支持 audio2 的固件");
    // Wait for the firmware to finish restoring the saved stock queue.
    auto until = now() + 2500;
    while (readFile(audioFile, 64) == "music") {
        if (stop() || now() >= until) throw Error("音频设备忙");
        std::this_thread::sleep_for(40ms);
    }
    if (stop()) throw Error("已取消");
    writeFile(audioFile, "game");
    state.ownsOutput = true;
    string device, arg;
    auto deadline = now() + 3500;
    while (now() < deadline) {
        // A premature "music" can be overwritten by a late acknowledgement.
        if (stop()) deadline = std::min(deadline, now() + 1500);
        std::this_thread::sleep_for(40ms);
        std::istringstream answer(readFile(audioFile, 64));
        if (answer >> device &&
            (device == "plughw:0,0" || device == "usb" || device == "plug:bluealsa")) {
            answer >> arg;
            break;
        }
        device.clear();
    }
    if (device.empty()) throw Error("无法取得音频，请检查固件");
    if (stop()) throw Error("已取消");
    if (firmwareHas("volume")) writeFile(volumeFile, "?");
    openDevice(device, arg);
#else
    SDL_AudioSpec want{};
    want.freq = sampleRate;
    want.format = AUDIO_S16SYS;
    want.channels = 2;
    want.samples = 1024;
    sdl = SDL_OpenAudioDevice(nullptr, 0, &want, nullptr, 0);
    if (!sdl) throw Error("无可用音频设备");
    SDL_PauseAudioDevice(sdl, 0);
#endif
}
#ifdef Q2_DEVICE
void Output::openDevice(string device, const string& arg) {
    if (device != "usb" && device != "plughw:0,0" && device != "plug:bluealsa")
        throw Error("不支持的音频输出");
    route = device;
    state.gain = softGain(arg);

    if (device == "usb") device = usbCard();
    jack = device == "plughw:0,0";
    snd_pcm_t* handle = nullptr;
    auto deadline = now() + (jack ? 2100 : 5100);
    while (!stop() && !state.sourcePaused && now() < deadline) {
        if (snd_pcm_open(&handle, device.c_str(), SND_PCM_STREAM_PLAYBACK, SND_PCM_NONBLOCK) == 0) break;
        handle = nullptr;
        std::this_thread::sleep_for(100ms);
    }
    if (!handle && (state.sourcePaused || stop())) return;
    if (!handle) throw Error("音频设备忙");
    pcm = handle;
    deadline = now() + 5000;
    while (!stop() && !state.sourcePaused) {
        int err = snd_pcm_set_params(handle, SND_PCM_FORMAT_S16_LE, SND_PCM_ACCESS_RW_INTERLEAVED, 2,
                                     sampleRate, 1, 90000);
        if (err == 0) break;
        if (err != -EBUSY || jack || now() > deadline) throw Error("输出格式不可用");
        std::this_thread::sleep_for(100ms);
    }
    if (state.sourcePaused || stop()) {
        release();
        return;
    }
    if (jack) {
        dac(0xc0044d1b, 0);
        dac(0xc0044d1f, 0);
    }
}
#endif
void Output::suspend() {
    if (state.source) release();
}
void Output::release() {
    if (capture) {
        fclose(capture);
        capture = nullptr;
    }
#ifdef Q2_DEVICE
    if (pcm) {
        auto handle = static_cast<snd_pcm_t*>(pcm);
        snd_pcm_drop(handle);
        snd_pcm_close(handle);
        pcm = nullptr;
        if (jack) dac(0xc0044d1f, 1);
    }
    if (state.source) {
        state.announced = false;
        state.ownsOutput = false;
    }
#else
    if (sdl) SDL_CloseAudioDevice(sdl);
#endif
}
// Close each PCM handle separately, keeping ownership between songs so
// the firmware's saved queue does not start playing in the gap.
void AudioState::giveBack() {
#ifdef Q2_DEVICE
    if (!source && ownsOutput.exchange(false)) {
        try {
            writeFile(audioFile, "music");
        } catch (...) {
            // Firmware also restores the output when the process exits.
        }
    }
#endif
}
void Output::clear() {
#ifdef Q2_DEVICE
    if (pcm) {
        auto handle = static_cast<snd_pcm_t*>(pcm);
        snd_pcm_drop(handle);
        snd_pcm_prepare(handle);
    }
#else
    if (sdl) SDL_ClearQueuedAudio(sdl);
#endif
}
void Output::drain() {
    auto deadline = now() + 1000;
    while (!stop() && now() < deadline) {
#ifdef Q2_DEVICE
        if (!pcm || snd_pcm_drain(static_cast<snd_pcm_t*>(pcm)) != -EAGAIN) break;
#else
        if (!sdl || !SDL_GetQueuedAudioSize(sdl)) break;
#endif
        std::this_thread::sleep_for(5ms);
    }
}
void Output::write(int16_t* samples, int frames) {
    if (frames <= 0) return;
    int v = state.gain;
#ifdef Q2_DEVICE
    if (!state.silent && now() - checked > 500) {
        if (state.source && pcm) {
            std::istringstream out(readFile("/tmp/q2-netease.out", 64));
            string device, arg;
            if (out >> device >> arg) {
                if (route != device) {
                    release();
                } else {
                    v = softGain(arg);
                    state.gain = v;
                }
            }
        }
        mono = enabled("/tmp/q2mono");
        swap = enabled("/tmp/q2swap");
        checked = now();
    }
    if (state.source && !pcm) {
        acquire();
        if (!pcm || stop() || state.sourcePaused) return;
        v = state.gain;
    }
#else
    if (!state.silent) v = state.level;
#endif
    const int scale = v < 0 ? 1000 : v < 50 ? 2 * v : 18 * v - 800;
    if (mono || swap || scale != 1000)
        for (int i = 0; i < 2 * frames; i += 2) {
            int a = samples[i], b = samples[i + 1];
            if (mono) a = b = (a + b) / 2;
            if (swap) std::swap(a, b);
            samples[i] = int16_t(a * scale / 1000);
            samples[i + 1] = int16_t(b * scale / 1000);
        }
    if (capture && fwrite(samples, 4, frames, capture) != size_t(frames))
        throw Error("写入测试输出失败");
    if (state.silent) {
        if (!state.fast)
            std::this_thread::sleep_for(std::chrono::microseconds(1000000LL * frames / sampleRate));
        return;
    }
#ifdef Q2_DEVICE
    auto handle = static_cast<snd_pcm_t*>(pcm);
    auto deadline = now() + 3000;
    while (frames && !stop() && !state.sourcePaused) {
        if (now() > deadline) throw Error("音频设备无响应");
        auto n = snd_pcm_writei(handle, samples, frames);
        if (n == 0 || n == -EAGAIN) {
            snd_pcm_wait(handle, 30);
            continue;
        }
        if (n < 0) {
            if (snd_pcm_recover(handle, int(n), 1) < 0) throw Error("音频输出已断开");
            continue;
        }
        samples += 2 * n;
        frames -= n;
    }
#else
    while (!stop() && SDL_GetQueuedAudioSize(sdl) > sampleRate * 4 / 10)
        std::this_thread::sleep_for(5ms);
    if (SDL_QueueAudio(sdl, samples, 4 * frames)) throw Error("音频输出错误");
#endif
}
} // namespace q2
