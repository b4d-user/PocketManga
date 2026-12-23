#pragma once

#include "core/http_client.hpp"
#include "core/types.hpp"
#include <mutex>
#include <string>

struct lua_State;

namespace pm {

// Isolated Lua 5.4 runtime for one manga source extension
class LuaExtension {
public:
    LuaExtension(const std::string& script_path, HttpClient& http);
    ~LuaExtension();

    LuaExtension(const LuaExtension&) = delete;
    LuaExtension& operator=(const LuaExtension&) = delete;

    bool load(std::string& out_error);
    const ExtensionMeta& meta() const { return meta_; }

    bool search(const std::string& query, int page, const std::string& lang,
                SearchResult& out, std::string& out_error);

    bool get_manga(const std::string& remote_id, Manga& out, std::string& out_error);

    bool get_chapters(const std::string& manga_remote_id, const std::string& lang,
                      std::vector<Chapter>& out, std::string& out_error);

    bool get_pages(const std::string& chapter_remote_id, bool data_saver,
                   std::vector<PageInfo>& out, std::string& out_error);

private:
    void register_bindings();

    std::string script_path_;
    HttpClient& http_;
    lua_State* L_ = nullptr;
    ExtensionMeta meta_;
    std::mutex mutex_;
};

} // namespace pm
