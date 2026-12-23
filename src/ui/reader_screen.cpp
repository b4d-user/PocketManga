#include "ui/app.hpp"
#include "ui/theme.hpp"
#include "core/cbz.hpp"
#include "core/fs_util.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <mutex>
#include <thread>
#include <unordered_map>

namespace pm {

namespace {

// Holds decoded screen-sized page in RAM (we keep at most 3: prev, current, next)
struct CachedPage {
    int page_index = -1;
    GrayImage image;
};

class ReaderScreen : public Screen {
public:
    ReaderScreen(App& app, const Manga& manga, const std::vector<Chapter>& chapters,
                 int chapter_idx, int start_page)
        : app_(app), manga_(manga), chapters_(chapters),
          ch_idx_(chapter_idx), page_idx_(start_page) {}

    ~ReaderScreen() override {
        alive_->store(false);
    }

    bool show_navbar() const override { return false; }

    void on_show() override {
        load_chapter(ch_idx_, page_idx_);
    }

    void load_chapter(int idx, int start_page) {
        if (idx < 0 || idx >= static_cast<int>(chapters_.size())) return;
        ch_idx_ = idx;
        page_idx_ = std::max(0, start_page);
        sub_idx_ = 0;
        sub_count_ = 1;
        pages_.clear();
        cbz_.close();
        offline_ = false;
        loading_pages_ = true;
        error_.clear();
        reset_zoom_state();
        current_source_ = GrayImage();
        clear_cache();

        Chapter ch = chapters_[static_cast<size_t>(ch_idx_)];
        // Refresh downloaded status from DB
        Chapter fresh;
        if (app_.db().get_chapter(ch.db_id, fresh)) {
            ch = fresh;
            chapters_[static_cast<size_t>(ch_idx_)] = fresh;
        }

        if (ch.is_downloaded && !ch.local_cbz_path.empty() && fs::exists(ch.local_cbz_path)) {
            if (cbz_.open(ch.local_cbz_path) && cbz_.page_count() > 0) {
                offline_ = true;
                total_pages_ = cbz_.page_count();
                if (page_idx_ >= total_pages_) page_idx_ = total_pages_ - 1;
                loading_pages_ = false;
                ensure_page_loaded(page_idx_, true);
                prefetch_neighbor(page_idx_ + 1);
                save_progress();
                app_.request_render(true);
                return;
            }
        }

        // Online fetch page list via extension
        total_pages_ = 0;
        if (!app_.platform().ensure_network(false)) {
            loading_pages_ = false;
            error_ = app_.i18n().tr("browse.network_error");
            app_.request_render(false);
            return;
        }
        app_.request_render(true);
        fetch_chapter_pages_online(ch.remote_id, false);
    }

    void fetch_chapter_pages_online(const std::string& rid, bool retried) {
        std::string src = manga_.source_id;
        bool ds = app_.config().mangadex_data_saver;
        auto alive = alive_;
        int my_gen = ++gen_;
        loading_pages_ = true;

        std::thread([this, alive, my_gen, src, rid, ds, retried]() {
            std::vector<PageInfo> list;
            std::string err;
            bool ok = app_.ext().get_pages(src, rid, ds, list, err);
            app_.post_ui([this, alive, my_gen, ok, list, err, rid, retried]() {
                if (!alive->load() || my_gen != gen_) return;
                loading_pages_ = false;
                if (!ok && !retried && HttpClient::is_network_error(err)) {
                    if (app_.platform().ensure_network(true)) {
                        fetch_chapter_pages_online(rid, true);
                        return;
                    }
                    error_ = app_.i18n().tr("browse.network_error");
                    app_.request_render(false);
                    return;
                }
                if (!ok || list.empty()) {
                    error_ = ok ? app_.i18n().tr("reader.no_pages") : err;
                    app_.request_render(false);
                    return;
                }
                pages_ = list;
                total_pages_ = static_cast<int>(pages_.size());
                if (page_idx_ >= total_pages_) page_idx_ = total_pages_ - 1;
                ensure_page_loaded(page_idx_, true);
                prefetch_neighbor(page_idx_ + 1);
                save_progress();
                app_.request_render(true);
            });
        }).detach();
    }

    void clear_cache() {
        std::lock_guard<std::mutex> lock(cache_mutex_);
        cache_.clear();
    }

    void trim_cache(int cur_page) {
        std::lock_guard<std::mutex> lock(cache_mutex_);
        for (auto it = cache_.begin(); it != cache_.end(); ) {
            if (it->first < cur_page - 1 || it->first > cur_page + 1) {
                it = cache_.erase(it);
            } else {
                ++it;
            }
        }
    }

    void reset_zoom_state() {
        zoom_ = 1.0f;
        pan_x_ = 0.5f;
        pan_y_ = 0.5f;
    }

    void compute_base_dims(float& base_w, float& base_h) const {
        float sw = static_cast<float>(app_.platform().width());
        float sh = static_cast<float>(app_.platform().height());
        if (current_source_.empty()) {
            base_w = sw;
            base_h = sh;
            return;
        }
        float iw = static_cast<float>(current_source_.width);
        float ih = static_cast<float>(current_source_.height);
        float sx = sw / iw;
        float sy = sh / ih;
        float s = (app_.config().fit_mode == FitMode::FitWidth) ? sx : std::min(sx, sy);
        base_w = iw * s;
        base_h = ih * s;
    }

    bool rerender_current_view() {
        if (current_source_.empty()) {
            // Try decoding from CBZ if offline
            if (offline_) {
                std::vector<uint8_t> raw;
                if (!cbz_.read_page(page_idx_, raw)) return false;
                if (!img::decode_to_gray(raw.data(), raw.size(), current_source_)) return false;
            } else {
                return false;
            }
        }
        int sc = 1;
        GrayImage im = img::render_zoomed_view(current_source_,
                                               app_.platform().width(),
                                               app_.platform().height(),
                                               app_.config().fit_mode,
                                               app_.config().auto_crop,
                                               app_.config().dither_16,
                                               sub_idx_,
                                               zoom_,
                                               pan_x_,
                                               pan_y_,
                                               &sc);
        if (im.empty()) return false;
        sub_count_ = sc;
        std::lock_guard<std::mutex> lock(cache_mutex_);
        cache_[page_idx_] = std::move(im);
        return true;
    }

    void apply_zoom(float scale_factor, int focus_x, int focus_y) {
        if (current_source_.empty() && !offline_) return;
        if (scale_factor <= 0.0f) {
            if (zoom_ <= 1.01f) return;
            reset_zoom_state();
            if (rerender_current_view()) app_.request_render(false);
            return;
        }
        float old_zoom = zoom_;
        float new_zoom = std::max(1.0f, std::min(4.0f, old_zoom * scale_factor));
        if (new_zoom < 1.08f) new_zoom = 1.0f;
        if (std::fabs(new_zoom - old_zoom) < 0.02f) return;

        if (new_zoom <= 1.01f) {
            reset_zoom_state();
        } else {
            float base_w = 1.0f, base_h = 1.0f;
            compute_base_dims(base_w, base_h);
            float sw = static_cast<float>(app_.platform().width());
            float sh = static_cast<float>(app_.platform().height());
            float fx = static_cast<float>(focus_x) - sw * 0.5f;
            float fy = static_cast<float>(focus_y) - sh * 0.5f;
            // Keep the content point under the pinch center stationary
            float world_x = pan_x_ + fx / (base_w * old_zoom);
            float world_y = pan_y_ + fy / (base_h * old_zoom);
            pan_x_ = world_x - fx / (base_w * new_zoom);
            pan_y_ = world_y - fy / (base_h * new_zoom);
            zoom_ = new_zoom;
        }
        if (rerender_current_view()) {
            app_.request_render(false);
        }
    }

    void pan_by(float dx_px, float dy_px) {
        if (zoom_ <= 1.01f) return;
        float base_w = 1.0f, base_h = 1.0f;
        compute_base_dims(base_w, base_h);
        pan_x_ -= dx_px / (base_w * zoom_);
        pan_y_ -= dy_px / (base_h * zoom_);
        if (rerender_current_view()) {
            app_.request_render(false);
        }
    }

    bool fetch_and_render_page(int p_idx, int s_idx, GrayImage& out_img, int& out_sub_cnt,
                               GrayImage* out_source = nullptr) {
        std::vector<uint8_t> raw;
        if (offline_) {
            if (!cbz_.read_page(p_idx, raw)) return false;
        } else {
            if (p_idx < 0 || p_idx >= static_cast<int>(pages_.size())) return false;
            const PageInfo& pi = pages_[static_cast<size_t>(p_idx)];
            std::map<std::string, std::string> headers;
            if (!pi.referer.empty()) headers["Referer"] = pi.referer;
            if (!pi.user_agent.empty()) headers["User-Agent"] = pi.user_agent;
            if (!app_.http().download_bytes(pi.url, raw, headers)) return false;
        }
        GrayImage gray;
        if (!img::decode_to_gray(raw.data(), raw.size(), gray)) return false;
        out_img = img::render_for_screen(gray,
                                         app_.platform().width(),
                                         app_.platform().height(),
                                         app_.config().fit_mode,
                                         app_.config().auto_crop,
                                         app_.config().dither_16,
                                         s_idx,
                                         &out_sub_cnt);
        if (out_source) *out_source = std::move(gray);
        return !out_img.empty();
    }

    void ensure_page_loaded(int p_idx, bool render_now, bool retried = false) {
        if (p_idx < 0 || p_idx >= total_pages_) return;
        if (offline_) {
            // Fast local CBZ decode
            GrayImage im;
            GrayImage src;
            int sc = 1;
            if (fetch_and_render_page(p_idx, sub_idx_, im, sc, &src)) {
                sub_count_ = sc;
                if (p_idx == page_idx_) {
                    current_source_ = std::move(src);
                }
                std::lock_guard<std::mutex> lock(cache_mutex_);
                cache_[p_idx] = std::move(im);
            } else if (render_now) {
                error_ = app_.i18n().tr1("reader.error_page", std::to_string(p_idx + 1));
            }
            return;
        }

        // Check RAM cache first
        {
            std::lock_guard<std::mutex> lock(cache_mutex_);
            if (cache_.count(p_idx) && sub_idx_ == 0 && !current_source_.empty() && p_idx == page_idx_) {
                error_.clear();
                return;
            }
            if (cache_.count(p_idx) && sub_idx_ == 0 && p_idx != page_idx_) {
                error_.clear();
                return;
            }
        }

        if (!app_.platform().ensure_network(retried)) {
            loading_page_ = false;
            error_ = app_.i18n().tr("browse.network_error");
            app_.request_render(false);
            return;
        }

        loading_page_ = true;
        error_.clear();
        auto alive = alive_;
        int my_gen = gen_;
        int s_idx = sub_idx_;
        int key_page = p_idx;
        PageInfo pi = pages_[static_cast<size_t>(p_idx)];
        int sw = app_.platform().width();
        int sh = app_.platform().height();
        FitMode fm = app_.config().fit_mode;
        bool ac = app_.config().auto_crop;
        bool dt = app_.config().dither_16;

        std::thread([this, alive, my_gen, key_page, s_idx, pi, sw, sh, fm, ac, dt, retried]() {
            std::map<std::string, std::string> headers;
            if (!pi.referer.empty()) headers["Referer"] = pi.referer;
            if (!pi.user_agent.empty()) headers["User-Agent"] = pi.user_agent;
            std::vector<uint8_t> raw;
            std::string dl_err;
            bool ok = app_.http().download_bytes(pi.url, raw, headers, nullptr, &dl_err);
            GrayImage im;
            GrayImage g;
            int sc = 1;
            if (ok) {
                ok = img::decode_to_gray(raw.data(), raw.size(), g);
                if (ok) {
                    im = img::render_for_screen(g, sw, sh, fm, ac, dt, s_idx, &sc);
                    ok = !im.empty();
                }
            }
            app_.post_ui([this, alive, my_gen, key_page, s_idx, ok, im, g, sc, dl_err, retried]() {
                if (!alive->load() || my_gen != gen_) return;
                if (key_page == page_idx_) {
                    loading_page_ = false;
                    if (ok) {
                        sub_count_ = sc;
                        current_source_ = g;
                        {
                            std::lock_guard<std::mutex> lock(cache_mutex_);
                            cache_[key_page] = im;
                        }
                        trim_cache(page_idx_);
                        error_.clear();
                        ++pages_since_full_;
                        bool full = (pages_since_full_ >= app_.config().full_update_every);
                        if (full) pages_since_full_ = 0;
                        app_.request_render(full);
                    } else if (!retried && HttpClient::is_network_error(dl_err)) {
                        ensure_page_loaded(key_page, true, true);
                    } else {
                        error_ = app_.i18n().tr1("reader.error_page", std::to_string(key_page + 1));
                        app_.request_render(false);
                    }
                } else if (ok && s_idx == 0) {
                    std::lock_guard<std::mutex> lock(cache_mutex_);
                    cache_[key_page] = im;
                }
            });
        }).detach();
    }

    void prefetch_neighbor(int p_idx) {
        if (offline_ || p_idx < 0 || p_idx >= total_pages_) return;
        if (!app_.platform().is_network_connected()) return;
        {
            std::lock_guard<std::mutex> lock(cache_mutex_);
            if (cache_.count(p_idx)) return;
        }
        auto alive = alive_;
        int my_gen = gen_;
        PageInfo pi = pages_[static_cast<size_t>(p_idx)];
        int sw = app_.platform().width();
        int sh = app_.platform().height();
        FitMode fm = app_.config().fit_mode;
        bool ac = app_.config().auto_crop;
        bool dt = app_.config().dither_16;
        std::thread([this, alive, my_gen, p_idx, pi, sw, sh, fm, ac, dt]() {
            std::map<std::string, std::string> headers;
            if (!pi.referer.empty()) headers["Referer"] = pi.referer;
            if (!pi.user_agent.empty()) headers["User-Agent"] = pi.user_agent;
            std::vector<uint8_t> raw;
            if (!app_.http().download_bytes(pi.url, raw, headers)) return;
            GrayImage g;
            if (!img::decode_to_gray(raw.data(), raw.size(), g)) return;
            int sc = 1;
            GrayImage im = img::render_for_screen(g, sw, sh, fm, ac, dt, 0, &sc);
            if (!im.empty() && alive->load() && my_gen == gen_) {
                std::lock_guard<std::mutex> lock(cache_mutex_);
                cache_[p_idx] = std::move(im);
            }
        }).detach();
    }

    void save_progress() {
        if (ch_idx_ < 0 || ch_idx_ >= static_cast<int>(chapters_.size())) return;
        const Chapter& ch = chapters_[static_cast<size_t>(ch_idx_)];
        app_.db().save_progress(manga_.db_id, ch.db_id, page_idx_, total_pages_);
    }

    void go_page(int delta) {
        if (total_pages_ <= 0) return;
        if (delta > 0) {
            if (sub_idx_ + 1 < sub_count_) {
                ++sub_idx_;
                ensure_page_loaded(page_idx_, true);
                app_.request_render(false);
                return;
            }
            if (page_idx_ + 1 < total_pages_) {
                ++page_idx_;
                sub_idx_ = 0;
                sub_count_ = 1;
                reset_zoom_state();
                current_source_ = GrayImage();
                trim_cache(page_idx_);
                ensure_page_loaded(page_idx_, true);
                prefetch_neighbor(page_idx_ + 1);
                save_progress();
                ++pages_since_full_;
                bool full = (pages_since_full_ >= app_.config().full_update_every);
                if (full) pages_since_full_ = 0;
                app_.request_render(full);
            } else if (ch_idx_ + 1 < static_cast<int>(chapters_.size())) {
                app_.db().mark_chapter_read(chapters_[static_cast<size_t>(ch_idx_)].db_id, true);
                load_chapter(ch_idx_ + 1, 0);
            } else {
                app_.show_toast(app_.i18n().tr("reader.end_of_chapter"));
            }
        } else if (delta < 0) {
            if (sub_idx_ > 0) {
                --sub_idx_;
                ensure_page_loaded(page_idx_, true);
                app_.request_render(false);
                return;
            }
            if (page_idx_ > 0) {
                --page_idx_;
                sub_idx_ = 0;
                sub_count_ = 1;
                reset_zoom_state();
                current_source_ = GrayImage();
                trim_cache(page_idx_);
                ensure_page_loaded(page_idx_, true);
                save_progress();
                ++pages_since_full_;
                bool full = (pages_since_full_ >= app_.config().full_update_every);
                if (full) pages_since_full_ = 0;
                app_.request_render(full);
            } else if (ch_idx_ > 0) {
                load_chapter(ch_idx_ - 1, 0);
            }
        }
    }

    void toggle_bookmark() {
        const Chapter& ch = chapters_[static_cast<size_t>(ch_idx_)];
        if (app_.db().has_bookmark(ch.db_id, page_idx_)) {
            app_.db().remove_bookmark_at(ch.db_id, page_idx_);
            app_.show_toast(app_.i18n().tr("reader.bookmark_removed"));
        } else {
            app_.db().add_bookmark(manga_.db_id, ch.db_id, page_idx_, "");
            app_.show_toast(app_.i18n().tr("reader.bookmark_added"));
        }
    }

    void render(Canvas& c) override {
        c.clear(theme::WHITE);
        const Chapter& ch = chapters_[static_cast<size_t>(ch_idx_)];

        if (loading_pages_) {
            c.draw_text_center(Rect{0, 0, c.width(), c.height()},
                               app_.i18n().tr("reader.loading_pages"), theme::FONT_TITLE, theme::BLACK);
            return;
        }

        if (!error_.empty()) {
            c.draw_text_wrapped(40, c.height() / 2 - 60, c.width() - 80, 120,
                                error_, theme::FONT_BODY, theme::BLACK);
        } else {
            GrayImage cur;
            bool has_img = false;
            {
                std::lock_guard<std::mutex> lock(cache_mutex_);
                auto it = cache_.find(page_idx_);
                if (it != cache_.end()) {
                    cur = it->second;
                    has_img = true;
                }
            }
            if (has_img) {
                c.blit_gray(cur, 0, 0);
            } else {
                c.draw_text_center(Rect{0, 0, c.width(), c.height()},
                                   app_.i18n().tr1("reader.loading_page", std::to_string(page_idx_ + 1)),
                                   theme::FONT_TITLE, theme::BLACK);
            }
        }

        // Minimal corner indicator (tiny, unobtrusive)
        if (!hud_) {
            std::string badge = std::to_string(page_idx_ + 1) + "/" + std::to_string(std::max(1, total_pages_));
            if (zoom_ > 1.01f) {
                char zbuf[16];
                std::snprintf(zbuf, sizeof(zbuf), "%.1fx • ", zoom_);
                badge = std::string(zbuf) + badge;
                zoom_reset_btn_ = Rect{8, c.height() - 40, 62, 32};
                c.draw_button(zoom_reset_btn_, app_.i18n().tr("reader.zoom_reset"), false, true, theme::FONT_TINY);
            } else {
                zoom_reset_btn_ = Rect{0, 0, 0, 0};
            }
            if (app_.db().has_bookmark(ch.db_id, page_idx_)) badge = "* " + badge;
            int bw = c.measure_text(badge, theme::FONT_TINY, true) + 12;
            c.fill_rect(c.width() - bw - 6, c.height() - 24, bw, 20, theme::WHITE);
            c.stroke_rect(c.width() - bw - 6, c.height() - 24, bw, 20, theme::LIGHT_GRAY, 1);
            c.draw_text_center(Rect{c.width() - bw - 6, c.height() - 24, bw, 20},
                               badge, theme::FONT_TINY, theme::BLACK, true);
            return;
        }

        // HUD Overlay
        int top_h = 84;
        c.fill_rect(0, 0, c.width(), top_h, theme::WHITE);
        c.draw_hline(0, top_h, c.width(), theme::BLACK, 2);
        hud_exit_ = Rect{12, 16, 110, 48};
        c.draw_button(hud_exit_, app_.i18n().tr("reader.exit"), false, true, theme::FONT_SMALL);

        bool bookmarked = app_.db().has_bookmark(ch.db_id, page_idx_);
        hud_bm_ = Rect{c.width() - 150, 16, 138, 48};
        c.draw_button(hud_bm_, app_.i18n().tr(bookmarked ? "reader.bookmarked_btn" : "reader.bookmark_btn"),
                      bookmarked, true, theme::FONT_SMALL);

        std::string info = app_.i18n().tr3("reader.chapter_page", ch.number,
                                           std::to_string(page_idx_ + 1),
                                           std::to_string(std::max(1, total_pages_)));
        c.draw_text(134, 16, manga_.title, theme::FONT_BODY, theme::BLACK, true, c.width() - 296);
        std::string mode_tag = app_.i18n().tr(offline_ ? "reader.offline" : "reader.online");
        std::string ztag;
        if (zoom_ > 1.01f) {
            char zbuf[16];
            std::snprintf(zbuf, sizeof(zbuf), "  %.1fx", zoom_);
            ztag = zbuf;
        }
        c.draw_text(134, 46, info + "  [" + mode_tag + "]" + ztag, theme::FONT_SMALL, theme::DARK_GRAY, false, c.width() - 296);

        // Bottom HUD
        int bot_h = 152;
        int by = c.height() - bot_h;
        c.fill_rect(0, by, c.width(), bot_h, theme::WHITE);
        c.draw_hline(0, by, c.width(), theme::BLACK, 2);

        // Row 1: progress bar + prev/next chapter
        hud_prev_ch_ = Rect{12, by + 12, 130, 44};
        hud_next_ch_ = Rect{c.width() - 142, by + 12, 130, 44};
        c.draw_button(hud_prev_ch_, app_.i18n().tr("reader.prev_chapter"), false, ch_idx_ > 0, theme::FONT_TINY);
        c.draw_button(hud_next_ch_, app_.i18n().tr("reader.next_chapter"), false,
                      ch_idx_ + 1 < static_cast<int>(chapters_.size()), theme::FONT_TINY);
        float ratio = (total_pages_ > 1) ? static_cast<float>(page_idx_) / (total_pages_ - 1) : 1.0f;
        c.draw_progress_bar(Rect{154, by + 22, c.width() - 308, 24}, ratio);

        // Row 2: fit, dir, crop, refresh
        int r2y = by + 72;
        int gap = 10;
        int bw4 = (c.width() - 24 - gap * 3) / 4;
        hud_fit_ = Rect{12, r2y, bw4, 52};
        hud_dir_ = Rect{12 + (bw4 + gap), r2y, bw4, 52};
        hud_crop_ = Rect{12 + (bw4 + gap) * 2, r2y, bw4, 52};
        hud_refresh_ = Rect{12 + (bw4 + gap) * 3, r2y, bw4, 52};

        const char* fit_key = "reader.fit_screen";
        if (app_.config().fit_mode == FitMode::FitWidth) fit_key = "reader.fit_width";
        else if (app_.config().fit_mode == FitMode::SplitSpread) fit_key = "reader.split_spread";
        else if (app_.config().fit_mode == FitMode::Webtoon) fit_key = "reader.webtoon";

        c.draw_button(hud_fit_, app_.i18n().tr(fit_key), false, true, theme::FONT_SMALL);
        c.draw_button(hud_dir_, app_.i18n().tr(app_.config().reading_dir == ReadingDirection::RTL ? "reader.dir_rtl" : "reader.dir_ltr"),
                      false, true, theme::FONT_SMALL);
        c.draw_button(hud_crop_, app_.i18n().tr(app_.config().auto_crop ? "reader.crop_on" : "reader.crop_off"),
                      app_.config().auto_crop, true, theme::FONT_TINY);
        c.draw_button(hud_refresh_, app_.i18n().tr("reader.full_refresh"), false, true, theme::FONT_TINY);
    }

    void on_event(const InputEvent& ev) override {
        bool rtl = (app_.config().reading_dir == ReadingDirection::RTL);
        bool zoomed = (zoom_ > 1.01f);
        int sw = app_.platform().width();
        int sh = app_.platform().height();

        if (ev.type == InputType::PinchZoom) {
            if (hud_) hud_ = false;
            apply_zoom(ev.scale, ev.x, ev.y);
            return;
        }
        if (ev.type == InputType::KeyPress) {
            if (ev.key == Key::Back) {
                if (hud_) { hud_ = false; app_.request_render(false); }
                else if (zoomed) { apply_zoom(0.0f, sw / 2, sh / 2); }
                else app_.pop_screen();
            } else if (ev.key == Key::Ok || ev.key == Key::Menu) {
                hud_ = !hud_;
                app_.request_render(false);
            } else if (ev.key == Key::ZoomIn) {
                apply_zoom(1.3f, sw / 2, sh / 2);
            } else if (ev.key == Key::ZoomOut) {
                apply_zoom(1.0f / 1.3f, sw / 2, sh / 2);
            } else if (ev.key == Key::NextPage) {
                go_page(rtl ? -1 : 1);
            } else if (ev.key == Key::PrevPage) {
                go_page(rtl ? 1 : -1);
            } else if (zoomed && ev.key == Key::Up) {
                pan_by(0.0f, sh * 0.35f);
            } else if (zoomed && ev.key == Key::Down) {
                pan_by(0.0f, -sh * 0.35f);
            } else if (zoomed && ev.key == Key::Left) {
                pan_by(sw * 0.35f, 0.0f);
            } else if (zoomed && ev.key == Key::Right) {
                pan_by(-sw * 0.35f, 0.0f);
            } else if (ev.key == Key::Right) {
                go_page(rtl ? -1 : 1);
            } else if (ev.key == Key::Left) {
                go_page(rtl ? 1 : -1);
            }
            return;
        }
        if (ev.type == InputType::SwipeLeft || ev.type == InputType::SwipeRight ||
            ev.type == InputType::SwipeUp || ev.type == InputType::SwipeDown) {
            if (zoomed && !hud_) {
                pan_by(static_cast<float>(ev.dx), static_cast<float>(ev.dy));
                return;
            }
            if (ev.type == InputType::SwipeLeft) { go_page(rtl ? -1 : 1); return; }
            if (ev.type == InputType::SwipeRight) { go_page(rtl ? 1 : -1); return; }
            return;
        }

        if (ev.type == InputType::Tap) {
            if (hud_) {
                if (hud_exit_.contains(ev.x, ev.y)) { app_.pop_screen(); return; }
                if (hud_bm_.contains(ev.x, ev.y)) { toggle_bookmark(); return; }
                if (hud_prev_ch_.contains(ev.x, ev.y) && ch_idx_ > 0) {
                    hud_ = false;
                    load_chapter(ch_idx_ - 1, 0);
                    return;
                }
                if (hud_next_ch_.contains(ev.x, ev.y) && ch_idx_ + 1 < static_cast<int>(chapters_.size())) {
                    hud_ = false;
                    load_chapter(ch_idx_ + 1, 0);
                    return;
                }
                if (hud_fit_.contains(ev.x, ev.y)) {
                    int m = (static_cast<int>(app_.config().fit_mode) + 1) % 4;
                    app_.config().fit_mode = static_cast<FitMode>(m);
                    app_.save_settings();
                    reset_zoom_state();
                    clear_cache();
                    ensure_page_loaded(page_idx_, true);
                    app_.request_render(false);
                    return;
                }
                if (hud_dir_.contains(ev.x, ev.y)) {
                    app_.config().reading_dir = (app_.config().reading_dir == ReadingDirection::RTL)
                        ? ReadingDirection::LTR : ReadingDirection::RTL;
                    app_.save_settings();
                    app_.request_render(false);
                    return;
                }
                if (hud_crop_.contains(ev.x, ev.y)) {
                    app_.config().auto_crop = !app_.config().auto_crop;
                    app_.save_settings();
                    reset_zoom_state();
                    clear_cache();
                    ensure_page_loaded(page_idx_, true);
                    app_.request_render(false);
                    return;
                }
                if (hud_refresh_.contains(ev.x, ev.y)) {
                    hud_ = false;
                    app_.request_render(true);
                    return;
                }
                hud_ = false;
                app_.request_render(false);
                return;
            }

            if (zoomed && zoom_reset_btn_.contains(ev.x, ev.y)) {
                apply_zoom(0.0f, sw / 2, sh / 2);
                return;
            }

            // 3 tap zones: left / center (HUD) / right
            if (ev.x < sw / 3) {
                if (zoomed) pan_by(sw * 0.4f, 0.0f);
                else go_page(rtl ? 1 : -1);
            } else if (ev.x > (sw * 2) / 3) {
                if (zoomed) pan_by(-sw * 0.4f, 0.0f);
                else go_page(rtl ? -1 : 1);
            } else {
                hud_ = true;
                app_.request_render(false);
            }
        }
    }

private:
    App& app_;
    Manga manga_;
    std::vector<Chapter> chapters_;
    int ch_idx_ = 0;
    int page_idx_ = 0;
    int sub_idx_ = 0;
    int sub_count_ = 1;
    int total_pages_ = 0;
    int pages_since_full_ = 0;
    float zoom_ = 1.0f;
    float pan_x_ = 0.5f;
    float pan_y_ = 0.5f;
    bool offline_ = false;
    bool loading_pages_ = false;
    bool loading_page_ = false;
    bool hud_ = false;
    std::string error_;

    CbzReader cbz_;
    std::vector<PageInfo> pages_;
    GrayImage current_source_;
    std::unordered_map<int, GrayImage> cache_;
    std::mutex cache_mutex_;
    std::shared_ptr<std::atomic<bool>> alive_{new std::atomic<bool>(true)};
    int gen_ = 0;

    Rect hud_exit_, hud_bm_, hud_prev_ch_, hud_next_ch_;
    Rect hud_fit_, hud_dir_, hud_crop_, hud_refresh_;
    Rect zoom_reset_btn_;
};

} // namespace

std::unique_ptr<Screen> make_reader_screen(App& app, const Manga& manga,
                                           const std::vector<Chapter>& chapters,
                                           int chapter_idx, int start_page) {
    return std::unique_ptr<Screen>(new ReaderScreen(app, manga, chapters, chapter_idx, start_page));
}

} // namespace pm
