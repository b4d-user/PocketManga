#include "core/http_client.hpp"
#include "core/fs_util.hpp"
#include "core/log.hpp"

#include <curl/curl.h>
#include <cstring>

namespace pm {

namespace {
size_t write_string_cb(char* ptr, size_t size, size_t nmemb, void* userdata) {
    std::string* out = static_cast<std::string*>(userdata);
    size_t total = size * nmemb;
    out->append(ptr, total);
    return total;
}

size_t write_bytes_cb(char* ptr, size_t size, size_t nmemb, void* userdata) {
    std::vector<uint8_t>* out = static_cast<std::vector<uint8_t>*>(userdata);
    size_t total = size * nmemb;
    const uint8_t* p = reinterpret_cast<const uint8_t*>(ptr);
    out->insert(out->end(), p, p + total);
    return total;
}

int xfer_progress_cb(void* clientp, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
    const std::atomic<bool>* cancel = static_cast<const std::atomic<bool>*>(clientp);
    if (cancel && cancel->load()) return 1; // abort transfer
    return 0;
}

bool has_header(const std::map<std::string, std::string>& headers, const std::string& name) {
    for (auto it = headers.begin(); it != headers.end(); ++it) {
        if (it->first.size() != name.size()) continue;
        bool eq = true;
        for (size_t i = 0; i < name.size(); ++i) {
            char a = it->first[i];
            char b = name[i];
            if (a >= 'A' && a <= 'Z') a = static_cast<char>(a - 'A' + 'a');
            if (b >= 'A' && b <= 'Z') b = static_cast<char>(b - 'A' + 'a');
            if (a != b) { eq = false; break; }
        }
        if (eq) return true;
    }
    return false;
}
} // namespace

HttpClient::HttpClient() = default;
HttpClient::~HttpClient() = default;

void HttpClient::global_init() {
    curl_global_init(CURL_GLOBAL_DEFAULT);
}

void HttpClient::global_cleanup() {
    curl_global_cleanup();
}

void HttpClient::set_ca_bundle(const std::string& ca_path) {
    ca_path_ = ca_path;
}

void HttpClient::set_timeout_sec(long timeout_sec) {
    timeout_sec_ = timeout_sec;
}

HttpResponse HttpClient::perform(const std::string& url,
                                 bool is_post,
                                 const std::string& post_body,
                                 const std::map<std::string, std::string>& headers,
                                 const std::atomic<bool>* cancel_flag) const {
    HttpResponse resp;
    CURL* curl = curl_easy_init();
    if (!curl) {
        resp.error = "curl_easy_init failed";
        return resp;
    }

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 8L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, timeout_sec_);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 12L);
    curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, ""); // enable gzip/deflate
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);

    if (!ca_path_.empty() && fs::exists(ca_path_)) {
        curl_easy_setopt(curl, CURLOPT_CAINFO, ca_path_.c_str());
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    } else {
        log::warn("http", "CA bundle not found: " + ca_path_);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);
    }

    struct curl_slist* slist = nullptr;
    if (!has_header(headers, "User-Agent")) {
        slist = curl_slist_append(slist, "User-Agent: PocketManga/0.1 (PocketBook PB618)");
    }
    for (auto it = headers.begin(); it != headers.end(); ++it) {
        std::string h = it->first + ": " + it->second;
        slist = curl_slist_append(slist, h.c_str());
    }
    if (slist) curl_easy_setopt(curl, CURLOPT_HTTPHEADER, slist);

    if (is_post) {
        curl_easy_setopt(curl, CURLOPT_POST, 1L);
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, post_body.data());
        curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, static_cast<long>(post_body.size()));
    }

    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_string_cb);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &resp.body);

    if (cancel_flag) {
        curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
        curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, xfer_progress_cb);
        curl_easy_setopt(curl, CURLOPT_XFERINFODATA, const_cast<std::atomic<bool>*>(cancel_flag));
    }

    CURLcode rc = curl_easy_perform(curl);
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &resp.status);

    if (rc != CURLE_OK) {
        resp.error = curl_easy_strerror(rc);
    }

    if (slist) curl_slist_free_all(slist);
    curl_easy_cleanup(curl);
    return resp;
}

HttpResponse HttpClient::get(const std::string& url,
                             const std::map<std::string, std::string>& headers,
                             const std::atomic<bool>* cancel_flag) const {
    return perform(url, false, "", headers, cancel_flag);
}

HttpResponse HttpClient::post(const std::string& url,
                              const std::string& body,
                              const std::map<std::string, std::string>& headers,
                              const std::atomic<bool>* cancel_flag) const {
    return perform(url, true, body, headers, cancel_flag);
}

bool HttpClient::download_bytes(const std::string& url,
                                std::vector<uint8_t>& out,
                                const std::map<std::string, std::string>& headers,
                                const std::atomic<bool>* cancel_flag,
                                std::string* out_error) const {
    out.clear();
    CURL* curl = curl_easy_init();
    if (!curl) {
        if (out_error) *out_error = "curl_easy_init failed";
        return false;
    }

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 8L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 45L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 12L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);

    if (!ca_path_.empty() && fs::exists(ca_path_)) {
        curl_easy_setopt(curl, CURLOPT_CAINFO, ca_path_.c_str());
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    } else {
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);
    }

    struct curl_slist* slist = nullptr;
    if (!has_header(headers, "User-Agent")) {
        slist = curl_slist_append(slist, "User-Agent: PocketManga/0.1 (PocketBook PB618)");
    }
    for (auto it = headers.begin(); it != headers.end(); ++it) {
        std::string h = it->first + ": " + it->second;
        slist = curl_slist_append(slist, h.c_str());
    }
    if (slist) curl_easy_setopt(curl, CURLOPT_HTTPHEADER, slist);

    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_bytes_cb);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &out);

    if (cancel_flag) {
        curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
        curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, xfer_progress_cb);
        curl_easy_setopt(curl, CURLOPT_XFERINFODATA, const_cast<std::atomic<bool>*>(cancel_flag));
    }

    CURLcode rc = curl_easy_perform(curl);
    long status = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);

    if (slist) curl_slist_free_all(slist);
    curl_easy_cleanup(curl);

    if (rc != CURLE_OK) {
        if (out_error) *out_error = curl_easy_strerror(rc);
        out.clear();
        return false;
    }
    if (status < 200 || status >= 300) {
        if (out_error) *out_error = "HTTP " + std::to_string(status);
        out.clear();
        return false;
    }
    return true;
}

std::string HttpClient::url_encode(const std::string& s) {
    CURL* curl = curl_easy_init();
    if (!curl) return s;
    char* enc = curl_easy_escape(curl, s.c_str(), static_cast<int>(s.size()));
    std::string out = enc ? enc : s;
    if (enc) curl_free(enc);
    curl_easy_cleanup(curl);
    return out;
}

bool HttpClient::is_network_error(const std::string& err) {
    if (err.empty()) return false;
    std::string low = err;
    for (size_t i = 0; i < low.size(); ++i) {
        char c = low[i];
        if (c >= 'A' && c <= 'Z') low[i] = static_cast<char>(c - 'A' + 'a');
    }
    return low.find("could not resolve") != std::string::npos ||
           low.find("couldn't resolve") != std::string::npos ||
           low.find("couldn't connect") != std::string::npos ||
           low.find("could not connect") != std::string::npos ||
           low.find("failed to connect") != std::string::npos ||
           low.find("network is unreachable") != std::string::npos ||
           low.find("no route to host") != std::string::npos ||
           low.find("timeout") != std::string::npos ||
           low.find("timed out") != std::string::npos ||
           low.find("http 0") != std::string::npos;
}

} // namespace pm
