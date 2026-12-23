#include "platform/platform.hpp"
#include "core/fs_util.hpp"
#include "core/log.hpp"

#include <inkview.h>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

namespace pm {

namespace {

class InkViewPlatform* g_inst = nullptr;

class InkViewPlatform : public Platform {
public:
    InkViewPlatform() {
        data_dir_ = "/mnt/ext1/PocketManga";
        sd_dir_ = "/mnt/ext2/PocketManga";
    }

    ~InkViewPlatform() override {
        if (bmp_mem_) {
            std::free(bmp_mem_);
            bmp_mem_ = nullptr;
            bmp_ = nullptr;
        }
    }

    int width() const override { return w_; }
    int height() const override { return h_; }
    uint8_t* framebuffer() override { return bmp_ ? bmp_->data : nullptr; }

    void ensure_fullscreen_panel() {
        if (GetPanelType() != PANEL_DISABLED) {
            SetPanelType(PANEL_DISABLED);
        }
        SetClip(0, 0, w_, h_);
    }

    void flush_full() override {
        if (!bmp_) return;
        ensure_fullscreen_panel();
        DrawBitmap(0, 0, bmp_);
        FullUpdate();
    }

    void flush_soft() override {
        if (!bmp_) return;
        ensure_fullscreen_panel();
        DrawBitmap(0, 0, bmp_);
        SoftUpdate();
    }

    void flush_partial(int x, int y, int w, int h) override {
        if (!bmp_) return;
        if (x < 0) { w += x; x = 0; }
        if (y < 0) { h += y; y = 0; }
        if (x + w > w_) w = w_ - x;
        if (y + h > h_) h = h_ - y;
        if (w <= 0 || h <= 0) return;
        ensure_fullscreen_panel();
        DrawBitmapArea(x, y, bmp_, x, y, w, h);
        PartialUpdate(x, y, w, h);
    }

    void open_keyboard(const std::string& title,
                       const std::string& initial,
                       KeyboardCallback cb) override {
        kb_cb_ = cb;
        kb_buf_.assign(512, '\0');
        size_t copy_len = initial.size() < 511 ? initial.size() : 511;
        std::memcpy(&kb_buf_[0], initial.data(), copy_len);
        OpenKeyboard(title.c_str(), &kb_buf_[0], 511, 0, kb_trampoline);
    }

    bool ensure_network() override {
        if (QueryNetwork() != 0) return true;
        int rc = NetConnect2(nullptr, 1);
        return rc == 0 || QueryNetwork() != 0;
    }

    std::string data_dir() const override { return data_dir_; }
    std::string sd_dir() const override { return sd_dir_; }

    bool has_sd_card() const override {
        return fs::is_dir("/mnt/ext2");
    }

    void request_redraw(bool full) override {
        if (full) flush_full();
        else flush_soft();
    }

    void quit() override {
        CloseApp();
    }

    int run(EventCallback cb) override {
        cb_ = cb;
        g_inst = this;
        InkViewMain(event_trampoline);
        g_inst = nullptr;
        return 0;
    }

private:
    void init_framebuffer() {
        w_ = ScreenWidth();
        h_ = ScreenHeight();
        if (w_ <= 0) w_ = 758;
        if (h_ <= 0) h_ = 1024;
        size_t sz = static_cast<size_t>(w_) * static_cast<size_t>(h_);
        bmp_mem_ = static_cast<uint8_t*>(std::malloc(sizeof(ibitmap) + sz));
        bmp_ = reinterpret_cast<ibitmap*>(bmp_mem_);
        bmp_->width = static_cast<unsigned short>(w_);
        bmp_->height = static_cast<unsigned short>(h_);
        bmp_->depth = 8;
        bmp_->scanline = static_cast<unsigned short>(w_);
        std::memset(bmp_->data, 255, sz);
        SetClip(0, 0, w_, h_);
        icanvas* cv = GetCanvas();
        log::info("inkview", "Screen initialized: " + std::to_string(w_) + "x" + std::to_string(h_) +
                  " panelH=" + std::to_string(PanelHeight()) +
                  " panelFBOff=" + std::to_string(PanelHeightFBOffset()) +
                  " panelType=" + std::to_string(GetPanelType()) +
                  (cv ? (" canvas=" + std::to_string(cv->width) + "x" + std::to_string(cv->height) +
                         " depth=" + std::to_string(cv->depth) +
                         " scanline=" + std::to_string(cv->scanline))
                      : " canvas=null"));
    }

    static Key map_key(int par1) {
        switch (par1) {
            case IV_KEY_OK: return Key::Ok;
            case IV_KEY_BACK: return Key::Back;
            case IV_KEY_UP: return Key::Up;
            case IV_KEY_DOWN: return Key::Down;
            case IV_KEY_LEFT: return Key::Left;
            case IV_KEY_RIGHT: return Key::Right;
            case IV_KEY_PREV:
            case IV_KEY_PREV2: return Key::PrevPage;
            case IV_KEY_NEXT:
            case IV_KEY_NEXT2: return Key::NextPage;
            case IV_KEY_MENU: return Key::Menu;
            default: return Key::None;
        }
    }

    static void kb_trampoline(char* text) {
        if (!g_inst) return;
        SetPanelType(PANEL_DISABLED);
        SetClip(0, 0, g_inst->w_, g_inst->h_);
        KeyboardCallback cb = g_inst->kb_cb_;
        g_inst->kb_cb_ = nullptr;
        if (cb) {
            if (text) cb(std::string(text), true);
            else cb(std::string(), false);
        }
    }

    static void poll_trampoline() {
        if (!g_inst) return;
        if (g_inst->cb_) {
            InputEvent ev;
            ev.type = InputType::Tick;
            g_inst->cb_(ev);
        }
        SetHardTimer("pm_poll", poll_trampoline, 150);
    }

    static int event_trampoline(int type, int par1, int par2) {
        if (!g_inst) return 0;
        return g_inst->handle_event(type, par1, par2);
    }

    int handle_event(int type, int par1, int par2) {
        if (type == EVT_INIT) {
            SetPanelType(PANEL_DISABLED);
            init_framebuffer();
            if (cb_) {
                InputEvent ev;
                ev.type = InputType::Init;
                cb_(ev);
            }
            SetHardTimer("pm_poll", poll_trampoline, 150);
            return 0;
        }
        if (type == EVT_SHOW) {
            SetPanelType(PANEL_DISABLED);
            SetClip(0, 0, w_, h_);
            flush_full();
            return 0;
        }
        if (type == EVT_EXIT) {
            ClearTimer(poll_trampoline);
            if (cb_) {
                InputEvent ev;
                ev.type = InputType::Exit;
                cb_(ev);
            }
            return 0;
        }
        if (type == EVT_KEYDOWN) {
            Key k = map_key(par1);
            if (k != Key::None && cb_) {
                InputEvent ev;
                ev.type = InputType::KeyPress;
                ev.key = k;
                cb_(ev);
                return 1;
            }
            return 0;
        }
        if (type == EVT_POINTERDOWN) {
            down_x_ = par1;
            down_y_ = par2;
            pointer_down_ = true;
            return 1;
        }
        if (type == EVT_POINTERUP && pointer_down_) {
            pointer_down_ = false;
            int dx = par1 - down_x_;
            int dy = par2 - down_y_;
            int adx = dx < 0 ? -dx : dx;
            int ady = dy < 0 ? -dy : dy;
            InputEvent ev;
            ev.x = par1;
            ev.y = par2;
            if (adx > 60 || ady > 60) {
                if (adx >= ady) {
                    ev.type = (dx < 0) ? InputType::SwipeLeft : InputType::SwipeRight;
                } else {
                    ev.type = (dy < 0) ? InputType::SwipeUp : InputType::SwipeDown;
                }
            } else {
                ev.type = InputType::Tap;
                ev.x = down_x_;
                ev.y = down_y_;
            }
            if (cb_) cb_(ev);
            return 1;
        }
        return 0;
    }

    int w_ = 758;
    int h_ = 1024;
    uint8_t* bmp_mem_ = nullptr;
    ibitmap* bmp_ = nullptr;
    std::string data_dir_;
    std::string sd_dir_;
    EventCallback cb_;
    KeyboardCallback kb_cb_;
    std::vector<char> kb_buf_;
    bool pointer_down_ = false;
    int down_x_ = 0;
    int down_y_ = 0;
};

} // namespace

std::unique_ptr<Platform> create_platform() {
    return std::unique_ptr<Platform>(new InkViewPlatform());
}

} // namespace pm
