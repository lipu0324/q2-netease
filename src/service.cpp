#include "service.hpp"
#include "cli.hpp"
#include <algorithm>
#include <arpa/inet.h>
#include <cctype>
#include <ifaddrs.h>
#include <net/if.h>
#include <openssl/pem.h>
#include <sys/utsname.h>
#include <unistd.h>

namespace q2 {
namespace {
using Params = std::map<string, string>;
JsonValue fields(std::initializer_list<std::pair<string, JsonValue>> args = {}) {
    JsonValue v(Json::objectValue);
    for (const auto& [k, x] : args)
        v[k] = x;
    return v;
}
string ip() {
    string out;
    ifaddrs* interfaces = nullptr;
    if (getifaddrs(&interfaces)) return {};
    for (auto a = interfaces; a; a = a->ifa_next) {
        if (!a->ifa_addr || a->ifa_addr->sa_family != AF_INET || (a->ifa_flags & IFF_LOOPBACK) ||
            !(a->ifa_flags & IFF_UP))
            continue;
        char buf[INET_ADDRSTRLEN];
        if (inet_ntop(AF_INET, &reinterpret_cast<sockaddr_in*>(a->ifa_addr)->sin_addr, buf,
                      sizeof buf)) {
            out = buf;
            if (!strncmp(a->ifa_name, "wlan", 4)) break;
        }
    }
    freeifaddrs(interfaces);
    return out;
}
string sign(EVP_PKEY* key, const string& bytes) {
    std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> c(EVP_MD_CTX_new(), EVP_MD_CTX_free);
    size_t len = EVP_PKEY_size(key);
    vector<unsigned char> sig(len);
    if (!c || !EVP_DigestSignInit(c.get(), nullptr, EVP_sha256(), nullptr, key) ||
        !EVP_DigestSignUpdate(c.get(), bytes.data(), bytes.size()) ||
        !EVP_DigestSignFinal(c.get(), sig.data(), &len))
        throw Error("开放平台签名失败");
    string out(4 * ((len + 2) / 3) + 1, 0);
    int size = EVP_EncodeBlock(reinterpret_cast<unsigned char*>(out.data()), sig.data(), int(len));
    out.resize(size);
    return out;
}
string join(const Params& values, bool escape) {
    string s;
    for (const auto& [k, x] : values) {
        if (x.empty()) continue;
        if (!s.empty()) s += "&";
        s += k + "=";
        if (!escape)
            s += x;
        else {
            char* raw = curl_easy_escape(nullptr, x.c_str(), int(x.size()));
            if (!raw) throw Error("编码失败");
            s += raw;
            curl_free(raw);
        }
    }
    return s;
}
string explain(int code) {
    switch (code) {
    case 1402:
        return "签名无效，请检查私钥";
    case 1404:
        return "请校准 Q2 系统时间";
    case 1405:
        return "请检查 App ID";
    case 1406:
    case 1407:
    case 1408:
        return "授权失效，请重新登录";
    case -444:
    case -445:
    case -446:
        return "请求过快，稍后再试";
    case -461:
        return "今日接口额度已用完";
    case 400:
        return "请检查已分配的设备参数";
    case 300:
        return "应用未获此接口权限";
    case 10003:
        return "当前设备无播放权限";
    case 10004:
        return "需要会员或单独购买";
    default:
        return "云音乐请求失败 " + std::to_string(code);
    }
}
bool yes(const JsonValue& v, bool fallback = false) {
    return v.isBool() ? v.asBool() : number(v, fallback) != 0;
}
} // namespace
Track parseSong(const JsonValue& v) {
    Track t;
    if (!v.isObject()) return t;
    t.id = value(v["encryptedId"], value(v["id"], value(v["songId"])));
    t.original = value(v["originalId"], value(v["originalSongId"]));
    if (t.original.empty() && v.isMember("encryptedId") && value(v["id"]) != t.id)
        t.original = value(v["id"]);
    t.title = plain(value(v["name"], value(v["songName"], "未知曲名")));
    t.duration = std::max(0, number(v["duration"], number(v["dt"])));
    t.liked = yes(v["liked"], yes(v["isLiked"]));
    t.available = yes(v["playFlag"], true) && yes(v["visible"], true) && value(v["plLevel"]) != "none";
    t.alg = value(v["alg"]);
    t.album = plain(value(v["albumName"]));
    t.cover = value(v["coverImgUrl"], value(v["picUrl"], value(v["coverUrl"])));
    if (v["album"].isObject()) {
        t.album = plain(value(v["album"]["name"], t.album));
        if (t.cover.empty()) t.cover = value(v["album"]["coverImgUrl"], value(v["album"]["picUrl"]));
    }
    auto& artists = v["artists"].empty() ? v["fullArtists"] : v["artists"];
    if (artists.isArray())
        for (auto& a : artists) {
            if (!t.artist.empty()) t.artist += " / ";
            t.artist += plain(a.isObject() ? value(a["name"]) : value(a));
        }
    if (t.artist.empty()) t.artist = plain(value(v["artistName"], value(v["artist"], "未知歌手")));
    return t;
}
Service::~Service() = default;
bool Service::loggedIn() const {
    return cli ? cli->loggedIn() : !access.empty();
}

Service::Service(Paths p, Network n, Cancel cancel)
    : paths(std::move(p)), net(std::move(n)), stop(std::move(cancel)) {
    auto conf = readFile(paths.data + "/config.json", 16384);
    if (conf.empty()) throw Error("请配置开放平台应用", -3);
    JsonValue cfg;
    try {
        cfg = parse(conf);
    } catch (const Error&) {
        throw Error("请检查 config.json 格式", -3);
    }
    if (!cfg.isObject()) throw Error("请检查 config.json 格式", -3);
    appId = value(cfg["appId"]);
    secret = value(cfg["appSecret"]);
    if (appId.empty() || appId.size() > 128) throw Error("请检查 App ID", -3);
    const auto mode = value(cfg["mode"], "cli");
    if (mode == "cli") {
        cli = std::make_unique<OfficialCli>(paths, stop, appId);
        return;
    }
    if (mode != "iot") throw Error("未知的接入方式", -3);
    auto pem = readFile(paths.data + "/private.pem", 16384);
    if (pem.empty()) throw Error("缺少 private.pem", -3);
    if (pem.find("-----BEGIN") == string::npos) {
        string fixed = "-----BEGIN PRIVATE KEY-----\n";
        int i = 0;
        for (unsigned char c : pem)
            if (!isspace(c)) {
                fixed += char(c);
                if (++i % 64 == 0) fixed += '\n';
            }
        pem = fixed + "\n-----END PRIVATE KEY-----\n";
    }
    auto b = BIO_new_mem_buf(pem.data(), int(pem.size()));
    if (b) {
        key.reset(
            PEM_read_bio_PrivateKey(b, nullptr, [](char*, int, int, void*) { return 0; }, nullptr));
        BIO_free(b);
    }
    OPENSSL_cleanse(pem.data(), pem.size());
    if (!key || EVP_PKEY_base_id(key.get()) != EVP_PKEY_RSA) throw Error("私钥格式错误", -3);
    device = cfg["device"];
    if (!device.isObject()) throw Error("未配置厂商设备参数", -3);
    for (auto field : {"os", "model", "brand", "channel", "deviceType"})
        if (value(device[field]).empty()) throw Error("请填写已分配的设备参数", -3);
    struct utsname os{};
    uname(&os);
    for (auto& [k, x] : Params{{"osVer", os.release}, {"netStatus", "wifi"}})
        if (value(device[k]).empty()) device[k] = x;
    device["appVer"] = "0.4.3";
    auto id = readFile(paths.data + "/device", 128);
    if (id.empty()) {
        id = randomId();
        writeFile(paths.data + "/device", id);
    }
    if (id.size() > 64 || !std::all_of(id.begin(), id.end(), [](unsigned char c) { return isalnum(c); }))
        throw Error("设备标识无效");
    device["deviceId"] = id;
    const string saved = readFile(paths.data + "/session.json", 32768);
    if (!saved.empty()) {
        try {
            const auto session = parse(saved);
            if (value(session["appId"]) == appId && value(session["device"]) == id) {
                guest = value(session["guest"]);
                access = value(session["access"]);
                refresh = value(session["refresh"]);
                if (session["expiry"].isInt64()) expiry = session["expiry"].asInt64();
            }
        } catch (const std::exception&) {
            logout();
        }
    }
}
void Service::save() {
    writeFile(paths.data + "/session.json", encode(fields({{"appId", appId},
                                                           {"device", device["deviceId"]},
                                                           {"guest", guest},
                                                           {"access", access},
                                                           {"refresh", refresh},
                                                           {"expiry", Json::Int64(expiry)}})));
}
void Service::logout() {
    if (cli) return cli->logout();
    access.clear();
    refresh.clear();
    uniKey.clear();
    star.clear();
    radioType.clear();
    expiry = 0;
    unlink((paths.data + "/session.json").c_str());
    save();
}
void Service::tokens(const JsonValue& data) {
    string token = value(data["accessToken"]);
    if (token.empty() || token == "null") throw Error("授权信息不完整");
    access = token;
    if (!value(data["refreshToken"]).empty()) refresh = value(data["refreshToken"]);
    int life = number(data["expireTime"], number(data["expiresTime"], 604800));
    expiry = epoch() / 1000 + std::max(1, life);
    save();
}

JsonValue Service::request(const string& op, const JsonValue& biz, const string& token) {
    if (stop && stop()) throw Error("已取消");
    if (epoch() < 1704067200000LL) throw Error("请校准 Q2 系统时间");
    auto dev = device;
    if (value(dev["clientIp"]).empty()) dev["clientIp"] = ip();
    Params args = {{"accessToken", token},      {"appId", appId},
                   {"bizContent", encode(biz)}, {"device", encode(dev)},
                   {"signType", "RSA_SHA256"},  {"timestamp", std::to_string(epoch())}};
    args["sign"] = sign(key.get(), join(args, false));
    string url = net.api() + "/openapi/music/basic/" + op;
    string form = join(args, true);
    if (op == "recommend/songlist/get/v2") {
        url += "?" + form;
        form.clear();
    }
    const auto response =
        parse(net.fetch(url, form, 2 * 1024 * 1024, stop, op == "play/data/record" ? 4 : 12));
    int rc = number(response["code"]);
    if (rc != 200) throw Error(explain(rc), rc);
    int sub = number(response["subCode"], 200);
    if (sub != 200 && sub != 0) throw Error(explain(sub), sub);
    return response["data"];
}
void Service::renew() {
    if (refresh.empty() || secret.empty()) {
        logout();
        throw Error(explain(1406), 1406);
    }
    try {
        tokens(request(
            "user/oauth2/token/refresh/v2",
            fields({{"clientId", appId}, {"clientSecret", secret}, {"refreshToken", refresh}}), access));
    } catch (const Error& e) {
        if (e.code >= 1406 && e.code <= 1408) logout();
        throw;
    }
}
JsonValue Service::call(const string& op, const JsonValue& biz) {
    if (!loggedIn()) throw Error(explain(1406), 1406);
    bool renewed = expiry && expiry <= epoch() / 1000 + 15;
    if (renewed) renew();
    for (;;) {
        try {
            return request(op, biz, access);
        } catch (const Error& e) {
            if (e.code == 1406 && !renewed) {
                renew();
                renewed = true;
                continue;
            }
            if (e.code >= 1406 && e.code <= 1408) logout();
            throw;
        }
    }
}
Login Service::login(bool restart) {
    if (cli) return cli->login(restart);
    if (restart || uniKey.empty()) {
        if (guest.empty()) {
            auto data = request("oauth2/login/anonymous", fields({{"clientId", appId}}), "");
            guest = value(data["accessToken"]);
            if (guest.empty()) throw Error("获取设备授权失败");
            save();
        }
        auto data =
            request("user/oauth2/qrcodekey/get/v2", fields({{"type", 2}, {"expiredKey", "300"}}), "");
        uniKey = value(data["uniKey"]);
        string url = value(data["qrCodeUrl"]);
        if (uniKey.empty() || url.empty() || url.size() > 512) throw Error("获取二维码失败");
        qrExpiry = now() + 300000;
        return {801, url};
    }
    if (now() >= qrExpiry) return {800, {}};
    JsonValue data;
    try {
        data = request("oauth2/device/login/qrcode/get", fields({{"key", uniKey}, {"clientId", appId}}),
                       guest);
    } catch (const Error& e) {
        if (e.code >= 1406 && e.code <= 1408) {
            guest.clear();
            save();
        }
        throw;
    }
    int status = number(data["status"], 804);
    if (status == 803) {
        tokens(data["accessToken"]);
        uniKey.clear();
    }
    return {status, {}};
}
string Service::profile() {
    if (cli) return cli->profile();
    return plain(value(call("user/profile/get/v2", fields())["nickname"], "已登录"));
}
void Service::like(const string& id, bool on) {
    if (cli) return cli->like(id, on);
    call("playlist/song/like/v2", fields({{"songId", id}, {"isLike", on}}));
}
Library Service::list(const Query& q) {
    if (cli) return cli->list(q);
    Library lib;
    auto paging = fields({{"offset", q.offset}, {"limit", 30}});
    string pid = q.key;
    JsonValue page;
    switch (q.type) {
    case Feed::Created:
    case Feed::Saved:
        page =
            call(q.type == Feed::Created ? "playlist/created/get/v2" : "playlist/subed/get/v2", paging);
        if (!page["records"].isArray()) throw Error("歌单数据不完整");
        lib.total = number(page["recordCount"]);
        for (auto& row : page["records"]) {
            if (!value(row["id"]).empty())
                lib.lists.push_back({value(row["id"]), plain(value(row["name"])),
                                     value(row["coverImgUrl"]), number(row["trackCount"])});
        }
        return lib;
    case Feed::Heart:
        if (star.empty()) star = value(call("playlist/star/get/v2", fields())["id"]);
        if (star.empty()) throw Error("红心歌单不可用");
        pid = star;
        [[fallthrough]];
    case Feed::Playlist:
        paging["playlistId"] = pid;
        page = call("playlist/song/list/get/v5", paging);
        break;
    case Feed::Search:
        paging["keyword"] = q.key;
        page = call("search/song/get/v3", paging);
        break;
    case Feed::Daily:
        page = call("recommend/songlist/get/v2", fields({{"limit", 30}}));
        break;
    case Feed::Heartbeat:
        if (star.empty()) star = value(call("playlist/star/get/v2", fields())["id"]);
        if (star.empty() || q.key.empty()) throw Error("红心歌单不可用");
        try {
            page = call("song/play/intelligence/get",
                        fields({{"playlistId", star},
                                {"songId", q.key},
                                {"type", q.fromPlayer ? "fromPlayOne" : "fromPlayAll"},
                                {"count", 20}}));
        } catch (const Error& e) {
            if (e.code == 404) throw Error("暂时没有心动推荐");
            throw;
        }
        break;
    case Feed::Radio:
        if (radioType.empty()) {
            auto modes = call("private/fm/roaming/category", fields());
            for (const auto& group : modes["categoryList"]) {
                for (const auto& d : group["detailList"]) {
                    if (radioType.empty() || value(d["code"]) == "DEFAULT") {
                        radioType = value(group["type"]);
                        radioCode = value(d["code"]);
                    }
                }
            }
            if (radioType.empty() || radioCode.empty()) throw Error("无可用漫游模式");
        }
        page = call("private/fm/roaming/song/list",
                    fields({{"type", radioType}, {"code", radioCode}, {"limit", 3}}));
        break;
    }
    if (!page.isArray()) lib.total = number(page["trackCount"], number(page["recordCount"]));
    const auto& rows = page.isArray()             ? page
                       : page["tracks"].isArray() ? page["tracks"]
                                                  : page["records"];
    if (!rows.isArray()) throw Error("歌曲数据不完整");
    for (const auto& row : rows) {
        auto t = parseSong(row);
        if (t.id.empty()) continue;
        if (q.type == Feed::Daily) t.source = t.sourceId = "dailySongRecommend";
        if (q.type == Feed::Radio) t.source = t.sourceId = "userfm";
        if (q.type == Feed::Playlist || q.type == Feed::Heart) {
            t.source = "list";
            t.sourceId = pid;
        }
        if (q.type == Feed::Heart) t.liked = true;
        lib.tracks.push_back(std::move(t));
    }
    if (q.type == Feed::Heartbeat) lib.total = int(lib.tracks.size());
    return lib;
}

vector<Line> Service::getLyrics(const string& id) {
    if (cli) return cli->getLyrics(id);
    return lyrics(value(call("song/lyric/get/v2", fields({{"songId", id}}))["lyric"]));
}
Stream Service::resolve(const string& id, int bitrate, const string& original) {
    if (cli) return cli->resolve(id, original, bitrate);
    auto data = call("song/playurl/get/v2", fields({{"songId", id}, {"bitrate", bitrate}}));
    if (value(data["url"]).empty()) throw Error("暂无播放权限");
    Stream m;
    m.url = net.mediaUrl(value(data["url"]));
    m.size = std::max(0, number(data["size"]));
    m.rate = number(data["br"]);
    if (m.rate >= 10000) m.rate /= 1000;
    auto& trial = data["freeTrail"].isObject() ? data["freeTrail"] : data["freeTrial"];
    if (!trial.isNull()) {
        m.trial = true;
        m.start = number(trial["start"]);
        m.end = number(trial["end"]);
        if (m.start < 0 || m.end <= m.start || m.end > 86400) throw Error("试听范围无效");
    }
    return m;
}
void Service::report(const Record& r) {
    if (cli) return;
    auto& t = r.track;
    if (!r.end.empty() && r.played <= 0) return;
    int br = r.media.rate;
    auto p = fields({{"id", t.id},
                     {"type", "song"},
                     {"action", r.end.empty() ? "startplay" : "play"},
                     {"bitrate", br >= 1000 ? 1999
                                 : br > 320 ? 999
                                 : br > 192 ? 320
                                            : 128},
                     {"file", 4},
                     {"startLogTime", Json::Int64(r.started)},
                     {"alg", t.alg}});
    if (!t.source.empty()) {
        p["sourceType"] = t.source;
        p["sourceId"] = t.sourceId;
    }
    if (!r.end.empty()) {
        p["time"] = (t.duration > 0 ? std::min(t.duration, r.played) : r.played) / 1000.0;
        p["end"] = r.end;
    }
    if (r.media.trial) {
        p["isAudition"] = 1;
        p["auditionStart"] = r.media.start;
        p["auditionEnd"] = r.media.end;
    }
    call("play/data/record", p);
}
} // namespace q2
