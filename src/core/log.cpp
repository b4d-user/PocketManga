#include "core/log.hpp"

#include <cstdio>
#include <ctime>
#include <mutex>

namespace pm {
namespace log {

namespace {
std::mutex g_mutex;
FILE* g_file = nullptr;
}

void init(const std::string& log_file_path) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_file) {
        std::fclose(g_file);
        g_file = nullptr;
    }
    if (!log_file_path.empty()) {
        g_file = std::fopen(log_file_path.c_str(), "a");
    }
}

void shutdown() {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_file) {
        std::fclose(g_file);
        g_file = nullptr;
    }
}

void write(Level level, const char* tag, const std::string& msg) {
    std::lock_guard<std::mutex> lock(g_mutex);
    const char* lvl = "INFO";
    if (level == Level::Warn) lvl = "WARN";
    else if (level == Level::Error) lvl = "ERR ";

    std::time_t now = std::time(nullptr);
    struct tm* t = std::localtime(&now);
    char ts[32];
    if (t) {
        std::strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", t);
    } else {
        ts[0] = '\0';
    }

    std::fprintf(stderr, "[%s] [%s] [%s] %s\n", ts, lvl, tag ? tag : "PM", msg.c_str());
    if (g_file) {
        std::fprintf(g_file, "[%s] [%s] [%s] %s\n", ts, lvl, tag ? tag : "PM", msg.c_str());
        std::fflush(g_file);
    }
}

} // namespace log
} // namespace pm
