#include "ui/app.hpp"
#include "ui/theme.hpp"

#include <algorithm>

namespace pm {

namespace {

class BookmarksScreen : public Screen {
public:
    BookmarksScreen(App& app, int64_t manga_db_id, const std::string& manga_title)
        : app_(app), manga_db_id_(manga_db_id), manga_title_(manga_title) {}

    int active_tab() const override { return manga_db_id_ > 0 ? -1 : 2; }

    void on_show() override {
        items_ = app_.db().get_bookmarks(manga_db_id_);
        int per_page = 8;
        int total_pages = std::max(1, static_cast<int>((items_.size() + per_page - 1) / per_page));
        if (page_ >= total_pages) page_ = total_pages - 1;
    }

    void render(Canvas& c) override {
        c.clear(theme::WHITE);
        std::string title = manga_db_id_ > 0
            ? app_.i18n().tr1("bookmarks.title_manga", manga_title_)
            : app_.i18n().tr("bookmarks.title");
        c.draw_header(title, manga_db_id_ > 0, &back_btn_);

        open_rects_.clear();
        del_rects_.clear();

        int top_y = theme::HEADER_H + 12;
        int bot_y = c.height() - theme::NAVBAR_H - 56;
        int per_page = 8;
        int total_pages = std::max(1, static_cast<int>((items_.size() + per_page - 1) / per_page));

        if (items_.empty()) {
            c.draw_text_center(Rect{0, top_y, c.width(), 160},
                               app_.i18n().tr("bookmarks.empty"), theme::FONT_BODY, theme::DARK_GRAY);
        } else {
            int row_h = (bot_y - top_y) / per_page;
            int start = page_ * per_page;
            for (int i = 0; i < per_page; ++i) {
                int idx = start + i;
                if (idx >= static_cast<int>(items_.size())) break;
                const Bookmark& bm = items_[static_cast<size_t>(idx)];
                int ry = top_y + i * row_h;
                Rect rr{theme::PAD, ry + 4, c.width() - theme::PAD * 2 - 122, row_h - 8};
                Rect dr{rr.x + rr.w + 8, ry + 8, 114, row_h - 16};
                open_rects_.push_back(std::make_pair(rr, idx));
                del_rects_.push_back(std::make_pair(dr, idx));

                c.stroke_rect(rr.x, rr.y, rr.w, rr.h, theme::BLACK, 1);
                c.draw_text(rr.x + 12, rr.y + 10, bm.manga_title, theme::FONT_BODY, theme::BLACK, true, rr.w - 24);
                std::string sub = app_.i18n().tr2("bookmarks.item_info", bm.chapter_number, std::to_string(bm.page_index + 1));
                if (!bm.chapter_title.empty()) sub += " — " + bm.chapter_title;
                c.draw_text(rr.x + 12, rr.y + 38, sub, theme::FONT_SMALL, theme::DARK_GRAY, false, rr.w - 24);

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
        int per_page = 8;
        int total_pages = std::max(1, static_cast<int>((items_.size() + per_page - 1) / per_page));
        if (ev.type == InputType::KeyPress) {
            if (ev.key == Key::Back) app_.pop_screen();
            else if (ev.key == Key::NextPage && page_ + 1 < total_pages) { ++page_; app_.request_render(false); }
            else if (ev.key == Key::PrevPage && page_ > 0) { --page_; app_.request_render(false); }
            return;
        }
        if (ev.type == InputType::Tap) {
            if (manga_db_id_ > 0 && back_btn_.contains(ev.x, ev.y)) { app_.pop_screen(); return; }
            if (prev_btn_.contains(ev.x, ev.y) && page_ > 0) { --page_; app_.request_render(false); return; }
            if (next_btn_.contains(ev.x, ev.y) && page_ + 1 < total_pages) { ++page_; app_.request_render(false); return; }

            for (size_t i = 0; i < del_rects_.size(); ++i) {
                if (del_rects_[i].first.contains(ev.x, ev.y)) {
                    app_.db().remove_bookmark(items_[static_cast<size_t>(del_rects_[i].second)].id);
                    on_show();
                    app_.request_render(false);
                    return;
                }
            }
            for (size_t i = 0; i < open_rects_.size(); ++i) {
                if (open_rects_[i].first.contains(ev.x, ev.y)) {
                    const Bookmark& bm = items_[static_cast<size_t>(open_rects_[i].second)];
                    Manga m;
                    if (!app_.db().get_manga(bm.manga_db_id, m)) return;
                    std::vector<Chapter> asc = app_.db().get_chapters(bm.manga_db_id, true);
                    int idx = 0;
                    for (size_t k = 0; k < asc.size(); ++k) {
                        if (asc[k].db_id == bm.chapter_db_id) { idx = static_cast<int>(k); break; }
                    }
                    if (!asc.empty()) {
                        app_.push_screen(make_reader_screen(app_, m, asc, idx, bm.page_index));
                    }
                    return;
                }
            }
        }
    }

private:
    App& app_;
    int64_t manga_db_id_ = 0;
    std::string manga_title_;
    std::vector<Bookmark> items_;
    int page_ = 0;
    Rect back_btn_, prev_btn_, next_btn_;
    std::vector<std::pair<Rect, int>> open_rects_;
    std::vector<std::pair<Rect, int>> del_rects_;
};

} // namespace

std::unique_ptr<Screen> make_bookmarks_screen(App& app, int64_t manga_db_id,
                                              const std::string& manga_title) {
    return std::unique_ptr<Screen>(new BookmarksScreen(app, manga_db_id, manga_title));
}

} // namespace pm
