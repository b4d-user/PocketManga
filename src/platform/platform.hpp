#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace pm {

enum class Key {
    None = 0,
    Ok,
    Back,
    Up,
    Down,
    Left,
    Right,
    PrevPage,
    NextPage,
    Menu
};

enum class InputType {
    Tap,
    SwipeLeft,
    SwipeRight,
    SwipeUp,
    SwipeDown,
    KeyPress,
    Tick,
    Init,
    Exit
};

struct InputEvent {
    InputType type = InputType::Tick;
    int x = 0;
    int y = 0;
    Key key = Key::None;
};

using EventCallback = std::function<void(const InputEvent&)>;
using KeyboardCallback = std::function<void(const std::string& text, bool accepted)>;

class Platform {
public:
    virtual ~Platform() = default;

    virtual int width() const = 0;
    virtual int height() const = 0;
    // 8-bit grayscale framebuffer: size = width() * height(), 0=black, 255=white
    virtual uint8_t* framebuffer() = 0;

    virtual void flush_full() = 0;
    virtual void flush_soft() = 0;
    virtual void flush_partial(int x, int y, int w, int h) = 0;

    virtual void open_keyboard(const std::string& title,
                               const std::string& initial,
                               KeyboardCallback cb) = 0;

    virtual bool ensure_network() = 0;

    virtual std::string data_dir() const = 0;
    virtual std::string sd_dir() const = 0;
    virtual bool has_sd_card() const = 0;

    virtual void request_redraw(bool full = false) = 0;
    virtual void quit() = 0;
    virtual int run(EventCallback cb) = 0;
};

std::unique_ptr<Platform> create_platform();

} // namespace pm
