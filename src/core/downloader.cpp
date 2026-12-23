#include "core/downloader.hpp"
#include "core/cbz.hpp"
#include "core/fs_util.hpp"
#include "core/image.hpp"
#include "core/log.hpp"
#include "extensions/extension_manager.hpp"

#include <cstdio>

namespace pm {

Downloader::Downloader(Database& db, ExtensionManager& ext, HttpClient& http)
    : db_(db), ext_(ext), http_(http) {}

Downloader::~Downloader() {
    stop();
}

void Downloader::start() {
    stopping_.store(false);
    if (!worker_.joinable()) {
        worker_ = std::thread(&Downloader::worker_loop, this);
    }
}

void Downloader::stop() {
    stopping_.store(true);
    cancel_current_.store(true);
    cv_.notify_all();
    if (worker_.joinable()) {
        worker_.join();
    }
}

void Downloader::set_storage_dir(const std::string& dir) {
    std::lock_guard<std::mutex> lock(mutex_);
    storage_dir_ = dir;
}

void Downloader::set_compress_pages(bool compress) {
    compress_pages_.store(compress);
}

void Downloader::set_data_saver(bool data_saver) {
    data_saver_.store(data_saver);
}

void Downloader::set_change_callback(ChangeCallback cb) {
    std::lock_guard<std::mutex> lock(mutex_);
    on_change_ = cb;
}

void Downloader::set_reconnect_callback(ReconnectCallback cb) {
    std::lock_guard<std::mutex> lock(mutex_);
    on_reconnect_ = cb;
}

bool Downloader::has_active_work() const {
    std::lock_guard<std::mutex> lock(mutex_);
    for (size_t i = 0; i < tasks_.size(); ++i) {
        if (tasks_[i].status == DownloadStatus::Running) return true;
    }
    return false;
}

void Downloader::notify() {
    ChangeCallback cb;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        cb = on_change_;
    }
    if (cb) cb();
}

int64_t Downloader::enqueue(const Manga& manga, const Chapter& chapter) {
    int64_t id = 0;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (size_t i = 0; i < tasks_.size(); ++i) {
            if (tasks_[i].chapter_db_id == chapter.db_id &&
                (tasks_[i].status == DownloadStatus::Pending ||
                 tasks_[i].status == DownloadStatus::Running)) {
                return tasks_[i].id;
            }
        }
        DownloadTask t;
        t.id = next_id_++;
        t.manga_db_id = manga.db_id;
        t.chapter_db_id = chapter.db_id;
        t.source_id = manga.source_id;
        t.manga_title = manga.title;
        t.chapter_remote_id = chapter.remote_id;
        t.chapter_number = chapter.number;
        t.chapter_volume = chapter.volume;
        t.status = DownloadStatus::Pending;

        std::string mdir = fs::join(fs::join(storage_dir_, "downloads"),
                                    fs::join(fs::sanitize_filename(manga.source_id),
                                             fs::sanitize_filename(manga.title)));
        std::string fname = "ch_" + fs::sanitize_filename(chapter.number.empty() ? chapter.remote_id : chapter.number) + ".cbz";
        t.output_path = fs::join(mdir, fname);

        id = t.id;
        tasks_.push_back(t);
    }
    cv_.notify_all();
    notify();
    return id;
}

void Downloader::cancel_all() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        cancel_current_.store(true);
        for (size_t i = 0; i < tasks_.size(); ++i) {
            if (tasks_[i].status == DownloadStatus::Pending) {
                tasks_[i].status = DownloadStatus::Cancelled;
            }
        }
    }
    cv_.notify_all();
    notify();
}

bool Downloader::is_queued_or_running(int64_t chapter_db_id) const {
    std::lock_guard<std::mutex> lock(mutex_);
    for (size_t i = 0; i < tasks_.size(); ++i) {
        if (tasks_[i].chapter_db_id == chapter_db_id &&
            (tasks_[i].status == DownloadStatus::Pending ||
             tasks_[i].status == DownloadStatus::Running)) {
            return true;
        }
    }
    return false;
}

std::vector<DownloadTask> Downloader::snapshot_tasks() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return tasks_;
}

bool Downloader::delete_downloaded_chapter(int64_t chapter_db_id) {
    Chapter ch;
    if (!db_.get_chapter(chapter_db_id, ch)) return false;
    if (!ch.local_cbz_path.empty()) {
        fs::remove_file(ch.local_cbz_path);
    }
    return db_.set_chapter_downloaded(chapter_db_id, false, "");
}

void Downloader::worker_loop() {
    while (!stopping_.load()) {
        size_t idx = 0;
        bool found = false;
        DownloadTask copy;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            cv_.wait(lock, [this]() {
                if (stopping_.load()) return true;
                for (size_t i = 0; i < tasks_.size(); ++i) {
                    if (tasks_[i].status == DownloadStatus::Pending) return true;
                }
                return false;
            });
            if (stopping_.load()) break;
            for (size_t i = 0; i < tasks_.size(); ++i) {
                if (tasks_[i].status == DownloadStatus::Pending) {
                    cancel_current_.store(false);
                    tasks_[i].status = DownloadStatus::Running;
                    idx = i;
                    copy = tasks_[i];
                    found = true;
                    break;
                }
            }
        }
        if (!found) continue;
        notify();
        process_task(copy);
        {
            std::lock_guard<std::mutex> lock(mutex_);
            for (size_t i = 0; i < tasks_.size(); ++i) {
                if (tasks_[i].id == copy.id) {
                    tasks_[i] = copy;
                    break;
                }
            }
            (void)idx;
        }
        notify();
    }
}

void Downloader::process_task(DownloadTask& task) {
    log::info("dl", "Starting download: " + task.manga_title + " ch." + task.chapter_number);
    ReconnectCallback reconnect_cb;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        reconnect_cb = on_reconnect_;
    }

    std::vector<PageInfo> pages;
    std::string err;
    if (!ext_.get_pages(task.source_id, task.chapter_remote_id, data_saver_.load(), pages, err)) {
        if (!stopping_.load() && !cancel_current_.load() &&
            HttpClient::is_network_error(err) && reconnect_cb && reconnect_cb()) {
            err.clear();
            pages.clear();
            ext_.get_pages(task.source_id, task.chapter_remote_id, data_saver_.load(), pages, err);
        }
    }
    if (pages.empty()) {
        task.status = DownloadStatus::Failed;
        task.error_msg = err.empty() ? "No pages" : err;
        log::error("dl", "get_pages failed: " + task.error_msg);
        return;
    }

    task.total_pages = static_cast<int>(pages.size());
    task.done_pages = 0;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (size_t i = 0; i < tasks_.size(); ++i) {
            if (tasks_[i].id == task.id) {
                tasks_[i].total_pages = task.total_pages;
                break;
            }
        }
    }
    notify();

    CbzWriter cbz;
    if (!cbz.open(task.output_path)) {
        task.status = DownloadStatus::Failed;
        task.error_msg = "Cannot create CBZ";
        return;
    }

    bool compress = compress_pages_.load();
    for (size_t i = 0; i < pages.size(); ++i) {
        if (stopping_.load() || cancel_current_.load()) {
            cbz.abort();
            task.status = DownloadStatus::Cancelled;
            return;
        }
        std::map<std::string, std::string> headers;
        if (!pages[i].referer.empty()) headers["Referer"] = pages[i].referer;
        if (!pages[i].user_agent.empty()) headers["User-Agent"] = pages[i].user_agent;

        std::vector<uint8_t> raw;
        std::string dl_err;
        if (!http_.download_bytes(pages[i].url, raw, headers, &cancel_current_, &dl_err)) {
            bool recovered = false;
            if (!stopping_.load() && !cancel_current_.load() &&
                HttpClient::is_network_error(dl_err) && reconnect_cb && reconnect_cb()) {
                dl_err.clear();
                raw.clear();
                recovered = http_.download_bytes(pages[i].url, raw, headers, &cancel_current_, &dl_err);
            }
            if (!recovered) {
                cbz.abort();
                task.status = cancel_current_.load() ? DownloadStatus::Cancelled : DownloadStatus::Failed;
                task.error_msg = dl_err.empty() ? "page download failed" : dl_err;
                return;
            }
        }

        std::vector<uint8_t> to_store;
        std::string ext_name = fs::extension(pages[i].url);
        // Strip query params from extension
        size_t qpos = ext_name.find('?');
        if (qpos != std::string::npos) ext_name.resize(qpos);
        if (ext_name.empty()) ext_name = ".jpg";

        if (compress) {
            std::vector<uint8_t> jpg;
            if (img::compress_page_for_pb618(raw.data(), raw.size(), 900, 1280, jpg) && !jpg.empty()) {
                to_store.swap(jpg);
                ext_name = ".jpg";
            } else {
                to_store.swap(raw);
            }
        } else {
            to_store.swap(raw);
        }

        char fname[32];
        std::snprintf(fname, sizeof(fname), "%04d%s", static_cast<int>(i + 1), ext_name.c_str());
        if (!cbz.add_page(fname, to_store.data(), to_store.size())) {
            cbz.abort();
            task.status = DownloadStatus::Failed;
            task.error_msg = "CBZ write error";
            return;
        }

        task.done_pages = static_cast<int>(i + 1);
        {
            std::lock_guard<std::mutex> lock(mutex_);
            for (size_t k = 0; k < tasks_.size(); ++k) {
                if (tasks_[k].id == task.id) {
                    tasks_[k].done_pages = task.done_pages;
                    break;
                }
            }
        }
        notify();
    }

    if (!cbz.finalize()) {
        task.status = DownloadStatus::Failed;
        task.error_msg = "CBZ finalize error";
        return;
    }

    db_.set_chapter_downloaded(task.chapter_db_id, true, task.output_path);
    task.status = DownloadStatus::Completed;
    log::info("dl", "Completed download: " + task.output_path);
}

} // namespace pm
