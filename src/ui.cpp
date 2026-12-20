#include "app.hpp"
#include <algorithm>
#include <ctime>
namespace q2 {
namespace {
const char* orderNames[] = {"顺序播放", "列表循环", "单曲循环", "随机播放", "心动模式"};
constexpr Icon orderIcons[] = {Icon::Ordered, Icon::Repeat, Icon::One, Icon::Shuffle, Icon::Pulse};
constexpr auto middle = Align::Center;
constexpr auto right = Align::Right;
string quality(int rate) {
    if (rate == 1999) return "Hi-Res";
    if (rate == 999) return "无损";
    return std::to_string(rate) + " kbps";
}
} // namespace
void App::header(const string& title) {
    canvas.icon(Icon::Back, 24, 23, ink);
    hit(0, 0, 48, 46, Back);
    canvas.text(47, 22, 227, title, 18, ink, Align::Left, true);
}
void App::busy(const string& message) {
    auto elapsed = std::max<ClockMs>(0, now() - top().started);
    for (int i = 0; i < 5; i++) {
        int h = 7 + 4 * (4 - abs((int(elapsed / 320) + i) % 8 - 4));
        canvas.rect(166 + 10 * i, 106 - h / 2, 5, h, red, 2);
    }
    canvas.center(149, message, 17, ink);
    if (elapsed >= 2000)
        canvas.center(187, "已等待 " + std::to_string(elapsed / 1000) + " 秒", 14, muted);
}
void App::drawHome() {
    auto& c = canvas;
    const int cur = top().cursor;
    const bool mini = queue.current() != nullptr;
    c.text(16, 27, 244, "网易云音乐", 25, ink, Align::Left, true);
    for (int i = 0; i < 2; i++) {
        int x = 297 + 47 * i;
        if (cur == 5 + i) c.glass(x - 19, 8, 38, 38, 19, Finish::Focus);
        c.icon(i ? Icon::Equalizer : Icon::Search, x, 27, i ? coral : ink);
        hit(x - 23, 0, 47, 51, 5 + i);
    }
    const int h = mini ? 105 : 139;
    c.picture(landscape, 16, 56, 343, h, 15, true);
    int base = 56 + h;
    const auto currentTime = std::time(nullptr);
    std::tm date{};
    if (localtime_r(&currentTime, &date) && date.tm_year >= 120) {
        constexpr const char* days[] = {"日", "一", "二", "三", "四", "五", "六"};
        string today = std::to_string(date.tm_mon + 1) + "月" + std::to_string(date.tm_mday) + "日  周" +
                       days[date.tm_wday];
        c.text(31, base - 58, 195, today, 12, 0xffede7, Align::Left, true);
    }
    c.text(30, base - 31, 232, "每日推荐", 25, white, Align::Left, true);
    if (cur == 0)
        c.disk(326, base - 32, 17, white);
    else
        c.glass(309, base - 49, 35, 35, 17);
    c.icon(Icon::Arrow, 326, base - 32, cur == 0 ? bg : white);
    hit(10, 53, 355, h + 5, 0);

    int row = base + 8, dy = mini ? 46 : 54;
    const char* labels[] = {"我喜欢", "私人漫游", "创建的歌单", "收藏的歌单"};
    const Icon icons[] = {Icon::Liked, Icon::Fm, Icon::Folder, Icon::Star};
    for (int i = 0; i < 4; i++) {
        int x = i % 2 ? 197 : 16, y = row + i / 2 * dy, cy = y + dy / 2;
        bool selected = cur == i + 1;
        if (i >= 2) c.rect(x + 33, y, 127, 1, white, 0, 35);
        if (selected) c.glass(x - 4, y + 1, 170, dy - 2, 12, Finish::Focus);
        c.icon(icons[i], x + 12, cy, coral);
        c.text(x + 34, cy - 1, 105, labels[i], 16, ink, Align::Left, selected);
        c.icon(Icon::More, x + 153, cy, selected ? white : 0x838387);
        hit(x - 8, y, 177, dy, i + 1);
    }
}
void App::drawMini() {
    auto t = queue.current();
    if (!t) return;
    auto& c = canvas;
    bool focused = top().page == Page::Home && top().cursor == 7;
    bool inQueue = top().page == Page::Queue;
    if (inQueue)
        drawSeek();
    else {
        c.glass(8, 266, 359, 50, 20, focused ? Finish::Focus : Finish::Frost);
    }
    c.cover(art, 16, 273, 37);
    c.text(64, 282, 196, t->title, 15, ink, Align::Left, true);
    c.text(64, 301, 196, playError.empty() ? t->artist : playError, 12, muted);
    c.icon(state.phase == Phase::Playing ? Icon::Pause : Icon::Play, 290, 291, ink);
    c.icon(Icon::Queue, 339, 291, ink);
    hit(0, 267, 267, 53, Mini);
    hit(267, 267, 52, 53, Toggle);
    hit(319, 267, 56, 53, ShowQueue);
    if (!inQueue && state.duration > 0)
        c.rect(29, 266, std::min(317, int(317LL * state.pos / state.duration)), 2, white, 1, 138);
}
void App::drawList() {
    auto& s = top();
    auto& c = canvas;
    bool q = s.page == Page::Queue;
    header(s.title);
    if (s.canHeartbeat()) {
        bool focus = s.cursor < 0;
        c.glass(208, 6, 108, 34, 17, focus ? Finish::Coral : Finish::Frost);
        c.icon(Icon::Liked, 228, 23, focus ? ink : red);
        c.text(246, 22, 66, "心动模式", 15, ink, Align::Left, true);
        hit(205, 0, 114, 45, Heartbeat);
    }
    if (q) {
        c.icon(orderIcons[int(queue.order)], 300, 23, rose);
        hit(276, 0, 46, 45, Cycle);
        c.icon(Icon::Trash, 348, 23, muted);
        hit(325, 0, 50, 45, ClearQueue);
    } else {
        c.glass(330, 6, 34, 34, 17);
        c.icon(Icon::Refresh, 347, 23, ink);
        hit(320, 0, 55, 45, Retry);
    }
    if (s.pending) {
        busy("正在加载" + s.title);
        return;
    }
    if (!s.error.empty() || rows() == 0) {
        c.icon(Icon::Note, 187, 103, red);
        c.center(145, s.error.empty() ? "这里还没有内容" : s.error, 17, ink);
        c.glass(124, 176, 127, 41, 18, Finish::Focus);
        c.center(196, "重新加载", 16, ink);
        hit(100, 166, 175, 60, Retry);
        return;
    }
    int visible = q ? 4 : queue.current() ? 5 : 6;
    s.cursor = std::clamp(s.cursor, s.canHeartbeat() ? -1 : 0, rows() - 1);
    int row = std::max(0, s.cursor);
    s.first = std::clamp(s.first, std::max(0, row - visible + 1),
                         std::min(row, std::max(0, rows() - visible)));
    auto& tracks = q ? queue.tracks : s.content.tracks;
    int n = int(tracks.size() + s.content.lists.size());
    for (int j = 0; j < visible && j + s.first < rows(); j++) {
        int i = s.first + j, y = 46 + j * 44;
        bool focus = i == s.cursor;
        if (focus) {
            c.glass(9, y, 355, 42, 13, Finish::Focus);
            c.rect(9, y + 11, 3, 20, red, 2);
        }
        hit(8, y, 354, 43, i);
        if (i >= n) {
            c.text(26, y + 20, 300,
                   s.query.type == Feed::Radio ? "换一组"
                   : i == n && s.query.offset  ? "上一页"
                                               : "下一页",
                   16, red);
            c.icon(Icon::More, 339, y + 21, muted);
            continue;
        }
        if (s.page == Page::Lists) {
            auto& p = s.content.lists[i];
            c.glass(17, y + 5, 34, 33, 9, Finish::Frost);
            c.icon(Icon::Album, 34, y + 21, focus ? white : muted);
            c.text(59, y + 20, 206, p.title, 16, ink);
            c.text(263, y + 20, 57, std::to_string(p.count) + " 首", 13, muted, right);
            c.icon(Icon::More, 340, y + 21, quiet);
        } else {
            auto& t = tracks[i];
            bool current = queue.current() && (q ? i == queue.index : t.id == queue.current()->id);
            if (current)
                c.icon(Icon::Wave, 31, y + 21, red);
            else
                c.text(14, y + 20, 34, std::to_string(1 + i + (q ? 0 : s.query.offset)), 13, muted,
                       middle);
            if (t.recommended) {
                c.rect(54, y + 4, 17, 17, red, 4);
                c.text(54, y + 12, 17, "荐", 12, ink, middle, true);
            }
            int inset = t.recommended ? 23 : 0;
            c.text(54 + inset, y + 12, 205 - inset, t.title, 16, t.available ? ink : quiet, Align::Left,
                   focus || current);
            c.text(54, y + 31, 230, t.artist, 12, muted);
            c.text(263, y + 20, 51, t.available ? formatTime(t.duration) : "受限", 12, muted, right);
            c.icon(q ? Icon::Cross : Icon::Plus, 340, y + 21, muted);
            hit(318, y, 44, 43, (q ? Remove : Add) + i);
        }
    }
    if (rows() > visible) {
        int travel = 44 * visible;
        c.rect(369, 46 + travel * s.first / rows(), 3, std::max(8, travel * visible / rows()), quiet, 1);
    }
}
void App::drawPlayer() {
    auto t = queue.current();
    if (!t) return;
    auto& c = canvas;
    hit(0, 0, Width, Height, NextView);
    if (top().page == Page::Playing) {
        c.artwork(art);
    } else {
        bool details = top().page == Page::Details;
        if (details) {
            c.cover(art, 16, 25, 151);
            const int size = c.fit(t->title, 151, 19, true) == t->title.size() ? 19 : 15;
            const auto split = c.fit(t->title, 151, size, true);
            bool wraps = split < t->title.size();
            c.text(16, wraps ? 192 : 200, 151, t->title.substr(0, split), size, white, Align::Left,
                   true);
            if (wraps) c.text(16, 211, 151, t->title.substr(split), size, white, Align::Left, true);
            c.text(16, wraps ? 232 : 224, 151, t->artist, 14, white, Align::Left, false, 183);

            const bool pulse = queue.order == Order::Heartbeat || heartbeatRequest;
            c.glass(16, 253, 40, 40, 20);
            c.icon(queue.radio ? Icon::Fm
                   : pulse     ? Icon::Pulse
                               : orderIcons[int(queue.order)],
                   36, 273,
                   heartbeatRequest ? quiet
                   : pulse          ? red
                                    : ink);
            hit(10, 247, 51, 52, Cycle);
            c.glass(67, 253, 40, 40, 20);
            c.icon(t->liked ? Icon::Liked : Icon::Heart, 87, 273,
                   favoriting ? quiet
                   : t->liked ? red
                              : ink);
            hit(61, 247, 51, 52, Heart);
            int rate = personal ? cliRate : bitrate;
            string label = rate >= 999 ? quality(rate) : std::to_string(rate) + "K";
            c.glass(118, 253, 49, 40, 20);
            c.text(118, 273, 49, label, rate == 1999 ? 12 : 14, ink, middle, true);
            hit(112, 247, 62, 52, Quality);
        }
        drawLyrics(details);
    }
    if (!playError.empty() && toast.empty()) {
        int y = top().page == Page::Details ? 112 : 245;
        c.glass(15, y, 345, 50, 19, Finish::Smoke);
        c.center(y + 25, playError, 15, ink, 318);
    }
}
void App::drawLyrics(bool compact) {
    auto& c = canvas;
    const int x = compact ? 189 : 24, width = Width - x - (compact ? 12 : 24);
    if (lines.empty()) {
        c.text(x, 160, width, wordsPending || fetching ? "正在获取歌词…" : "暂无同步歌词",
               compact ? 16 : 19, muted);
        return;
    }
    int step = compact ? 57 : 63;
    int remaining = lyricMovedAt ? std::clamp<int>(280 - int(now() - lyricMovedAt), 0, 280) : 0;
    int shift = step * remaining * remaining / (280 * 280);
    int at = lyricIndex(state.pos);
    for (int j = -3; j <= 3; ++j) {
        int i = at + j, y = 157 + step * j + shift;
        if (i < 0 || i >= int(lines.size()) || y < -16 || y > Height + 16) continue;
        const auto& text = lines[i].text;
        int distance = abs(y - 157);
        int alpha = std::clamp(262 - distance * 230 / 155, 0, 255);
        if (j) {
            int size = compact ? 17 : 23;
            c.text(x, y, width, text, size, white, Align::Left, true, std::min(153, alpha),
                   distance > 90 ? 1 : 0);
            continue;
        }
        int size = compact ? 21 : 27;
        if (c.fit(text, width, size, true) < text.size()) size = compact ? 19 : 23;
        auto split = c.fit(text, width, size, true);
        if (split == text.size())
            c.text(x, y, width, text, size, white, Align::Left, true, alpha);
        else {
            // Balance a short last line without splitting a UTF-8 character.
            int measured = width;
            while (measured > width / 2 && c.fit(text, measured, size, true) < text.size()) {
                int candidateWidth = measured - 8;
                size_t pivot = c.fit(text, candidateWidth, size, true);
                if (!pivot ||
                    c.fit(text.substr(pivot), candidateWidth, size, true) < text.size() - pivot)
                    break;
                split = pivot;
                measured = candidateWidth;
            }
            auto space = text.rfind(' ', split);
            if (space != string::npos && space > split / 2) split = space;
            int d = (size + 5) / 2;
            c.text(x, y - d, width, text.substr(0, split), size, white, Align::Left, true, alpha);
            if (text[split] == ' ') ++split;
            c.text(x, y + d, width, text.substr(split), size, white, Align::Left, true, alpha);
        }
    }
}
void App::drawSeek() {
    auto t = queue.current();
    if (!t) return;
    auto& c = canvas;
    int total = state.duration ? state.duration : t->duration;
    int pos = std::clamp(state.pos, 0, std::max(0, total));
    int progress = total ? int(331LL * pos / total) : 0;
    c.glass(9, 222, 357, 94, 20, Finish::Smoke);
    c.rect(22, 250, 331, 4, white, 2, 56);
    c.rect(22, 250, progress, 4, red, 2);
    c.disk(22 + progress, 252, 5, white);
    hit(4, 222, 367, 45, Seek);
    c.text(22, 234, 62, formatTime(pos), 12, muted);
    c.text(285, 234, 68, formatTime(total), 12, muted, right);
    string msg = playError;
    if (fetching || state.phase == Phase::Loading) {
        msg = fetching ? "正在准备播放" : "正在缓冲";
        if (fetching && now() - fetchAt > 2000)
            msg += "  " + std::to_string((now() - fetchAt) / 1000) + " 秒";
    }
    if (waitingMore) msg = "加载下一组…";
    if (!msg.empty())
        c.center(234, msg, 12, rose, 223);
    else if (playing && playing->requestedRate)
        c.center(234, "请求 " + quality(playing->requestedRate), 12, muted, 160);
    else if (playing && playing->rate > 0)
        c.center(234,
                 playing->trial         ? "试听"
                 : playing->rate >= 999 ? "无损"
                                        : std::to_string(playing->rate) + " kbps",
                 12, muted, 142);
}
void App::drawSearch() {
    auto& c = canvas;
    c.icon(Icon::Back, 22, 27, ink);
    hit(0, 0, 44, 50, Back);
    c.glass(43, 8, 247, 38, 17, Finish::Smoke);
    c.icon(Icon::Search, 63, 27, muted);
    c.text(82, 26, 196, keyboard.text.empty() ? "歌名、歌手" : keyboard.text, 16,
           keyboard.text.empty() ? muted : ink);
    string hint = keyboard.hint.empty()
                      ? (keyboard.history.empty() ? "拼音按数字输入，如 3364 → 风" : "最近搜索")
                      : keyboard.hint;
    c.text(16, 68, 276, hint, 14, muted);
    auto cells = keyboard.cells();
    for (int i = 0; i < int(cells.size()); ++i) {
        auto& k = cells[i];
        bool submit = k.action == "go";
        auto fill = submit ? Finish::Coral : i == top().cursor ? Finish::Focus : Finish::Frost;
        if (submit && i == top().cursor) c.rect(k.x - 2, k.y - 2, k.w + 4, k.h + 4, white, 20, 205);
        c.glass(k.x, k.y, k.w, k.h, submit ? 18 : k.w > 50 ? 12 : 10, fill);
        c.text(k.x + 1, k.y + k.h / 2, k.w - 2, k.label, k.y == 87 ? 19 : 15, ink, middle,
               submit || i == top().cursor);
        hit(k.x, k.y, k.w, k.h, i);
    }
}
void App::drawSettings() {
    auto& c = canvas;
    header("设置");
    const char* names[] = {"在线音质", "播放模式", "清空搜索历史", "退出登录", "停止并退出"};
    const Icon symbols[] = {Icon::Equalizer, orderIcons[int(queue.order)], Icon::Clock, Icon::Person,
                            Icon::Power};
    c.glass(12, 47, 351, 225, 18);
    for (int i = 0; i < 5; i++) {
        int y = 47 + 45 * i;
        bool focused = i == top().cursor;
        if (i) c.rect(57, y, 282, 1, white, 0, 23);
        if (focused) c.glass(15, y + 2, 345, 41, 15, Finish::Focus);
        c.icon(symbols[i], 36, y + 22, i == 3 ? rose : muted);
        c.text(57, y + 21, 142, names[i], 16, i == 3 ? rose : ink, Align::Left, focused);
        string extra;
        if (i == 0) extra = quality(personal ? cliRate : bitrate);
        if (i == 1) extra = queue.radio ? "私人漫游" : orderNames[int(queue.order)];
        if (i == 3) extra = user;
        c.text(198, y + 21, 122, extra, 14, muted, right);
        c.icon(Icon::More, 341, y + 21, muted);
        hit(12, y, 351, 45, i);
    }
    c.center(295, "Q2 Netease    /    0.4.3", 13, quiet);
}
void App::render() {
    auto& c = canvas;
    c.clear(queue.current() ? light : nullptr);
    hits.clear();
    switch (top().page) {
    case Page::Setup:
        c.disk(187, 54, 24, red);
        c.icon(Icon::Wave, 187, 54, white);
        c.center(108, fatal, 19, ink);
        c.center(149,
                 paths.root.find("/.q2/apps/netease") != string::npos
                     ? "请放入 .q2/apps/netease/userdata"
                     : "请将以下文件放入 .netease/userdata",
                 15, muted);
        c.center(178, "config.json  和  private.pem", 16, ink);
        c.center(211, "凭据仅供本机直连使用", 14, muted);
        c.glass(112, 244, 151, 46, 23, Finish::Coral);
        c.center(266, "重新读取", 17, white);
        hit(100, 235, 175, 65, Retry);
        break;
    case Page::Login:
        c.center(26, "网易云音乐  ·  扫码登录", 19, ink);
        if (loginError.empty() && !qrUrl.empty()) {
            c.qr(qrUrl);
            c.center(288, qrStatus == 802 ? "已扫码，请在手机上确认" : "用网易云音乐 App 扫码", 16, ink);
        } else if (loginError.empty()) {
            busy(starting ? "正在初始化账号" : "正在获取二维码");
            c.center(282, "返回键退出", 13, quiet);
        } else {
            c.center(128, loginError, 17, ink);
            c.glass(112, 170, 151, 46, 23, Finish::Coral);
            c.center(192, "重新获取", 16, white);
        }
        hit(0, 42, 375, 278, Retry);
        break;
    case Page::Home:
        drawHome();
        drawMini();
        break;
    case Page::Queue:
    case Page::Songs:
    case Page::Lists:
        drawList();
        drawMini();
        break;
    case Page::Search:
        drawSearch();
        break;
    case Page::Playing:
    case Page::Lyrics:
    case Page::Details:
        drawPlayer();
        break;
    case Page::Settings:
        drawSettings();
        break;
    case Page::Logout:
        if (waiting) {
            busy("正在退出登录");
            break;
        }
        c.glass(17, 69, 341, 194, 25, Finish::Smoke);
        c.center(108, "退出当前账号？", 21, ink, 294, true);
        c.center(146, "本机登录状态与搜索历史将清除", 15, muted);
        for (int i = 0; i < 2; i++) {
            int x = 33 + 160 * i;
            c.glass(x, 194, 148, 50, 22, i == top().cursor ? Finish::Coral : Finish::Frost);
            c.text(x, 218, 148, i ? "退出登录" : "取消", 17, ink, middle);
            hit(x, 194, 148, 50, i);
        }
        break;
    }
    if (!toast.empty()) {
        int w = std::clamp(int(toast.size()) * 6 + 44, 128, 354);
        c.glass((375 - w) / 2, 128, w, 49, 19, Finish::Smoke);
        c.center(152, toast, 16, white, w - 15, true);
    }
}
} // namespace q2
