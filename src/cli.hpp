#pragma once
#include "bridge.hpp"
#include "service.hpp"
namespace q2 {
class OfficialCli {
    Paths paths;
    Cancel stop;
    string script, runtime;
    ClockMs deadline = 0;
    int64_t changedAt = 0;
    int poller = -1;
    bool valid = false;
    string favoriteId;
    std::unique_ptr<BridgeDirectory> audioDirectory;
    string lyricId, lyricOriginal;
    vector<Line> lyricLines;
    string execute(vector<string> args, bool setup = false, const string& pipe = {});
    JsonValue run(vector<string> args, const string& intent = "", const string& pipe = {});
    bool check();
    void cancelLogin();

  public:
    OfficialCli(Paths p, Cancel cancel, const string& appId);
    ~OfficialCli();
    bool loggedIn() const { return valid; }
    Login login(bool restart);
    void logout();
    string profile();
    Library list(const Query& q);
    void like(const string& id, bool on);
    vector<Line> getLyrics(const string& id);
    Stream resolve(const string& id, const string& original);
};
} // namespace q2
