#include "core/config.hpp"
#include "core/fs_util.hpp"
#include "yyjson.h"

namespace pm {

namespace {
std::string json_str(yyjson_val* obj, const char* key, const std::string& def) {
    yyjson_val* v = yyjson_obj_get(obj, key);
    if (v && yyjson_is_str(v)) return yyjson_get_str(v);
    return def;
}
int json_int(yyjson_val* obj, const char* key, int def) {
    yyjson_val* v = yyjson_obj_get(obj, key);
    if (v && yyjson_is_int(v)) return static_cast<int>(yyjson_get_int(v));
    return def;
}
bool json_bool(yyjson_val* obj, const char* key, bool def) {
    yyjson_val* v = yyjson_obj_get(obj, key);
    if (v && yyjson_is_bool(v)) return yyjson_get_bool(v);
    return def;
}
} // namespace

bool load_config(const std::string& path, AppConfig& cfg) {
    std::string content;
    if (!fs::read_file(path, content)) return false;
    yyjson_doc* doc = yyjson_read(content.data(), content.size(), 0);
    if (!doc) return false;
    yyjson_val* root = yyjson_doc_get_root(doc);
    if (root && yyjson_is_obj(root)) {
        cfg.language = json_str(root, "language", cfg.language);
        cfg.use_sd_card = json_bool(root, "use_sd_card", cfg.use_sd_card);
        cfg.full_update_every = json_int(root, "full_update_every", cfg.full_update_every);
        if (cfg.full_update_every < 1) cfg.full_update_every = 1;
        cfg.reading_dir = static_cast<ReadingDirection>(
            json_int(root, "reading_dir", static_cast<int>(cfg.reading_dir)));
        cfg.fit_mode = static_cast<FitMode>(
            json_int(root, "fit_mode", static_cast<int>(cfg.fit_mode)));
        cfg.auto_crop = json_bool(root, "auto_crop", cfg.auto_crop);
        cfg.dither_16 = json_bool(root, "dither_16", cfg.dither_16);
        cfg.compress_on_download = json_bool(root, "compress_on_download", cfg.compress_on_download);
        cfg.mangadex_lang = json_str(root, "mangadex_lang", cfg.mangadex_lang);
        cfg.mangadex_data_saver = json_bool(root, "mangadex_data_saver", cfg.mangadex_data_saver);
        cfg.last_source_id = json_str(root, "last_source_id", cfg.last_source_id);
    }
    yyjson_doc_free(doc);
    return true;
}

bool save_config(const std::string& path, const AppConfig& cfg) {
    yyjson_mut_doc* doc = yyjson_mut_doc_new(nullptr);
    yyjson_mut_val* root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);

    yyjson_mut_obj_add_str(doc, root, "language", cfg.language.c_str());
    yyjson_mut_obj_add_bool(doc, root, "use_sd_card", cfg.use_sd_card);
    yyjson_mut_obj_add_int(doc, root, "full_update_every", cfg.full_update_every);
    yyjson_mut_obj_add_int(doc, root, "reading_dir", static_cast<int>(cfg.reading_dir));
    yyjson_mut_obj_add_int(doc, root, "fit_mode", static_cast<int>(cfg.fit_mode));
    yyjson_mut_obj_add_bool(doc, root, "auto_crop", cfg.auto_crop);
    yyjson_mut_obj_add_bool(doc, root, "dither_16", cfg.dither_16);
    yyjson_mut_obj_add_bool(doc, root, "compress_on_download", cfg.compress_on_download);
    yyjson_mut_obj_add_str(doc, root, "mangadex_lang", cfg.mangadex_lang.c_str());
    yyjson_mut_obj_add_bool(doc, root, "mangadex_data_saver", cfg.mangadex_data_saver);
    yyjson_mut_obj_add_str(doc, root, "last_source_id", cfg.last_source_id.c_str());

    size_t len = 0;
    char* json = yyjson_mut_write(doc, YYJSON_WRITE_PRETTY, &len);
    bool ok = false;
    if (json) {
        ok = fs::write_file_bytes(path, json, len);
        std::free(json);
    }
    yyjson_mut_doc_free(doc);
    return ok;
}

} // namespace pm
