#pragma once

#include "extensions/lua_host.hpp"
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace pm {

class ExtensionManager {
public:
    explicit ExtensionManager(HttpClient& http);

    size_t load_all(const std::string& extensions_dir);
    std::vector<ExtensionMeta> list_extensions() const;
    std::shared_ptr<LuaExtension> find(const std::string& id) const;

    bool search(const std::string& source_id, const std::string& query, int page,
                const std::string& lang, SearchResult& out, std::string& out_error);
    bool get_manga(const std::string& source_id, const std::string& remote_id,
                   Manga& out, std::string& out_error);
    bool get_chapters(const std::string& source_id, const std::string& manga_remote_id,
                      const std::string& lang, std::vector<Chapter>& out, std::string& out_error);
    bool get_pages(const std::string& source_id, const std::string& chapter_remote_id,
                   bool data_saver, std::vector<PageInfo>& out, std::string& out_error);

private:
    HttpClient& http_;
    mutable std::mutex mutex_;
    std::vector<std::shared_ptr<LuaExtension>> extensions_;
};

} // namespace pm
