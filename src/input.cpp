#include "app.hpp"
#include <algorithm>
#include <cmath>
#include <random>

namespace q2 {
int App::rows() const {
    auto& s = top();
    switch (s.page) {
    case Page::Home:
        return queue.current() ? 8 : 7;
    case Page::Search:
        return int(keyboard.cells().size());
    case Page::Queue:
        return int(queue.tracks.size());
    case Page::Settings:
        return 5;
    case Page::Logout:
        return 2;
    case Page::Lists:
    case Page::Songs: {
        if (s.pending || !s.error.empty()) return 1;
        int n = int(s.content.tracks.size() + s.content.lists.size());
        return n + (s.query.offset + n < s.content.total || s.query.type == Feed::Radio) +
               (s.query.offset > 0);
    }
    default:
        return 1;
    }
}
void App::move(int delta) {
    auto& s = top();
    if (playerView(s.page)) {
        audio.change(-delta);
    } else {
        int n = rows();
        if (n > 0) {
            if (s.page == Page::Home || s.page == Page::Search)
                s.cursor = ((s.cursor + delta) % n + n) % n;
            else
                s.cursor = std::clamp(s.cursor + delta, s.canHeartbeat() ? -1 : 0, n - 1);
        }
    }
    dirty = true;
}
void App::cycleQuality() {
    if (personal)
        cliRate = cliRate == 128 ? 320 : cliRate == 320 ? 999 : cliRate == 999 ? 1999 : 128;
    else
        bitrate = bitrate == 128 ? 192 : bitrate == 192 ? 320 : bitrate == 320 ? 999 : 128;
    preferences();
    notify("下次播放时生效");
}
void App::act(int id, int x) {
    dirty = true;
    auto& s = top();
    if (id == Back) {
        back();
        return;
    }
    if (id == Find) {
        keyboard.reset();
        push(Page::Search);
        return;
    }
    if (id == Settings) {
        push(Page::Settings);
        return;
    }
    if (id == Mini) {
        showPlayer();
        return;
    }
    if (id == Toggle) {
        toggle();
        return;
    }
    if (id == Previous || id == Next) {
        advance(id == Next ? 1 : -1);
        return;
    }
    if (id == Heartbeat) {
        if (!s.canHeartbeat()) return;
        string seed;
        if (auto song = queue.current(); song && song->liked)
            seed = song->id;
        else {
            std::mt19937 random(static_cast<unsigned>(now()));
            auto& tracks = s.content.tracks;
            seed = tracks[std::uniform_int_distribution<size_t>(0, tracks.size() - 1)(random)].id;
        }
        open({Feed::Heartbeat, seed}, "心动模式");
        return;
    }
    if (id == Heart) {
        favorite();
        return;
    }
    if (id == Quality) return cycleQuality();
    if (id == Cycle) {
        cycle();
        return;
    }
    if (id == ShowQueue) {
        if (s.page == Page::Queue) {
            back();
            return;
        }
        if (queue.current()) {
            push(Page::Queue, "播放队列");
            top().cursor = queue.index;
        }
        return;
    }
    if (id == NextView || id == PreviousView) {
        bool forward = id == NextView;
        if (s.page == Page::Playing)
            s.page = forward ? Page::Lyrics : Page::Details;
        else if (s.page == Page::Lyrics)
            s.page = forward ? Page::Details : Page::Playing;
        else if (s.page == Page::Details)
            s.page = forward ? Page::Playing : Page::Lyrics;
        toast.clear();
        return;
    }
    if (id == Seek) {
        if (!playing || playing->trial || (!playing->size && !playing->bridge) || state.duration <= 0)
            notify("此歌曲暂不支持跳转");
        else
            player.seek(int(int64_t(state.duration) * std::clamp(x - 22, 0, 331) / 331));
        return;
    }
    if (id == ClearQueue || (id >= Remove && queue.tracks.size() == 1)) {
        stop();
        beforeHeartbeat.reset();
        queue.reset({}, -1, false);
        continuation.reset();
        ++queueId;
        while (stack.size() > 1 && (top().page == Page::Queue || playerView(top().page)))
            stack.pop_back();
        notify("队列已清空");
        return;
    }
    if (id >= Remove) {
        int pos = id - Remove;
        if (pos < 0 || pos >= int(queue.tracks.size())) return;
        bool current = pos == queue.index;
        if (current) stop("ui", true);
        queue.remove(pos);
        s.cursor = std::max(0, std::min(s.cursor, int(queue.tracks.size()) - 1));
        if (!queue.current()) {
            act(ClearQueue);
            return;
        }
        if (current) begin();
        return;
    }
    if (id >= Add) {
        int pos = id - Add;
        if (pos < 0 || pos >= int(s.content.tracks.size())) return;
        if (!s.content.tracks[pos].available) {
            notify("暂无播放权限");
            return;
        }
        if (queue.tracks.size() >= 600) {
            notify("队列已满");
            return;
        }
        if (queue.radio && queue.current()) {
            notify("私人漫游使用独立队列");
            return;
        }
        queue.tracks.push_back(s.content.tracks[pos]);
        if (!queue.current()) {
            queue.select(0);
            begin();
        } else
            queue.select(queue.index);
        notify("已加入播放队列");
        return;
    }
    switch (s.page) {
    case Page::Setup:
        boot();
        break;
    case Page::Login:
        if (!waiting) {
            if (starting)
                boot();
            else
                auth(true);
        }
        break;
    case Page::Home:
        switch (id) {
        case 0:
            open({Feed::Daily, ""}, "每日推荐");
            break;
        case 1:
            open({Feed::Heart, ""}, "我喜欢的音乐");
            break;
        case 2:
            open({Feed::Radio, ""}, "私人漫游");
            break;
        case 3:
            open({Feed::Created, ""}, "创建的歌单");
            break;
        case 4:
            open({Feed::Saved, ""}, "收藏的歌单");
            break;
        case 5:
            act(Find);
            break;
        case 6:
            act(Settings);
            break;
        case 7:
            showPlayer();
            break;
        }
        break;
    case Page::Lists:
    case Page::Songs: {
        if (s.pending) return;
        if (!s.error.empty() || id == Retry) {
            s.query.refresh = true;
            load();
            s.query.refresh = false;
            return;
        }
        if (id < 0 || id >= rows()) return;
        s.cursor = id;
        int n = int(s.content.lists.size() + s.content.tracks.size());
        if (id >= n) {
            bool previous = s.query.offset > 0 && id == n;
            s.query.offset = s.query.type == Feed::Radio ? 0
                             : previous                  ? std::max(0, s.query.offset - 30)
                                                         : s.query.offset + n;
            s.first = s.cursor = 0;
            load();
        } else if (s.page == Page::Lists) {
            auto list = s.content.lists[id];
            open({Feed::Playlist, list.id}, list.title);
        } else
            choose(id);
        break;
    }
    case Page::Search: {
        auto cells = keyboard.cells();
        string action = id >= 0 && id < int(cells.size()) ? cells[id].action : "";
        if (keyboard.press(action)) {
            auto& h = keyboard.history;
            h.erase(std::remove(h.begin(), h.end(), keyboard.text), h.end());
            h.insert(h.begin(), keyboard.text);
            if (h.size() > 8) h.resize(8);
            preferences();
            open({Feed::Search, keyboard.text}, keyboard.text);
        } else {
            s.cursor = std::min(s.cursor, int(keyboard.cells().size()) - 1);
            if (action == "clear") preferences();
        }
        break;
    }
    case Page::Playing:
    case Page::Lyrics:
    case Page::Details:
        act(NextView);
        break;
    case Page::Queue:
        choose(id);
        break;
    case Page::Settings:
        if (id == 0) {
            cycleQuality();
        } else if (id == 1)
            cycle();
        else if (id == 2) {
            keyboard.history.clear();
            preferences();
            notify("已清空搜索历史");
        } else if (id == 3)
            push(Page::Logout);
        else if (id == 4)
            done = true;
        break;
    case Page::Logout:
        if (id == 0)
            back();
        else if (!waiting) {
            stop();
            beforeHeartbeat.reset();
            queue.reset({}, -1, false);
            continuation.reset();
            ++queueId;
            keyboard.history.clear();
            preferences();
            user.clear();
            profileNeeded = false;
            waiting = true;
            top().started = now();
            jobs.submit(
                [this](Service& api) {
                    api.logout();
                    return [this] {
                        waiting = false;
                        boot();
                    };
                },
                [this](Error e) {
                    waiting = false;
                    handle(e);
                },
                true);
        }
        break;
    }
}
void App::hit(int x, int y, int w, int h, int id) {
    hits.push_back({x, y, w, h, id});
}
int App::target(int x, int y) const {
    for (auto it = hits.rbegin(); it != hits.rend(); ++it)
        if (x >= it->x && x < it->x + it->w && y >= it->y && y < it->y + it->h) return it->id;
    return -999;
}
void App::event(const Event& e) {
    try {
        if (e.type == 'q') {
            done = true;
            return;
        }
        if (e.type == 'r') {
            dirty = true;
            return;
        }
        if (e.type == 'w' || e.type == 'k' || (e.type == 't' && e.action == 'd')) {
            if (backlight.wake(audio.silent) && e.type == 't') {
                downX = -1;
                return;
            }
        }
        if (e.type == 'v') {
            audio.feedback(e.x, e.text);
            return;
        }
        if (top().page == Page::Search && (e.type == 's' || e.type == 'b')) {
            if (e.type == 's')
                keyboard.type(e.text);
            else
                keyboard.press("del");
            top().cursor = 0;
            dirty = true;
            return;
        }
        if (e.type == 'k' && e.action == 'u') {
            switch (Key(e.x)) {
            case Key::Back:
                act(Back);
                break;
            case Key::Center:
                act(top().canHeartbeat() && top().cursor < 0 ? Heartbeat : top().cursor);
                break;
            case Key::Play:
                if (top().page != Page::Search) act(Toggle);
                break;
            case Key::Prev:
                act(Previous);
                break;
            case Key::Next:
                act(Next);
                break;
            }
        }
        if (e.type == 'w') {
            wheel -= e.x;
            int steps = wheel / 8;
            wheel %= 8;
            if (steps) move(steps);
        }
        if (e.type != 't') return;
        if (e.action == 'd') {
            downX = e.x;
            downY = e.y;
            downAction = target(e.x, e.y);
            downAt = now();
            return;
        }
        if (e.action != 'u' || downX < 0) return;
        int dx = e.x - downX, dy = e.y - downY;
        downX = -1;
        auto page = top().page;
        if (downAction == Seek && abs(dy) < 40) {
            act(Seek, e.x);
            return;
        }
        if (abs(dx) > 45 && abs(dx) > abs(dy)) {
            if (playerView(page))
                act(dx < 0 ? NextView : PreviousView);
            else if (page == Page::Queue && dx < 0)
                back();
            else if (dx > 0 && stack.size() > 1)
                back();
            return;
        }
        if (playerView(page)) {
            if (abs(dy) > 40 && abs(dy) > abs(dx)) {
                if (dy > 0)
                    back();
                else
                    act(ShowQueue);
                return;
            }
        } else if (abs(dy) > 24) {
            move(-dy / 24);
            return;
        }
        if (downAction == -999 || downAction != target(e.x, e.y) || abs(dy) > 18 || abs(dx) > 20) return;
#ifdef Q2_DEVICE
        if (now() - downAt > 550 && downAction == NextView && !audio.silent) {
            backlight.dim(false);
            return;
        }
#endif
        if (now() - downAt > 550 && page == Page::Songs && downAction >= 0 && downAction < Add)
            act(Add + downAction);
        else
            act(downAction, e.x);
    } catch (const Error& err) {
        notify(err.what());
    }
}
} // namespace q2
