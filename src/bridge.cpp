#include "bridge.hpp"
#include <cstring>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

namespace q2 {
BridgeDirectory::BridgeDirectory() {
    char pattern[] = "/tmp/q2-netease.XXXXXX";
    if (!mkdtemp(pattern)) throw Error("无法创建音频通道");
    path = pattern;
}
BridgeDirectory::~BridgeDirectory() {
    unlink((path + "/pcm").c_str());
    unlink((path + "/control").c_str());
    rmdir(path.c_str());
}
Bridge::Bridge(const BridgeDirectory& directory) {
    const auto& dir = directory.path;
    auto fifo = dir + "/pcm";
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    strcpy(addr.sun_path, (dir + "/control").c_str());
    unlink(addr.sun_path);
    unlink(fifo.c_str());
    server = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (server < 0 || bind(server, reinterpret_cast<sockaddr*>(&addr), sizeof addr) ||
        listen(server, 1) || mkfifo(fifo.c_str(), 0600) ||
        (pcm = open(fifo.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC)) < 0) {
        if (server >= 0) close(server);
        unlink(addr.sun_path);
        unlink(fifo.c_str());
        throw Error("无法初始化音频通道");
    }
    fcntl(pcm, F_SETPIPE_SZ, 4096);
}
Bridge::~Bridge() {
    close(server);
    close(pcm);
}
} // namespace q2
