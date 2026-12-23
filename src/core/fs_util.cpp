#include "core/fs_util.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

namespace pm {
namespace fs {

bool exists(const std::string& path) {
    struct stat st;
    return ::stat(path.c_str(), &st) == 0;
}

bool is_dir(const std::string& path) {
    struct stat st;
    if (::stat(path.c_str(), &st) != 0) return false;
    return S_ISDIR(st.st_mode);
}

bool mkdir_p(const std::string& path) {
    if (path.empty()) return false;
    if (is_dir(path)) return true;

    std::string cur;
    if (path[0] == '/') cur = "/";

    size_t i = 0;
    while (i < path.size()) {
        while (i < path.size() && path[i] == '/') ++i;
        if (i >= path.size()) break;
        size_t j = path.find('/', i);
        std::string part = (j == std::string::npos) ? path.substr(i) : path.substr(i, j - i);
        i = (j == std::string::npos) ? path.size() : j + 1;
        if (cur.empty() || cur.back() == '/') cur += part;
        else cur += "/" + part;
        if (!is_dir(cur)) {
            if (::mkdir(cur.c_str(), 0755) != 0 && errno != EEXIST) {
                return false;
            }
        }
    }
    return is_dir(path);
}

std::string join(const std::string& a, const std::string& b) {
    if (a.empty()) return b;
    if (b.empty()) return a;
    if (a.back() == '/') return (b.front() == '/') ? (a + b.substr(1)) : (a + b);
    return (b.front() == '/') ? (a + b) : (a + "/" + b);
}

std::string dirname(const std::string& path) {
    if (path.empty()) return ".";
    size_t end = path.size();
    while (end > 1 && path[end - 1] == '/') --end;
    size_t pos = path.rfind('/', end - 1);
    if (pos == std::string::npos) return ".";
    if (pos == 0) return "/";
    return path.substr(0, pos);
}

std::string basename(const std::string& path) {
    if (path.empty()) return "";
    size_t end = path.size();
    while (end > 1 && path[end - 1] == '/') --end;
    size_t pos = path.rfind('/', end - 1);
    if (pos == std::string::npos) return path.substr(0, end);
    return path.substr(pos + 1, end - pos - 1);
}

std::string extension(const std::string& path) {
    std::string base = basename(path);
    size_t pos = base.rfind('.');
    if (pos == std::string::npos || pos == 0) return "";
    std::string ext = base.substr(pos);
    for (size_t i = 0; i < ext.size(); ++i) {
        ext[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(ext[i])));
    }
    return ext;
}

std::string sanitize_filename(const std::string& name) {
    std::string out;
    out.reserve(name.size());
    for (size_t i = 0; i < name.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(name[i]);
        if (c < 32 || c == '/' || c == '\\' || c == ':' || c == '*' ||
            c == '?' || c == '"' || c == '<' || c == '>' || c == '|') {
            out.push_back('_');
        } else {
            out.push_back(static_cast<char>(c));
        }
    }
    while (!out.empty() && (out.back() == ' ' || out.back() == '.')) {
        out.pop_back();
    }
    if (out.empty()) out = "item";
    if (out.size() > 80) out.resize(80);
    return out;
}

bool read_file(const std::string& path, std::string& out) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    out.clear();
    char buf[8192];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) {
        out.append(buf, n);
    }
    bool ok = !std::ferror(f);
    std::fclose(f);
    return ok;
}

bool read_file_bytes(const std::string& path, std::vector<uint8_t>& out) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    out.clear();
    std::fseek(f, 0, SEEK_END);
    long sz = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (sz > 0) {
        out.resize(static_cast<size_t>(sz));
        size_t n = std::fread(&out[0], 1, static_cast<size_t>(sz), f);
        bool ok = (n == static_cast<size_t>(sz));
        std::fclose(f);
        if (!ok) out.clear();
        return ok;
    }
    uint8_t buf[8192];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) {
        out.insert(out.end(), buf, buf + n);
    }
    bool ok = !std::ferror(f);
    std::fclose(f);
    return ok;
}

bool write_file_bytes(const std::string& path, const void* data, size_t size) {
    std::string dir = dirname(path);
    if (!dir.empty() && dir != ".") {
        mkdir_p(dir);
    }
    std::string tmp = path + ".tmp";
    FILE* f = std::fopen(tmp.c_str(), "wb");
    if (!f) return false;
    bool ok = true;
    if (size > 0) {
        ok = (std::fwrite(data, 1, size, f) == size);
    }
    if (std::fclose(f) != 0) ok = false;
    if (!ok) {
        ::unlink(tmp.c_str());
        return false;
    }
    ::unlink(path.c_str());
    if (::rename(tmp.c_str(), path.c_str()) != 0) {
        ::unlink(tmp.c_str());
        return false;
    }
    return true;
}

bool write_file(const std::string& path, const std::string& data) {
    return write_file_bytes(path, data.data(), data.size());
}

bool copy_file(const std::string& src, const std::string& dst) {
    std::vector<uint8_t> data;
    if (!read_file_bytes(src, data)) return false;
    return write_file_bytes(dst, data.empty() ? nullptr : &data[0], data.size());
}

bool copy_dir_if_missing(const std::string& src_dir, const std::string& dst_dir) {
    if (!is_dir(src_dir)) return false;
    mkdir_p(dst_dir);
    std::vector<std::string> files = list_files(src_dir);
    for (size_t i = 0; i < files.size(); ++i) {
        std::string dst = join(dst_dir, basename(files[i]));
        if (!exists(dst)) {
            copy_file(files[i], dst);
        }
    }
    return true;
}

bool remove_file(const std::string& path) {
    return ::unlink(path.c_str()) == 0;
}

int64_t file_size(const std::string& path) {
    struct stat st;
    if (::stat(path.c_str(), &st) != 0) return -1;
    return static_cast<int64_t>(st.st_size);
}

std::vector<std::string> list_files(const std::string& dir, const std::string& suffix) {
    std::vector<std::string> res;
    DIR* d = ::opendir(dir.c_str());
    if (!d) return res;
    struct dirent* ent;
    while ((ent = ::readdir(d)) != nullptr) {
        std::string name = ent->d_name;
        if (name == "." || name == "..") continue;
        std::string full = join(dir, name);
        if (is_dir(full)) continue;
        if (!suffix.empty()) {
            if (name.size() < suffix.size()) continue;
            std::string tail = name.substr(name.size() - suffix.size());
            std::string low_tail = tail;
            std::string low_suf = suffix;
            for (size_t i = 0; i < low_tail.size(); ++i)
                low_tail[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(low_tail[i])));
            for (size_t i = 0; i < low_suf.size(); ++i)
                low_suf[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(low_suf[i])));
            if (low_tail != low_suf) continue;
        }
        res.push_back(full);
    }
    ::closedir(d);
    std::sort(res.begin(), res.end(), natural_less);
    return res;
}

bool natural_less(const std::string& a, const std::string& b) {
    size_t ia = 0, ib = 0;
    while (ia < a.size() && ib < b.size()) {
        unsigned char ca = static_cast<unsigned char>(a[ia]);
        unsigned char cb = static_cast<unsigned char>(b[ib]);
        if (std::isdigit(ca) && std::isdigit(cb)) {
            while (ia < a.size() && a[ia] == '0') ++ia;
            while (ib < b.size() && b[ib] == '0') ++ib;
            size_t ja = ia, jb = ib;
            while (ja < a.size() && std::isdigit(static_cast<unsigned char>(a[ja]))) ++ja;
            while (jb < b.size() && std::isdigit(static_cast<unsigned char>(b[jb]))) ++jb;
            size_t la = ja - ia, lb = jb - ib;
            if (la != lb) return la < lb;
            for (size_t k = 0; k < la; ++k) {
                if (a[ia + k] != b[ib + k]) return a[ia + k] < b[ib + k];
            }
            ia = ja;
            ib = jb;
        } else {
            char la = static_cast<char>(std::tolower(ca));
            char lb = static_cast<char>(std::tolower(cb));
            if (la != lb) return la < lb;
            ++ia;
            ++ib;
        }
    }
    return a.size() < b.size();
}

} // namespace fs
} // namespace pm
