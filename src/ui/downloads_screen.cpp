#include "ui/app.hpp"
#include "ui/theme.hpp"
#include "core/fs_util.hpp"

#include <algorithm>

namespace pm {

namespace {

class DownloadsScreen : public Screen {
public:
    explicit DownloadsScreen(App& app) : app_(app) {}

    int active_tab() const override { return 3; }

    void on_show() override {
        saved_ = app_.db().get_downloaded_chapters();
    }

    void render(Canvas& c) override {
        c.clear(theme::WHITE);
        c.draw_header(app_.i18n().tr("downloads.title"));

        auto tasks = app_.downloader().snapshot_tasks();
        saved_ = app_.db().get_downloaded_chapters();

        int y = theme::HEADER_H + 12;
        c.draw_text(theme::PAD, y, app_.i18n().tr1("downloads.queue_header", std::to_string(tasks.size())),
                    theme::FONT_BODY, theme::BLACK, true, c.width() - 200);
        cancel_btn_ = Rect{c.width() - theme::PAD - 160, y - 4, 160, 36};
        c.draw_button(cancel_btn_, app_.i18n().tr("downloads.cancel_all"), false, !tasks.empty(), theme::FONT_SMALL);
        y += 42;

        if (tasks.empty()) {
            c.draw_text(theme::PAD, y, app_.i18n().tr("downloads.empty_queue"),
                        theme::FONT_SMALL, theme::DARK_GRAY);
            y += 38;
        } else {
            int show = std::min<int>(4, static_cast<int>(tasks.size()));
            for (int i = 0; i < show; ++i) {
                const DownloadTask& t = tasks[tasks.size() - 1 - static_cast<size_t>(i)];
                Rect r{theme::PAD, y, c.width() - theme::PAD * 2, 54};
                c.stroke_rect(r.x, r.y, r.w, r.h, theme::LIGHT_GRAY, 1);
                c.draw_text(r.x + 10, r.y + 6, t.manga_title + " — Ch. " + t.chapter_number,
                            theme::FONT_SMALL, theme::BLACK, true, r.w - 20);
                std::string st;
                if (t.status == DownloadStatus::Pending) st = app_.i18n().tr("downloads.status_pending");
                else if (t.status == DownloadStatus::Running)
                    st = app_.i18n().tr2("downloads.status_running", std::to_string(t.done_pages), std::to_string(t.total_pages));
                else if (t.status == DownloadStatus::Completed) st = app_.i18n().tr("downloads.status_done");
                else if (t.status == DownloadStatus::Cancelled) st = app_.i18n().tr("downloads.status_cancelled");
                else st = app_.i18n().tr1("downloads.status_failed", t.error_msg);
                c.draw_text(r.x + 10, r.y + 28, st, theme::FONT_TINY, theme::DARK_GRAY, false, r.w - 200);
                if (t.status == DownloadStatus::Running && t.total_pages > 0) {
                    c.draw_progress_bar(Rect{r.x + r.w - 170, r.y + 28, 158, 16},
                                        static_cast<float>(t.done_pages) / t.total_pages);
                }
                y += 60;
            }
        }

        // Saved chapters
        y += 8;
        c.draw_hline(theme::PAD, y, c.width() - theme::PAD * 2, theme::BLACK, 2);
        y += 10;
        c.draw_text(theme::PAD, y, app_.i18n().tr1("downloads.saved_header", std::to_string(saved_.size())),
                    theme::FONT_BODY, theme::BLACK, true);
        y += 34;

        del_rects_.clear();
        int bot_y = c.height() - theme::NAVBAR_H - 54;
        int avail_h = bot_y - y;
        int per_page = std::max(1, avail_h / 58);
        int total_pages = std::max(1, static_cast<int>((saved_.size() + per_page - 1) / per_page));
        if (page_ >= total_pages) page_ = total_pages - 1;

        if (saved_.empty()) {
            c.draw_text(theme::PAD, y + 12, app_.i18n().tr("downloads.empty_saved"),
                        theme::FONT_SMALL, theme::DARK_GRAY);
        } else {
            int start = page_ * per_page;
            for (int i = 0; i < per_page; ++i) {
                int idx = start + i;
                if (idx >= static_cast<int>(saved_.size())) break;
                const Chapter& ch = saved_[static_cast<size_t>(idx)];
                int ry = y + i * 58;
                Rect rr{theme::PAD, ry, c.width() - theme::PAD * 2 - 122, 50};
                Rect dr{rr.x + rr.w + 8, ry + 4, 114, 42};
                del_rects_.push_back(std::make_pair(dr, idx));

                c.stroke_rect(rr.x, rr.y, rr.w, rr.h, theme::LIGHT_GRAY, 1);
                c.draw_text(rr.x + 10, rr.y + 6, ch.title + " — Ch. " + ch.number,
                            theme::FONT_SMALL, theme::BLACK, true, rr.w - 20);
                int64_t fsz = fs::file_size(ch.local_cbz_path);
                std::string sz_str = (fsz > 0) ? (std::to_string(fsz / 1024) + " KB") : "CBZ";
                c.draw_text(rr.x + 10, rr.y + 28, sz_str, theme::FONT_TINY, theme::MID_GRAY);
                c.draw_button(dr, app_.i18n().tr("common.delete"), false, true, theme::FONT_SMALL);
            }
        }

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
        if (ev.type == InputType::KeyPress && ev.key == Key::Back) {
            app_.pop_screen();
            return;
        }
        if (ev.type == InputType::Tap) {
            if (cancel_btn_.contains(ev.x, ev.y)) {
                app_.downloader().cancel_all();
                return;
            }
            if (prev_btn_.contains(ev.x, ev.y) && page_ > 0) { --page_; app_.request_render(false); return; }
            if (next_btn_.contains(ev.x, ev.y)) { ++page_; app_.request_render(false); return; }
            for (size_t i = 0; i < del_rects_.size(); ++i) {
                if (del_rects_[i].first.contains(ev.x, ev.y)) {
                    app_.downloader().delete_downloaded_chapter(
                        saved_[static_cast<size_t>(del_rects_[i].second)].db_id);
                    saved_ = app_.db().get_downloaded_chapters();
                    app_.show_toast(app_.i18n().tr("downloads.deleted"));
                    return;
                }
            }
        }
    }

private:
    App& app_;
    std::vector<Chapter> saved_;
    int page_ = 0;
    Rect cancel_btn_, prev_btn_, next_btn_;
    std::vector<std::pair<Rect, int>> del_rects_;
};

} // namespace

std::unique_ptr<Screen> make_downloads_screen(App& app) {
    return std::unique_ptr<Screen>(new DownloadsScreen(app));
}

} // namespace pm
