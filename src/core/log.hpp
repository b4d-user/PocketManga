#pragma once

#include <string>

namespace pm {
namespace log {

enum class Level {
    Info,
    Warn,
    Error
};

void init(const std::string& log_file_path);
void shutdown();
void write(Level level, const char* tag, const std::string& msg);

inline void info(const char* tag, const std::string& msg) { write(Level::Info, tag, msg); }
inline void warn(const char* tag, const std::string& msg) { write(Level::Warn, tag, msg); }
inline void error(const char* tag, const std::string& msg) { write(Level::Error, tag, msg); }

} // namespace log
} // namespace pm
