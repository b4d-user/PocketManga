#include "extensions/extension_manager.hpp"
#include "core/fs_util.hpp"
#include "core/log.hpp"

namespace pm {

ExtensionManager::ExtensionManager(HttpClient& http) : http_(http) {}

size_t ExtensionManager::load_all(const std::string& extensions_dir) {
    std::vector<std::shared_ptr<LuaExtension>> loaded;
    std::vector<std::string> files = fs::list_files(extensions_dir, ".lua");
    for (size_t i = 0; i < files.size(); ++i) {
        auto ext = std::make_shared<LuaExtension>(files[i], http_);
        std::string err;
        if (ext->load(err)) {
            log::info("ext", "Loaded extension: " + ext->meta().name + " (" + ext->meta().id + ")");
            loaded.push_back(ext);
        } else {
            log::error("ext", "Failed to load " + files[i] + ": " + err);
        }
    }
    std::lock_guard<std::mutex> lock(mutex_);
    extensions_.swap(loaded);
    return extensions_.size();
}

std::vector<ExtensionMeta> ExtensionManager::list_extensions() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<ExtensionMeta> out;
    for (size_t i = 0; i < extensions_.size(); ++i) {
        out.push_back(extensions_[i]->meta());
    }
    return out;
}

std::shared_ptr<LuaExtension> ExtensionManager::find(const std::string& id) const {
    std::lock_guard<std::mutex> lock(mutex_);
    for (size_t i = 0; i < extensions_.size(); ++i) {
        if (extensions_[i]->meta().id == id) return extensions_[i];
    }
    return nullptr;
}

bool ExtensionManager::search(const std::string& source_id, const std::string& query, int page,
                              const std::string& lang, SearchResult& out, std::string& out_error) {
    auto ext = find(source_id);
    if (!ext) { out_error = "Extension not found: " + source_id; return false; }
    return ext->search(query, page, lang, out, out_error);
}

bool ExtensionManager::get_manga(const std::string& source_id, const std::string& remote_id,
                                 Manga& out, std::string& out_error) {
    auto ext = find(source_id);
    if (!ext) { out_error = "Extension not found: " + source_id; return false; }
    return ext->get_manga(remote_id, out, out_error);
}

bool ExtensionManager::get_chapters(const std::string& source_id, const std::string& manga_remote_id,
                                    const std::string& lang, std::vector<Chapter>& out, std::string& out_error) {
    auto ext = find(source_id);
    if (!ext) { out_error = "Extension not found: " + source_id; return false; }
    return ext->get_chapters(manga_remote_id, lang, out, out_error);
}

bool ExtensionManager::get_pages(const std::string& source_id, const std::string& chapter_remote_id,
                                 bool data_saver, std::vector<PageInfo>& out, std::string& out_error) {
    auto ext = find(source_id);
    if (!ext) { out_error = "Extension not found: " + source_id; return false; }
    return ext->get_pages(chapter_remote_id, data_saver, out, out_error);
}

} // namespace pm
