#pragma once
#include "draw.hpp"
#include "search.hpp"
#include "service.hpp"
#include <deque>
#include <optional>

namespace q2 {
enum class Page {
    Setup,
    Login,
    Home,
    Lists,
    Songs,
    Search,
    Playing,
    Lyrics,
    Queue,
    Settings,
    Logout,
    Details
};
inline bool playerView(Page p) {
    return p == Page::Playing || p == Page::Lyrics || p == Page::Details;
}
struct Screen {
    Page page;
    string title;
    int cursor = 0, first = 0;
    Query query;
    Library content;
    bool pending = false;
    string error;
    uint64_t serial = 0;
    ClockMs started = 0;
    std::shared_ptr<int> lifetime = std::make_shared<int>(0);
    bool canHeartbeat() const {
        return page == Page::Songs && query.type == Feed::Heart && !pending && error.empty() &&
               !content.tracks.empty();
    }
    Screen(Page which, string name = {}) : page(which), title(std::move(name)) {}
};
enum Action {
    Back = -1,
    Find = -2,
    Settings = -3,
    Mini = -4,
    Toggle = -5,
    Previous = -6,
    Next = -7,
    Heart = -8,
    ShowQueue = -9,
    Cycle = -10,
    NextView = -11,
    Retry = -12,
    Seek = -13,
    PreviousView = -14,
    ClearQueue = -15,
    Heartbeat = -16,
    Quality = -17,
    Add = 10000,
    Remove = 20000
};
struct Hit {
    int x, y, w, h, id;
};
class Jobs {
    using Done = std::function<void()>;
    using RequestFn = std::function<Done(Service&)>;
    struct Task {
        RequestFn task;
        std::function<void(Error)> fail;
        bool important;
        Cancel stale;
    };
    Paths paths;
    Network net;
    std::atomic<bool> quit{false};
    std::mutex lock;
    std::condition_variable signal;
    std::deque<Task> pending;
    std::deque<Done> results;
    bool active = false;
    std::atomic<bool> draining{false};
    std::thread worker;
    void run();

  public:
    Jobs(Paths p, Network n);
    ~Jobs();
    void submit(RequestFn job, std::function<void(Error)> fail, bool important = false,
                Cancel stale = {});
    void poll();
    void finish();
    bool cancelled() const { return quit || draining; }
};
class App {
    friend class Source;
    Paths paths;
    Network net;
    Canvas canvas;
    Keyboard keyboard;
    AudioState& audio;
    Player player;
    Backlight backlight;
    vector<Screen> stack;
    vector<Hit> hits;
    Queue queue;
    Status state;
    string user, toast, qrUrl, loginError, fatal;
    int qrStatus = 0, bitrate = 320, cliRate = 128, wheel = 0, downX = -1, downY = 0, downAction = 0;
    int lyricRow = -1;
    ClockMs lyricMovedAt = 0;
    ClockMs busyAt = 0, fetchAt = 0;
    ClockMs downAt = 0, toastUntil = 0, pollAt = 0, frameAt = 0, reportAt = 0;
    uint64_t serial = 0;
    std::atomic<unsigned> trackId{0}, queueId{0};
    std::atomic<bool> profileNeeded{false};
    bool starting = false, wordsPending = false, waitForAudio = false;
    bool personal = false, dirty = true, waiting = false, fetching = false, favoriting = false,
         moreRadio = false;
    unsigned sourceCover = 0;
    int retried = 0, playedBefore = 0;
    string playError;
    vector<Line> lines;
    Image art, landscape;
    std::shared_ptr<const Backdrop> light;
    std::optional<Stream> playing;
    Jobs jobs;
    Screen& top() { return stack.back(); }
    const Screen& top() const { return stack.back(); }
    void push(Page page, string title = {});
    void replace(Page page);
    void back();
    void notify(string text);
    void boot();
    void auth(bool reset);
    void home();
    void open(Query query, string title);
    void load();
    void handle(const Error& e);
    void favorite();
    void extend(bool wait);
    std::optional<Query> continuation;
    struct SavedQueue {
        Queue songs;
        std::optional<Query> continuation;
    };
    std::optional<SavedQueue> beforeHeartbeat;
    std::shared_ptr<int> heartbeatRequest;
    bool waitingMore = false;
    void refreshState();
    void choose(int pos);
    void begin(bool resume = false);
    void metadata(Track song);
    void advance(int step, bool automatic = false);
    void toggle();
    void record(const Status& s, string end);
    void stop(string reason = "ui", bool keepOutput = false);
    void cycle();
    void startHeartbeat();
    void cycleQuality();
    void preferences();
    void showPlayer();
    void act(int id, int x = 0);
    void move(int delta);
    int rows() const;
    int target(int x, int y) const;
    void hit(int x, int y, int w, int h, int id);
    void render();
    void header(const string& title);
    void busy(const string& message);
    void drawHome();
    void drawList();
    int lyricIndex(int position) const;
    void drawPlayer();
    void drawLyrics(bool compact);
    void drawSeek();
    void drawSearch();
    void drawSettings();
    void drawMini();

  public:
    bool done = false, hidden = false;
    App(Paths p, Network n, AudioState& controls);
    ~App();
    void event(const Event& e);
    bool update(bool visible = true);
    const Frame& frame() const { return canvas.pixels; }
#ifdef Q2_TESTING
    JsonValue inspect() const;
#endif
};
} // namespace q2
