#include "ui/app.hpp"
#include "ui/theme.hpp"

#include <algorithm>

namespace pm {

namespace {

class LibraryScreen : public Screen {
public:
    explicit LibraryScreen(App& app) : app_(app) {}

    void on_show() override {
        reload();
    }

    int active_tab() const override { return 0; }

    void reload() {
        items_ = app_.db().get_library_manga(only_downloaded_);
        int per_page = 6; // 3x2 grid (portrait covers ~2:3)
        int pages = std::max(1, static_cast<int>((items_.size() + per_page - 1) / per_page));
        if (page_ >= pages) page_ = pages - 1;
        if (page_ < 0) page_ = 0;
    }

    void render(Canvas& c) override {
        c.clear(theme::WHITE);
        c.draw_header(app_.i18n().tr("library.title"));

        // Filter bar
        int fy = theme::HEADER_H + 10;
        filter_all_ = Rect{theme::PAD, fy, 150, 42};
        filter_dl_ = Rect{theme::PAD + 162, fy, 180, 42};
        c.draw_button(filter_all_, app_.i18n().tr("library.filter_all"), !only_downloaded_);
        c.draw_button(filter_dl_, app_.i18n().tr("library.filter_downloaded"), only_downloaded_);

        card_rects_.clear();
        int per_page = 6;
        int total_pages = std::max(1, static_cast<int>((items_.size() + per_page - 1) / per_page));

        int top_y = fy + 56;
        int bot_y = c.height() - theme::NAVBAR_H - 58;
        int avail_h = bot_y - top_y;

        if (items_.empty()) {
            c.draw_text_wrapped(theme::PAD + 20, top_y + 80, c.width() - theme::PAD * 2 - 40, 200,
                                app_.i18n().tr("library.empty"), theme::FONT_BODY, theme::DARK_GRAY);
        } else {
            int cols = 3, rows = 2;
            int gap = 18;
            int cw = (c.width() - theme::PAD * 2 - gap * (cols - 1)) / cols;
            int ch = (avail_h - gap * (rows - 1)) / rows;
            int start = page_ * per_page;

            for (int r = 0; r < rows; ++r) {
                for (int col = 0; col < cols; ++col) {
                    int idx = start + r * cols + col;
                    if (idx >= static_cast<int>(items_.size())) break;
                    const Manga& m = items_[static_cast<size_t>(idx)];
                    int x = theme::PAD + col * (cw + gap);
                    int y = top_y + r * (ch + gap);
                    Rect cr{x, y, cw, ch};
                    card_rects_.push_back(std::make_pair(cr, idx));

                    int img_h = ch - 52;
                    c.fill_rect(x, y, cw, img_h, theme::PALE_GRAY);
                    const GrayImage* cov = app_.get_cover(m.source_id, m.remote_id, m.cover_url, cw, img_h);
                    if (cov) {
                        c.blit_gray_cover(*cov, x, y, cw, img_h);
                    } else {
                        c.draw_text_center(Rect{x, y, cw, img_h}, m.source_id, theme::FONT_SMALL, theme::MID_GRAY);
                    }
                    c.stroke_rect(x, y, cw, img_h, theme::BLACK, 2);

                    // Progress/unread badge
                    if (!m.last_chapter_num.empty()) {
                        std::string b = app_.i18n().tr1("library.continue_badge", m.last_chapter_num);
                        int bw = std::min(cw - 8, c.measure_text(b, theme::FONT_TINY, true) + 12);
                        c.fill_rect(x + 4, y + 4, bw, 22, theme::BLACK);
                        c.draw_text_center(Rect{x + 4, y + 4, bw, 22}, b, theme::FONT_TINY, theme::WHITE, true);
                    } else if (m.unread_count > 0) {
                        std::string b = std::to_string(m.unread_count);
                        int bw = std::max(28, c.measure_text(b, theme::FONT_TINY, true) + 12);
                        c.fill_rect(x + 4, y + 4, bw, 22, theme::BLACK);
                        c.draw_text_center(Rect{x + 4, y + 4, bw, 22}, b, theme::FONT_TINY, theme::WHITE, true);
                    }

                    // Downloaded count badge (bottom-right of cover)
                    if (m.downloaded_count > 0) {
                        std::string db = "CBZ:" + std::to_string(m.downloaded_count);
                        int bw = std::min(cw - 8, c.measure_text(db, theme::FONT_TINY, true) + 10);
                        c.fill_rect(x + cw - bw - 4, y + img_h - 26, bw, 22, theme::WHITE);
                        c.stroke_rect(x + cw - bw - 4, y + img_h - 26, bw, 22, theme::BLACK, 1);
                        c.draw_text_center(Rect{x + cw - bw - 4, y + img_h - 26, bw, 22}, db, theme::FONT_TINY, theme::BLACK, true);
                    }

                    c.draw_text(x + 2, y + img_h + 6, m.title, theme::FONT_SMALL, theme::BLACK, true, cw - 4);
                    std::string sub = m.source_id;
                    if (m.chapter_count > 0) {
                        sub += " • " + app_.i18n().tr1("library.chapters_count", std::to_string(m.chapter_count));
                    }
                    c.draw_text(x + 2, y + img_h + 26, sub, theme::FONT_TINY, theme::DARK_GRAY, false, cw - 4);
                }
            }
        }

        // Pagination footer
        int py = c.height() - theme::NAVBAR_H - 50;
        prev_btn_ = Rect{theme::PAD, py, 120, 42};
        next_btn_ = Rect{c.width() - theme::PAD - 120, py, 120, 42};
        c.draw_button(prev_btn_, app_.i18n().tr("common.prev"), false, page_ > 0);
        c.draw_button(next_btn_, app_.i18n().tr("common.next"), false, page_ + 1 < total_pages);
        std::string pinfo = app_.i18n().tr2("common.page_of", std::to_string(page_ + 1), std::to_string(total_pages));
        c.draw_text_center(Rect{prev_btn_.x + prev_btn_.w, py, next_btn_.x - (prev_btn_.x + prev_btn_.w), 42},
                           pinfo, theme::FONT_BODY, theme::BLACK, false);
    }

    void on_event(const InputEvent& ev) override {
        int per_page = 6;
        int total_pages = std::max(1, static_cast<int>((items_.size() + per_page - 1) / per_page));
        if (ev.type == InputType::KeyPress) {
            if ((ev.key == Key::NextPage || ev.key == Key::Right) && page_ + 1 < total_pages) {
                ++page_;
                app_.request_render(false);
            } else if ((ev.key == Key::PrevPage || ev.key == Key::Left) && page_ > 0) {
                --page_;
                app_.request_render(false);
            } else if (ev.key == Key::Back) {
                app_.pop_screen();
            }
            return;
        }
        if (ev.type == InputType::Tap) {
            if (filter_all_.contains(ev.x, ev.y)) {
                only_downloaded_ = false;
                page_ = 0;
                reload();
                app_.request_render(false);
                return;
            }
            if (filter_dl_.contains(ev.x, ev.y)) {
                only_downloaded_ = true;
                page_ = 0;
                reload();
                app_.request_render(false);
                return;
            }
            if (prev_btn_.contains(ev.x, ev.y) && page_ > 0) {
                --page_;
                app_.request_render(false);
                return;
            }
            if (next_btn_.contains(ev.x, ev.y) && page_ + 1 < total_pages) {
                ++page_;
                app_.request_render(false);
                return;
            }
            for (size_t i = 0; i < card_rects_.size(); ++i) {
                if (card_rects_[i].first.contains(ev.x, ev.y)) {
                    const Manga& m = items_[static_cast<size_t>(card_rects_[i].second)];
                    app_.push_screen(make_manga_screen(app_, m));
                    return;
                }
            }
        }
    }

private:
    App& app_;
    std::vector<Manga> items_;
    bool only_downloaded_ = false;
    int page_ = 0;
    Rect filter_all_, filter_dl_, prev_btn_, next_btn_;
    std::vector<std::pair<Rect, int>> card_rects_;
};

} // namespace

std::unique_ptr<Screen> make_library_screen(App& app) {
    return std::unique_ptr<Screen>(new LibraryScreen(app));
}

} // namespace pm
