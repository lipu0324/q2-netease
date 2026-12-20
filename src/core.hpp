#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <json/json.h>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace q2 {
using std::string;
using std::vector;
using JsonValue = Json::Value;
using Cancel = std::function<bool()>;
using ClockMs = int64_t;
ClockMs now();
ClockMs epoch();
bool firmwareHas(const string& word);
string readFile(const string& path, size_t limit = 1024 * 1024);
void writeFile(const string& path, const string& bytes);
JsonValue parse(const string& data);
string encode(const JsonValue& data);
string value(const JsonValue& v, const string& fallback = {});
int number(const JsonValue& v, int fallback = 0);
string plain(string s);
string formatTime(int ms);
string randomId();
struct Error : std::runtime_error {
    static constexpr int playerUnavailable = -4;
    int code;
    explicit Error(string message, int status = 0) : std::runtime_error(message), code(status) {}
};
struct Paths {
    string root, data, ca;
    string assets() const { return root + "/assets/"; }
};
struct Track {
    string id, title, artist, album, cover, alg, source, sourceId, original;
    int duration = 0;
    bool liked = false, available = true, recommended = false;
};
struct Playlist {
    string id, title, cover;
    int count = 0;
};
struct Library {
    vector<Playlist> lists;
    vector<Track> tracks;
    int total = 0;
};
struct Bridge;
struct Stream {
    string url;
    int rate = 0, requestedRate = 0;
    int64_t size = 0;
    bool trial = false;
    int start = 0, end = 0;
    std::shared_ptr<Bridge> bridge;
};
struct Line {
    int ms;
    string text;
};
vector<Line> lyrics(const string& raw);
int currentLine(const vector<Line>& lines, int ms);
enum class Order { Sequential, RepeatAll, RepeatOne, Shuffle, Heartbeat };
struct Queue {
    vector<Track> tracks;
    int index = -1;
    Order order = Order::Sequential;
    bool radio = false;
    const Track* current() const;
    int next(int step, bool automatic);
    void remove(int pos);
    void select(int pos);
    void reset(vector<Track> page, int pos, bool fm);

  private:
    vector<int> history, upcoming;
};
} // namespace q2
