#pragma once
#include "core.hpp"
#include <map>
namespace q2 {
struct Cell {
    int x, y, w, h;
    string label, action;
};
class Keyboard {
    std::map<string, vector<std::pair<string, string>>> dictionary;
    vector<string> choices;
    int page = 0, mode = 0;
    void suggest();

  public:
    string text, digits, hint;
    vector<string> history;
    explicit Keyboard(const string& path);
    void reset();
    void type(const string& chars);
    bool press(const string& action);
    vector<Cell> cells() const;
};
} // namespace q2
