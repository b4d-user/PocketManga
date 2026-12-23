#include "platform/platform.hpp"
#include "core/fs_util.hpp"
#include "core/log.hpp"

#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>

// Avoid X11 macro collisions with pm::Key::None and pm::InputType::KeyPress
static const int PM_X_KEYPRESS = KeyPress;
#undef None
#undef KeyPress

#include <cstdlib>
#include <cstring>
#include <memory>
#include <sys/select.h>
#include <unistd.h>
#include <vector>

namespace pm {

namespace {

class X11Platform : public Platform {
public:
    X11Platform() {
        const char* home = std::getenv("HOME");
        if (home && home[0]) {
            data_dir_ = std::string(home) + "/.pocketmanga";
        } else {
            data_dir_ = "./pocketmanga_data";
        }
        sd_dir_ = data_dir_ + "/sd_mock";
    }

    ~X11Platform() override {
        if (ximg_) {
            ximg_->data = nullptr;
            XDestroyImage(ximg_);
            ximg_ = nullptr;
        }
        if (dpy_) {
            if (win_) XDestroyWindow(dpy_, win_);
            XCloseDisplay(dpy_);
            dpy_ = nullptr;
        }
    }

    int width() const override { return w_; }
    int height() const override { return h_; }
    uint8_t* framebuffer() override { return gray_buf_.empty() ? nullptr : gray_buf_.data(); }

    void flush_full() override { blit_to_x11(0, 0, w_, h_); }
    void flush_soft() override { blit_to_x11(0, 0, w_, h_); }
    void flush_partial(int x, int y, int w, int h) override { blit_to_x11(x, y, w, h); }

    void open_keyboard(const std::string& title,
                       const std::string& initial,
                       KeyboardCallback cb) override {
        kb_active_ = true;
        kb_title_ = title;
        kb_text_ = initial;
        kb_cb_ = cb;
        draw_kb_overlay();
    }

    bool is_network_connected() const override { return true; }
    bool ensure_network(bool) override { return true; }

    std::string data_dir() const override { return data_dir_; }
    std::string sd_dir() const override { return sd_dir_; }
    bool has_sd_card() const override { return false; }

    void request_redraw(bool) override { flush_soft(); }
    void quit() override { running_ = false; }

    int run(EventCallback cb) override {
        cb_ = cb;
        dpy_ = XOpenDisplay(nullptr);
        if (!dpy_) {
            log::error("x11", "Cannot open X11 display");
            return 1;
        }
        int screen = DefaultScreen(dpy_);
        Visual* vis = DefaultVisual(dpy_, screen);
        int depth = DefaultDepth(dpy_, screen);

        gray_buf_.assign(static_cast<size_t>(w_) * static_cast<size_t>(h_), 255);
        rgb_buf_.assign(static_cast<size_t>(w_) * static_cast<size_t>(h_) * 4, 255);

        win_ = XCreateSimpleWindow(dpy_, RootWindow(dpy_, screen),
                                   100, 60, static_cast<unsigned>(w_), static_cast<unsigned>(h_),
                                   1, BlackPixel(dpy_, screen), WhitePixel(dpy_, screen));
        XStoreName(dpy_, win_, "PocketManga Emulator (PB618 758x1024)");

        // Lock window size to PB618 dimensions
        XSizeHints hints;
        hints.flags = PMinSize | PMaxSize;
        hints.min_width = hints.max_width = w_;
        hints.min_height = hints.max_height = h_;
        XSetWMNormalHints(dpy_, win_, &hints);

        wm_delete_ = XInternAtom(dpy_, "WM_DELETE_WINDOW", False);
        XSetWMProtocols(dpy_, win_, &wm_delete_, 1);

        XSelectInput(dpy_, win_,
                     ExposureMask | ButtonPressMask | ButtonReleaseMask |
                     KeyPressMask | StructureNotifyMask);
        XMapWindow(dpy_, win_);

        ximg_ = XCreateImage(dpy_, vis, static_cast<unsigned>(depth), ZPixmap, 0,
                             reinterpret_cast<char*>(rgb_buf_.data()),
                             static_cast<unsigned>(w_), static_cast<unsigned>(h_),
                             32, w_ * 4);
        gc_ = DefaultGC(dpy_, screen);

        if (cb_) {
            InputEvent ev;
            ev.type = InputType::Init;
            cb_(ev);
        }

        running_ = true;
        int xfd = ConnectionNumber(dpy_);
        while (running_) {
            while (XPending(dpy_) > 0) {
                XEvent xev;
                XNextEvent(dpy_, &xev);
                handle_xevent(xev);
                if (!running_) break;
            }
            if (!running_) break;

            // Wait up to 80ms for X11 event, then deliver Tick for background callbacks
            fd_set fds;
            FD_ZERO(&fds);
            FD_SET(xfd, &fds);
            struct timeval tv;
            tv.tv_sec = 0;
            tv.tv_usec = 80000;
            ::select(xfd + 1, &fds, nullptr, nullptr, &tv);

            if (cb_ && !kb_active_) {
                InputEvent ev;
                ev.type = InputType::Tick;
                cb_(ev);
            }
        }

        if (cb_) {
            InputEvent ev;
            ev.type = InputType::Exit;
            cb_(ev);
        }
        return 0;
    }

private:
    void blit_to_x11(int x, int y, int w, int h) {
        if (!dpy_ || !ximg_ || gray_buf_.empty()) return;
        if (x < 0) { w += x; x = 0; }
        if (y < 0) { h += y; y = 0; }
        if (x + w > w_) w = w_ - x;
        if (y + h > h_) h = h_ - y;
        if (w <= 0 || h <= 0) return;

        for (int row = y; row < y + h; ++row) {
            const uint8_t* src = &gray_buf_[static_cast<size_t>(row) * w_ + x];
            uint8_t* dst = &rgb_buf_[(static_cast<size_t>(row) * w_ + x) * 4];
            for (int col = 0; col < w; ++col) {
                uint8_t g = src[col];
                dst[col * 4 + 0] = g;
                dst[col * 4 + 1] = g;
                dst[col * 4 + 2] = g;
                dst[col * 4 + 3] = 255;
            }
        }
        XPutImage(dpy_, win_, gc_, ximg_, x, y, x, y,
                  static_cast<unsigned>(w), static_cast<unsigned>(h));
        if (kb_active_) draw_kb_overlay();
        XFlush(dpy_);
    }

    void draw_kb_overlay() {
        if (!dpy_) return;
        int bx = 60, by = h_ / 2 - 70, bw = w_ - 120, bh = 140;
        XSetForeground(dpy_, gc_, WhitePixel(dpy_, DefaultScreen(dpy_)));
        XFillRectangle(dpy_, win_, gc_, bx, by, static_cast<unsigned>(bw), static_cast<unsigned>(bh));
        XSetForeground(dpy_, gc_, BlackPixel(dpy_, DefaultScreen(dpy_)));
        XDrawRectangle(dpy_, win_, gc_, bx, by, static_cast<unsigned>(bw), static_cast<unsigned>(bh));
        XDrawRectangle(dpy_, win_, gc_, bx + 2, by + 2, static_cast<unsigned>(bw - 4), static_cast<unsigned>(bh - 4));

        std::string hdr = "[Input] Enter=OK  Esc=Cancel";
        XDrawString(dpy_, win_, gc_, bx + 18, by + 30, hdr.c_str(), static_cast<int>(hdr.size()));
        XDrawRectangle(dpy_, win_, gc_, bx + 18, by + 50, static_cast<unsigned>(bw - 36), 44);
        std::string shown = kb_text_ + "_";
        XDrawString(dpy_, win_, gc_, bx + 28, by + 78, shown.c_str(), static_cast<int>(shown.size()));
        XFlush(dpy_);
    }

    void handle_kb_key(XKeyEvent* ev) {
        char buf[32];
        KeySym ks = NoSymbol;
        int len = XLookupString(ev, buf, sizeof(buf) - 1, &ks, nullptr);
        if (ks == XK_Escape) {
            kb_active_ = false;
            KeyboardCallback cb = kb_cb_;
            kb_cb_ = nullptr;
            flush_soft();
            if (cb) cb("", false);
            return;
        }
        if (ks == XK_Return || ks == XK_KP_Enter) {
            kb_active_ = false;
            std::string txt = kb_text_;
            KeyboardCallback cb = kb_cb_;
            kb_cb_ = nullptr;
            flush_soft();
            if (cb) cb(txt, true);
            return;
        }
        if (ks == XK_BackSpace) {
            if (!kb_text_.empty()) {
                // Remove one UTF-8 character
                size_t i = kb_text_.size() - 1;
                while (i > 0 && (static_cast<unsigned char>(kb_text_[i]) & 0xC0) == 0x80) --i;
                kb_text_.resize(i);
            }
            draw_kb_overlay();
            return;
        }
        if (len > 0) {
            for (int i = 0; i < len; ++i) {
                unsigned char c = static_cast<unsigned char>(buf[i]);
                if (c >= 32) kb_text_.push_back(static_cast<char>(c));
            }
            draw_kb_overlay();
        }
    }

    void handle_xevent(XEvent& xev) {
        if (xev.type == ClientMessage &&
            static_cast<Atom>(xev.xclient.data.l[0]) == wm_delete_) {
            running_ = false;
            return;
        }
        if (xev.type == Expose) {
            blit_to_x11(0, 0, w_, h_);
            return;
        }
        if (xev.type == PM_X_KEYPRESS) {
            if (kb_active_) {
                handle_kb_key(&xev.xkey);
                return;
            }
            KeySym ks = XLookupKeysym(&xev.xkey, 0);
            Key k = Key::None;
            if (ks == XK_Return || ks == XK_KP_Enter || ks == XK_space) k = Key::Ok;
            else if (ks == XK_Escape || ks == XK_BackSpace) k = Key::Back;
            else if (ks == XK_Up) k = Key::Up;
            else if (ks == XK_Down) k = Key::Down;
            else if (ks == XK_Left) k = Key::Left;
            else if (ks == XK_Right) k = Key::Right;
            else if (ks == XK_Page_Up || ks == XK_Prior) k = Key::PrevPage;
            else if (ks == XK_Page_Down || ks == XK_Next) k = Key::NextPage;
            else if (ks == XK_m || ks == XK_M) k = Key::Menu;
            else if (ks == XK_plus || ks == XK_equal || ks == XK_KP_Add) k = Key::ZoomIn;
            else if (ks == XK_minus || ks == XK_KP_Subtract) k = Key::ZoomOut;
            else if ((ks == XK_0 || ks == XK_KP_0) && cb_) {
                InputEvent ev;
                ev.type = InputType::PinchZoom;
                ev.x = w_ / 2;
                ev.y = h_ / 2;
                ev.scale = 0.0f; // reset to 1:1
                cb_(ev);
                return;
            }
            if (k != Key::None && cb_) {
                InputEvent ev;
                ev.type = InputType::KeyPress;
                ev.key = k;
                cb_(ev);
            }
            return;
        }
        if (xev.type == ButtonPress && (xev.xbutton.button == Button4 || xev.xbutton.button == Button5)) {
            if (kb_active_ || !cb_) return;
            InputEvent ev;
            ev.type = InputType::PinchZoom;
            ev.x = xev.xbutton.x;
            ev.y = xev.xbutton.y;
            ev.scale = (xev.xbutton.button == Button4) ? 1.25f : 0.8f;
            cb_(ev);
            return;
        }
        if (xev.type == ButtonPress && xev.xbutton.button == Button1) {
            if (kb_active_) return;
            down_x_ = xev.xbutton.x;
            down_y_ = xev.xbutton.y;
            pointer_down_ = true;
            return;
        }
        if (xev.type == ButtonRelease && xev.xbutton.button == Button1 && pointer_down_) {
            pointer_down_ = false;
            if (kb_active_) return;
            int ux = xev.xbutton.x;
            int uy = xev.xbutton.y;
            int dx = ux - down_x_;
            int dy = uy - down_y_;
            int adx = dx < 0 ? -dx : dx;
            int ady = dy < 0 ? -dy : dy;
            InputEvent ev;
            if (adx > 45 || ady > 45) {
                ev.x = ux;
                ev.y = uy;
                ev.dx = dx;
                ev.dy = dy;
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
            return;
        }
    }

    int w_ = 758;
    int h_ = 1024;
    Display* dpy_ = nullptr;
    Window win_ = 0;
    GC gc_ = nullptr;
    XImage* ximg_ = nullptr;
    Atom wm_delete_ = 0;
    std::vector<uint8_t> gray_buf_;
    std::vector<uint8_t> rgb_buf_;
    std::string data_dir_;
    std::string sd_dir_;
    EventCallback cb_;
    bool running_ = false;
    bool pointer_down_ = false;
    int down_x_ = 0;
    int down_y_ = 0;

    bool kb_active_ = false;
    std::string kb_title_;
    std::string kb_text_;
    KeyboardCallback kb_cb_;
};

} // namespace

std::unique_ptr<Platform> create_platform() {
    return std::unique_ptr<Platform>(new X11Platform());
}

} // namespace pm
