#pragma once

#include "platform/platform.hpp"
#include "ui/canvas.hpp"

namespace pm {

class App;

class Screen {
public:
    virtual ~Screen() = default;
    virtual void on_show() {}
    virtual void render(Canvas& c) = 0;
    virtual void on_event(const InputEvent& ev) = 0;
    virtual bool show_navbar() const { return true; }
    virtual int active_tab() const { return -1; }
    virtual bool wants_full_refresh() const { return false; }
};

} // namespace pm
