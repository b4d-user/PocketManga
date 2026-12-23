#pragma once

#include "core/database.hpp"
#include "core/http_client.hpp"
#include "core/types.hpp"

#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <queue>
#include <string>
#include <thread>
#include <vector>

namespace pm {

class ExtensionManager;

class Downloader {
public:
    using ChangeCallback = std::function<void()>;
    using ReconnectCallback = std::function<bool()>;

    Downloader(Database& db, ExtensionManager& ext, HttpClient& http);
    ~Downloader();

    void start();
    void stop();

    void set_storage_dir(const std::string& dir);
    void set_compress_pages(bool compress);
    void set_data_saver(bool data_saver);
    void set_change_callback(ChangeCallback cb);
    void set_reconnect_callback(ReconnectCallback cb);

    int64_t enqueue(const Manga& manga, const Chapter& chapter);
    void cancel_all();
    bool is_queued_or_running(int64_t chapter_db_id) const;
    bool has_active_work() const;
    std::vector<DownloadTask> snapshot_tasks() const;

    bool delete_downloaded_chapter(int64_t chapter_db_id);

private:
    void worker_loop();
    void process_task(DownloadTask& task);
    void notify();

    Database& db_;
    ExtensionManager& ext_;
    HttpClient& http_;

    std::string storage_dir_;
    std::atomic<bool> compress_pages_{true};
    std::atomic<bool> data_saver_{true};
    std::atomic<bool> stopping_{false};
    std::atomic<bool> cancel_current_{false};
    int64_t next_id_ = 1;

    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::vector<DownloadTask> tasks_;
    std::thread worker_;
    ChangeCallback on_change_;
    ReconnectCallback on_reconnect_;
};

} // namespace pm
