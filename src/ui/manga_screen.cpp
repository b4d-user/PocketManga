#include "ui/app.hpp"
#include "ui/theme.hpp"

#include <algorithm>
#include <thread>

namespace pm {

namespace {

class MangaScreen : public Screen {
public:
    MangaScreen(App& app, const Manga& m) : app_(app), manga_(m) {
        Manga existing;
        if (app_.db().get_manga_by_remote(manga_.source_id, manga_.remote_id, existing)) {
            manga_ = existing;
        } else {
            manga_.db_id = app_.db().upsert_manga(manga_);
        }
    }

    bool show_navbar() const override { return true; }
    int active_tab() const override { return -1; }

    void on_show() override {
        chapters_ = app_.db().get_chapters(manga_.db_id, ascending_);
        has_progress_ = app_.db().get_progress(manga_.db_id, progress_);
        if (!fetched_) {
            fetched_ = true;
            fetch_remote();
        }
    }

    void fetch_remote(bool retried = false) {
        if (loading_) return;
        bool need_net = chapters_.empty() || retried;
        if (need_net) {
            if (!app_.platform().ensure_network(retried)) {
                if (chapters_.empty()) {
                    app_.show_toast(app_.i18n().tr("browse.network_error"));
                }
                app_.request_render(false);
                return;
            }
        } else if (!app_.platform().is_network_connected()) {
            // Chapters already cached locally: allow offline browsing without forcing Wi-Fi dialog
            return;
        }
        loading_ = true;
        std::string src = manga_.source_id;
        std::string rid = manga_.remote_id;
        int64_t mid = manga_.db_id;
        std::string lang = app_.config().mangadex_lang;
        app_.request_render(false);

        std::thread([this, src, rid, mid, lang, retried]() {
            Manga details = manga_;
            std::string err;
            app_.ext().get_manga(src, rid, details, err);
            details.db_id = mid;
            app_.db().upsert_manga(details);

            std::vector<Chapter> chs;
            std::string cerr;
            bool ok = app_.ext().get_chapters(src, rid, lang, chs, cerr);
            if (ok && !chs.empty()) {
                app_.db().upsert_chapters(mid, src, chs);
            }
            app_.post_ui([this, ok, cerr, retried]() {
                loading_ = false;
                if (!ok && !retried && chapters_.empty() && HttpClient::is_network_error(cerr)) {
                    fetch_remote(true);
                    return;
                }
                Manga fresh;
                if (app_.db().get_manga(manga_.db_id, fresh)) manga_ = fresh;
                chapters_ = app_.db().get_chapters(manga_.db_id, ascending_);
                has_progress_ = app_.db().get_progress(manga_.db_id, progress_);
                if (!ok && chapters_.empty() && !cerr.empty()) {
                    app_.show_toast(cerr);
                }
                app_.request_render(false);
            });
        }).detach();
    }

    void open_reader_at_progress() {
        if (chapters_.empty()) return;
        std::vector<Chapter> asc = app_.db().get_chapters(manga_.db_id, true);
        int idx = 0;
        int start_page = 0;
        if (has_progress_) {
            for (size_t i = 0; i < asc.size(); ++i) {
                if (asc[i].db_id == progress_.chapter_db_id) {
                    idx = static_cast<int>(i);
                    start_page = progress_.page_index;
                    break;
                }
            }
        }
        app_.push_screen(make_reader_screen(app_, manga_, asc, idx, start_page));
    }

    void open_chapter(const Chapter& ch) {
        std::vector<Chapter> asc = app_.db().get_chapters(manga_.db_id, true);
        int idx = 0;
        for (size_t i = 0; i < asc.size(); ++i) {
            if (asc[i].db_id == ch.db_id) {
                idx = static_cast<int>(i);
                break;
            }
        }
        app_.push_screen(make_reader_screen(app_, manga_, asc, idx, ch.last_page));
    }

    void render(Canvas& c) override {
        c.clear(theme::WHITE);
        c.draw_header(manga_.title, true, &back_btn_);

        // Top info card
        int y = theme::HEADER_H + 14;
        int cw = 150, ch = 210;
        const GrayImage* cov = app_.get_cover(manga_.source_id, manga_.remote_id, manga_.cover_url, cw, ch);
        if (cov) {
            c.blit_gray_cover(*cov, theme::PAD, y, cw, ch);
        } else {
            c.fill_rect(theme::PAD, y, cw, ch, theme::PALE_GRAY);
        }
        c.stroke_rect(theme::PAD, y, cw, ch, theme::BLACK, 2);

        int tx = theme::PAD + cw + 16;
        int tw = c.width() - tx - theme::PAD;
        c.draw_text(tx, y, manga_.title, theme::FONT_TITLE - 2, theme::BLACK, true, tw);
        int iy = y + 32;
        if (!manga_.author.empty()) {
            c.draw_text(tx, iy, app_.i18n().tr1("manga.author", manga_.author), theme::FONT_SMALL, theme::DARK_GRAY, false, tw);
            iy += 22;
        }
        c.draw_text(tx, iy, app_.i18n().tr1("manga.source", manga_.source_id), theme::FONT_SMALL, theme::DARK_GRAY, false, tw);
        iy += 22;
        if (!manga_.status.empty()) {
            c.draw_text(tx, iy, app_.i18n().tr1("manga.status", manga_.status), theme::FONT_SMALL, theme::DARK_GRAY, false, tw);
            iy += 24;
        }
        std::string desc = manga_.description.empty() ? app_.i18n().tr("manga.no_description") : manga_.description;
        c.draw_text_wrapped(tx, iy, tw, y + ch - iy, desc, theme::FONT_SMALL, theme::BLACK);

        // Action buttons row
        int by = y + ch + 14;
        int bgap = 8;
        int bw4 = (c.width() - theme::PAD * 2 - bgap * 3) / 4;
        lib_btn_ = Rect{theme::PAD, by, bw4, 44};
        read_btn_ = Rect{theme::PAD + (bw4 + bgap) * 1, by, bw4, 44};
        bm_btn_ = Rect{theme::PAD + (bw4 + bgap) * 2, by, bw4, 44};
        dl_all_btn_ = Rect{theme::PAD + (bw4 + bgap) * 3, by, bw4, 44};

        c.draw_button(lib_btn_, app_.i18n().tr(manga_.in_library ? "manga.in_library" : "manga.add_library"),
                      manga_.in_library, true, theme::FONT_SMALL);
        std::string rlabel = has_progress_
            ? app_.i18n().tr1("manga.continue_ch", progress_.chapter_number)
            : app_.i18n().tr("manga.read");
        c.draw_button(read_btn_, rlabel, true, !chapters_.empty(), theme::FONT_SMALL);
        c.draw_button(bm_btn_, app_.i18n().tr("manga.bookmarks"), false, true, theme::FONT_SMALL);
        c.draw_button(dl_all_btn_, app_.i18n().tr("manga.download_all"), false, !chapters_.empty(), theme::FONT_SMALL);

        // Chapters header
        int chy = by + 56;
        c.draw_hline(theme::PAD, chy, c.width() - theme::PAD * 2, theme::BLACK, 2);
        std::string ch_hdr = app_.i18n().tr1("manga.chapters", std::to_string(chapters_.size()));
        if (loading_) ch_hdr += "  (" + app_.i18n().tr("common.loading") + ")";
        c.draw_text(theme::PAD, chy + 10, ch_hdr, theme::FONT_BODY, theme::BLACK, true, c.width() - 260);
        order_btn_ = Rect{c.width() - theme::PAD - 110, chy + 6, 110, 34};
        c.draw_button(order_btn_, app_.i18n().tr("manga.reverse_order"), false, true, theme::FONT_SMALL);

        // Chapter list (paginated, 8 per page)
        ch_rects_.clear();
        dl_rects_.clear();
        int list_top = chy + 48;
        int list_bot = c.height() - theme::NAVBAR_H - 56;
        int per_page = 8;
        int total_pages = std::max(1, static_cast<int>((chapters_.size() + per_page - 1) / per_page));
        if (page_ >= total_pages) page_ = total_pages - 1;

        if (chapters_.empty()) {
            c.draw_text_center(Rect{0, list_top, c.width(), 120},
                               loading_ ? app_.i18n().tr("manga.loading_chapters") : app_.i18n().tr("manga.no_chapters"),
                               theme::FONT_BODY, theme::DARK_GRAY);
        } else {
            int row_h = (list_bot - list_top) / per_page;
            int start = page_ * per_page;
            for (int i = 0; i < per_page; ++i) {
                int idx = start + i;
                if (idx >= static_cast<int>(chapters_.size())) break;
                const Chapter& ch_item = chapters_[static_cast<size_t>(idx)];
                int ry = list_top + i * row_h;
                Rect rr{theme::PAD, ry + 2, c.width() - theme::PAD * 2 - 122, row_h - 4};
                Rect dr{rr.x + rr.w + 8, ry + 4, 114, row_h - 8};
                ch_rects_.push_back(std::make_pair(rr, idx));
                dl_rects_.push_back(std::make_pair(dr, idx));

                c.fill_rect(rr.x, rr.y, rr.w, rr.h, ch_item.is_read ? theme::PALE_GRAY : theme::WHITE);
                c.draw_hline(rr.x, rr.y + rr.h, rr.w, theme::LIGHT_GRAY, 1);

                std::string label = ch_item.volume.empty()
                    ? app_.i18n().tr1("manga.chapter_item_no_vol", ch_item.number)
                    : app_.i18n().tr2("manga.chapter_item", ch_item.volume, ch_item.number);
                if (!ch_item.title.empty()) label += " — " + ch_item.title;
                c.draw_text(rr.x + 8, ry + 8, label, theme::FONT_BODY - 1,
                            ch_item.is_read ? theme::DARK_GRAY : theme::BLACK, !ch_item.is_read, rr.w - 16);

                std::string sub;
                if (ch_item.is_read) sub = app_.i18n().tr("manga.chapter_read");
                else if (ch_item.total_pages > 0 && ch_item.last_page > 0) {
                    sub = app_.i18n().tr2("manga.chapter_progress",
                                          std::to_string(ch_item.last_page + 1),
                                          std::to_string(ch_item.total_pages));
                }
                if (!ch_item.scanlator.empty()) {
                    if (!sub.empty()) sub += " • ";
                    sub += ch_item.scanlator;
                }
                if (!sub.empty()) {
                    c.draw_text(rr.x + 8, ry + 32, sub, theme::FONT_TINY, theme::MID_GRAY, false, rr.w - 16);
                }

                bool queued = app_.downloader().is_queued_or_running(ch_item.db_id);
                if (ch_item.is_downloaded) {
                    c.draw_button(dr, app_.i18n().tr("manga.chapter_dl_done"), true, true, theme::FONT_SMALL);
                } else if (queued) {
                    c.draw_button(dr, app_.i18n().tr("manga.chapter_queued"), false, false, theme::FONT_TINY);
                } else {
                    c.draw_button(dr, app_.i18n().tr("manga.chapter_dl_btn"), false, true, theme::FONT_SMALL);
                }
            }
        }

        // Pagination footer
        int py = c.height() - theme::NAVBAR_H - 50;
        prev_btn_ = Rect{theme::PAD, py, 120, 42};
        next_btn_ = Rect{c.width() - theme::PAD - 120, py, 120, 42};
        c.draw_button(prev_btn_, app_.i18n().tr("common.prev"), false, page_ > 0);
        c.draw_button(next_btn_, app_.i18n().tr("common.next"), false, page_ + 1 < total_pages);
        c.draw_text_center(Rect{prev_btn_.x + prev_btn_.w, py, next_btn_.x - (prev_btn_.x + prev_btn_.w), 42},
                           app_.i18n().tr2("common.page_of", std::to_string(page_ + 1), std::to_string(total_pages)),
                           theme::FONT_BODY, theme::BLACK);
    }

    void on_event(const InputEvent& ev) override {
        int per_page = 8;
        int total_pages = std::max(1, static_cast<int>((chapters_.size() + per_page - 1) / per_page));
        if (ev.type == InputType::KeyPress) {
            if (ev.key == Key::Back) app_.pop_screen();
            else if (ev.key == Key::NextPage && page_ + 1 < total_pages) { ++page_; app_.request_render(false); }
            else if (ev.key == Key::PrevPage && page_ > 0) { --page_; app_.request_render(false); }
            return;
        }
        if (ev.type == InputType::Tap) {
            if (back_btn_.contains(ev.x, ev.y)) { app_.pop_screen(); return; }
            if (lib_btn_.contains(ev.x, ev.y)) {
                manga_.in_library = !manga_.in_library;
                app_.db().set_in_library(manga_.db_id, manga_.in_library);
                app_.show_toast(app_.i18n().tr(manga_.in_library ? "manga.added_to_library" : "manga.removed_from_library"));
                return;
            }
            if (read_btn_.contains(ev.x, ev.y) && !chapters_.empty()) {
                open_reader_at_progress();
                return;
            }
            if (bm_btn_.contains(ev.x, ev.y)) {
                app_.push_screen(make_bookmarks_screen(app_, manga_.db_id, manga_.title));
                return;
            }
            if (dl_all_btn_.contains(ev.x, ev.y) && !chapters_.empty()) {
                if (!app_.platform().ensure_network()) {
                    app_.show_toast(app_.i18n().tr("browse.network_error"));
                    return;
                }
                int cnt = 0;
                for (size_t i = 0; i < chapters_.size(); ++i) {
                    if (!chapters_[i].is_downloaded) {
                        app_.downloader().enqueue(manga_, chapters_[i]);
                        ++cnt;
                    }
                }
                app_.show_toast(app_.i18n().tr1("manga.queued_count", std::to_string(cnt)));
                return;
            }
            if (order_btn_.contains(ev.x, ev.y)) {
                ascending_ = !ascending_;
                chapters_ = app_.db().get_chapters(manga_.db_id, ascending_);
                page_ = 0;
                app_.request_render(false);
                return;
            }
            if (prev_btn_.contains(ev.x, ev.y) && page_ > 0) { --page_; app_.request_render(false); return; }
            if (next_btn_.contains(ev.x, ev.y) && page_ + 1 < total_pages) { ++page_; app_.request_render(false); return; }

            for (size_t i = 0; i < dl_rects_.size(); ++i) {
                if (dl_rects_[i].first.contains(ev.x, ev.y)) {
                    const Chapter& ch_item = chapters_[static_cast<size_t>(dl_rects_[i].second)];
                    if (!ch_item.is_downloaded) {
                        if (!app_.platform().ensure_network()) {
                            app_.show_toast(app_.i18n().tr("browse.network_error"));
                            return;
                        }
                        app_.downloader().enqueue(manga_, ch_item);
                        app_.request_render(false);
                    }
                    return;
                }
            }
            for (size_t i = 0; i < ch_rects_.size(); ++i) {
                if (ch_rects_[i].first.contains(ev.x, ev.y)) {
                    open_chapter(chapters_[static_cast<size_t>(ch_rects_[i].second)]);
                    return;
                }
            }
        }
    }

private:
    App& app_;
    Manga manga_;
    std::vector<Chapter> chapters_;
    ReadingProgress progress_;
    bool has_progress_ = false;
    bool fetched_ = false;
    bool loading_ = false;
    bool ascending_ = false;
    int page_ = 0;

    Rect back_btn_, lib_btn_, read_btn_, bm_btn_, dl_all_btn_, order_btn_, prev_btn_, next_btn_;
    std::vector<std::pair<Rect, int>> ch_rects_;
    std::vector<std::pair<Rect, int>> dl_rects_;
};

} // namespace

std::unique_ptr<Screen> make_manga_screen(App& app, const Manga& manga) {
    return std::unique_ptr<Screen>(new MangaScreen(app, manga));
}

} // namespace pm
