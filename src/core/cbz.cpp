#include "core/cbz.hpp"
#include "core/fs_util.hpp"
#include "miniz.h"

#include <algorithm>
#include <unistd.h>

namespace pm {

namespace {
bool is_image_name(const std::string& name) {
    std::string ext = fs::extension(name);
    return ext == ".jpg" || ext == ".jpeg" || ext == ".png" || ext == ".webp" || ext == ".bmp";
}
} // namespace

// --- CbzWriter ---

CbzWriter::CbzWriter() = default;

CbzWriter::~CbzWriter() {
    if (zip_) abort();
}

bool CbzWriter::open(const std::string& path) {
    path_ = path;
    tmp_path_ = path + ".part";
    fs::mkdir_p(fs::dirname(path));
    ::unlink(tmp_path_.c_str());

    mz_zip_archive* z = new mz_zip_archive();
    mz_zip_zero_struct(z);
    if (!mz_zip_writer_init_file(z, tmp_path_.c_str(), 0)) {
        delete z;
        return false;
    }
    zip_ = z;
    finalized_ = false;
    return true;
}

bool CbzWriter::add_page(const std::string& filename, const void* data, size_t size) {
    if (!zip_) return false;
    mz_zip_archive* z = static_cast<mz_zip_archive*>(zip_);
    return mz_zip_writer_add_mem(z, filename.c_str(), data, size, MZ_NO_COMPRESSION) == MZ_TRUE;
}

bool CbzWriter::finalize() {
    if (!zip_) return false;
    mz_zip_archive* z = static_cast<mz_zip_archive*>(zip_);
    bool ok = (mz_zip_writer_finalize_archive(z) == MZ_TRUE);
    mz_zip_writer_end(z);
    delete z;
    zip_ = nullptr;
    if (!ok) {
        ::unlink(tmp_path_.c_str());
        return false;
    }
    ::unlink(path_.c_str());
    if (::rename(tmp_path_.c_str(), path_.c_str()) != 0) {
        ::unlink(tmp_path_.c_str());
        return false;
    }
    finalized_ = true;
    return true;
}

void CbzWriter::abort() {
    if (!zip_) return;
    mz_zip_archive* z = static_cast<mz_zip_archive*>(zip_);
    mz_zip_writer_end(z);
    delete z;
    zip_ = nullptr;
    if (!finalized_ && !tmp_path_.empty()) {
        ::unlink(tmp_path_.c_str());
    }
}

// --- CbzReader ---

CbzReader::CbzReader() = default;

CbzReader::~CbzReader() {
    close();
}

bool CbzReader::open(const std::string& path) {
    close();
    mz_zip_archive* z = new mz_zip_archive();
    mz_zip_zero_struct(z);
    if (!mz_zip_reader_init_file(z, path.c_str(), 0)) {
        delete z;
        return false;
    }
    mz_uint num = mz_zip_reader_get_num_files(z);
    for (mz_uint i = 0; i < num; ++i) {
        mz_zip_archive_file_stat st;
        if (!mz_zip_reader_file_stat(z, i, &st)) continue;
        if (st.m_is_directory) continue;
        std::string name = st.m_filename;
        if (!is_image_name(name)) continue;
        Entry e;
        e.name = name;
        e.zip_index = i;
        entries_.push_back(e);
    }
    std::sort(entries_.begin(), entries_.end(),
              [](const Entry& a, const Entry& b) { return fs::natural_less(a.name, b.name); });
    zip_ = z;
    return true;
}

void CbzReader::close() {
    entries_.clear();
    if (zip_) {
        mz_zip_archive* z = static_cast<mz_zip_archive*>(zip_);
        mz_zip_reader_end(z);
        delete z;
        zip_ = nullptr;
    }
}

bool CbzReader::read_page(int index, std::vector<uint8_t>& out) const {
    out.clear();
    if (!zip_ || index < 0 || index >= static_cast<int>(entries_.size())) return false;
    mz_zip_archive* z = static_cast<mz_zip_archive*>(zip_);
    size_t sz = 0;
    void* buf = mz_zip_reader_extract_to_heap(z, entries_[static_cast<size_t>(index)].zip_index, &sz, 0);
    if (!buf) return false;
    out.resize(sz);
    if (sz > 0) {
        std::copy(static_cast<uint8_t*>(buf), static_cast<uint8_t*>(buf) + sz, out.begin());
    }
    mz_free(buf);
    return true;
}

} // namespace pm
