#include "network.hpp"
namespace q2 {
string Network::api() const {
#ifdef Q2_TESTING
    if (!fixture.empty()) return fixture;
#endif
    return "https://openapi.music.163.com";
}
string Network::mediaUrl(string url) const {
    if (url.compare(0, 7, "http://") == 0) url.replace(0, 7, "https://");
    if (url.compare(0, 8, "https://") || url.find_first_of("\r\n\t") != string::npos ||
        url.find('\0') != string::npos || url.size() > 8192)
        throw Error("无效的媒体链接");
    auto host = url.substr(8, url.find_first_of("/?#", 8) - 8);
    if (host.empty() || host.find('@') != string::npos) throw Error("无效的媒体地址");
    return url;
}
static int progress(void* opaque, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
    auto& cancelled = *static_cast<const Cancel*>(opaque);
    return cancelled && cancelled();
}
Request Network::open(const string& url, const Cancel& cancel) const {
    Request req(curl_easy_init());
    if (!req) throw Error("网络初始化失败");
    CURL* c = req.get();
    curl_easy_setopt(c, CURLOPT_URL, url.c_str());
    curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT_MS, 4500L);
    curl_easy_setopt(c, CURLOPT_CAINFO, ca.c_str());
    curl_easy_setopt(c, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(c, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(c, CURLOPT_USERAGENT, "Q2-Netease/0.4.3");
    curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, progress);
    curl_easy_setopt(c, CURLOPT_XFERINFODATA, &cancel);
    curl_easy_setopt(c, CURLOPT_FAILONERROR, 1L);
#if LIBCURL_VERSION_NUM >= 0x075500
    curl_easy_setopt(c, CURLOPT_PROTOCOLS_STR, "https");
    curl_easy_setopt(c, CURLOPT_REDIR_PROTOCOLS_STR, "https");
#else
    curl_easy_setopt(c, CURLOPT_PROTOCOLS, long(CURLPROTO_HTTPS));
    curl_easy_setopt(c, CURLOPT_REDIR_PROTOCOLS, long(CURLPROTO_HTTPS));
#endif
    return req;
}
struct Payload {
    string bytes;
    size_t limit;
};
static size_t append(char* raw, size_t size, size_t count, void* context) {
    auto& p = *static_cast<Payload*>(context);
    size_t n = size * count;
    if (n > p.limit - p.bytes.size()) return 0;
    try {
        p.bytes.append(raw, n);
    } catch (...) {
        return 0;
    }
    return n;
}
string Network::fetch(const string& url, const string& form, size_t limit, const Cancel& cancel,
                      long timeout) const {
    auto req = open(url, cancel);
    auto c = req.get();
    Payload p{{}, limit};
    curl_easy_setopt(c, CURLOPT_TIMEOUT, timeout);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, append);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, &p);
    curl_easy_setopt(c, CURLOPT_ACCEPT_ENCODING, "");
    if (!form.empty()) curl_easy_setopt(c, CURLOPT_POSTFIELDS, form.c_str());
    // Do not redirect signed API requests, including those using GET.
    if (url.compare(0, api().size() + 1, api() + "/") != 0) {
        curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
        curl_easy_setopt(c, CURLOPT_MAXREDIRS, 4L);
    }
    auto rc = curl_easy_perform(c);
    long status = 0;
    curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &status);
    if (rc == CURLE_PEER_FAILED_VERIFICATION || rc == CURLE_SSL_CACERT_BADFILE)
        throw Error("证书验证失败，请检查系统时间", -2);
    if (status >= 300) throw Error("服务请求失败 " + std::to_string(status), int(status));
    if (rc == CURLE_WRITE_ERROR) throw Error("响应过大");
    if (rc != CURLE_OK || !status) throw Error("网络连接失败，请检查 Wi-Fi", -1);
    return std::move(p.bytes);
}
} // namespace q2
