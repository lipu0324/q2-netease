#include "app.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <unistd.h>

namespace q2 {
using namespace std::chrono_literals;
// The API worker serializes refresh and account changes. Only completions touch UI state.
Jobs::Jobs(Paths p, Network n) : paths(std::move(p)), net(std::move(n)), worker(&Jobs::run, this) {}
Jobs::~Jobs() {
    finish();
}
void Jobs::submit(RequestFn job, std::function<void(Error)> fail, bool important, Cancel stale) {
    std::lock_guard<std::mutex> guard(lock);
    pending.push_back({std::move(job), std::move(fail), important, std::move(stale)});
    signal.notify_one();
}
void Jobs::run() {
    std::unique_ptr<Service> api;
    bool essential = false;
    Cancel stale;
    std::unique_lock<std::mutex> guard(lock);
    for (;;) {
        signal.wait(guard, [&] { return quit || !pending.empty(); });
        if (quit) break;
        auto task = std::move(pending.front());
        pending.pop_front();
        stale = std::move(task.stale);
        if (stale && stale()) {
            signal.notify_all();
            continue;
        }
        active = true;
        essential = task.important;
        guard.unlock();
        Done done;
        try {
            if (!api)
                api = std::make_unique<Service>(
                    paths, net, [&] { return quit || (draining && !essential) || (stale && stale()); });
            done = task.task(*api);
        } catch (const std::exception& e) {
            auto error = dynamic_cast<const Error*>(&e);
            if (task.fail)
                done = [fail = task.fail, err = error ? *error : Error("云音乐数据异常")] { fail(err); };
        }
        guard.lock();
        if (done && (!stale || !stale())) results.push_back(std::move(done));
        active = false;
        signal.notify_all();
    }
}
void Jobs::poll() {
    std::deque<Done> completed;
    {
        std::lock_guard<std::mutex> guard(lock);
        results.swap(completed);
    }
    for (auto& fn : completed)
        fn();
}
void Jobs::finish() {
    if (!worker.joinable()) return;
    std::unique_lock<std::mutex> guard(lock);
    draining = true;
    pending.erase(std::remove_if(pending.begin(), pending.end(), [](auto& t) { return !t.important; }),
                  pending.end());
    signal.wait_for(guard, 1100ms, [&] { return pending.empty() && !active; });
    quit = true;
    guard.unlock();
    signal.notify_all();
    worker.join();
}
App::App(Paths p, Network n, AudioState& controls)
    : paths(std::move(p)), net(std::move(n)), canvas(paths.assets() + "noto.otf"),
      keyboard(paths.assets() + "pinyin.txt"), audio(controls), player(net, controls), jobs(paths, net) {
    landscape = thumbnail(readFile(paths.assets() + "dusk.png", 512 * 1024), 343);
    try {
        auto raw = readFile(paths.data + "/prefs.json", 4096);
        if (!raw.empty()) {
            const auto v = parse(raw);
            int br = number(v["rate"]);
            if (br == 128 || br == 192 || br == 320 || br == 999) bitrate = br;
            int rate = number(v["cliRate"]);
            if (rate == 128 || rate == 320 || rate == 999 || rate == 1999) cliRate = rate;
            queue.order = Order(std::clamp(number(v["order"]), 0, 3));
            for (auto& h : v["history"])
                if (h.isString() && keyboard.history.size() < 8)
                    keyboard.history.push_back(plain(value(h).substr(0, 96)));
        }
    } catch (...) {
    }
    boot();
}
App::~App() {
    stop("interrupt");
    jobs.finish();
}
void App::preferences() {
    JsonValue p;
    p["rate"] = bitrate;
    p["cliRate"] = cliRate;
    p["order"] = queue.order == Order::Heartbeat ? 0 : int(queue.order);
    for (auto& h : keyboard.history)
        p["history"].append(h);
    writeFile(paths.data + "/prefs.json", encode(p));
}
void App::push(Page page, string title) {
    stack.emplace_back(page, std::move(title));
    top().serial = ++serial;
    wheel = 0;
    downX = -1;
    toast.clear();
    dirty = true;
}
void App::replace(Page page) {
    stack.clear();
    push(page);
}
void App::back() {
    if (stack.size() <= 1) {
        if (audio.source)
            hidden = true;
        else
            done = true;
        return;
    }
    stack.pop_back();
    wheel = 0;
    downX = -1;
    toast.clear();
    dirty = true;
    if (top().page == Page::Songs && top().query.type == Feed::Heart && top().query.refresh) {
        load();
        top().query.refresh = false;
    }
}
void App::notify(string s) {
    toast = std::move(s);
    toastUntil = now() + 2100;
    dirty = true;
}
void App::handle(const Error& e) {
    if (e.code >= 1406 && e.code <= 1408) {
        stop();
        beforeHeartbeat.reset();
        queue.reset({}, -1, false);
        continuation.reset();
        ++queueId;
        user.clear();
        boot();
        notify(e.what());
    } else
        notify(e.what());
}
void App::boot() {
    replace(Page::Login);
    starting = waiting = true;
    top().started = now();
    loginError.clear();
    qrUrl.clear();
    qrStatus = 0;
    jobs.submit(
        [this](Service& api) {
            return [this, logged = api.loggedIn(), local = api.personal()] {
                personal = local;
                starting = false;
                waiting = false;
                if (logged)
                    home();
                else
                    auth(true);
            };
        },
        [this](Error e) {
            waiting = false;
            dirty = true;
            if (e.code == -3) {
                fatal = e.what();
                replace(Page::Setup);
            } else
                loginError = e.what();
        });
}
void App::auth(bool reset) {
    if (waiting) return;
    if (reset) {
        top().started = now();
        qrUrl.clear();
        qrStatus = 0;
        loginError.clear();
    }
    waiting = dirty = true;
    jobs.submit(
        [this, reset](Service& api) {
            auto reply = api.login(reset);
            return [this, reply] {
                waiting = false;
                dirty = true;
                if (!reply.url.empty()) qrUrl = reply.url;
                qrStatus = reply.status;
                pollAt = now() + 2500;
                if (qrStatus == 803) {
                    qrUrl.clear();
                    home();
                } else if (qrStatus != 801 && qrStatus != 802)
                    loginError = "二维码已失效";
            };
        },
        [this](Error e) {
            waiting = false;
            dirty = true;
            loginError = e.what();
        });
}
void App::home() {
    replace(Page::Home);
    user = "已登录";
    profileNeeded = true;
    jobs.submit(
        [this](Service& api) {
            auto name = api.profile();
            return [this, name] {
                user = name;
                dirty = true;
            };
        },
        [this](Error e) { handle(e); }, false, [this] { return !profileNeeded; });
}
void App::open(Query query, string title) {
    push(query.type == Feed::Created || query.type == Feed::Saved ? Page::Lists : Page::Songs,
         std::move(title));
    top().query = std::move(query);
    load();
}
void App::load() {
    auto& s = top();
    if (s.pending) return;
    if (personal) profileNeeded = false;
    if (s.cursor < 0) s.cursor = 0;
    s.started = now();
    s.pending = true;
    s.error.clear();
    dirty = true;
    auto id = s.serial;
    jobs.submit(
        [this, id, q = s.query](Service& api) {
            auto data = api.list(q);
            if (q.type == Feed::Heartbeat) {
                for (auto& t : data.tracks)
                    t.recommended = !t.liked;
                if (std::none_of(data.tracks.begin(), data.tracks.end(),
                                 [](const Track& t) { return t.available; }))
                    throw Error(data.tracks.empty() ? "暂时没有心动推荐" : "心动推荐暂无可播歌曲");
            }
            return [this, id, data = std::move(data)]() mutable {
                for (auto& screen : stack)
                    if (screen.serial == id) {
                        screen.pending = false;
                        screen.content = std::move(data);
                        // Only replace playback after a valid response to an active request.
                        if (screen.query.type == Feed::Heartbeat && &screen == &top() && !hidden) {
                            auto& tracks = screen.content.tracks;
                            auto first = std::find_if(tracks.begin(), tracks.end(),
                                                      [](const Track& t) { return t.available; });
                            screen.cursor = int(first - tracks.begin());
                            dirty = true;
                            choose(screen.cursor);
                            return;
                        }
                        screen.cursor = std::min(
                            screen.cursor, std::max(0, int(std::max(screen.content.lists.size(),
                                                                    screen.content.tracks.size())) -
                                                           1));
                        dirty = true;
                    }
            };
        },
        [this, id](Error e) {
            for (auto& screen : stack)
                if (screen.serial == id) {
                    screen.pending = false;
                    screen.error = e.what();
                    dirty = true;
                }
            if (e.code >= 1406 && e.code <= 1408) handle(e);
        },
        false, [lifetime = std::weak_ptr<int>(s.lifetime)] { return lifetime.expired(); });
}
void App::favorite() {
    if (favoriting || !queue.current()) return;
    auto id = queue.current()->id;
    bool on = !queue.current()->liked;
    favoriting = true;
    dirty = true;
    jobs.submit(
        [this, id, on](Service& api) {
            api.like(id, on);
            return [this, id, on] {
                favoriting = false;
                for (auto& t : queue.tracks)
                    if (t.id == id) t.liked = on;
                if (beforeHeartbeat)
                    for (auto& t : beforeHeartbeat->songs.tracks)
                        if (t.id == id) t.liked = on;
                for (auto& s : stack) {
                    if (s.query.type == Feed::Heart) s.query.refresh = true;
                    for (auto& t : s.content.tracks)
                        if (t.id == id) t.liked = on;
                }
                if (top().page == Page::Songs && top().query.type == Feed::Heart && !top().pending) {
                    load();
                    top().query.refresh = false;
                }
                dirty = true;
            };
        },
        [this](Error e) {
            favoriting = false;
            handle(e);
        },
        true);
}
void App::extend(bool wait) {
    if (!continuation) return;
    waitingMore |= wait;
    if (moreRadio) return;
    moreRadio = true;
    auto id = queueId.load();
    jobs.submit(
        [this, id, q = *continuation](Service& api) {
            auto result = api.list(q);
            return [this, id, q, result = std::move(result)]() mutable {
                if (id != queueId) return;
                moreRadio = false;
                if (queue.radio && std::none_of(result.tracks.begin(), result.tracks.end(),
                                                [](const Track& t) { return t.available; }))
                    result.tracks.clear();
                if (result.tracks.empty())
                    continuation.reset();
                else {
                    if (queue.radio && queue.tracks.size() > 30 && queue.index >= 3) {
                        queue.tracks.erase(queue.tracks.begin(), queue.tracks.begin() + 3);
                        queue.select(queue.index - 3);
                    }
                    for (auto& t : result.tracks) {
                        if (queue.tracks.size() >= 600) break;
                        queue.tracks.push_back(std::move(t));
                    }
                    if (!queue.radio && continuation) {
                        continuation->offset = q.offset + int(result.tracks.size());
                        if (continuation->offset >= result.total || queue.tracks.size() >= 600)
                            continuation.reset();
                    }
                }
                dirty = true;
                if (waitingMore) {
                    waitingMore = false;
                    if (result.tracks.empty()) {
                        stop("playend");
                        notify("没有更多歌曲");
                    } else
                        advance(1, true);
                }
            };
        },
        [this, id](Error e) {
            if (id != queueId) return;
            moreRadio = false;
            if (waitingMore) {
                waitingMore = false;
                stop("playend");
            }
            handle(e);
        },
        false, [this, id] { return id != queueId; });
}
void App::record(const Status& s, string end) {
    if (!queue.current() || !playing || playing->bridge) return;
    if (end.empty()) reportAt = epoch() - s.played;
    if (!reportAt) return;
    Record rec{*queue.current(), *playing, reportAt, playedBefore + s.played, end};
    rec.media.url.clear();
    jobs.submit(
        [rec](Service& api) -> std::function<void()> {
            api.report(rec);
            return {};
        },
        {}, true);
    if (!end.empty()) reportAt = 0;
}
void App::stop(string reason, bool keepOutput) {
    heartbeatRequest.reset();
    ++trackId;
    auto s = player.stop(keepOutput);
    if (s.played && !reportAt) record(s, {});
    record(s, reason);
    playing.reset();
    wordsPending = waitForAudio = false;
    playedBefore = 0;
    reportAt = 0;
    state = {};
    fetching = false;
    playError.clear();
    dirty = true;
}
void App::metadata(Track t) {
    auto id = trackId.load();
    wordsPending = true;
    if (!t.cover.empty())
        jobs.submit(
            [this, id, url = t.cover](Service&) {
                auto link = net.mediaUrl(url);
                if (link.find(".music.126.net/") != string::npos && link.find('?') == string::npos)
                    link += "?param=400y400";
                auto bytes = net.fetch(
                    link, {}, 2 * 1024 * 1024, [this, id] { return jobs.cancelled() || id != trackId; },
                    6);
                auto img = thumbnail(bytes, Height);
                if (!audio.source || !img.size || bytes.compare(0, 2, "\xff\xd8") != 0) bytes = {};
                auto haze = img.size ? backdrop(img) : nullptr;
                return [this, id, img = std::move(img), haze = std::move(haze),
                        bytes = std::move(bytes)]() mutable {
                    if (id == trackId) {
                        if (!bytes.empty()) {
                            try {
                                writeFile("/tmp/q2-netease.state.jpg", bytes);
                                sourceCover = id;
                            } catch (const Error&) {
                                // The full-screen cover is usable even if the system copy failed.
                            }
                        }
                        art = std::move(img);
                        light = std::move(haze);
                        dirty = true;
                    }
                };
            },
            {}, false, [this, id] { return id != trackId; });
    jobs.submit(
        [this, id, t](Service& api) {
            auto l = api.getLyrics(t.id);
            return [this, id, l = std::move(l)]() mutable {
                if (id == trackId) {
                    wordsPending = false;
                    lines = std::move(l);
                    dirty = true;
                }
            };
        },
        [this, id](Error e) {
            if (id != trackId) return;
            wordsPending = false;
            dirty = true;
            if (e.code >= 1406 && e.code <= 1408) handle(e);
        },
        false, [this, id] { return id != trackId; });
}
void App::begin(bool resume) {
    if (!queue.current()) return;
    auto t = *queue.current();
    if (!t.available) {
        player.stop();
        notify("此歌曲暂不可播放");
        return;
    }
    int pos = 0;
    if (resume) {
        pos = state.pos;
        playedBefore += state.played;
        player.stop(true);
        playing.reset();
        ++trackId;
    } else {
        retried = 0;
        lines.clear();
        lyricRow = -1;
        lyricMovedAt = 0;
        art = {};
        sourceCover = 0;
        light.reset();
        playedBefore = 0;
    }
    auto id = trackId.load();
    fetchAt = now();
    fetching = dirty = true;
    playError.clear();
    jobs.submit(
        [this, id, t, br = personal ? cliRate : bitrate, pos](Service& api) {
            auto result = api.resolve(t.id, br, t.original);
            return [this, id, t, result = std::move(result), pos]() mutable {
                if (id != trackId) return;
                fetching = false;
                playing = std::move(result);
                dirty = true;
                player.start(*playing, t.duration, pos);
                // Avoid launching another Node process while the official
                // playback daemon is still waiting for its first response.
                waitForAudio = wordsPending = bool(playing->bridge);
                if (!waitForAudio) metadata(t);
                if (playing->trial) notify("当前仅可试听");
                if (continuation && queue.index + 1 >= int(queue.tracks.size())) extend(false);
            };
        },
        [this, id](Error e) {
            if (id != trackId) return;
            fetching = false;
            if (e.code == Error::playerUnavailable && !retried) {
                ++retried;
                notify("正在重新连接");
                begin(true);
                return;
            }
            player.stop();
            playError = e.what();
            dirty = true;
            handle(e);
        },
        false, [this, id] { return id != trackId; });
}
void App::showPlayer() {
    if (!queue.current()) return;
    for (size_t i = 0; i < stack.size(); ++i)
        if (playerView(stack[i].page)) {
            stack.erase(stack.begin() + i + 1, stack.end());
            toast.clear();
            dirty = true;
            return;
        }
    push(Page::Details);
}
void App::choose(int pos) {
    if (top().page == Page::Queue) {
        if (pos < 0 || pos >= int(queue.tracks.size())) return;
        if (!queue.tracks[pos].available) {
            notify("暂无播放权限");
            return;
        }
        stop("ui", true);
        queue.select(pos);
    } else {
        auto& s = top();
        if (pos < 0 || pos >= int(s.content.tracks.size())) return;
        if (!s.content.tracks[pos].available) {
            notify("暂无播放权限");
            return;
        }
        stop("ui", true);
        ++queueId;
        moreRadio = false;
        continuation.reset();
        beforeHeartbeat.reset();
        queue.reset(s.content.tracks, pos, s.query.type == Feed::Radio);
        if (s.query.type == Feed::Heartbeat) queue.order = Order::Heartbeat;
        int offset = s.query.offset + int(queue.tracks.size());
        if (queue.radio || offset < s.content.total) {
            continuation = s.query;
            continuation->offset = offset;
        }
    }
    waitingMore = false;
    showPlayer();
    begin();
}
void App::advance(int step, bool automatic) {
    if (!queue.current()) return;
    waitingMore = false;
    if (step > 0 && continuation && queue.index + 1 >= int(queue.tracks.size()) &&
        (queue.radio || !automatic || queue.order != Order::RepeatOne)) {
        extend(true);
        return;
    }
    auto old = queue.index;
    Queue next = queue;
    int index = next.next(step, automatic);
    if (index < 0 && step > 0 && continuation) {
        extend(true);
        return;
    }
    if (index < 0 && step < 0) return;
    stop(automatic ? "playend" : "ui", index >= 0);
    if (index < 0) {
        notify("播放完毕");
        return;
    }
    queue = std::move(next);
    if (top().page == Page::Queue && old != index) top().cursor = index;
    begin();
}
void App::toggle() {
    if (!queue.current() || fetching) return;
    if (state.phase == Phase::Idle || state.phase == Phase::Finished || state.phase == Phase::Failed ||
        !playError.empty()) {
        stop();
        begin();
    } else
        player.pause();
    dirty = true;
}
void App::startHeartbeat() {
    if (!queue.current() || waitingMore) return;
    heartbeatRequest = std::make_shared<int>(0);
    auto request = std::weak_ptr<int>(heartbeatRequest);
    notify("正在获取心动推荐");
    jobs.submit(
        [this, request, seed = queue.current()->id](Service& api) {
            auto data = api.list({Feed::Heartbeat, seed, 0, false, true});
            auto& songs = data.tracks;
            songs.erase(std::remove_if(songs.begin(), songs.end(),
                                       [&](const Track& t) { return !t.available || t.id == seed; }),
                        songs.end());
            if (songs.empty()) throw Error("暂无可播的心动推荐");
            for (auto& song : songs)
                song.recommended = !song.liked;
            return [this, request, songs = std::move(songs)]() mutable {
                if (request.expired() || !queue.current()) return;
                heartbeatRequest.reset();
                // Keep decoding the current track while replacing only the queue.
                songs.insert(songs.begin(), *queue.current());
                ++queueId;
                moreRadio = false;
                beforeHeartbeat = SavedQueue{std::move(queue), std::move(continuation)};
                continuation.reset();
                queue.reset(std::move(songs), 0, false);
                queue.order = Order::Heartbeat;
                if (top().page == Page::Queue) top().cursor = 0;
                notify("心动模式 · 下一首开始推荐");
            };
        },
        [this, request](Error e) {
            if (request.expired()) return;
            heartbeatRequest.reset();
            // Keep the original playlist and let the cycle continue past an unavailable mode.
            queue.order = Order::Sequential;
            queue.select(queue.index);
            preferences();
            handle(e);
        },
        false, [request] { return request.expired(); });
}
void App::cycle() {
    bool details = top().page == Page::Details;
    if (queue.radio) {
        if (!details) return notify("私人漫游自动续播");
        ++queueId;
        continuation.reset();
        queue.radio = moreRadio = waitingMore = false;
        queue.order = Order::Sequential;
    } else if (heartbeatRequest) {
        heartbeatRequest.reset();
        queue.order = Order::Sequential;
    } else if (queue.order == Order::Heartbeat) {
        if (beforeHeartbeat && queue.current()) {
            auto current = *queue.current();
            queue = std::move(beforeHeartbeat->songs);
            continuation = std::move(beforeHeartbeat->continuation);
            beforeHeartbeat.reset();
            ++queueId;
            auto& tracks = queue.tracks;
            auto found = std::find_if(tracks.begin(), tracks.end(),
                                      [&](const Track& t) { return t.id == current.id; });
            if (found == tracks.end()) {
                if (tracks.size() < 600) {
                    ++queue.index;
                    tracks.insert(tracks.begin() + queue.index, current);
                } else
                    tracks[queue.index] = current;
            } else
                queue.index = int(found - tracks.begin());
        }
        queue.order = Order::Sequential;
    } else if (details && queue.order == Order::Shuffle) {
        return startHeartbeat();
    } else if (details && queue.order == Order::Sequential) {
        queue.order = Order::RepeatOne;
    } else {
        queue.order = Order((int(queue.order) + 1) % 4);
    }
    queue.select(queue.index);
    if (top().page == Page::Queue) top().cursor = std::max(0, queue.index);
    const char* labels[] = {"顺序播放", "列表循环", "单曲循环", "随机播放"};
    notify(labels[int(queue.order)]);
    preferences();
}
int App::lyricIndex(int position) const {
    int offset = playing && playing->trial ? 1000 * playing->start : 0;
    return std::max(0, currentLine(lines, position + offset));
}
void App::refreshState() {
    auto status = player.status();
    auto page = top().page;
    if (page == Page::Lyrics || page == Page::Details) {
        const int row = lyricIndex(status.pos);
        if (row != lyricRow) {
            // Animate normal line changes. Jumps, initial entry and seeks snap to the target.
            bool next = lyricRow >= 0 && row == lyricRow + 1 && status.phase == Phase::Playing &&
                        status.pos >= state.pos && status.pos - state.pos < 600;
            lyricMovedAt = next ? now() : 0;
            lyricRow = row;
            dirty = true;
        }
        if (lyricMovedAt && now() >= frameAt) {
            if (now() - lyricMovedAt >= 280) lyricMovedAt = 0;
            dirty = true;
        }
    } else {
        lyricRow = -1;
        lyricMovedAt = 0;
    }
    if (status.phase != state.phase ||
        (status.phase == Phase::Paused &&
         (status.pos != state.pos || status.duration != state.duration)) ||
        (status.phase == Phase::Playing && now() >= frameAt &&
         (page == Page::Home || page == Page::Queue || page == Page::Songs || page == Page::Lists)))
        dirty = true;
    state = status;
    if (!playing || fetching) return;
    if (waitForAudio && queue.current() && status.played > 0) {
        waitForAudio = false;
        metadata(*queue.current());
    }
    if (status.played > 0 && !reportAt) record(status, {});
    if (status.phase == Phase::Finished && !waitingMore) advance(1, true);
    if (status.phase == Phase::Failed && playError.empty()) {
        if (!retried && !playing->trial && (playing->size || playing->bridge) &&
            (status.error == "音频流打开失败" || status.error == "连接中断，点播放重试" ||
             status.error == "音频连接超时，点播放重试" || status.error == "未能启动官方播放器")) {
            ++retried;
            notify("正在重新连接");
            begin(true);
        } else {
            record(status, "exception");
            player.stop();
            playError = status.error;
            waitForAudio = wordsPending = false;
            playing.reset();
            notify(playError);
        }
    }
}
bool App::update(bool visible) {
    jobs.poll();
    refreshState();
    if ((top().pending || fetching || (waiting && qrUrl.empty())) && now() >= busyAt) {
        dirty = true;
        busyAt = now() + 320;
    }
    if (top().page == Page::Login && !waiting && loginError.empty() && !qrUrl.empty() && now() >= pollAt)
        auth(false);
    if (!toast.empty() && now() > toastUntil) {
        toast.clear();
        dirty = true;
    }
    if (!dirty || !visible) return false;
    dirty = false;
    render();
    frameAt = now() + (lyricMovedAt ? 30 : 120);
    return true;
}
} // namespace q2
