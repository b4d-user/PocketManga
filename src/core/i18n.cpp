#include "core/i18n.hpp"
#include "core/fs_util.hpp"
#include "core/log.hpp"
#include "yyjson.h"

namespace pm {

namespace {
std::string stem(const std::string& path) {
    std::string b = fs::basename(path);
    size_t p = b.rfind('.');
    if (p == std::string::npos) return b;
    return b.substr(0, p);
}
} // namespace

bool I18n::load_file_into(const std::string& path,
                          std::unordered_map<std::string, std::string>& target,
                          std::string* out_code,
                          std::string* out_name) {
    std::string content;
    if (!fs::read_file(path, content)) return false;

    yyjson_doc* doc = yyjson_read(content.data(), content.size(), 0);
    if (!doc) {
        log::warn("i18n", "Invalid JSON in locale file: " + path);
        return false;
    }

    yyjson_val* root = yyjson_doc_get_root(doc);
    if (!root || !yyjson_is_obj(root)) {
        yyjson_doc_free(doc);
        return false;
    }

    yyjson_obj_iter iter;
    yyjson_obj_iter_init(root, &iter);
    yyjson_val* key;
    while ((key = yyjson_obj_iter_next(&iter)) != nullptr) {
        yyjson_val* val = yyjson_obj_iter_get_val(key);
        const char* kstr = yyjson_get_str(key);
        if (!kstr) continue;
        if (std::string(kstr) == "_meta" && yyjson_is_obj(val)) {
            if (out_code) {
                yyjson_val* c = yyjson_obj_get(val, "code");
                if (c && yyjson_is_str(c)) *out_code = yyjson_get_str(c);
            }
            if (out_name) {
                yyjson_val* n = yyjson_obj_get(val, "name");
                if (n && yyjson_is_str(n)) *out_name = yyjson_get_str(n);
            }
            continue;
        }
        if (yyjson_is_str(val)) {
            target[kstr] = yyjson_get_str(val);
        }
    }

    yyjson_doc_free(doc);
    return true;
}

void I18n::scan(const std::string& locales_dir) {
    locales_dir_ = locales_dir;
    available_.clear();
    fallback_.clear();

    std::vector<std::string> files = fs::list_files(locales_dir, ".json");
    for (size_t i = 0; i < files.size(); ++i) {
        std::string code = stem(files[i]);
        std::string name = code;
        std::unordered_map<std::string, std::string> tmp;
        if (load_file_into(files[i], tmp, &code, &name)) {
            LocaleInfo info;
            info.code = code;
            info.name = name;
            info.path = files[i];
            available_.push_back(info);
            if (code == "ru") {
                fallback_ = tmp;
            }
        }
    }

    if (fallback_.empty() && !available_.empty()) {
        load_file_into(available_[0].path, fallback_);
    }
    log::info("i18n", "Found locales: " + std::to_string(available_.size()));
}

bool I18n::load(const std::string& code) {
    strings_.clear();
    for (size_t i = 0; i < available_.size(); ++i) {
        if (available_[i].code == code) {
            if (load_file_into(available_[i].path, strings_)) {
                current_code_ = code;
                log::info("i18n", "Loaded locale: " + available_[i].name + " (" + code + ")");
                return true;
            }
        }
    }
    // Fallback to ru or first available
    current_code_ = available_.empty() ? "ru" : available_[0].code;
    strings_ = fallback_;
    return false;
}

std::string I18n::tr(const std::string& key) const {
    auto it = strings_.find(key);
    if (it != strings_.end()) return it->second;
    auto fit = fallback_.find(key);
    if (fit != fallback_.end()) return fit->second;
    return key;
}

std::string I18n::tr(const std::string& key, const std::vector<std::string>& args) const {
    std::string s = tr(key);
    for (size_t i = 0; i < args.size(); ++i) {
        std::string token = "{" + std::to_string(i) + "}";
        size_t pos = 0;
        while ((pos = s.find(token, pos)) != std::string::npos) {
            s.replace(pos, token.size(), args[i]);
            pos += args[i].size();
        }
    }
    return s;
}

std::string I18n::current_name() const {
    for (size_t i = 0; i < available_.size(); ++i) {
        if (available_[i].code == current_code_) return available_[i].name;
    }
    return current_code_;
}

} // namespace pm
