#include "ui/app.hpp"
#include "ui/theme.hpp"

#include <algorithm>
#include <thread>

namespace pm {

namespace {

class BrowseScreen : public Screen {
public:
    explicit BrowseScreen(App& app) : app_(app) {}

    void on_show() override {
        sources_ = app_.ext().list_extensions();
        if (!sources_.empty()) {
            bool found = false;
            for (size_t i = 0; i < sources_.size(); ++i) {
                if (sources_[i].id == app_.config().last_source_id) {
                    src_idx_ = static_cast<int>(i);
                    found = true;
                    break;
                }
            }
            if (!found) {
                src_idx_ = 0;
                app_.config().last_source_id = sources_[0].id;
            }
        }
    }

    int active_tab() const override { return 1; }

    void run_search(int page, bool retried = false) {
        if (sources_.empty() || loading_) return;
        if (!app_.platform().ensure_network(retried)) {
            error_ = app_.i18n().tr("browse.network_error");
            app_.request_render(false);
            return;
        }
        loading_ = true;
        error_.clear();
        page_ = page;
        std::string source_id = sources_[static_cast<size_t>(src_idx_)].id;
        std::string q = query_;
        std::string lang = app_.config().mangadex_lang;
        app_.request_render(false);

        std::thread([this, source_id, q, page, lang, retried]() {
            SearchResult res;
            std::string err;
            bool ok = app_.ext().search(source_id, q, page, lang, res, err);
            app_.post_ui([this, ok, res, err, page, retried]() {
                loading_ = false;
                if (ok) {
                    results_ = res.items;
                    has_more_ = res.has_more;
                    error_.clear();
                } else if (!retried && HttpClient::is_network_error(err)) {
                    run_search(page, true);
                    return;
                } else {
                    error_ = app_.i18n().tr1("browse.error_search", err);
                }
                app_.request_render(false);
            });
        }).detach();
    }

    void render(Canvas& c) override {
        c.clear(theme::WHITE);
        c.draw_header(app_.i18n().tr("browse.title"));

        if (sources_.empty()) {
            c.draw_text_wrapped(theme::PAD, theme::HEADER_H + 60, c.width() - theme::PAD * 2, 120,
                                app_.i18n().tr("browse.no_sources"), theme::FONT_BODY, theme::DARK_GRAY);
            return;
        }

        // Source selector row
        int sy = theme::HEADER_H + 10;
        std::string sname = sources_[static_cast<size_t>(src_idx_)].name;
        c.draw_text(theme::PAD, sy + 10, app_.i18n().tr1("browse.source", sname),
                    theme::FONT_BODY, theme::BLACK, true, c.width() - 240);
        src_btn_ = Rect{c.width() - theme::PAD - 200, sy, 200, 42};
        c.draw_button(src_btn_, app_.i18n().tr("browse.next_source"), false, sources_.size() > 1);

        // Search input row
        int qy = sy + 52;
        search_box_ = Rect{theme::PAD, qy, c.width() - theme::PAD * 2 - 140, 46};
        search_btn_ = Rect{search_box_.x + search_box_.w + 10, qy, 130, 46};
        c.fill_rect(search_box_.x, search_box_.y, search_box_.w, search_box_.h, theme::WHITE);
        c.stroke_rect(search_box_.x, search_box_.y, search_box_.w, search_box_.h, theme::BLACK, 2);
        std::string qdisp = query_.empty() ? app_.i18n().tr("browse.search_placeholder") : query_;
        c.draw_text(search_box_.x + 12, search_box_.y + 11, qdisp, theme::FONT_BODY,
                    query_.empty() ? theme::MID_GRAY : theme::BLACK, false, search_box_.w - 24);
        c.draw_button(search_btn_, app_.i18n().tr("browse.search_btn"), true, !loading_);

        int top_y = qy + 58;
        int bot_y = c.height() - theme::NAVBAR_H - 58;
        row_rects_.clear();

        if (loading_) {
            c.draw_text_center(Rect{0, top_y, c.width(), 120},
                               app_.i18n().tr("browse.searching"), theme::FONT_TITLE, theme::BLACK);
        } else if (!error_.empty()) {
            c.draw_text_wrapped(theme::PAD, top_y + 30, c.width() - theme::PAD * 2, 160,
                                error_, theme::FONT_BODY, theme::BLACK);
        } else if (results_.empty()) {
            c.draw_text_wrapped(theme::PAD, top_y + 40, c.width() - theme::PAD * 2, 120,
                                app_.i18n().tr("browse.enter_query"), theme::FONT_BODY, theme::DARK_GRAY);
        } else {
            // Up to 6 items per view as crisp horizontal cards with cover thumbnail
            int avail_h = bot_y - top_y;
            int row_h = avail_h / 6;
            int count = std::min(6, static_cast<int>(results_.size()));
            for (int i = 0; i < count; ++i) {
                const Manga& m = results_[static_cast<size_t>(i)];
                int y = top_y + i * row_h;
                Rect rr{theme::PAD, y + 4, c.width() - theme::PAD * 2, row_h - 8};
                row_rects_.push_back(std::make_pair(rr, i));

                c.fill_rect(rr.x, rr.y, rr.w, rr.h, theme::WHITE);
                c.stroke_rect(rr.x, rr.y, rr.w, rr.h, theme::BLACK, 1);

                int cw = static_cast<int>((rr.h - 8) * 0.7f);
                int ch = rr.h - 8;
                const GrayImage* cov = app_.get_cover(m.source_id, m.remote_id, m.cover_url, cw, ch);
                if (cov) {
                    c.blit_gray_cover(*cov, rr.x + 4, rr.y + 4, cw, ch);
                } else {
                    c.fill_rect(rr.x + 4, rr.y + 4, cw, ch, theme::PALE_GRAY);
                }
                c.stroke_rect(rr.x + 4, rr.y + 4, cw, ch, theme::BLACK, 1);

                int tx = rr.x + cw + 16;
                int tw = rr.w - cw - 28;
                c.draw_text(tx, rr.y + 10, m.title, theme::FONT_BODY, theme::BLACK, true, tw);
                if (!m.alt_title.empty()) {
                    c.draw_text(tx, rr.y + 38, m.alt_title, theme::FONT_SMALL, theme::DARK_GRAY, false, tw);
                }
                std::string meta;
                if (!m.author.empty()) meta += m.author + "  ";
                if (!m.status.empty()) meta += m.status;
                if (!meta.empty()) {
                    c.draw_text(tx, rr.y + 62, meta, theme::FONT_SMALL, theme::MID_GRAY, false, tw);
                }
            }
            // Show next batch button if results > 6 via page indicator
        }

        // Pagination footer
        int py = c.height() - theme::NAVBAR_H - 50;
        prev_btn_ = Rect{theme::PAD, py, 120, 42};
        next_btn_ = Rect{c.width() - theme::PAD - 120, py, 120, 42};
        c.draw_button(prev_btn_, app_.i18n().tr("common.prev"), false, page_ > 1 && !loading_);
        c.draw_button(next_btn_, app_.i18n().tr("common.next"), false, has_more_ && !loading_);
        c.draw_text_center(Rect{prev_btn_.x + prev_btn_.w, py, next_btn_.x - (prev_btn_.x + prev_btn_.w), 42},
                           std::to_string(page_), theme::FONT_BODY, theme::BLACK);
    }

    void on_event(const InputEvent& ev) override {
        if (ev.type == InputType::KeyPress) {
            if (ev.key == Key::Back) app_.pop_screen();
            else if (ev.key == Key::NextPage && has_more_) run_search(page_ + 1);
            else if (ev.key == Key::PrevPage && page_ > 1) run_search(page_ - 1);
            return;
        }
        if (ev.type == InputType::Tap && !sources_.empty()) {
            if (src_btn_.contains(ev.x, ev.y) && sources_.size() > 1) {
                src_idx_ = (src_idx_ + 1) % static_cast<int>(sources_.size());
                app_.config().last_source_id = sources_[static_cast<size_t>(src_idx_)].id;
                app_.save_settings();
                results_.clear();
                error_.clear();
                page_ = 1;
                has_more_ = false;
                app_.request_render(false);
                return;
            }
            if (search_box_.contains(ev.x, ev.y)) {
                app_.platform().open_keyboard(app_.i18n().tr("browse.search_dialog"), query_,
                    [this](const std::string& text, bool accepted) {
                        if (accepted) {
                            query_ = text;
                            run_search(1);
                        } else {
                            app_.request_render(false);
                        }
                    });
                return;
            }
            if (search_btn_.contains(ev.x, ev.y)) {
                run_search(1);
                return;
            }
            if (prev_btn_.contains(ev.x, ev.y) && page_ > 1) {
                run_search(page_ - 1);
                return;
            }
            if (next_btn_.contains(ev.x, ev.y) && has_more_) {
                run_search(page_ + 1);
                return;
            }
            for (size_t i = 0; i < row_rects_.size(); ++i) {
                if (row_rects_[i].first.contains(ev.x, ev.y)) {
                    Manga m = results_[static_cast<size_t>(row_rects_[i].second)];
                    app_.push_screen(make_manga_screen(app_, m));
                    return;
                }
            }
        }
    }

private:
    App& app_;
    std::vector<ExtensionMeta> sources_;
    int src_idx_ = 0;
    std::string query_;
    std::vector<Manga> results_;
    bool loading_ = false;
    bool has_more_ = false;
    int page_ = 1;
    std::string error_;

    Rect src_btn_, search_box_, search_btn_, prev_btn_, next_btn_;
    std::vector<std::pair<Rect, int>> row_rects_;
};

} // namespace

std::unique_ptr<Screen> make_browse_screen(App& app) {
    return std::unique_ptr<Screen>(new BrowseScreen(app));
}

} // namespace pm
