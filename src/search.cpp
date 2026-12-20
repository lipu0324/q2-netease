#include "search.hpp"
#include "platform.hpp"
#include <algorithm>
#include <fstream>
namespace q2 {
namespace {
void popCharacter(string& s) {
    if (s.empty()) return;
    size_t pos = s.size() - 1;
    while (pos && (s[pos] & 0xc0) == 0x80)
        --pos;
    s.resize(pos);
}
} // namespace
Keyboard::Keyboard(const string& path) {
    std::ifstream file(path);
    string pinyin, chars;
    while (file >> pinyin >> chars) {
        string keys;
        for (char c : pinyin)
            if (c >= 'a' && c <= 'z') keys += "22233344455566677778889999"[c - 'a'];
        dictionary[keys].emplace_back(pinyin, chars);
    }
}
void Keyboard::reset() {
    text.clear();
    digits.clear();
    mode = 0;
    suggest();
}
void Keyboard::suggest() {
    choices.clear();
    page = 0;
    hint.clear();
    if (digits.empty()) return;
    if (!dictionary.count(digits)) {
        hint = digits;
        return;
    }
    static const string common =
        "风的我你爱心天云月光雨花海夜星山梦路水听晴歌周杰伦陈奕迅王菲林俊五月天邓紫棋孙燕姿张学友许嵩薛"
        "之谦李荣浩毛不易刘德华许巍汪峰苏打绿朴树告白气球七里香睛再见如愿年后来世界喜快乐美好只一生有会"
        "小想说在时回到等待去人这那是和就吗";
    for (auto& [pinyin, han] : dictionary.at(digits)) {
        if (!hint.empty()) hint += " · ";
        hint += pinyin;
        for (size_t i = 0; i + 3 <= han.size(); i += 3) {
            auto c = han.substr(i, 3);
            if (std::find(choices.begin(), choices.end(), c) == choices.end()) choices.push_back(c);
        }
    }
    std::stable_sort(choices.begin(), choices.end(),
                     [](auto& a, auto& b) { return common.find(a) < common.find(b); });
}
void Keyboard::type(const string& chars) {
    if (text.size() + chars.size() <= 96) text += plain(chars);
    digits.clear();
    suggest();
}
bool Keyboard::press(const string& a) {
    if (a == "del") {
        if (!digits.empty())
            digits.pop_back();
        else
            popCharacter(text);
        suggest();
    } else if (a == "mode" || a == "numbers" || a == "pinyin") {
        mode = a == "numbers" ? 2 : a == "pinyin" ? 0 : (mode + 1) % 3;
        digits.clear();
        suggest();
    } else if (a == "prev")
        page = std::max(0, page - 1);
    else if (a == "next") {
        if ((page + 1) * 7 < int(choices.size())) ++page;
    } else if (a == "go") {
        if (!choices.empty()) type(choices[page * 7]);
        return text.find_first_not_of(' ') != string::npos;
    } else if (a.compare(0, 2, "h:") == 0) {
        text = a.substr(2);
        return true;
    } else if (a.compare(0, 2, "d:") == 0) {
        if (digits.size() < 6) digits += a.substr(2);
        suggest();
    } else if (a == "clear")
        history.clear();
    else
        type(a);
    return false;
}

vector<Cell> Keyboard::cells() const {
    vector<Cell> out;
    auto add = [&](int x, int y, int w, int h, string label, string action) {
        out.push_back({x, y, w, h, label, action});
    };
    if (mode == 1) {
        const string rows[] = {"qwertyuiop", "asdfghjkl", "zxcvbnm"};
        for (int j = 0; j < 3; ++j) {
            int x = (Width - int(rows[j].size()) * 36) / 2;
            for (char c : rows[j]) {
                add(x, 137 + j * 45, 33, 41, string(1, char(c - 32)), string(1, c));
                x += 36;
            }
        }
        add(326, 227, 42, 41, "删", "del");
        add(7, 272, 95, 41, "123", "mode");
        add(106, 272, 158, 41, "空格", " ");
        add(268, 272, 99, 41, "拼音", "pinyin");
    } else {
        const char* labels[] = {"空格",  "2 ABC",  "3 DEF", "4 GHI", "5 JKL",
                                "6 MNO", "7 PQRS", "8 TUV", "9 WXYZ"};
        for (int i = 0; i < 9; i++) {
            auto key = std::to_string(i + 1);
            add(9 + i % 3 * 120, 137 + i / 3 * 45, 116, 41, mode ? key : labels[i],
                mode ? key : (i ? "d:" + key : " "));
        }
        add(9, 272, 116, 41, mode ? "拼音" : "ABC", "mode");
        add(129, 272, 116, 41, mode ? "0" : "123", mode ? "0" : "numbers");
        add(249, 272, 116, 41, "删除", "del");
    }
    if (digits.empty()) {
        for (int i = 0; i < std::min(3, int(history.size())); ++i)
            add(9 + i * 120, 89, 116, 37, history[i], "h:" + history[i]);
        if (!history.empty()) add(305, 51, 60, 32, "清空", "clear");
    } else {
        for (int i = 0; i < 7 && page * 7 + i < int(choices.size()); i++) {
            auto c = choices[page * 7 + i];
            add(49 + 40 * i, 87, 37, 40, c, c);
        }
        if (page) add(7, 87, 36, 40, "‹", "prev");
        if ((page + 1) * 7 < int(choices.size())) add(331, 87, 36, 40, "›", "next");
    }
    add(298, 8, 69, 38, "搜索", "go");
    return out;
}
} // namespace q2
