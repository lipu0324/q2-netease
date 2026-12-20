#include "core.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <fcntl.h>
#include <fstream>
#include <openssl/rand.h>
#include <random>
#include <sstream>
#include <unistd.h>

namespace q2 {
using namespace std::chrono;
ClockMs now() {
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}
ClockMs epoch() {
    return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

bool firmwareHas(const string& word) {
    int fd = open("/tmp/q2-addon.caps", O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    char buf[4096];
    auto n = read(fd, buf, sizeof buf);
    close(fd);
    if (n <= 0 || n == sizeof buf) return false;
    std::istringstream input(string(buf, size_t(n)));
    string item;
    while (input >> item)
        if (item == word) return true;
    return false;
}

string readFile(const string& path, size_t limit) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return {};
    string data;
    char buf[4096];
    while (f) {
        f.read(buf, sizeof buf);
        data.append(buf, f.gcount());
        if (data.size() > limit) throw Error("文件过大");
    }
    return data;
}

void writeFile(const string& path, const string& bytes) {
    string tmp = path + ".XXXXXX";
    int fd = mkstemp(tmp.data());
    if (fd < 0) throw Error("无法写入，请检查存储卡");
    size_t off = 0;
    while (off < bytes.size()) {
        ssize_t n = write(fd, bytes.data() + off, bytes.size() - off);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        off += size_t(n);
    }
    bool ok = off == bytes.size() && fsync(fd) == 0;
    if (close(fd) || !ok || rename(tmp.c_str(), path.c_str())) {
        unlink(tmp.c_str());
        throw Error("保存失败，请检查存储卡");
    }
}

JsonValue parse(const string& data) {
    Json::CharReaderBuilder b;
    b["collectComments"] = false;
    b["stackLimit"] = 64;
    b["failIfExtra"] = true;
    b["rejectDupKeys"] = true;
    std::unique_ptr<Json::CharReader> r(b.newCharReader());
    JsonValue v;
    if (!r->parse(data.data(), data.data() + data.size(), &v, nullptr)) throw Error("无法解析数据");
    return v;
}

string encode(const JsonValue& data) {
    Json::StreamWriterBuilder b;
    b["indentation"] = "";
    b["emitUTF8"] = true;
    return Json::writeString(b, data);
}

string value(const JsonValue& v, const string& fallback) {
    return v.isString() || v.isIntegral() ? v.asString() : fallback;
}
int number(const JsonValue& v, int fallback) {
    if (v.isInt()) return v.asInt();
    if (!v.isString()) return fallback;
    string raw = v.asString();
    char* end = nullptr;
    errno = 0;
    auto n = strtol(raw.c_str(), &end, 10);
    return errno || end == raw.c_str() || *end || n > INT32_MAX || n < INT32_MIN ? fallback : int(n);
}
string plain(string s) {
    for (auto& c : s)
        if ((unsigned char)c < 32) c = ' ';
    return s;
}
string formatTime(int ms) {
    int s = std::max(0, ms) / 1000;
    char buf[24];
    snprintf(buf, sizeof buf, "%02d:%02d", s / 60, s % 60);
    return buf;
}
string randomId() {
    unsigned char bytes[16];
    if (RAND_bytes(bytes, sizeof bytes) != 1) throw Error("生成设备标识失败");
    string s;
    const char* hex = "0123456789abcdef";
    for (auto b : bytes) {
        s += hex[b >> 4];
        s += hex[b & 15];
    }
    return s;
}

vector<Line> lyrics(const string& raw) {
    std::istringstream in(raw);
    vector<Line> lines;
    string row;
    int offset = 0;
    while (std::getline(in, row) && lines.size() < 4096) {
        size_t pos = 0;
        vector<int> times;
        if (row.compare(0, 3, "\xef\xbb\xbf") == 0) pos = 3;
        while (pos < row.size() && row[pos] == '[' && times.size() < 64) {
            size_t end = row.find(']', pos);
            if (end == string::npos) break;
            auto tag = row.substr(pos + 1, end - pos - 1);
            pos = end + 1;
            if (tag.compare(0, 7, "offset:") == 0) {
                offset = std::clamp(number(tag.substr(7)), -600000, 600000);
                continue;
            }
            int m = 0, s = 0, n = 0;
            if (sscanf(tag.c_str(), "%4d:%2d%n", &m, &s, &n) != 2 || m < 0 || s < 0 || s >= 60) continue;
            int ms = 0;
            if (n < int(tag.size()) && (tag[n] == '.' || tag[n] == ':')) {
                int weight = 100;
                for (++n; n < int(tag.size()) && tag[n] >= '0' && tag[n] <= '9'; ++n) {
                    ms += (tag[n] - '0') * weight;
                    weight /= 10;
                }
            }
            if (n == int(tag.size())) times.push_back(60000 * m + s * 1000 + ms);
        }
        auto t = plain(row.substr(pos, 768));
        while (!t.empty() && t.back() == ' ')
            t.pop_back();
        if (!t.empty())
            for (int at : times)
                lines.push_back({at, t});
    }
    for (auto& l : lines)
        l.ms = std::max(0, l.ms - offset);
    std::stable_sort(lines.begin(), lines.end(), [](auto& a, auto& b) { return a.ms < b.ms; });
    return lines;
}
int currentLine(const vector<Line>& lines, int ms) {
    return int(std::upper_bound(lines.begin(), lines.end(), ms,
                                [](int a, const Line& b) { return a < b.ms; }) -
               lines.begin()) -
           1;
}
const Track* Queue::current() const {
    return index >= 0 && index < int(tracks.size()) ? &tracks[index] : nullptr;
}
void Queue::reset(vector<Track> page, int pos, bool fm) {
    tracks = std::move(page);
    radio = fm;
    if (order == Order::Heartbeat) order = Order::Sequential;
    select(pos);
}
void Queue::select(int pos) {
    index = pos >= 0 && pos < int(tracks.size()) ? pos : -1;
    upcoming.clear();
    history.clear();
}
int Queue::next(int step, bool automatic) {
    if (!current()) return -1;
    if (!radio && automatic && order == Order::RepeatOne) return index;
    if (!radio && order == Order::Shuffle) {
        if (step < 0) {
            if (history.empty()) return index;
            upcoming.push_back(index);
            index = history.back();
            history.pop_back();
        } else {
            if (upcoming.empty()) {
                for (int i = 0; i < int(tracks.size()); ++i)
                    if (i != index && tracks[i].available) upcoming.push_back(i);
                std::mt19937 rng(static_cast<unsigned>(now()));
                std::shuffle(upcoming.begin(), upcoming.end(), rng);
            }
            if (upcoming.empty()) return index;
            history.push_back(index);
            if (history.size() > tracks.size()) history.erase(history.begin());
            index = upcoming.back();
            upcoming.pop_back();
        }
        return index;
    }
    int n = int(tracks.size()), candidate = index;
    for (int i = 0; i < n; ++i) {
        candidate += step;
        if (candidate < 0 || candidate >= n) {
            if (radio || (automatic && order == Order::Sequential)) return -1;
            candidate = (candidate + n) % n;
        }
        if (tracks[candidate].available) return index = candidate;
    }
    return -1;
}
void Queue::remove(int pos) {
    if (pos < 0 || pos >= int(tracks.size())) return;
    tracks.erase(tracks.begin() + pos);
    select(tracks.empty() ? -1 : std::min(index - (pos < index), int(tracks.size()) - 1));
    if (current() && !current()->available) {
        for (size_t i = 1; i < tracks.size(); ++i) {
            auto nextIndex = (size_t(index) + i) % tracks.size();
            if (tracks[nextIndex].available) {
                select(int(nextIndex));
                return;
            }
        }
        select(-1);
    }
}
} // namespace q2
