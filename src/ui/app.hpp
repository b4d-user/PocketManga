#pragma once

#include "core/config.hpp"
#include "core/database.hpp"
#include "core/downloader.hpp"
#include "core/http_client.hpp"
#include "core/i18n.hpp"
#include "core/image.hpp"
#include "extensions/extension_manager.hpp"
#include "platform/platform.hpp"
#include "ui/canvas.hpp"
#include "ui/screen.hpp"

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <queue>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace pm {

class App {
public:
    explicit App(Platform& platform);
    ~App();

    int run();

    // Accessors
    Platform& platform() { return platform_; }
    Database& db() { return db_; }
    I18n& i18n() { return i18n_; }
    AppConfig& config() { return config_; }
    HttpClient& http() { return http_; }
    ExtensionManager& ext() { return ext_; }
    Downloader& downloader() { return downloader_; }
    Canvas& canvas() { return canvas_; }

    std::string data_dir() const { return platform_.data_dir(); }
    std::string storage_dir() const;
    std::string config_path() const;
    void save_settings();
    void reload_locale(const std::string& code);

    // Screen navigation
    void switch_tab(int tab_index);
    void push_screen(std::unique_ptr<Screen> screen);
    void pop_screen();

    // Async helpers (safe to call from worker threads)
    void post_ui(std::function<void()> fn);
    void show_toast(const std::string& msg);
    void request_render(bool full = false);

    // Cover thumbnail cache (non-blocking lazy load)
    const GrayImage* get_cover(const std::string& source_id,
                               const std::string& remote_id,
                               const std::string& cover_url,
                               int w = 160, int h = 224);

private:
    void init_assets_and_services();
    void on_platform_event(const InputEvent& ev);
    void render_current(bool full);
    void draw_navbar(Canvas& c);
    bool handle_navbar_tap(int x, int y);
    void drain_ui_queue();

    Platform& platform_;
    Canvas canvas_;
    AppConfig config_;
    I18n i18n_;
    Database db_;
    HttpClient http_;
    ExtensionManager ext_;
    Downloader downloader_;

    std::vector<std::unique_ptr<Screen>> stack_;
    std::mutex ui_mutex_;
    std::queue<std::function<void()>> ui_queue_;
    std::atomic<bool> dirty_{false};
    std::atomic<bool> dirty_full_{false};

    std::string toast_msg_;
    int toast_ticks_ = 0;

    std::string covers_dir_;
    std::unordered_map<std::string, GrayImage> cover_mem_;
    std::unordered_set<std::string> cover_inflight_;
    std::mutex cover_mutex_;

    int keepalive_ticks_ = 0;
    std::atomic<bool> exiting_{false};
};

// Screen factory functions
std::unique_ptr<Screen> make_library_screen(App& app);
std::unique_ptr<Screen> make_browse_screen(App& app);
std::unique_ptr<Screen> make_manga_screen(App& app, const Manga& manga);
std::unique_ptr<Screen> make_reader_screen(App& app, const Manga& manga,
                                           const std::vector<Chapter>& chapters,
                                           int chapter_idx, int start_page = 0);
std::unique_ptr<Screen> make_bookmarks_screen(App& app, int64_t manga_db_id = 0,
                                              const std::string& manga_title = "");
std::unique_ptr<Screen> make_downloads_screen(App& app);
std::unique_ptr<Screen> make_settings_screen(App& app);

} // namespace pm
