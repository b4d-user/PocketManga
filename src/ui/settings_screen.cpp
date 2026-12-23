#include "ui/app.hpp"
#include "ui/theme.hpp"
#include "core/fs_util.hpp"

namespace pm {

namespace {

class SettingsScreen : public Screen {
public:
    explicit SettingsScreen(App& app) : app_(app) {}

    int active_tab() const override { return 4; }

    void render(Canvas& c) override {
        c.clear(theme::WHITE);
        c.draw_header(app_.i18n().tr("settings.title"));

        rows_.clear();
        int y = theme::HEADER_H + 16;
        int rh = 62;
        int gap = 8;

        auto add_row = [&](int id, const std::string& label, const std::string& val, bool enabled = true) {
            Rect r{theme::PAD, y, c.width() - theme::PAD * 2, rh};
            rows_.push_back(std::make_pair(r, id));
            c.fill_rect(r.x, r.y, r.w, r.h, theme::WHITE);
            c.stroke_rect(r.x, r.y, r.w, r.h, enabled ? theme::BLACK : theme::LIGHT_GRAY, 1);
            c.draw_text(r.x + 14, r.y + 18, label, theme::FONT_BODY,
                        enabled ? theme::BLACK : theme::MID_GRAY, true, r.w - 280);
            Rect vr{r.x + r.w - 260, r.y + 9, 246, rh - 18};
            c.draw_button(vr, val, false, enabled, theme::FONT_SMALL);
            y += rh + gap;
        };

        const AppConfig& cfg = app_.config();
        add_row(1, app_.i18n().tr("settings.language"), app_.i18n().current_name());

        bool has_sd = app_.platform().has_sd_card();
        std::string st_val = has_sd
            ? app_.i18n().tr(cfg.use_sd_card ? "settings.storage_sd" : "settings.storage_internal")
            : app_.i18n().tr("settings.storage_sd_unavail");
        add_row(2, app_.i18n().tr("settings.storage"), st_val, has_sd);

        add_row(3, app_.i18n().tr("settings.full_update_every"), std::to_string(cfg.full_update_every));
        add_row(4, app_.i18n().tr("settings.reading_dir"),
                app_.i18n().tr(cfg.reading_dir == ReadingDirection::RTL ? "reader.dir_rtl" : "reader.dir_ltr"));

        const char* fit_key = "reader.fit_screen";
        if (cfg.fit_mode == FitMode::FitWidth) fit_key = "reader.fit_width";
        else if (cfg.fit_mode == FitMode::SplitSpread) fit_key = "reader.split_spread";
        else if (cfg.fit_mode == FitMode::Webtoon) fit_key = "reader.webtoon";
        add_row(5, app_.i18n().tr("settings.fit_mode"), app_.i18n().tr(fit_key));

        add_row(6, app_.i18n().tr("settings.auto_crop"), app_.i18n().tr(cfg.auto_crop ? "common.on" : "common.off"));
        add_row(7, app_.i18n().tr("settings.dither"), app_.i18n().tr(cfg.dither_16 ? "common.on" : "common.off"));
        add_row(8, app_.i18n().tr("settings.compress_dl"), app_.i18n().tr(cfg.compress_on_download ? "common.on" : "common.off"));
        add_row(9, app_.i18n().tr("settings.mangadex_lang"), cfg.mangadex_lang);
        add_row(10, app_.i18n().tr("settings.data_saver"), app_.i18n().tr(cfg.mangadex_data_saver ? "common.on" : "common.off"));
        add_row(11, app_.i18n().tr("settings.reload_ext"),
                std::to_string(app_.ext().list_extensions().size()));

        y += 8;
        c.draw_text(theme::PAD, y, app_.i18n().tr1("settings.about_dirs", app_.data_dir()),
                    theme::FONT_TINY, theme::DARK_GRAY, false, c.width() - theme::PAD * 2);
        c.draw_text(theme::PAD, y + 20, app_.i18n().tr("settings.locales_hint"),
                    theme::FONT_TINY, theme::MID_GRAY, false, c.width() - theme::PAD * 2);
    }

    void on_event(const InputEvent& ev) override {
        if (ev.type == InputType::KeyPress && ev.key == Key::Back) {
            app_.pop_screen();
            return;
        }
        if (ev.type == InputType::Tap) {
            for (size_t i = 0; i < rows_.size(); ++i) {
                if (rows_[i].first.contains(ev.x, ev.y)) {
                    handle_row(rows_[i].second);
                    return;
                }
            }
        }
    }

private:
    void handle_row(int id) {
        AppConfig& cfg = app_.config();
        if (id == 1) {
            // Cycle through all discovered locales/*.json
            auto& avail = app_.i18n().available();
            if (!avail.empty()) {
                size_t cur = 0;
                for (size_t i = 0; i < avail.size(); ++i) {
                    if (avail[i].code == app_.i18n().current_code()) { cur = i; break; }
                }
                size_t next = (cur + 1) % avail.size();
                app_.reload_locale(avail[next].code);
            }
            return;
        }
        if (id == 2 && app_.platform().has_sd_card()) {
            cfg.use_sd_card = !cfg.use_sd_card;
        } else if (id == 3) {
            if (cfg.full_update_every == 1) cfg.full_update_every = 4;
            else if (cfg.full_update_every == 4) cfg.full_update_every = 6;
            else if (cfg.full_update_every == 6) cfg.full_update_every = 8;
            else if (cfg.full_update_every == 8) cfg.full_update_every = 12;
            else cfg.full_update_every = 1;
        } else if (id == 4) {
            cfg.reading_dir = (cfg.reading_dir == ReadingDirection::RTL)
                ? ReadingDirection::LTR : ReadingDirection::RTL;
        } else if (id == 5) {
            cfg.fit_mode = static_cast<FitMode>((static_cast<int>(cfg.fit_mode) + 1) % 4);
        } else if (id == 6) {
            cfg.auto_crop = !cfg.auto_crop;
        } else if (id == 7) {
            cfg.dither_16 = !cfg.dither_16;
        } else if (id == 8) {
            cfg.compress_on_download = !cfg.compress_on_download;
        } else if (id == 9) {
            if (cfg.mangadex_lang == "ru") cfg.mangadex_lang = "en";
            else if (cfg.mangadex_lang == "en") cfg.mangadex_lang = "all";
            else cfg.mangadex_lang = "ru";
        } else if (id == 10) {
            cfg.mangadex_data_saver = !cfg.mangadex_data_saver;
        } else if (id == 11) {
            size_t cnt = app_.ext().load_all(fs::join(app_.data_dir(), "extensions"));
            app_.show_toast(app_.i18n().tr1("settings.ext_reloaded", std::to_string(cnt)));
            return;
        }
        app_.save_settings();
        app_.show_toast(app_.i18n().tr("settings.saved"));
    }

    App& app_;
    std::vector<std::pair<Rect, int>> rows_;
};

} // namespace

std::unique_ptr<Screen> make_settings_screen(App& app) {
    return std::unique_ptr<Screen>(new SettingsScreen(app));
}

} // namespace pm
