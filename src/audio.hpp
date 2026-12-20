#pragma once
#include "core.hpp"
#include <cstdio>
namespace q2 {
constexpr int sampleRate = 44100;
struct AudioState {
    std::atomic<int> level{30}, gain{-1};
    std::atomic<bool> ownsOutput{false}, volumeKnown{false};
    // Source mode shares the same decoder with the foreground-only player.
    bool source = false;
    std::atomic<bool> announced{false}, sourcePaused{false};
    bool silent = false;
    bool fast = false;
    string dump;
    void change(int delta);
    void giveBack();
    void feedback(int volume, const string& arg);
};
class Output {
  public:
    Output(AudioState& state, Cancel stop);
    ~Output();
    void write(int16_t* stereo, int frames);
    void suspend();
    void drain();
    void clear();

  private:
    void acquire();
    void openDevice(string device, const string& arg);
    string route;
    void release();
    AudioState& state;
    Cancel stop;
    void* pcm = nullptr;
    unsigned int sdl = 0;
    FILE* capture = nullptr;
    bool jack = false, mono = false, swap = false;
    ClockMs checked = 0;
};
} // namespace q2
