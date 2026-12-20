#include "player.hpp"
#include <chrono>
#include <iostream>
#include <thread>
using namespace q2;
using namespace std::chrono_literals;
int main(int argc, char** argv) {
    if (argc != 7) return 2;
    curl_global_init(CURL_GLOBAL_ALL);
    Network net{argv[1], argv[2]};
    AudioState controls;
    string mode = argv[6];
    controls.dump = argv[5];
    controls.silent = true;
    controls.fast = mode != "pause" && mode != "cancel";
    {
        Player p(net, controls);
        Stream media;
        media.url = net.fixture + "/files/" + argv[3];
        media.size = std::stoll(argv[4]);
        if (mode == "trial") {
            media.trial = true;
            media.start = 6;
            media.end = 8;
        }
        auto until = now() + 25000;
        p.start(media, 9000);
        bool checked = false;
        while (now() < until) {
            auto s = p.status();
            if (s.phase == Phase::Failed) {
                std::cerr << s.error << "\n";
                return 3;
            }
            if (s.phase == Phase::Finished) {
                std::cout << s.played << " " << s.pos << " " << s.retries << "\n";
                return !s.played || (mode == "pause" && !checked);
            }
            if (mode == "cancel" && now() > until - 24800) {
                p.stop();
                return 0;
            }
            if (mode == "pause" && s.pos > 350 && !checked) {
                p.pause();
                std::this_thread::sleep_for(200ms);
                auto at = p.status();
                if (at.phase != Phase::Paused) return 4;
                std::this_thread::sleep_for(150ms);
                if (p.status().pos != at.pos) return 5;
                p.seek(8000);
                std::this_thread::sleep_for(200ms);
                if (p.status().pos != 8000 || p.status().phase != Phase::Paused) return 6;
                p.pause();
                checked = true;
            }
            std::this_thread::sleep_for(10ms);
        }
    }
    return 1;
}
