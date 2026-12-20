#include "service.hpp"
#include <iostream>
#include <set>
using namespace q2;
#define VERIFY(x)                                                                                       \
    do {                                                                                                \
        if (!(x)) throw std::runtime_error(#x);                                                         \
    } while (0)

static void core() {
    auto lines = lyrics("[00:02.123][00:01:12]风\n[00:00.0]雨\n[ar:xxx]\n[offset:100]");
    VERIFY(lines.size() == 3 && lines[1].ms == 1020 && lines[2].ms == 2023);
    VERIFY(currentLine(lines, 1019) == 0 && currentLine(lines, 1020) == 1);
    VERIFY(currentLine({}, 44) == -1);
    VERIFY(number("99999999999999", -1) == -1);
    VERIFY(parse(encode("雪 山")) == "雪 山");
    Queue q;
    q.reset(vector<Track>(5), 0, false);
    q.tracks[1].available = false;
    VERIFY(q.next(1, true) == 2);
    q.order = Order::RepeatOne;
    VERIFY(q.next(1, true) == 2 && q.next(-1, false) == 0);
    q.order = Order::Shuffle;
    std::set<int> visited{0};
    for (int i = 0; i < 3; ++i)
        visited.insert(q.next(1, true));
    VERIFY(visited == std::set<int>({0, 2, 3, 4}));
    int last = q.index;
    VERIFY(q.next(-1, false) != last && q.next(1, false) == last);
    q.remove(0);
    VERIFY(q.index == last - 1);
    q.order = Order::Sequential;
    q.select(3);
    VERIFY(q.next(1, true) == -1);
    q.order = Order::RepeatAll;
    VERIFY(q.next(1, true) == 1);
    q.reset(vector<Track>(3), 0, false);
    q.tracks[1].available = false;
    q.remove(0);
    VERIFY(q.index == 1 && q.current()->available);
    q.remove(1);
    VERIFY(!q.current());
    q.reset({}, 0, false);
    VERIFY(!q.current() && q.next(1, false) == -1);
}
static void api(string dir, string fixture) {
    Paths p{dir, dir + "/userdata", dir + "/assets/ca.pem"};
    Network net{p.ca, fixture};
    Service s(p, net, {});
    VERIFY(!s.loggedIn());
    VERIFY(s.login(true).url == "https://example.invalid/music");
    VERIFY(s.login(false).status == 801);
    VERIFY(s.login(false).status == 802);
    VERIFY(s.login(false).status == 803);
    Service next(p, net, {});
    VERIFY(next.loggedIn());
    VERIFY(next.profile() == "云端旅人");
    VERIFY(next.list({Feed::Created, ""}).lists.size() == 2);
    VERIFY(next.list({Feed::Saved, ""}).lists.size() == 1);
    VERIFY(next.list({Feed::Heart, ""}).tracks.front().liked);
    auto daily = next.list({Feed::Daily, ""});
    VERIFY(daily.tracks.size() >= 5);
    VERIFY(next.list({Feed::Playlist, "a", 30}).tracks.size() == 3);
    VERIFY(next.list({Feed::Search, "风 & +"}).tracks.front().artist == "原野");
    VERIFY(next.list({Feed::Radio, ""}).tracks.size() == 3);
    auto t = daily.tracks.front();
    next.like(t.id, true);
    VERIFY(next.list({Feed::Daily, ""}).tracks.front().liked);
    next.like(t.id, false);
    VERIFY(!next.list({Feed::Daily, ""}).tracks.front().liked);
    VERIFY(next.getLyrics(t.id).size() > 2);
    auto media = next.resolve(t.id, 320);
    VERIFY(media.rate == 320);
    auto nowMs = epoch();
    next.report({t, media, nowMs, 0, ""});
    next.report({t, media, nowMs, 3500, "ui"});
    VERIFY(next.resolve("trial", 128).trial);
    bool denied = false;
    try {
        next.resolve("blocked", 128);
    } catch (const Error& e) {
        denied = e.code == 10003;
    }
    VERIFY(denied);
    next.logout();
    VERIFY(!Service(p, net, {}).loggedIn());
}
int main(int argc, char** argv) {
    try {
        curl_global_init(CURL_GLOBAL_ALL);
        core();
        if (argc == 3) api(argv[1], argv[2]);
        curl_global_cleanup();
        std::cout << "passed\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << "\n";
        return 1;
    }
}
