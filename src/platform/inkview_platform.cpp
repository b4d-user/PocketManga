#include "platform/platform.hpp"
#include "core/fs_util.hpp"
#include "core/log.hpp"

#include <inkview.h>
#include <resolv.h>
#include <cmath>
#include <cstdio>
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

    bool is_network_connected() const override {
        int q = QueryNetwork();
        NET_STATE st = GetNetState();
        if (st == DISCONNECTED) return false;
        return ((q & NET_CONNECTED) != 0) || (st == CONNECTED);
    }

    void keep_network_alive() override {
        if (is_network_connected()) {
            NetMgrPing();
        }
    }

    bool ensure_network(bool force_reconnect = false) override {
        if (!force_reconnect && is_network_connected()) {
            NetMgrPing();
            return true;
        }

        int q_before = QueryNetwork();
        int st_before = static_cast<int>(GetNetState());
        int mgr_before = NetMgrStatus();
        log::info("net", "ensure_network(force=" + std::string(force_reconnect ? "1" : "0") +
                  ") q=" + std::to_string(q_before) +
                  " state=" + std::to_string(st_before) +
                  " mgr=" + std::to_string(mgr_before));

        if (mgr_before != 0) {
            int mrc = NetMgr(1);
            log::info("net", "NetMgr(1) rc=" + std::to_string(mrc));
        }
        WiFiPower(1);

        // 1. First try connecting silently to known Wi-Fi networks
        int rc_silent = NetConnectSilent(nullptr);
        log::info("net", "NetConnectSilent(nullptr) rc=" + std::to_string(rc_silent));
        if (rc_silent == NET_OK && is_network_connected()) {
            res_init();
            NetMgrPing();
            log::info("net", "Silent Wi-Fi reconnect succeeded");
            return true;
        }

        // 2. Fallback: open system Wi-Fi connection dialog
        int rc_dialog = NetConnect2(nullptr, 1);
        log::info("net", "NetConnect2(nullptr, 1) rc=" + std::to_string(rc_dialog));

        // Restore fullscreen panel/clip after system dialog closes
        SetPanelType(PANEL_DISABLED);
        SetClip(0, 0, w_, h_);

        bool ok = (rc_dialog == NET_OK) || is_network_connected();
        if (ok) {
            res_init();
            NetMgrPing();
        }
        flush_full();
        log::info("net", std::string("ensure_network result=") + (ok ? "connected" : "failed"));
        return ok;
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
        const char* model = GetDeviceModel();
        const char* sw = GetSoftwareVersion();
        mt_stride_ = detect_mtinfo_stride(sw);
        log::info("inkview", "Screen initialized: " + std::to_string(w_) + "x" + std::to_string(h_) +
                  " model=" + std::string(model ? model : "?") +
                  " sw=" + std::string(sw ? sw : "?") +
                  " mt_stride=" + std::to_string(mt_stride_) +
                  " sizeof_mt=" + std::to_string(sizeof(iv_mtinfo)) +
                  " panelH=" + std::to_string(PanelHeight()) +
                  " panelFBOff=" + std::to_string(PanelHeightFBOffset()) +
                  " panelType=" + std::to_string(GetPanelType()) +
                  (cv ? (" canvas=" + std::to_string(cv->width) + "x" + std::to_string(cv->height) +
                         " depth=" + std::to_string(cv->depth) +
                         " scanline=" + std::to_string(cv->scanline))
                      : " canvas=null"));
    }

    static size_t detect_mtinfo_stride(const char* sw) {
        if (sw) {
            // Find version numbers like "6.10." or "U618.6.8.1234"
            for (const char* p = sw; *p; ++p) {
                int maj = 0, min = 0;
                if (std::sscanf(p, "%d.%d", &maj, &min) == 2 && (maj == 5 || maj == 6 || maj == 7)) {
                    if (maj > 6 || (maj == 6 && min >= 10)) {
                        return 40; // FW >= 6.10 adds tilt_x, tilt_y
                    }
                    return sizeof(iv_mtinfo);
                }
            }
        }
        return sizeof(iv_mtinfo);
    }

    void finish_pinch() {
        if (!pinch_active_) return;
        pinch_active_ = false;
        if (pinch_start_dist_ > 1.0f && cb_) {
            float scale = pinch_last_dist_ / pinch_start_dist_;
            if (scale < 0.92f || scale > 1.08f) {
                InputEvent ev;
                ev.type = InputType::PinchZoom;
                ev.x = pinch_cx_;
                ev.y = pinch_cy_;
                ev.scale = scale;
                cb_(ev);
            }
        }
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
            case IV_KEY_ZOOMIN: return Key::ZoomIn;
            case IV_KEY_ZOOMOUT: return Key::ZoomOut;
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
        if (type == EVT_NET_CONNECTED) {
            res_init();
            log::info("net", "EVT_NET_CONNECTED -> res_init()");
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
            p0_x_ = par1;
            p0_y_ = par2;
            p0_down_ = true;
            if (!pinch_active_) {
                down_x_ = par1;
                down_y_ = par2;
                pointer_down_ = true;
            }
            return 1;
        }
        if (type == EVT_POINTERMOVE) {
            p0_x_ = par1;
            p0_y_ = par2;
            return 1;
        }
        if (type == EVT_MTSYNC) {
            if (par2 >= 2) {
                iv_mtinfo* base = GetTouchInfoI(static_cast<unsigned int>(par1));
                if (base) {
                    const uint8_t* raw = reinterpret_cast<const uint8_t*>(base);
                    const iv_mtinfo* m0 = base;
                    const iv_mtinfo* m1 = reinterpret_cast<const iv_mtinfo*>(raw + mt_stride_);
                    bool m1_ok = m1->active && m1->x >= 0 && m1->x <= w_ && m1->y >= 0 && m1->y <= h_;
                    int x0 = p0_x_;
                    int y0 = p0_y_;
                    bool m0_ok = p0_down_;
                    if (!m0_ok && m0->active && m0->x >= 0 && m0->x <= w_ && m0->y >= 0 && m0->y <= h_) {
                        x0 = m0->x;
                        y0 = m0->y;
                        m0_ok = true;
                    }
                    if (m0_ok && m1_ok) {
                        float dx = static_cast<float>(m1->x - x0);
                        float dy = static_cast<float>(m1->y - y0);
                        float dist = std::hypot(dx, dy);
                        int cx = (x0 + m1->x) / 2;
                        int cy = (y0 + m1->y) / 2;
                        if (!pinch_active_) {
                            if (dist >= 25.0f) {
                                pinch_active_ = true;
                                pointer_down_ = false;
                                pinch_start_dist_ = dist;
                                pinch_last_dist_ = dist;
                                pinch_cx_ = cx;
                                pinch_cy_ = cy;
                            }
                        } else if (dist >= 10.0f) {
                            pinch_last_dist_ = dist;
                            pinch_cx_ = cx;
                            pinch_cy_ = cy;
                        }
                    }
                }
            } else if (par2 == 0) {
                bool was_pinch = pinch_active_;
                if (pinch_active_) {
                    finish_pinch();
                }
                p0_down_ = false;
                pointer_down_ = false;
                return was_pinch ? 1 : 0;
            }
            return pinch_active_ ? 1 : 0;
        }
        if (type == EVT_POINTERCANCEL) {
            if (pinch_active_) finish_pinch();
            pointer_down_ = false;
            p0_down_ = false;
            return 1;
        }
        if (type == EVT_POINTERUP) {
            p0_down_ = false;
            if (pinch_active_) {
                finish_pinch();
                pointer_down_ = false;
                return 1;
            }
            if (pointer_down_) {
                pointer_down_ = false;
                int dx = par1 - down_x_;
                int dy = par2 - down_y_;
                int adx = dx < 0 ? -dx : dx;
                int ady = dy < 0 ? -dy : dy;
                InputEvent ev;
                ev.x = par1;
                ev.y = par2;
                ev.dx = dx;
                ev.dy = dy;
                if (adx > 45 || ady > 45) {
                    if (adx >= ady) {
                        ev.type = (dx < 0) ? InputType::SwipeLeft : InputType::SwipeRight;
                    } else {
                        ev.type = (dy < 0) ? InputType::SwipeUp : InputType::SwipeDown;
                    }
                } else {
                    ev.type = InputType::Tap;
                    ev.x = down_x_;
                    ev.y = down_y_;
                    ev.dx = 0;
                    ev.dy = 0;
                }
                if (cb_) cb_(ev);
                return 1;
            }
            return 0;
        }
        return 0;
    }

    int w_ = 758;
    int h_ = 1024;
    size_t mt_stride_ = sizeof(iv_mtinfo);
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
    bool p0_down_ = false;
    int p0_x_ = 0;
    int p0_y_ = 0;
    bool pinch_active_ = false;
    float pinch_start_dist_ = 0.0f;
    float pinch_last_dist_ = 0.0f;
    int pinch_cx_ = 0;
    int pinch_cy_ = 0;
};

} // namespace

std::unique_ptr<Platform> create_platform() {
    return std::unique_ptr<Platform>(new InkViewPlatform());
}

} // namespace pm
