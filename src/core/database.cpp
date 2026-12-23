#include "core/database.hpp"
#include "core/log.hpp"
#include "sqlite3.h"

#include <ctime>

namespace pm {

namespace {
std::string col_text(sqlite3_stmt* st, int idx) {
    const unsigned char* p = sqlite3_column_text(st, idx);
    if (!p) return "";
    return std::string(reinterpret_cast<const char*>(p));
}
} // namespace

Database::Database() = default;

Database::~Database() {
    close();
}

bool Database::open(const std::string& db_path) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (db_) {
        sqlite3_close(db_);
        db_ = nullptr;
    }
    int rc = sqlite3_open(db_path.c_str(), &db_);
    if (rc != SQLITE_OK) {
        log::error("db", "Failed to open SQLite DB: " + db_path + " err=" +
                         (db_ ? sqlite3_errmsg(db_) : "oom"));
        if (db_) {
            sqlite3_close(db_);
            db_ = nullptr;
        }
        return false;
    }
    sqlite3_busy_timeout(db_, 5000);
    // TRUNCATE is safer than WAL on FAT32/microSD
    exec("PRAGMA journal_mode=TRUNCATE;");
    exec("PRAGMA synchronous=NORMAL;");
    exec("PRAGMA foreign_keys=ON;");
    return init_schema();
}

void Database::close() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (db_) {
        sqlite3_close(db_);
        db_ = nullptr;
    }
}

bool Database::exec(const char* sql) {
    char* err = nullptr;
    int rc = sqlite3_exec(db_, sql, nullptr, nullptr, &err);
    if (rc != SQLITE_OK) {
        log::error("db", std::string("SQL error: ") + (err ? err : "unknown"));
        if (err) sqlite3_free(err);
        return false;
    }
    return true;
}

bool Database::init_schema() {
    const char* schema =
        "CREATE TABLE IF NOT EXISTS manga ("
        "  id INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  source_id TEXT NOT NULL,"
        "  remote_id TEXT NOT NULL,"
        "  title TEXT NOT NULL,"
        "  alt_title TEXT DEFAULT '',"
        "  author TEXT DEFAULT '',"
        "  description TEXT DEFAULT '',"
        "  status TEXT DEFAULT '',"
        "  cover_url TEXT DEFAULT '',"
        "  cover_local_path TEXT DEFAULT '',"
        "  in_library INTEGER DEFAULT 0,"
        "  updated_at INTEGER DEFAULT 0,"
        "  UNIQUE(source_id, remote_id)"
        ");"
        "CREATE TABLE IF NOT EXISTS chapters ("
        "  id INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  manga_id INTEGER NOT NULL,"
        "  source_id TEXT NOT NULL,"
        "  remote_id TEXT NOT NULL,"
        "  volume TEXT DEFAULT '',"
        "  number TEXT DEFAULT '',"
        "  title TEXT DEFAULT '',"
        "  scanlator TEXT DEFAULT '',"
        "  lang TEXT DEFAULT '',"
        "  published_at INTEGER DEFAULT 0,"
        "  sort_order REAL DEFAULT 0,"
        "  is_read INTEGER DEFAULT 0,"
        "  is_downloaded INTEGER DEFAULT 0,"
        "  local_cbz_path TEXT DEFAULT '',"
        "  last_page INTEGER DEFAULT 0,"
        "  total_pages INTEGER DEFAULT 0,"
        "  UNIQUE(source_id, remote_id),"
        "  FOREIGN KEY(manga_id) REFERENCES manga(id) ON DELETE CASCADE"
        ");"
        "CREATE TABLE IF NOT EXISTS reading_progress ("
        "  manga_id INTEGER PRIMARY KEY,"
        "  chapter_id INTEGER NOT NULL,"
        "  page_index INTEGER DEFAULT 0,"
        "  total_pages INTEGER DEFAULT 0,"
        "  updated_at INTEGER DEFAULT 0,"
        "  FOREIGN KEY(manga_id) REFERENCES manga(id) ON DELETE CASCADE,"
        "  FOREIGN KEY(chapter_id) REFERENCES chapters(id) ON DELETE CASCADE"
        ");"
        "CREATE TABLE IF NOT EXISTS bookmarks ("
        "  id INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  manga_id INTEGER NOT NULL,"
        "  chapter_id INTEGER NOT NULL,"
        "  page_index INTEGER NOT NULL,"
        "  note TEXT DEFAULT '',"
        "  created_at INTEGER DEFAULT 0,"
        "  UNIQUE(chapter_id, page_index),"
        "  FOREIGN KEY(manga_id) REFERENCES manga(id) ON DELETE CASCADE,"
        "  FOREIGN KEY(chapter_id) REFERENCES chapters(id) ON DELETE CASCADE"
        ");"
        "CREATE INDEX IF NOT EXISTS idx_chapters_manga ON chapters(manga_id);"
        "CREATE INDEX IF NOT EXISTS idx_bookmarks_manga ON bookmarks(manga_id);";
    return exec(schema);
}

int64_t Database::upsert_manga(const Manga& m) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return 0;

    int64_t now = static_cast<int64_t>(std::time(nullptr));
    const char* sql =
        "INSERT INTO manga (source_id, remote_id, title, alt_title, author, description, "
        "status, cover_url, cover_local_path, in_library, updated_at) "
        "VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11) "
        "ON CONFLICT(source_id, remote_id) DO UPDATE SET "
        "title=CASE WHEN excluded.title<>'' THEN excluded.title ELSE manga.title END, "
        "alt_title=CASE WHEN excluded.alt_title<>'' THEN excluded.alt_title ELSE manga.alt_title END, "
        "author=CASE WHEN excluded.author<>'' THEN excluded.author ELSE manga.author END, "
        "description=CASE WHEN excluded.description<>'' THEN excluded.description ELSE manga.description END, "
        "status=CASE WHEN excluded.status<>'' THEN excluded.status ELSE manga.status END, "
        "cover_url=CASE WHEN excluded.cover_url<>'' THEN excluded.cover_url ELSE manga.cover_url END, "
        "cover_local_path=CASE WHEN excluded.cover_local_path<>'' THEN excluded.cover_local_path ELSE manga.cover_local_path END, "
        "updated_at=excluded.updated_at;";

    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &st, nullptr) != SQLITE_OK) {
        log::error("db", std::string("upsert_manga prepare: ") + sqlite3_errmsg(db_));
        return 0;
    }
    sqlite3_bind_text(st, 1, m.source_id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 2, m.remote_id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 3, m.title.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 4, m.alt_title.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 5, m.author.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 6, m.description.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 7, m.status.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 8, m.cover_url.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 9, m.cover_local_path.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(st, 10, m.in_library ? 1 : 0);
    sqlite3_bind_int64(st, 11, now);
    sqlite3_step(st);
    sqlite3_finalize(st);

    const char* sel = "SELECT id FROM manga WHERE source_id=?1 AND remote_id=?2;";
    if (sqlite3_prepare_v2(db_, sel, -1, &st, nullptr) != SQLITE_OK) return 0;
    sqlite3_bind_text(st, 1, m.source_id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 2, m.remote_id.c_str(), -1, SQLITE_TRANSIENT);
    int64_t id = 0;
    if (sqlite3_step(st) == SQLITE_ROW) {
        id = sqlite3_column_int64(st, 0);
    }
    sqlite3_finalize(st);
    return id;
}

bool Database::set_in_library(int64_t manga_db_id, bool in_lib) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return false;
    sqlite3_stmt* st = nullptr;
    const char* sql = "UPDATE manga SET in_library=?1, updated_at=?2 WHERE id=?3;";
    if (sqlite3_prepare_v2(db_, sql, -1, &st, nullptr) != SQLITE_OK) return false;
    sqlite3_bind_int(st, 1, in_lib ? 1 : 0);
    sqlite3_bind_int64(st, 2, static_cast<int64_t>(std::time(nullptr)));
    sqlite3_bind_int64(st, 3, manga_db_id);
    bool ok = (sqlite3_step(st) == SQLITE_DONE);
    sqlite3_finalize(st);
    return ok;
}

bool Database::set_cover_local_path(int64_t manga_db_id, const std::string& path) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return false;
    sqlite3_stmt* st = nullptr;
    const char* sql = "UPDATE manga SET cover_local_path=?1 WHERE id=?2;";
    if (sqlite3_prepare_v2(db_, sql, -1, &st, nullptr) != SQLITE_OK) return false;
    sqlite3_bind_text(st, 1, path.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(st, 2, manga_db_id);
    bool ok = (sqlite3_step(st) == SQLITE_DONE);
    sqlite3_finalize(st);
    return ok;
}

bool Database::get_manga(int64_t manga_db_id, Manga& out) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return false;
    const char* sql =
        "SELECT id, source_id, remote_id, title, alt_title, author, description, "
        "status, cover_url, cover_local_path, in_library, updated_at "
        "FROM manga WHERE id=?1;";
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &st, nullptr) != SQLITE_OK) return false;
    sqlite3_bind_int64(st, 1, manga_db_id);
    bool found = false;
    if (sqlite3_step(st) == SQLITE_ROW) {
        out.db_id = sqlite3_column_int64(st, 0);
        out.source_id = col_text(st, 1);
        out.remote_id = col_text(st, 2);
        out.title = col_text(st, 3);
        out.alt_title = col_text(st, 4);
        out.author = col_text(st, 5);
        out.description = col_text(st, 6);
        out.status = col_text(st, 7);
        out.cover_url = col_text(st, 8);
        out.cover_local_path = col_text(st, 9);
        out.in_library = sqlite3_column_int(st, 10) != 0;
        out.updated_at = sqlite3_column_int64(st, 11);
        found = true;
    }
    sqlite3_finalize(st);
    return found;
}

bool Database::get_manga_by_remote(const std::string& source_id, const std::string& remote_id, Manga& out) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return false;
    const char* sql =
        "SELECT id, source_id, remote_id, title, alt_title, author, description, "
        "status, cover_url, cover_local_path, in_library, updated_at "
        "FROM manga WHERE source_id=?1 AND remote_id=?2;";
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &st, nullptr) != SQLITE_OK) return false;
    sqlite3_bind_text(st, 1, source_id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 2, remote_id.c_str(), -1, SQLITE_TRANSIENT);
    bool found = false;
    if (sqlite3_step(st) == SQLITE_ROW) {
        out.db_id = sqlite3_column_int64(st, 0);
        out.source_id = col_text(st, 1);
        out.remote_id = col_text(st, 2);
        out.title = col_text(st, 3);
        out.alt_title = col_text(st, 4);
        out.author = col_text(st, 5);
        out.description = col_text(st, 6);
        out.status = col_text(st, 7);
        out.cover_url = col_text(st, 8);
        out.cover_local_path = col_text(st, 9);
        out.in_library = sqlite3_column_int(st, 10) != 0;
        out.updated_at = sqlite3_column_int64(st, 11);
        found = true;
    }
    sqlite3_finalize(st);
    return found;
}

std::vector<Manga> Database::get_library_manga(bool only_downloaded) {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<Manga> res;
    if (!db_) return res;

    const char* sql =
        "SELECT m.id, m.source_id, m.remote_id, m.title, m.alt_title, m.author, m.description, "
        "m.status, m.cover_url, m.cover_local_path, m.in_library, m.updated_at, "
        "(SELECT COUNT(*) FROM chapters c WHERE c.manga_id=m.id), "
        "(SELECT COUNT(*) FROM chapters c WHERE c.manga_id=m.id AND c.is_read=0), "
        "(SELECT COUNT(*) FROM chapters c WHERE c.manga_id=m.id AND c.is_downloaded=1), "
        "COALESCE((SELECT c.number FROM reading_progress rp JOIN chapters c ON c.id=rp.chapter_id WHERE rp.manga_id=m.id), '') "
        "FROM manga m "
        "WHERE m.in_library=1 "
        "ORDER BY COALESCE((SELECT updated_at FROM reading_progress rp WHERE rp.manga_id=m.id), m.updated_at) DESC;";

    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &st, nullptr) != SQLITE_OK) return res;
    while (sqlite3_step(st) == SQLITE_ROW) {
        Manga m;
        m.db_id = sqlite3_column_int64(st, 0);
        m.source_id = col_text(st, 1);
        m.remote_id = col_text(st, 2);
        m.title = col_text(st, 3);
        m.alt_title = col_text(st, 4);
        m.author = col_text(st, 5);
        m.description = col_text(st, 6);
        m.status = col_text(st, 7);
        m.cover_url = col_text(st, 8);
        m.cover_local_path = col_text(st, 9);
        m.in_library = sqlite3_column_int(st, 10) != 0;
        m.updated_at = sqlite3_column_int64(st, 11);
        m.chapter_count = sqlite3_column_int(st, 12);
        m.unread_count = sqlite3_column_int(st, 13);
        m.downloaded_count = sqlite3_column_int(st, 14);
        m.last_chapter_num = col_text(st, 15);
        if (!only_downloaded || m.downloaded_count > 0) {
            res.push_back(m);
        }
    }
    sqlite3_finalize(st);
    return res;
}

bool Database::upsert_chapters(int64_t manga_db_id, const std::string& source_id,
                               const std::vector<Chapter>& chapters) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return false;
    exec("BEGIN TRANSACTION;");
    const char* sql =
        "INSERT INTO chapters (manga_id, source_id, remote_id, volume, number, title, "
        "scanlator, lang, published_at, sort_order) "
        "VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10) "
        "ON CONFLICT(source_id, remote_id) DO UPDATE SET "
        "volume=excluded.volume, number=excluded.number, title=excluded.title, "
        "scanlator=excluded.scanlator, lang=excluded.lang, sort_order=excluded.sort_order;";
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &st, nullptr) != SQLITE_OK) {
        exec("ROLLBACK;");
        return false;
    }
    for (size_t i = 0; i < chapters.size(); ++i) {
        const Chapter& c = chapters[i];
        double ord = c.sort_order;
        if (ord == 0.0 && !c.number.empty()) {
            char* endp = nullptr;
            ord = std::strtod(c.number.c_str(), &endp);
        }
        sqlite3_reset(st);
        sqlite3_bind_int64(st, 1, manga_db_id);
        sqlite3_bind_text(st, 2, source_id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(st, 3, c.remote_id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(st, 4, c.volume.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(st, 5, c.number.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(st, 6, c.title.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(st, 7, c.scanlator.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(st, 8, c.lang.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(st, 9, c.published_at);
        sqlite3_bind_double(st, 10, ord);
        sqlite3_step(st);
    }
    sqlite3_finalize(st);
    return exec("COMMIT;");
}

std::vector<Chapter> Database::get_chapters(int64_t manga_db_id, bool ascending) {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<Chapter> res;
    if (!db_) return res;
    std::string sql =
        "SELECT id, manga_id, source_id, remote_id, volume, number, title, scanlator, lang, "
        "published_at, sort_order, is_read, is_downloaded, local_cbz_path, last_page, total_pages "
        "FROM chapters WHERE manga_id=?1 ORDER BY sort_order ";
    sql += ascending ? "ASC, id ASC;" : "DESC, id DESC;";
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db_, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) return res;
    sqlite3_bind_int64(st, 1, manga_db_id);
    while (sqlite3_step(st) == SQLITE_ROW) {
        Chapter c;
        c.db_id = sqlite3_column_int64(st, 0);
        c.manga_db_id = sqlite3_column_int64(st, 1);
        c.source_id = col_text(st, 2);
        c.remote_id = col_text(st, 3);
        c.volume = col_text(st, 4);
        c.number = col_text(st, 5);
        c.title = col_text(st, 6);
        c.scanlator = col_text(st, 7);
        c.lang = col_text(st, 8);
        c.published_at = sqlite3_column_int64(st, 9);
        c.sort_order = sqlite3_column_double(st, 10);
        c.is_read = sqlite3_column_int(st, 11) != 0;
        c.is_downloaded = sqlite3_column_int(st, 12) != 0;
        c.local_cbz_path = col_text(st, 13);
        c.last_page = sqlite3_column_int(st, 14);
        c.total_pages = sqlite3_column_int(st, 15);
        res.push_back(c);
    }
    sqlite3_finalize(st);
    return res;
}

bool Database::get_chapter(int64_t chapter_db_id, Chapter& out) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return false;
    const char* sql =
        "SELECT id, manga_id, source_id, remote_id, volume, number, title, scanlator, lang, "
        "published_at, sort_order, is_read, is_downloaded, local_cbz_path, last_page, total_pages "
        "FROM chapters WHERE id=?1;";
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &st, nullptr) != SQLITE_OK) return false;
    sqlite3_bind_int64(st, 1, chapter_db_id);
    bool found = false;
    if (sqlite3_step(st) == SQLITE_ROW) {
        out.db_id = sqlite3_column_int64(st, 0);
        out.manga_db_id = sqlite3_column_int64(st, 1);
        out.source_id = col_text(st, 2);
        out.remote_id = col_text(st, 3);
        out.volume = col_text(st, 4);
        out.number = col_text(st, 5);
        out.title = col_text(st, 6);
        out.scanlator = col_text(st, 7);
        out.lang = col_text(st, 8);
        out.published_at = sqlite3_column_int64(st, 9);
        out.sort_order = sqlite3_column_double(st, 10);
        out.is_read = sqlite3_column_int(st, 11) != 0;
        out.is_downloaded = sqlite3_column_int(st, 12) != 0;
        out.local_cbz_path = col_text(st, 13);
        out.last_page = sqlite3_column_int(st, 14);
        out.total_pages = sqlite3_column_int(st, 15);
        found = true;
    }
    sqlite3_finalize(st);
    return found;
}

bool Database::mark_chapter_read(int64_t chapter_db_id, bool is_read) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return false;
    const char* sql = "UPDATE chapters SET is_read=?1 WHERE id=?2;";
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &st, nullptr) != SQLITE_OK) return false;
    sqlite3_bind_int(st, 1, is_read ? 1 : 0);
    sqlite3_bind_int64(st, 2, chapter_db_id);
    bool ok = (sqlite3_step(st) == SQLITE_DONE);
    sqlite3_finalize(st);
    return ok;
}

bool Database::set_chapter_downloaded(int64_t chapter_db_id, bool downloaded, const std::string& cbz_path) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return false;
    const char* sql = "UPDATE chapters SET is_downloaded=?1, local_cbz_path=?2 WHERE id=?3;";
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &st, nullptr) != SQLITE_OK) return false;
    sqlite3_bind_int(st, 1, downloaded ? 1 : 0);
    sqlite3_bind_text(st, 2, cbz_path.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(st, 3, chapter_db_id);
    bool ok = (sqlite3_step(st) == SQLITE_DONE);
    sqlite3_finalize(st);
    return ok;
}

std::vector<Chapter> Database::get_downloaded_chapters() {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<Chapter> res;
    if (!db_) return res;
    const char* sql =
        "SELECT c.id, c.manga_id, c.source_id, c.remote_id, c.volume, c.number, "
        "m.title, c.scanlator, c.lang, c.published_at, c.sort_order, c.is_read, "
        "c.is_downloaded, c.local_cbz_path, c.last_page, c.total_pages "
        "FROM chapters c JOIN manga m ON m.id=c.manga_id "
        "WHERE c.is_downloaded=1 ORDER BY m.title ASC, c.sort_order ASC;";
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &st, nullptr) != SQLITE_OK) return res;
    while (sqlite3_step(st) == SQLITE_ROW) {
        Chapter c;
        c.db_id = sqlite3_column_int64(st, 0);
        c.manga_db_id = sqlite3_column_int64(st, 1);
        c.source_id = col_text(st, 2);
        c.remote_id = col_text(st, 3);
        c.volume = col_text(st, 4);
        c.number = col_text(st, 5);
        c.title = col_text(st, 6); // manga title for Downloads screen
        c.scanlator = col_text(st, 7);
        c.lang = col_text(st, 8);
        c.published_at = sqlite3_column_int64(st, 9);
        c.sort_order = sqlite3_column_double(st, 10);
        c.is_read = sqlite3_column_int(st, 11) != 0;
        c.is_downloaded = sqlite3_column_int(st, 12) != 0;
        c.local_cbz_path = col_text(st, 13);
        c.last_page = sqlite3_column_int(st, 14);
        c.total_pages = sqlite3_column_int(st, 15);
        res.push_back(c);
    }
    sqlite3_finalize(st);
    return res;
}

bool Database::save_progress(int64_t manga_db_id, int64_t chapter_db_id,
                             int page_index, int total_pages) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return false;
    int64_t now = static_cast<int64_t>(std::time(nullptr));

    sqlite3_stmt* st = nullptr;
    const char* sql_rp =
        "INSERT INTO reading_progress (manga_id, chapter_id, page_index, total_pages, updated_at) "
        "VALUES (?1, ?2, ?3, ?4, ?5) "
        "ON CONFLICT(manga_id) DO UPDATE SET "
        "chapter_id=excluded.chapter_id, page_index=excluded.page_index, "
        "total_pages=excluded.total_pages, updated_at=excluded.updated_at;";
    if (sqlite3_prepare_v2(db_, sql_rp, -1, &st, nullptr) != SQLITE_OK) return false;
    sqlite3_bind_int64(st, 1, manga_db_id);
    sqlite3_bind_int64(st, 2, chapter_db_id);
    sqlite3_bind_int(st, 3, page_index);
    sqlite3_bind_int(st, 4, total_pages);
    sqlite3_bind_int64(st, 5, now);
    bool ok = (sqlite3_step(st) == SQLITE_DONE);
    sqlite3_finalize(st);

    const char* sql_ch =
        "UPDATE chapters SET last_page=?1, total_pages=?2, "
        "is_read=CASE WHEN ?2>0 AND ?1>=?2-1 THEN 1 ELSE is_read END "
        "WHERE id=?3;";
    if (sqlite3_prepare_v2(db_, sql_ch, -1, &st, nullptr) == SQLITE_OK) {
        sqlite3_bind_int(st, 1, page_index);
        sqlite3_bind_int(st, 2, total_pages);
        sqlite3_bind_int64(st, 3, chapter_db_id);
        sqlite3_step(st);
        sqlite3_finalize(st);
    }
    return ok;
}

bool Database::get_progress(int64_t manga_db_id, ReadingProgress& out) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return false;
    const char* sql =
        "SELECT rp.manga_id, rp.chapter_id, rp.page_index, rp.total_pages, rp.updated_at, c.number "
        "FROM reading_progress rp JOIN chapters c ON c.id=rp.chapter_id "
        "WHERE rp.manga_id=?1;";
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &st, nullptr) != SQLITE_OK) return false;
    sqlite3_bind_int64(st, 1, manga_db_id);
    bool found = false;
    if (sqlite3_step(st) == SQLITE_ROW) {
        out.manga_db_id = sqlite3_column_int64(st, 0);
        out.chapter_db_id = sqlite3_column_int64(st, 1);
        out.page_index = sqlite3_column_int(st, 2);
        out.total_pages = sqlite3_column_int(st, 3);
        out.updated_at = sqlite3_column_int64(st, 4);
        out.chapter_number = col_text(st, 5);
        found = true;
    }
    sqlite3_finalize(st);
    return found;
}

bool Database::get_chapter_progress(int64_t chapter_db_id, int& page_index, int& total_pages) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return false;
    const char* sql = "SELECT last_page, total_pages FROM chapters WHERE id=?1;";
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &st, nullptr) != SQLITE_OK) return false;
    sqlite3_bind_int64(st, 1, chapter_db_id);
    bool found = false;
    if (sqlite3_step(st) == SQLITE_ROW) {
        page_index = sqlite3_column_int(st, 0);
        total_pages = sqlite3_column_int(st, 1);
        found = true;
    }
    sqlite3_finalize(st);
    return found;
}

int64_t Database::add_bookmark(int64_t manga_db_id, int64_t chapter_db_id,
                               int page_index, const std::string& note) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return 0;
    int64_t now = static_cast<int64_t>(std::time(nullptr));
    const char* sql =
        "INSERT INTO bookmarks (manga_id, chapter_id, page_index, note, created_at) "
        "VALUES (?1, ?2, ?3, ?4, ?5) "
        "ON CONFLICT(chapter_id, page_index) DO UPDATE SET note=excluded.note, created_at=excluded.created_at;";
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &st, nullptr) != SQLITE_OK) return 0;
    sqlite3_bind_int64(st, 1, manga_db_id);
    sqlite3_bind_int64(st, 2, chapter_db_id);
    sqlite3_bind_int(st, 3, page_index);
    sqlite3_bind_text(st, 4, note.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(st, 5, now);
    sqlite3_step(st);
    sqlite3_finalize(st);
    return sqlite3_last_insert_rowid(db_);
}

bool Database::remove_bookmark(int64_t bookmark_id) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return false;
    const char* sql = "DELETE FROM bookmarks WHERE id=?1;";
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &st, nullptr) != SQLITE_OK) return false;
    sqlite3_bind_int64(st, 1, bookmark_id);
    bool ok = (sqlite3_step(st) == SQLITE_DONE);
    sqlite3_finalize(st);
    return ok;
}

bool Database::remove_bookmark_at(int64_t chapter_db_id, int page_index) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return false;
    const char* sql = "DELETE FROM bookmarks WHERE chapter_id=?1 AND page_index=?2;";
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &st, nullptr) != SQLITE_OK) return false;
    sqlite3_bind_int64(st, 1, chapter_db_id);
    sqlite3_bind_int(st, 2, page_index);
    bool ok = (sqlite3_step(st) == SQLITE_DONE);
    sqlite3_finalize(st);
    return ok;
}

bool Database::has_bookmark(int64_t chapter_db_id, int page_index) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return false;
    const char* sql = "SELECT 1 FROM bookmarks WHERE chapter_id=?1 AND page_index=?2 LIMIT 1;";
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &st, nullptr) != SQLITE_OK) return false;
    sqlite3_bind_int64(st, 1, chapter_db_id);
    sqlite3_bind_int(st, 2, page_index);
    bool found = (sqlite3_step(st) == SQLITE_ROW);
    sqlite3_finalize(st);
    return found;
}

std::vector<Bookmark> Database::get_bookmarks(int64_t manga_db_id) {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<Bookmark> res;
    if (!db_) return res;
    const char* sql = (manga_db_id > 0)
        ? "SELECT b.id, b.manga_id, b.chapter_id, b.page_index, b.note, b.created_at, "
          "m.title, c.number, c.title "
          "FROM bookmarks b JOIN manga m ON m.id=b.manga_id JOIN chapters c ON c.id=b.chapter_id "
          "WHERE b.manga_id=?1 ORDER BY b.created_at DESC;"
        : "SELECT b.id, b.manga_id, b.chapter_id, b.page_index, b.note, b.created_at, "
          "m.title, c.number, c.title "
          "FROM bookmarks b JOIN manga m ON m.id=b.manga_id JOIN chapters c ON c.id=b.chapter_id "
          "ORDER BY b.created_at DESC;";
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &st, nullptr) != SQLITE_OK) return res;
    if (manga_db_id > 0) sqlite3_bind_int64(st, 1, manga_db_id);
    while (sqlite3_step(st) == SQLITE_ROW) {
        Bookmark b;
        b.id = sqlite3_column_int64(st, 0);
        b.manga_db_id = sqlite3_column_int64(st, 1);
        b.chapter_db_id = sqlite3_column_int64(st, 2);
        b.page_index = sqlite3_column_int(st, 3);
        b.note = col_text(st, 4);
        b.created_at = sqlite3_column_int64(st, 5);
        b.manga_title = col_text(st, 6);
        b.chapter_number = col_text(st, 7);
        b.chapter_title = col_text(st, 8);
        res.push_back(b);
    }
    sqlite3_finalize(st);
    return res;
}

} // namespace pm
