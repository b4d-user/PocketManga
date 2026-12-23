#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace pm {

enum class ReadingDirection {
    RTL = 0, // Manga (right to left)
    LTR = 1  // Left to right
};

enum class FitMode {
    FitScreen = 0,
    FitWidth = 1,
    SplitSpread = 2,
    Webtoon = 3
};

enum class DownloadStatus {
    Pending = 0,
    Running = 1,
    Completed = 2,
    Failed = 3,
    Cancelled = 4
};

struct ExtensionMeta {
    std::string id;
    std::string name;
    std::string version;
    std::string lang;
    std::string base_url;
    std::string script_path;
};

struct Manga {
    int64_t db_id = 0;
    std::string source_id;
    std::string remote_id;
    std::string title;
    std::string alt_title;
    std::string author;
    std::string description;
    std::string status; // ongoing, completed, hiatus, cancelled
    std::string cover_url;
    std::string cover_local_path;
    bool in_library = false;
    int64_t updated_at = 0;

    // Populated for library badges
    int chapter_count = 0;
    int unread_count = 0;
    int downloaded_count = 0;
    std::string last_chapter_num;
};

struct Chapter {
    int64_t db_id = 0;
    int64_t manga_db_id = 0;
    std::string source_id;
    std::string remote_id;
    std::string volume;
    std::string number;
    std::string title;
    std::string scanlator;
    std::string lang;
    int64_t published_at = 0;
    double sort_order = 0.0;
    bool is_read = false;
    bool is_downloaded = false;
    std::string local_cbz_path;
    int last_page = 0;
    int total_pages = 0;
};

struct PageInfo {
    int index = 0;
    std::string url;
    std::string referer;
    std::string user_agent;
};

struct ReadingProgress {
    int64_t manga_db_id = 0;
    int64_t chapter_db_id = 0;
    int page_index = 0;
    int total_pages = 0;
    int64_t updated_at = 0;
    std::string chapter_number;
};

struct Bookmark {
    int64_t id = 0;
    int64_t manga_db_id = 0;
    int64_t chapter_db_id = 0;
    int page_index = 0;
    std::string note;
    int64_t created_at = 0;
    // Joined info for UI display
    std::string manga_title;
    std::string chapter_number;
    std::string chapter_title;
};

struct SearchResult {
    std::vector<Manga> items;
    bool has_more = false;
};

struct DownloadTask {
    int64_t id = 0;
    int64_t manga_db_id = 0;
    int64_t chapter_db_id = 0;
    std::string source_id;
    std::string manga_title;
    std::string chapter_remote_id;
    std::string chapter_number;
    std::string chapter_volume;
    DownloadStatus status = DownloadStatus::Pending;
    int done_pages = 0;
    int total_pages = 0;
    std::string error_msg;
    std::string output_path;
};

struct LocaleInfo {
    std::string code;
    std::string name;
    std::string path;
};

struct AppConfig {
    std::string language = "ru";
    bool use_sd_card = false;
    int full_update_every = 8;
    ReadingDirection reading_dir = ReadingDirection::RTL;
    FitMode fit_mode = FitMode::FitScreen;
    bool auto_crop = true;
    bool dither_16 = true;
    bool compress_on_download = true;
    std::string mangadex_lang = "ru";
    bool mangadex_data_saver = true;
    std::string last_source_id;
};

} // namespace pm
