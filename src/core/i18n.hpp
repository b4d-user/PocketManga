#pragma once

#include "core/types.hpp"
#include <string>
#include <unordered_map>
#include <vector>

namespace pm {

class I18n {
public:
    I18n() = default;

    // Scans locales_dir for *.json files with optional "_meta": {"code", "name"}
    void scan(const std::string& locales_dir);

    // Loads language by code (or file stem), falling back to "ru"
    bool load(const std::string& code);

    // Translate key
    std::string tr(const std::string& key) const;

    // Translate key with placeholder substitution {0}, {1}, ...
    std::string tr(const std::string& key, const std::vector<std::string>& args) const;

    std::string tr1(const std::string& key, const std::string& a0) const {
        return tr(key, std::vector<std::string>{a0});
    }
    std::string tr2(const std::string& key, const std::string& a0, const std::string& a1) const {
        return tr(key, std::vector<std::string>{a0, a1});
    }
    std::string tr3(const std::string& key, const std::string& a0, const std::string& a1, const std::string& a2) const {
        return tr(key, std::vector<std::string>{a0, a1, a2});
    }

    const std::string& current_code() const { return current_code_; }
    std::string current_name() const;
    const std::vector<LocaleInfo>& available() const { return available_; }

private:
    bool load_file_into(const std::string& path, std::unordered_map<std::string, std::string>& target,
                        std::string* out_code = nullptr, std::string* out_name = nullptr);

    std::string locales_dir_;
    std::string current_code_ = "ru";
    std::vector<LocaleInfo> available_;
    std::unordered_map<std::string, std::string> fallback_;
    std::unordered_map<std::string, std::string> strings_;
};

} // namespace pm
