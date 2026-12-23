#include "ui/app.hpp"
#include "ui/theme.hpp"
#include "core/fs_util.hpp"
#include "core/log.hpp"

#include <chrono>
#include <condition_variable>
#include <thread>

namespace pm {

App::App(Platform& platform)
    : platform_(platform),
      ext_(http_),
      downloader_(db_, ext_, http_) {}

App::~App() {
    exiting_.store(true);
    downloader_.stop();
    HttpClient::global_cleanup();
    log::shutdown();
}

std::string App::config_path() const {
    return fs::join(platform_.data_dir(), "config.json");
}

std::string App::storage_dir() const {
    if (config_.use_sd_card && platform_.has_sd_card()) {
        return platform_.sd_dir();
    }
    return platform_.data_dir();
}

void App::init_assets_and_services() {
    std::string ddir = platform_.data_dir();
    fs::mkdir_p(ddir);
    fs::mkdir_p(fs::join(ddir, "fonts"));
    fs::mkdir_p(fs::join(ddir, "locales"));
    fs::mkdir_p(fs::join(ddir, "extensions"));
    covers_dir_ = fs::join(ddir, "covers");
    fs::mkdir_p(covers_dir_);

    log::init(fs::join(ddir, "pocketmanga.log"));
    log::info("app", "Starting PocketManga, data_dir=" + ddir);

    // Copy bundled assets on desktop or if missing on device
#ifdef PM_ASSET_DIR
    std::string asset_dir = PM_ASSET_DIR;
    if (fs::is_dir(asset_dir)) {
        fs::copy_dir_if_missing(fs::join(asset_dir, "fonts"), fs::join(ddir, "fonts"));
        fs::copy_dir_if_missing(fs::join(asset_dir, "locales"), fs::join(ddir, "locales"));
        fs::copy_dir_if_missing(fs::join(asset_dir, "extensions"), fs::join(ddir, "extensions"));
        std::string ca_src = fs::join(asset_dir, "cacert.pem");
        std::string ca_dst = fs::join(ddir, "cacert.pem");
        if (fs::exists(ca_src) && !fs::exists(ca_dst)) {
            fs::copy_file(ca_src, ca_dst);
        }
    }
#endif

    load_config(config_path(), config_);

    // Load fonts
    std::string freg = fs::join(ddir, "fonts/LiberationSans-Regular.ttf");
    std::string fbold = fs::join(ddir, "fonts/LiberationSans-Bold.ttf");
    if (!fs::exists(freg)) {
        freg = "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf";
        fbold = "/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf";
    }
    canvas_.attach(platform_.framebuffer(), platform_.width(), platform_.height());
    canvas_.load_fonts(freg, fbold);

    // Load localization
    i18n_.scan(fs::join(ddir, "locales"));
    i18n_.load(config_.language);

    // Database
    db_.open(fs::join(ddir, "pocketmanga.db"));

    // HTTP client with bundled CA bundle
    HttpClient::global_init();
    http_.set_ca_bundle(fs::join(ddir, "cacert.pem"));

    // Extensions
    ext_.load_all(fs::join(ddir, "extensions"));

    // Downloader
    downloader_.set_storage_dir(storage_dir());
    downloader_.set_compress_pages(config_.compress_on_download);
    downloader_.set_data_saver(config_.mangadex_data_saver);
    downloader_.set_change_callback([this]() {
        post_ui([this]() {
            request_render(false);
        });
    });
    downloader_.set_reconnect_callback([this]() -> bool {
        if (exiting_.load()) return false;
        auto done = std::make_shared<std::atomic<bool>>(false);
        auto ok = std::make_shared<std::atomic<bool>>(false);
        auto mtx = std::make_shared<std::mutex>();
        auto cv = std::make_shared<std::condition_variable>();
        post_ui([this, done, ok, mtx, cv]() {
            bool res = !exiting_.load() && platform_.ensure_network(true);
            ok->store(res);
            {
                std::lock_guard<std::mutex> lock(*mtx);
                done->store(true);
            }
            cv->notify_all();
        });
        std::unique_lock<std::mutex> lock(*mtx);
        cv->wait_for(lock, std::chrono::seconds(90), [this, done]() {
            return done->load() || exiting_.load();
        });
        return done->load() && ok->load();
    });
    downloader_.start();

    switch_tab(0);
}

void App::save_settings() {
    save_config(config_path(), config_);
    downloader_.set_storage_dir(storage_dir());
    downloader_.set_compress_pages(config_.compress_on_download);
    downloader_.set_data_saver(config_.mangadex_data_saver);
}

void App::reload_locale(const std::string& code) {
    config_.language = code;
    i18n_.load(code);
    save_settings();
    request_render(true);
}

void App::switch_tab(int tab_index) {
    stack_.clear();
    if (tab_index == 0) stack_.push_back(make_library_screen(*this));
    else if (tab_index == 1) stack_.push_back(make_browse_screen(*this));
    else if (tab_index == 2) stack_.push_back(make_bookmarks_screen(*this));
    else if (tab_index == 3) stack_.push_back(make_downloads_screen(*this));
    else stack_.push_back(make_settings_screen(*this));
    stack_.back()->on_show();
    request_render(true);
}

void App::push_screen(std::unique_ptr<Screen> screen) {
    stack_.push_back(std::move(screen));
    stack_.back()->on_show();
    request_render(true);
}

void App::pop_screen() {
    if (stack_.size() > 1) {
        stack_.pop_back();
        stack_.back()->on_show();
        request_render(true);
    } else {
        exiting_ = true;
        platform_.quit();
    }
}

void App::post_ui(std::function<void()> fn) {
    std::lock_guard<std::mutex> lock(ui_mutex_);
    ui_queue_.push(fn);
}

void App::show_toast(const std::string& msg) {
    toast_msg_ = msg;
    toast_ticks_ = 22; // ~2-3s
    request_render(false);
}

void App::request_render(bool full) {
    if (full) dirty_full_.store(true);
    dirty_.store(true);
}

const GrayImage* App::get_cover(const std::string& source_id,
                                const std::string& remote_id,
                                const std::string& cover_url,
                                int, int) {
    if (cover_url.empty()) return nullptr;
    static const int CACHE_W = 230;
    static const int CACHE_H = 328;
    std::string key = fs::sanitize_filename(source_id + "_" + remote_id);
    {
        std::lock_guard<std::mutex> lock(cover_mutex_);
        auto it = cover_mem_.find(key);
        if (it != cover_mem_.end()) return &it->second;
    }

    std::string cache_path = fs::join(covers_dir_, key + "_v2.pmgr");
    if (fs::exists(cache_path)) {
        GrayImage g;
        if (img::load_pmgr(cache_path, g)) {
            std::lock_guard<std::mutex> lock(cover_mutex_);
            auto res = cover_mem_.insert(std::make_pair(key, std::move(g)));
            return &res.first->second;
        }
    }

    // Queue background download once (only when network is active)
    if (!platform_.is_network_connected()) return nullptr;
    {
        std::lock_guard<std::mutex> lock(cover_mutex_);
        if (cover_inflight_.count(key)) return nullptr;
        cover_inflight_.insert(key);
    }

    std::string url = cover_url;
    std::string src = source_id;
    std::thread([this, key, url, src, cache_path]() {
        std::map<std::string, std::string> headers;
        if (src == "mangalib") headers["Referer"] = "https://mangalib.me/";
        else if (src == "mangadex") headers["Referer"] = "https://mangadex.org/";
        std::vector<uint8_t> raw;
        if (http_.download_bytes(url, raw, headers)) {
            GrayImage dec;
            if (img::decode_to_gray(raw.data(), raw.size(), dec)) {
                GrayImage thumb = img::make_cover_thumb(dec, CACHE_W, CACHE_H);
                img::save_pmgr(cache_path, thumb);
                {
                    std::lock_guard<std::mutex> lock(cover_mutex_);
                    cover_mem_[key] = std::move(thumb);
                }
                post_ui([this]() { request_render(false); });
            }
        }
        std::lock_guard<std::mutex> lock(cover_mutex_);
        cover_inflight_.erase(key);
    }).detach();

    return nullptr;
}

void App::drain_ui_queue() {
    std::queue<std::function<void()>> local;
    {
        std::lock_guard<std::mutex> lock(ui_mutex_);
        local.swap(ui_queue_);
    }
    while (!local.empty()) {
        auto fn = local.front();
        local.pop();
        if (fn) fn();
    }
}

void App::draw_navbar(Canvas& c) {
    int y = c.height() - theme::NAVBAR_H;
    c.fill_rect(0, y, c.width(), theme::NAVBAR_H, theme::WHITE);
    c.draw_hline(0, y, c.width(), theme::BLACK, 2);

    const char* keys[5] = {
        "nav.library", "nav.browse", "nav.bookmarks", "nav.downloads", "nav.settings"
    };
    int active = stack_.empty() ? -1 : stack_.back()->active_tab();
    int tw = c.width() / 5;
    for (int i = 0; i < 5; ++i) {
        Rect r{i * tw, y + 2, (i == 4) ? (c.width() - i * tw) : tw, theme::NAVBAR_H - 2};
        bool sel = (i == active);
        if (sel) {
            c.fill_rect(r.x, r.y, r.w, r.h, theme::BLACK);
        } else if (i > 0) {
            c.draw_vline(r.x, r.y + 8, r.h - 16, theme::LIGHT_GRAY, 1);
        }
        c.draw_text_center(r, i18n_.tr(keys[i]), theme::FONT_SMALL,
                           sel ? theme::WHITE : theme::BLACK, sel);
    }
}

bool App::handle_navbar_tap(int x, int y) {
    if (stack_.empty() || !stack_.back()->show_navbar()) return false;
    if (y < platform_.height() - theme::NAVBAR_H) return false;
    int tw = platform_.width() / 5;
    int idx = x / tw;
    if (idx < 0) idx = 0;
    if (idx > 4) idx = 4;
    switch_tab(idx);
    return true;
}

void App::render_current(bool full) {
    if (stack_.empty()) return;
    canvas_.attach(platform_.framebuffer(), platform_.width(), platform_.height());
    stack_.back()->render(canvas_);
    if (stack_.back()->show_navbar()) {
        draw_navbar(canvas_);
    }
    if (!toast_msg_.empty()) {
        int tw = std::min(platform_.width() - 60,
                          canvas_.measure_text(toast_msg_, theme::FONT_BODY, false) + 40);
        int th = 46;
        int tx = (platform_.width() - tw) / 2;
        int ty = platform_.height() - (stack_.back()->show_navbar() ? theme::NAVBAR_H : 0) - th - 16;
        canvas_.fill_rect(tx, ty, tw, th, theme::BLACK);
        canvas_.stroke_rect(tx, ty, tw, th, theme::WHITE, 2);
        canvas_.draw_text_center(Rect{tx, ty, tw, th}, toast_msg_, theme::FONT_BODY, theme::WHITE, false);
    }
    if (full) platform_.flush_full();
    else platform_.flush_soft();
}

void App::on_platform_event(const InputEvent& ev) {
    if (ev.type == InputType::Init) {
        init_assets_and_services();
        dirty_full_.store(true);
        dirty_.store(true);
        return;
    }
    if (ev.type == InputType::Exit) {
        exiting_.store(true);
        return;
    }
    if (ev.type == InputType::Tick) {
        drain_ui_queue();
        if (downloader_.has_active_work()) {
            ++keepalive_ticks_;
            if (keepalive_ticks_ >= 130) { // ~20s at 150ms tick
                keepalive_ticks_ = 0;
                platform_.keep_network_alive();
            }
        } else {
            keepalive_ticks_ = 0;
        }
        if (toast_ticks_ > 0) {
            --toast_ticks_;
            if (toast_ticks_ == 0) {
                toast_msg_.clear();
                dirty_.store(true);
            }
        }
        if (dirty_.exchange(false)) {
            bool full = dirty_full_.exchange(false);
            render_current(full);
        }
        return;
    }

    if (ev.type == InputType::Tap && handle_navbar_tap(ev.x, ev.y)) {
        // Handled by navbar
    } else if (!stack_.empty()) {
        stack_.back()->on_event(ev);
    }

    drain_ui_queue();
    if (dirty_.exchange(false)) {
        bool full = dirty_full_.exchange(false);
        render_current(full);
    }
}

int App::run() {
    return platform_.run([this](const InputEvent& ev) {
        on_platform_event(ev);
    });
}

} // namespace pm
