#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace pm {
namespace fs {

bool exists(const std::string& path);
bool is_dir(const std::string& path);
bool mkdir_p(const std::string& path);
std::string join(const std::string& a, const std::string& b);
std::string dirname(const std::string& path);
std::string basename(const std::string& path);
std::string extension(const std::string& path);
std::string sanitize_filename(const std::string& name);

bool read_file(const std::string& path, std::string& out);
bool read_file_bytes(const std::string& path, std::vector<uint8_t>& out);
bool write_file(const std::string& path, const std::string& data);
bool write_file_bytes(const std::string& path, const void* data, size_t size);
bool copy_file(const std::string& src, const std::string& dst);
bool copy_dir_if_missing(const std::string& src_dir, const std::string& dst_dir);
bool remove_file(const std::string& path);
int64_t file_size(const std::string& path);

std::vector<std::string> list_files(const std::string& dir, const std::string& suffix = "");
bool natural_less(const std::string& a, const std::string& b);

} // namespace fs
} // namespace pm
