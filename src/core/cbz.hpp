#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace pm {

// Writes a CBZ (ZIP STORE - zero compression for fast reads on PB618 CPU)
class CbzWriter {
public:
    CbzWriter();
    ~CbzWriter();

    CbzWriter(const CbzWriter&) = delete;
    CbzWriter& operator=(const CbzWriter&) = delete;

    bool open(const std::string& path);
    bool add_page(const std::string& filename, const void* data, size_t size);
    bool finalize();
    void abort();

private:
    std::string path_;
    std::string tmp_path_;
    void* zip_ = nullptr;
    bool finalized_ = false;
};

// Reads pages from a CBZ archive sorted naturally
class CbzReader {
public:
    CbzReader();
    ~CbzReader();

    CbzReader(const CbzReader&) = delete;
    CbzReader& operator=(const CbzReader&) = delete;

    bool open(const std::string& path);
    void close();
    int page_count() const { return static_cast<int>(entries_.size()); }
    bool read_page(int index, std::vector<uint8_t>& out) const;
    const std::string& page_name(int index) const { return entries_[static_cast<size_t>(index)].name; }

private:
    struct Entry {
        std::string name;
        uint32_t zip_index = 0;
    };
    void* zip_ = nullptr;
    std::vector<Entry> entries_;
};

} // namespace pm
