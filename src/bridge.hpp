#pragma once
#include "core.hpp"
namespace q2 {
// The CLI can reuse a daemon with the first play command's environment.
struct BridgeDirectory {
    string path;
    BridgeDirectory();
    ~BridgeDirectory();
    BridgeDirectory(const BridgeDirectory&) = delete;
    BridgeDirectory& operator=(const BridgeDirectory&) = delete;
};
// Each track uses fresh endpoints so old PCM cannot reach the next track.
struct Bridge {
    int server = -1, pcm = -1;
    explicit Bridge(const BridgeDirectory& directory);
    ~Bridge();
    Bridge(const Bridge&) = delete;
    Bridge& operator=(const Bridge&) = delete;
};
} // namespace q2
