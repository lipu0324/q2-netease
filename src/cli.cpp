#include "cli.hpp"
#include <algorithm>
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sstream>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

namespace q2 {
namespace {
int64_t modified(const string& path) {
    struct stat st{};
    if (stat(path.c_str(), &st)) return 0;
    return int64_t(st.st_mtim.tv_sec) * 1000000000 + st.st_mtim.tv_nsec;
}
void terminate(int pid) {
    if (pid <= 0 || waitpid(pid, nullptr, WNOHANG) != 0) return;
    kill(pid, SIGTERM);
    for (int i = 0; i < 12; ++i) {
        if (waitpid(pid, nullptr, WNOHANG) != 0) return;
        usleep(10000);
    }
    kill(pid, SIGKILL);
    while (waitpid(pid, nullptr, 0) < 0 && errno == EINTR) {
    }
}
vector<pid_t> children() {
    vector<pid_t> result;
    // Only children of this application. A CLI login may start a detached
    // poller, which this process adopts using PR_SET_CHILD_SUBREAPER.
    for (auto thread : {string("self/task/") + std::to_string(getpid()), string("thread-self")}) {
        std::istringstream ids(readFile("/proc/" + thread + "/children", 4096));
        int id;
        while (ids >> id)
            if (id > 0) result.push_back(id);
    }
    return result;
}
vector<char*> ptrs(vector<string>& values) {
    vector<char*> result;
    for (auto& s : values)
        result.push_back(s.data());
    result.push_back(nullptr);
    return result;
}
JsonValue object(const string& result) {
    try {
        return parse(result);
    } catch (const Error&) {
        // Some interactive versions prepend a single status line.
        auto p = result.find("\n{");
        if (p != string::npos) return parse(result.substr(p + 1));
        throw Error("官方 CLI 未返回有效数据");
    }
}
const JsonValue& data(const JsonValue& reply) {
    if (reply.isObject()) {
        for (auto key : {"data", "result"})
            if (!reply[key].isNull()) return reply[key];
    }
    return reply;
}
const JsonValue* rows(const JsonValue& v, bool playlists, int depth = 0) {
    if (v.isArray()) return &v;
    if (depth >= 4 || !v.isObject()) return nullptr;
    for (auto key : {"records", "items", "list", "data", "result", "playlist", "playlists", "songs",
                     "tracks", "songList", "dailySongs", "recommend", "resources", "favorites",
                     "heartbeat", "dailyRecommend", "radio"}) {
        if (playlists && (string(key) == "songs" || string(key) == "tracks")) continue;
        if (auto r = rows(v[key], playlists, depth + 1)) return r;
    }
    return nullptr;
}
string uuid(const JsonValue& v) {
    return value(v["encryptedId"], value(v["id"], value(v["playlistId"])));
}
bool failure(const JsonValue& v) {
    if (!v.isObject()) return false;
    int code = number(v["code"], 200);
    return (v["success"].isBool() && !v["success"].asBool()) || (code != 200 && code != 0);
}
} // namespace

OfficialCli::OfficialCli(Paths p, Cancel cancel, const string& appId)
    : paths(std::move(p)), stop(std::move(cancel)) {
    script = paths.root + "/cli/node_modules/@music163/ncm-cli/dist/index.js";
    runtime = paths.root + "/cli/node";
    if (access(runtime.c_str(), X_OK) || access(script.c_str(), R_OK))
        throw Error("请安装含官方 CLI 的完整包", -3);
    prctl(PR_SET_CHILD_SUBREAPER, 1, 0, 0, 0);
    const auto store = paths.data + "/.config/ncm-cli/credentials.enc.json";
    const auto receipt = paths.data + "/.cli-app";
    auto keyTime = modified(paths.data + "/private.pem");
    // A receipt is written only after both config commands have succeeded.
    // Once verified, the user can remove the original PEM from the SD card.
    if (!modified(store) || readFile(receipt, 256) != appId || keyTime > modified(receipt)) {
        if (!keyTime) throw Error("首次配置需要 private.pem", -3);
        unlink(receipt.c_str());
        execute({"appId"}, true);
        execute({"privateKey"}, true);
        if (!modified(store)) throw Error("官方 CLI 未能保存配置", -3);
        writeFile(receipt, appId);
    }
    if (modified(paths.data + "/.config/ncm-cli/tokens.enc.json")) valid = check();
}
OfficialCli::~OfficialCli() {
    cancelLogin();
    // Stopping a detached worker may make its daemon and mpv our children.
    for (int pass = 0; pass < 4; ++pass) {
        auto ids = children();
        if (ids.empty()) break;
        for (auto id : ids)
            terminate(id);
    }
    while (waitpid(-1, nullptr, WNOHANG) > 0) {
    }
}
string OfficialCli::execute(vector<string> args, bool setup, const string& pipe) {
    while (waitpid(-1, nullptr, WNOHANG) > 0) {
    }
    if (stop && stop()) throw Error("已取消");
    vector<string> argv = {runtime,
                           "--max-old-space-size=24",
                           "--max-semi-space-size=1",
                           "--optimize-for-size",
                           "--no-opt",
                           setup ? paths.root + "/cli/setup.cjs" : script};
    argv.insert(argv.end(), args.begin(), args.end());
    vector<string> env = {
        "HOME=" + paths.data,
        "LANG=C.UTF-8",
        "TMPDIR=/tmp",
        "PATH=" + paths.root + "/cli:/usr/bin:/bin:/usr/sbin:/sbin",
        "Q2_MPV=" + paths.root + "/cli/mpv-core",
        "SSL_CERT_FILE=" + paths.ca,
        "NODE_EXTRA_CA_CERTS=" + paths.ca,
        "NODE_OPTIONS=--max-old-space-size=24 --max-semi-space-size=1 --dns-result-order=ipv4first",
        "UV_THREADPOOL_SIZE=2"};
    if (!pipe.empty()) env.push_back("Q2_AUDIO_PIPE=" + pipe);
#ifdef Q2_TESTING
    for (auto name : {"LD_LIBRARY_PATH", "HTTPS_PROXY", "NO_PROXY"})
        if (auto v = getenv(name)) env.push_back(string(name) + "=" + v);
    if (auto opt = getenv("Q2_TEST_NODE_OPTIONS"))
        for (auto& s : env)
            if (s.find("NODE_OPTIONS=") == 0) s += " " + string(opt);
#endif
    auto av = ptrs(argv), ep = ptrs(env);
    int channel[2];
    if (pipe2(channel, O_CLOEXEC)) throw Error("无法启动 CLI 通道");
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_adddup2(&actions, channel[1], STDOUT_FILENO);
    pid_t child = -1;
    int rc = posix_spawn(&child, runtime.c_str(), &actions, nullptr, av.data(), ep.data());
    posix_spawn_file_actions_destroy(&actions);
    close(channel[1]);
    if (rc) {
        close(channel[0]);
        throw Error("官方 CLI 启动失败");
    }
    fcntl(channel[0], F_SETFL, O_NONBLOCK);
    string output;
    int status = 0;
    auto until = now() + 65000;
    try {
        while (true) {
            if (stop && stop()) throw Error("已取消");
            if (now() > until) throw Error("官方 CLI 超时，请重试");
            char bytes[8192];
            auto n = read(channel[0], bytes, sizeof bytes);
            if (n > 0) {
                if (output.size() + size_t(n) > 4 * 1024 * 1024) throw Error("曲目过多，请使用搜索");
                output.append(bytes, size_t(n));
                continue;
            }
            if (n < 0 && errno != EINTR && errno != EAGAIN) throw Error("读取 CLI 输出失败");
            int w = waitpid(child, &status, WNOHANG);
            if (w == child) break;
            if (w < 0 && errno != EINTR) throw Error("官方 CLI 进程异常");
            if (!n)
                usleep(10000);
            else {
                pollfd fd{channel[0], POLLIN, 0};
                poll(&fd, 1, 40);
            }
        }
    } catch (...) {
        close(channel[0]);
        terminate(child);
        throw;
    }
    close(channel[0]);
    if (WIFEXITED(status) && WEXITSTATUS(status) != 0 && output.empty() && args.size() >= 2 &&
        args[0] == "recommend" && args[1] == "heartbeat")
        throw Error("心动模式不可用，请检查网络或权限");
    if (!WIFEXITED(status) || (WEXITSTATUS(status) != 0 && (setup || output.empty())))
        throw Error(setup ? "配置官方 CLI 失败" : "CLI 执行失败，请检查网络", setup ? -3 : 0);
    return output;
}
JsonValue OfficialCli::run(vector<string> args, const string& intent, const string& pipe) {
    bool heartbeat = args.size() >= 2 && args[0] == "recommend" && args[1] == "heartbeat";
    if (!intent.empty()) args.insert(args.end(), {"--userInput", intent});
    auto output = execute(std::move(args), false, pipe);
    // ncm-cli can start mpv successfully without printing JSON. For playback
    // only, the IPC connection and PCM frames confirm that audio really starts.
    if (!pipe.empty() && output.find_first_not_of(" \r\n\t") == string::npos)
        return JsonValue(Json::objectValue);
    if (heartbeat && (output.find("Usage: ncm-cli") != string::npos ||
                      output.find("unknown command") != string::npos))
        throw Error("当前 CLI 未提供心动模式");
    auto v = object(output);
    if (failure(v)) {
        string msg = value(v["message"], value(v["error"]));
        int code = number(v["code"]);
        if (code == 401 || (code >= 1406 && code <= 1408) || msg.find("未登录") != string::npos ||
            msg.find("重新登录") != string::npos) {
            valid = false;
            throw Error("授权失效，请重新登录", 1406);
        }
        if (heartbeat && (msg.find("命令") != string::npos || msg.find("不支持") != string::npos))
            throw Error("当前 CLI 未提供心动模式");
        if (heartbeat && code == 404) throw Error("暂时没有心动推荐");
        if (msg.find("权限") != string::npos || msg.find("会员") != string::npos)
            throw Error("暂无播放或访问权限");
        if (msg.find("额度") != string::npos) throw Error("今日接口额度已用完");
        if (msg.find("配置") != string::npos || msg.find("签名") != string::npos)
            throw Error("请检查应用凭据");
        if (msg.find("daemon") != string::npos || msg.find("Daemon") != string::npos)
            throw Error("播放服务无响应，请重试", Error::playerUnavailable);
        if (msg.find("mpv") != string::npos) throw Error("请检查 mpv 播放器");
        throw Error("云音乐操作失败，请重试");
    }
    return v;
}
bool OfficialCli::check() {
    const auto result = object(execute({"login", "--check"}));
    if (!result.isObject() || !result["success"].isBool()) throw Error("无法确认登录状态");
    return result["success"].asBool();
}
void OfficialCli::cancelLogin() {
    terminate(poller);
    poller = -1;
    deadline = 0;
}
Login OfficialCli::login(bool restart) {
    auto store = paths.data + "/.config/ncm-cli/tokens.enc.json";
    if (restart) {
        cancelLogin();
        auto before = children();
        const auto v = run({"login", "--background", "--output", "json"});
        for (int id : children())
            if (std::find(before.begin(), before.end(), id) == before.end()) {
                poller = id;
                break;
            }
        auto url = value(v["qrCodeUrl"], value(v["clickableUrl"]));
        if (url.empty() || url.size() > 512) throw Error("获取二维码失败");
        changedAt = modified(store);
        deadline = now() + 300000;
        return {801, url};
    }
    auto stamp = modified(store);
    bool exited = poller > 0 && waitpid(poller, nullptr, WNOHANG) == poller;
    if (exited) poller = -1;
    if (stamp != changedAt || exited || now() >= deadline) {
        changedAt = stamp;
        if (check()) {
            valid = true;
            cancelLogin();
            return {803, {}};
        }
        if (exited || now() >= deadline) {
            cancelLogin();
            return {800, {}};
        }
    }
    return {801, {}};
}
void OfficialCli::logout() {
    cancelLogin();
    run({"logout"});
    valid = false;
    favoriteId.clear();
    lyricId.clear();
    lyricOriginal.clear();
    lyricLines.clear();
}
string OfficialCli::profile() {
    const auto reply = run({"user", "info"}, "查看当前登录账号");
    const auto& obj = data(reply);
    if (!obj.isObject()) return "已登录";
    const auto& p = obj["profile"].isObject() ? obj["profile"] : obj;
    return plain(value(p["nickname"], value(p["nickName"], "已登录")));
}
Library OfficialCli::list(const Query& q) {
    // List commands default to 20 or 30 entries. playlist tracks returns a
    // bare array without a total, so look ahead one song for the next page.
    auto paged = [&](vector<string> args, const string& intent) {
        args.insert(args.end(), {"--limit", "31", "--offset", std::to_string(q.offset)});
        return run(std::move(args), intent);
    };
    auto hearts = [&] {
        auto result = list({Feed::Playlist, favoriteId, q.offset, q.refresh});
        for (auto& t : result.tracks)
            t.liked = true;
        return result;
    };
    auto favorites = [&] {
        auto reply = run({"user", "favorite"}, "查看我喜欢的音乐");
        const auto& content = data(reply);
        favoriteId.clear();
        if (content.isObject())
            favoriteId = uuid(content["playlist"].isObject() ? content["playlist"] : content);
        if (favoriteId.empty() && reply.isObject()) favoriteId = value(reply["playlistId"]);
        return reply;
    };
    JsonValue reply;
    switch (q.type) {
    case Feed::Created:
        reply = paged({"playlist", "created"}, "查看创建的歌单");
        break;
    case Feed::Saved:
        reply = paged({"playlist", "collected"}, "查看收藏的歌单");
        break;
    case Feed::Playlist:
        reply = paged({"playlist", "tracks", "--playlistId", q.key}, "查看歌单歌曲");
        break;
    case Feed::Search:
        reply = paged({"search", "song", "--keyword", q.key}, "搜索歌曲 " + q.key);
        break;
    case Feed::Daily:
        reply = run({"recommend", "daily"}, "查看每日推荐");
        break;
    case Feed::Heart:
        if (q.offset > 0 && !q.refresh && !favoriteId.empty()) return hearts();
        reply = favorites();
        break;
    case Feed::Heartbeat:
        if (favoriteId.empty()) favorites();
        if (favoriteId.empty() || q.key.empty()) throw Error("未取得红心歌单编号，请刷新歌单");
        reply = run(
            {"recommend", "heartbeat", "--playlistId", favoriteId, "--songId", q.key, "--count", "20"},
            "心动模式推荐");
        break;
    case Feed::Radio:
        reply =
            run({"recommend", "fm", "--type", "mode", "--code", "DEFAULT", "--limit", "3"}, "私人漫游");
        break;
    }
    bool lists = q.type == Feed::Created || q.type == Feed::Saved;
    const auto& content = data(reply);
    const JsonValue* records = rows(content, lists);
    if (q.type == Feed::Heart && !records && !favoriteId.empty()) return hearts();
    if (!records) throw Error(lists ? "歌单数据不完整" : "歌曲数据不完整");
    Library lib;
    for (const auto& item : *records) {
        if (!item.isObject()) continue;
        if (lists) {
            auto id = uuid(item);
            if (!id.empty())
                lib.lists.push_back({id, plain(value(item["name"], value(item["playlistName"]))),
                                     value(item["coverImgUrl"]),
                                     number(item["trackCount"], number(item["songCount"]))});
        } else {
            auto song = parseSong(item["song"].isObject() ? item["song"] : item);
            if (song.id.empty()) continue;
            if (q.type == Feed::Heart) song.liked = true;
            if (song.original.empty()) song.original = value(item["originalId"]);
            lib.tracks.push_back(std::move(song));
        }
    }
    int count = int(lib.tracks.size() + lib.lists.size());
    if (!records->empty() && !count) throw Error("无法识别曲目编号");
    lib.total = q.offset + count;
    if (q.type == Feed::Radio || q.type == Feed::Daily || q.type == Feed::Heartbeat) return lib;
    if (content.isObject() && count >= 30)
        lib.total = std::max(lib.total, number(content["recordCount"]));
    if (lib.tracks.size() > 30) lib.tracks.resize(30);
    if (lib.lists.size() > 30) lib.lists.resize(30);
    return lib;
}
void OfficialCli::like(const string& id, bool on) {
    run({"song", on ? "like" : "dislike", "--songId", id}, on ? "喜欢当前歌曲" : "取消喜欢当前歌曲");
    favoriteId.clear();
}
vector<Line> OfficialCli::getLyrics(const string& id) {
    if (id == lyricId && !id.empty()) return lyricLines;
    const auto reply = run({"song", "lyric", "--songId", id}, "查看当前歌曲歌词");
    const auto& v = data(reply);
    if (!v.isString() && !v.isObject()) return {};
    if (v.isObject() && value(v["songId"], id) != id) return {};
    auto raw = v.isString()
                   ? value(v)
                   : value(v["lyric"], v["lrc"].isObject() ? value(v["lrc"]["lyric"]) : value(v["lrc"]));
    lyricLines = lyrics(raw);
    lyricId = id;
    lyricOriginal = v.isObject() ? value(v["originalId"]) : "";
    return lyricLines;
}
Stream OfficialCli::resolve(const string& id, const string& original, int bitrate) {
    if (id.empty()) throw Error("缺少官方播放编号");
    // Some song lists only include the opaque ID. The official lyric record
    // can also supply originalId. Reuse its lyrics on the player screen.
    string numberId = original;
    if (numberId.empty()) {
        getLyrics(id);
        if (lyricId == id) numberId = lyricOriginal;
    }
    if (numberId.empty() || numberId == "0" || numberId.find_first_not_of("0123456789") != string::npos)
        throw Error("缺少官方播放编号");
    Stream media;
    // The CLI daemon may remember the first pipe path across screen sessions.
    // Keep the directory for this process, but replace both endpoints per song.
    static const BridgeDirectory audioDirectory;
    media.bridge = std::make_shared<Bridge>(audioDirectory);
    media.requestedRate = bitrate;
    run({"play", "--song", "--encrypted-id", id, "--original-id", numberId, "--bitrate",
         std::to_string(bitrate)},
        "", audioDirectory.path);
    return media;
}
} // namespace q2
