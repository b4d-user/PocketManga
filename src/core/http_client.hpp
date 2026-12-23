#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace pm {

struct HttpResponse {
    long status = 0;
    std::string body;
    std::string error;
    bool ok() const { return error.empty() && status >= 200 && status < 300; }
};

class HttpClient {
public:
    HttpClient();
    ~HttpClient();

    static void global_init();
    static void global_cleanup();

    void set_ca_bundle(const std::string& ca_path);
    void set_timeout_sec(long timeout_sec);

    HttpResponse get(const std::string& url,
                     const std::map<std::string, std::string>& headers = {},
                     const std::atomic<bool>* cancel_flag = nullptr) const;

    HttpResponse post(const std::string& url,
                      const std::string& body,
                      const std::map<std::string, std::string>& headers = {},
                      const std::atomic<bool>* cancel_flag = nullptr) const;

    bool download_bytes(const std::string& url,
                        std::vector<uint8_t>& out,
                        const std::map<std::string, std::string>& headers = {},
                        const std::atomic<bool>* cancel_flag = nullptr,
                        std::string* out_error = nullptr) const;

    static std::string url_encode(const std::string& s);
    static bool is_network_error(const std::string& err);

private:
    HttpResponse perform(const std::string& url,
                         bool is_post,
                         const std::string& post_body,
                         const std::map<std::string, std::string>& headers,
                         const std::atomic<bool>* cancel_flag) const;

    std::string ca_path_;
    long timeout_sec_ = 25;
};

} // namespace pm
