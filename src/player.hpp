#pragma once
#include "audio.hpp"
#include "network.hpp"
#include <condition_variable>
#include <mutex>
#include <thread>

namespace q2 {
enum class Phase { Idle, Loading, Playing, Paused, Finished, Failed };
struct Status {
    Phase phase = Phase::Idle;
    int pos = 0, played = 0, duration = 0, retries = 0;
    string error;
};

class Player {
  public:
    Player(Network network, AudioState& controls);
    ~Player();
    void start(Stream media, int duration, int offset = 0);
    void pause();
    void seek(int ms);
    Status stop(bool keepOutput = false);
    Status status() const;

  private:
    void run();
    void decode(unsigned ticket, const Stream& media, int offset);
    void external(unsigned ticket, const Stream& media, int offset);
    Network net;
    AudioState& state;
    mutable std::mutex lock;
    std::condition_variable wake;
    bool closing = false, ready = false, paused = false, releaseOutput = false;
    std::atomic<unsigned> stamp{0};
    int jump = -1, begin = 0;
    Stream stream;
    Status info;
    std::thread worker;
};
struct Image {
    int size = 0;
    vector<uint32_t> pixels;
};
Image thumbnail(const string& bytes, int size);
} // namespace q2
