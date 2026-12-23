#pragma once

#include "core/image.hpp"
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

typedef struct FT_LibraryRec_* FT_Library;
typedef struct FT_FaceRec_* FT_Face;

namespace pm {

struct Rect {
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;

    bool contains(int px, int py) const {
        return px >= x && px < x + w && py >= y && py < y + h;
    }
};

class Canvas {
public:
    Canvas();
    ~Canvas();

    void attach(uint8_t* fb, int w, int h);
    bool load_fonts(const std::string& regular_path, const std::string& bold_path);

    int width() const { return w_; }
    int height() const { return h_; }

    void clear(uint8_t color = 255);
    void fill_rect(int x, int y, int w, int h, uint8_t color);
    void stroke_rect(int x, int y, int w, int h, uint8_t color, int thickness = 1);
    void draw_hline(int x, int y, int w, uint8_t color, int thickness = 1);
    void draw_vline(int x, int y, int h, uint8_t color, int thickness = 1);

    void blit_gray(const GrayImage& img, int dx, int dy);
    void blit_gray_scaled(const GrayImage& img, int dx, int dy, int dw, int dh);
    void blit_gray_cover(const GrayImage& img, int dx, int dy, int dw, int dh);

    // Text rendering (UTF-8)
    int measure_text(const std::string& utf8, int size, bool bold = false);
    int draw_text(int x, int y, const std::string& utf8, int size,
                  uint8_t color = 0, bool bold = false, int max_w = 0);
    int draw_text_center(const Rect& r, const std::string& utf8, int size,
                         uint8_t color = 0, bool bold = false);
    int draw_text_wrapped(int x, int y, int max_w, int max_h,
                          const std::string& utf8, int size,
                          uint8_t color = 0, bool bold = false, int line_gap = 4);

    // Common UI widgets
    void draw_button(const Rect& r, const std::string& label,
                     bool active = false, bool enabled = true, int font_size = 18);
    void draw_header(const std::string& title, bool show_back = false, Rect* back_rect = nullptr);
    void draw_progress_bar(const Rect& r, float ratio);

private:
    struct Glyph {
        int w = 0;
        int h = 0;
        int left = 0;
        int top = 0;
        int advance = 0;
        std::vector<uint8_t> bitmap;
    };

    const Glyph* get_glyph(uint32_t cp, int size, bool bold);
    static uint32_t next_utf8(const std::string& s, size_t& i);
    std::string ellipsize(const std::string& utf8, int size, bool bold, int max_w);

    uint8_t* fb_ = nullptr;
    int w_ = 0;
    int h_ = 0;

    FT_Library ft_ = nullptr;
    FT_Face face_reg_ = nullptr;
    FT_Face face_bold_ = nullptr;
    std::unordered_map<uint64_t, Glyph> glyph_cache_;
};

} // namespace pm
