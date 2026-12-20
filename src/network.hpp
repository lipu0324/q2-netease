#pragma once
#include "core.hpp"
#include <curl/curl.h>
#include <memory>
namespace q2 {
struct CurlDelete {
    void operator()(CURL* c) const { curl_easy_cleanup(c); }
};
using Request = std::unique_ptr<CURL, CurlDelete>;
struct Network {
    string ca;
#ifdef Q2_TESTING
    string fixture;
#endif
    string api() const;
    string mediaUrl(string url) const;
    Request open(const string& url, const Cancel& cancel) const;
    string fetch(const string& url, const string& form, size_t limit, const Cancel& cancel,
                 long timeout = 12) const;
};
} // namespace q2
