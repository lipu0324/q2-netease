#pragma once
#include "network.hpp"
#include <map>
#include <openssl/evp.h>
namespace q2 {
enum class Feed { Daily, Heart, Created, Saved, Playlist, Search, Radio, Heartbeat };
struct Query {
    Feed type = Feed::Daily;
    string key;
    int offset = 0;
    bool refresh = false;
    bool fromPlayer = false;
};
struct Login {
    int status;
    string url;
};
struct Record {
    Track track;
    Stream media;
    ClockMs started;
    int played;
    string end;
};
class OfficialCli;
Track parseSong(const JsonValue& row);
class Service {
  public:
    Service(Paths paths, Network net, Cancel stop);
    ~Service();
    bool loggedIn() const;
    bool personal() const { return bool(cli); }
    Login login(bool restart);
    void logout();
    string profile();
    Library list(const Query& q);
    void like(const string& id, bool on);
    vector<Line> getLyrics(const string& id);
    Stream resolve(const string& id, int bitrate, const string& original = {});
    void report(const Record& record);

  private:
    std::unique_ptr<OfficialCli> cli;
    Paths paths;
    Network net;
    Cancel stop;
    std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)> key{nullptr, EVP_PKEY_free};
    string appId, secret, access, refresh, guest, uniKey, star, radioType, radioCode;
    JsonValue device;
    ClockMs expiry = 0, qrExpiry = 0;
    void save();
    void tokens(const JsonValue& data);
    void renew();
    JsonValue request(const string& operation, const JsonValue& biz, const string& token);
    JsonValue call(const string& operation, const JsonValue& biz);
};
} // namespace q2
