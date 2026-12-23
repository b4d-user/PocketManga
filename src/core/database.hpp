#pragma once

#include "core/types.hpp"
#include <mutex>
#include <string>
#include <vector>

struct sqlite3;

namespace pm {

class Database {
public:
    Database();
    ~Database();

    Database(const Database&) = delete;
    Database& operator=(const Database&) = delete;

    bool open(const std::string& db_path);
    void close();

    // Manga
    int64_t upsert_manga(const Manga& m);
    bool set_in_library(int64_t manga_db_id, bool in_lib);
    bool set_cover_local_path(int64_t manga_db_id, const std::string& path);
    bool get_manga(int64_t manga_db_id, Manga& out);
    bool get_manga_by_remote(const std::string& source_id, const std::string& remote_id, Manga& out);
    std::vector<Manga> get_library_manga(bool only_downloaded = false);

    // Chapters
    bool upsert_chapters(int64_t manga_db_id, const std::string& source_id,
                         const std::vector<Chapter>& chapters);
    std::vector<Chapter> get_chapters(int64_t manga_db_id, bool ascending = false);
    bool get_chapter(int64_t chapter_db_id, Chapter& out);
    bool mark_chapter_read(int64_t chapter_db_id, bool is_read);
    bool set_chapter_downloaded(int64_t chapter_db_id, bool downloaded, const std::string& cbz_path);
    std::vector<Chapter> get_downloaded_chapters();

    // Progress
    bool save_progress(int64_t manga_db_id, int64_t chapter_db_id,
                       int page_index, int total_pages);
    bool get_progress(int64_t manga_db_id, ReadingProgress& out);
    bool get_chapter_progress(int64_t chapter_db_id, int& page_index, int& total_pages);

    // Bookmarks
    int64_t add_bookmark(int64_t manga_db_id, int64_t chapter_db_id,
                         int page_index, const std::string& note = "");
    bool remove_bookmark(int64_t bookmark_id);
    bool remove_bookmark_at(int64_t chapter_db_id, int page_index);
    bool has_bookmark(int64_t chapter_db_id, int page_index);
    std::vector<Bookmark> get_bookmarks(int64_t manga_db_id = 0);

private:
    bool exec(const char* sql);
    bool init_schema();

    sqlite3* db_ = nullptr;
    std::mutex mutex_;
};

} // namespace pm
