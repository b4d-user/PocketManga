#include "ui/canvas.hpp"
#include "ui/theme.hpp"
#include "core/log.hpp"

#include <ft2build.h>
#include FT_FREETYPE_H

#include <algorithm>
#include <cstring>

namespace pm {

Canvas::Canvas() {
    if (FT_Init_FreeType(&ft_) != 0) {
        ft_ = nullptr;
        log::error("canvas", "FT_Init_FreeType failed");
    }
}

Canvas::~Canvas() {
    if (face_reg_) FT_Done_Face(face_reg_);
    if (face_bold_) FT_Done_Face(face_bold_);
    if (ft_) FT_Done_FreeType(ft_);
}

void Canvas::attach(uint8_t* fb, int w, int h) {
    fb_ = fb;
    w_ = w;
    h_ = h;
}

bool Canvas::load_fonts(const std::string& regular_path, const std::string& bold_path) {
    if (!ft_) return false;
    glyph_cache_.clear();
    if (face_reg_) { FT_Done_Face(face_reg_); face_reg_ = nullptr; }
    if (face_bold_) { FT_Done_Face(face_bold_); face_bold_ = nullptr; }

    if (FT_New_Face(ft_, regular_path.c_str(), 0, &face_reg_) != 0) {
        log::error("canvas", "Failed to load regular font: " + regular_path);
        return false;
    }
    if (FT_New_Face(ft_, bold_path.c_str(), 0, &face_bold_) != 0) {
        log::warn("canvas", "Failed to load bold font, using regular: " + bold_path);
        face_bold_ = nullptr;
    }
    return true;
}

void Canvas::clear(uint8_t color) {
    if (!fb_ || w_ <= 0 || h_ <= 0) return;
    std::memset(fb_, color, static_cast<size_t>(w_) * static_cast<size_t>(h_));
}

void Canvas::fill_rect(int x, int y, int w, int h, uint8_t color) {
    if (!fb_) return;
    int x0 = std::max(0, x);
    int y0 = std::max(0, y);
    int x1 = std::min(w_, x + w);
    int y1 = std::min(h_, y + h);
    if (x1 <= x0 || y1 <= y0) return;
    for (int row = y0; row < y1; ++row) {
        std::memset(fb_ + static_cast<size_t>(row) * w_ + x0, color, static_cast<size_t>(x1 - x0));
    }
}

void Canvas::stroke_rect(int x, int y, int w, int h, uint8_t color, int thickness) {
    fill_rect(x, y, w, thickness, color);
    fill_rect(x, y + h - thickness, w, thickness, color);
    fill_rect(x, y, thickness, h, color);
    fill_rect(x + w - thickness, y, thickness, h, color);
}

void Canvas::draw_hline(int x, int y, int w, uint8_t color, int thickness) {
    fill_rect(x, y, w, thickness, color);
}

void Canvas::draw_vline(int x, int y, int h, uint8_t color, int thickness) {
    fill_rect(x, y, thickness, h, color);
}

void Canvas::blit_gray(const GrayImage& img, int dx, int dy) {
    if (!fb_ || img.empty()) return;
    int sx0 = (dx < 0) ? -dx : 0;
    int sy0 = (dy < 0) ? -dy : 0;
    int ox = std::max(0, dx);
    int oy = std::max(0, dy);
    int cw = std::min(img.width - sx0, w_ - ox);
    int ch = std::min(img.height - sy0, h_ - oy);
    if (cw <= 0 || ch <= 0) return;
    for (int y = 0; y < ch; ++y) {
        std::memcpy(fb_ + static_cast<size_t>(oy + y) * w_ + ox,
                    img.pixels.data() + static_cast<size_t>(sy0 + y) * img.width + sx0,
                    static_cast<size_t>(cw));
    }
}

void Canvas::blit_gray_scaled(const GrayImage& img, int dx, int dy, int dw, int dh) {
    if (img.empty() || dw <= 0 || dh <= 0) return;
    if (img.width == dw && img.height == dh) {
        blit_gray(img, dx, dy);
        return;
    }
    GrayImage scaled = img::resize_gray(img, dw, dh);
    blit_gray(scaled, dx, dy);
}

void Canvas::blit_gray_cover(const GrayImage& img, int dx, int dy, int dw, int dh) {
    if (!fb_ || img.empty() || dw <= 0 || dh <= 0) return;
    if (img.width == dw && img.height == dh) {
        blit_gray(img, dx, dy);
        return;
    }
    double sx = static_cast<double>(dw) / static_cast<double>(img.width);
    double sy = static_cast<double>(dh) / static_cast<double>(img.height);
    double scale = std::max(sx, sy);
    int sw = std::max(dw, static_cast<int>(img.width * scale + 0.5));
    int sh = std::max(dh, static_cast<int>(img.height * scale + 0.5));
    GrayImage scaled = img::resize_gray(img, sw, sh);
    int crop_x = (sw - dw) / 2;
    int crop_y = (sh - dh) / 2;

    int x0 = std::max(0, dx);
    int y0 = std::max(0, dy);
    int x1 = std::min(w_, dx + dw);
    int y1 = std::min(h_, dy + dh);
    if (x1 <= x0 || y1 <= y0) return;
    int copy_w = x1 - x0;
    int src_x = crop_x + (x0 - dx);
    for (int y = y0; y < y1; ++y) {
        int src_y = crop_y + (y - dy);
        std::memcpy(fb_ + static_cast<size_t>(y) * w_ + x0,
                    scaled.pixels.data() + static_cast<size_t>(src_y) * sw + src_x,
                    static_cast<size_t>(copy_w));
    }
}

uint32_t Canvas::next_utf8(const std::string& s, size_t& i) {
    if (i >= s.size()) return 0;
    unsigned char c = static_cast<unsigned char>(s[i++]);
    if (c < 0x80) return c;
    if ((c & 0xE0) == 0xC0 && i < s.size()) {
        unsigned char c1 = static_cast<unsigned char>(s[i++]);
        return ((c & 0x1F) << 6) | (c1 & 0x3F);
    }
    if ((c & 0xF0) == 0xE0 && i + 1 < s.size()) {
        unsigned char c1 = static_cast<unsigned char>(s[i++]);
        unsigned char c2 = static_cast<unsigned char>(s[i++]);
        return ((c & 0x0F) << 12) | ((c1 & 0x3F) << 6) | (c2 & 0x3F);
    }
    if ((c & 0xF8) == 0xF0 && i + 2 < s.size()) {
        unsigned char c1 = static_cast<unsigned char>(s[i++]);
        unsigned char c2 = static_cast<unsigned char>(s[i++]);
        unsigned char c3 = static_cast<unsigned char>(s[i++]);
        return ((c & 0x07) << 18) | ((c1 & 0x3F) << 12) | ((c2 & 0x3F) << 6) | (c3 & 0x3F);
    }
    return '?';
}

const Canvas::Glyph* Canvas::get_glyph(uint32_t cp, int size, bool bold) {
    uint64_t key = (static_cast<uint64_t>(cp) << 16) |
                   (static_cast<uint64_t>(size & 0x7FFF) << 1) |
                   (bold ? 1ULL : 0ULL);
    auto it = glyph_cache_.find(key);
    if (it != glyph_cache_.end()) return &it->second;

    FT_Face face = (bold && face_bold_) ? face_bold_ : face_reg_;
    if (!face) return nullptr;
    FT_Set_Pixel_Sizes(face, 0, static_cast<FT_UInt>(size));
    if (FT_Load_Char(face, cp, FT_LOAD_RENDER) != 0) return nullptr;

    Glyph g;
    FT_GlyphSlot slot = face->glyph;
    g.w = static_cast<int>(slot->bitmap.width);
    g.h = static_cast<int>(slot->bitmap.rows);
    g.left = slot->bitmap_left;
    g.top = slot->bitmap_top;
    g.advance = static_cast<int>(slot->advance.x >> 6);
    if (g.w > 0 && g.h > 0 && slot->bitmap.buffer) {
        g.bitmap.resize(static_cast<size_t>(g.w) * static_cast<size_t>(g.h));
        for (int row = 0; row < g.h; ++row) {
            std::memcpy(&g.bitmap[static_cast<size_t>(row) * g.w],
                        slot->bitmap.buffer + row * slot->bitmap.pitch,
                        static_cast<size_t>(g.w));
        }
    }
    auto res = glyph_cache_.insert(std::make_pair(key, std::move(g)));
    return &res.first->second;
}

int Canvas::measure_text(const std::string& utf8, int size, bool bold) {
    int width = 0;
    size_t i = 0;
    while (i < utf8.size()) {
        uint32_t cp = next_utf8(utf8, i);
        const Glyph* g = get_glyph(cp, size, bold);
        if (g) width += g->advance;
    }
    return width;
}

std::string Canvas::ellipsize(const std::string& utf8, int size, bool bold, int max_w) {
    if (max_w <= 0) return utf8;
    if (measure_text(utf8, size, bold) <= max_w) return utf8;
    const std::string dots = "...";
    int dots_w = measure_text(dots, size, bold);
    std::string out;
    int cur = 0;
    size_t i = 0;
    while (i < utf8.size()) {
        size_t prev = i;
        uint32_t cp = next_utf8(utf8, i);
        const Glyph* g = get_glyph(cp, size, bold);
        int adv = g ? g->advance : 0;
        if (cur + adv + dots_w > max_w) break;
        out.append(utf8, prev, i - prev);
        cur += adv;
    }
    return out + dots;
}

int Canvas::draw_text(int x, int y, const std::string& utf8, int size,
                      uint8_t color, bool bold, int max_w) {
    if (!fb_ || !face_reg_) return 0;
    std::string txt = (max_w > 0) ? ellipsize(utf8, size, bold, max_w) : utf8;
    int pen_x = x;
    int baseline_y = y + size;
    size_t i = 0;
    while (i < txt.size()) {
        uint32_t cp = next_utf8(txt, i);
        const Glyph* g = get_glyph(cp, size, bold);
        if (!g) continue;
        int gx = pen_x + g->left;
        int gy = baseline_y - g->top;
        for (int row = 0; row < g->h; ++row) {
            int dy = gy + row;
            if (dy < 0 || dy >= h_) continue;
            for (int col = 0; col < g->w; ++col) {
                int dx = gx + col;
                if (dx < 0 || dx >= w_) continue;
                uint8_t alpha = g->bitmap[static_cast<size_t>(row) * g->w + col];
                if (alpha == 0) continue;
                uint8_t& dst = fb_[static_cast<size_t>(dy) * w_ + dx];
                if (alpha == 255) {
                    dst = color;
                } else {
                    dst = static_cast<uint8_t>((dst * (255 - alpha) + color * alpha) / 255);
                }
            }
        }
        pen_x += g->advance;
    }
    return pen_x - x;
}

int Canvas::draw_text_center(const Rect& r, const std::string& utf8, int size,
                             uint8_t color, bool bold) {
    std::string txt = ellipsize(utf8, size, bold, std::max(10, r.w - 8));
    int tw = measure_text(txt, size, bold);
    int tx = r.x + (r.w - tw) / 2;
    int ty = r.y + (r.h - size) / 2 - 2;
    return draw_text(tx, ty, txt, size, color, bold, 0);
}

int Canvas::draw_text_wrapped(int x, int y, int max_w, int max_h,
                              const std::string& utf8, int size,
                              uint8_t color, bool bold, int line_gap) {
    if (!fb_ || max_w <= 0) return 0;
    int line_h = size + line_gap;
    int cur_y = y;
    size_t i = 0;

    while (i < utf8.size() && cur_y + size <= y + max_h) {
        std::string line;
        std::string word;
        int line_w = 0;
        while (i < utf8.size()) {
            size_t next_i = i;
            uint32_t cp = next_utf8(utf8, next_i);
            if (cp == '\n') {
                if (!word.empty()) {
                    if (line.empty()) line = word;
                    else line += word;
                }
                i = next_i;
                break;
            }
            std::string ch = utf8.substr(i, next_i - i);
            i = next_i;
            if (cp == ' ' || cp == '\t') {
                if (!word.empty()) {
                    int ww = measure_text(word, size, bold);
                    if (!line.empty() && line_w + ww > max_w) {
                        i -= ch.size() + word.size();
                        word.clear();
                        break;
                    }
                    line += word;
                    line_w += ww;
                    word.clear();
                }
                int sw = measure_text(" ", size, bold);
                if (!line.empty() && line_w + sw <= max_w) {
                    line += " ";
                    line_w += sw;
                }
            } else {
                word += ch;
                int ww = measure_text(word, size, bold);
                if (line.empty() && ww > max_w && word.size() > ch.size()) {
                    word.resize(word.size() - ch.size());
                    i -= ch.size();
                    line = word;
                    word.clear();
                    break;
                }
            }
        }
        if (!word.empty()) {
            int ww = measure_text(word, size, bold);
            if (line.empty() || line_w + ww <= max_w) {
                line += word;
            } else {
                i -= word.size();
            }
        }
        if (!line.empty()) {
            draw_text(x, cur_y, line, size, color, bold, max_w);
        }
        cur_y += line_h;
    }
    return cur_y - y;
}

void Canvas::draw_button(const Rect& r, const std::string& label,
                         bool active, bool enabled, int font_size) {
    uint8_t bg = active ? theme::BLACK : (enabled ? theme::WHITE : theme::PALE_GRAY);
    uint8_t fg = active ? theme::WHITE : (enabled ? theme::BLACK : theme::MID_GRAY);
    uint8_t bd = enabled ? theme::BLACK : theme::LIGHT_GRAY;
    fill_rect(r.x, r.y, r.w, r.h, bg);
    stroke_rect(r.x, r.y, r.w, r.h, bd, 2);
    draw_text_center(r, label, font_size, fg, active);
}

void Canvas::draw_header(const std::string& title, bool show_back, Rect* back_rect) {
    fill_rect(0, 0, w_, theme::HEADER_H, theme::WHITE);
    draw_hline(0, theme::HEADER_H - 2, w_, theme::BLACK, 2);
    int tx = theme::PAD;
    if (show_back) {
        Rect br{theme::PAD, 10, 96, theme::HEADER_H - 20};
        draw_button(br, "<", false, true, theme::FONT_BODY);
        if (back_rect) *back_rect = br;
        tx = br.x + br.w + 14;
    }
    draw_text(tx, 14, title, theme::FONT_TITLE, theme::BLACK, true, w_ - tx - theme::PAD);
}

void Canvas::draw_progress_bar(const Rect& r, float ratio) {
    if (ratio < 0.0f) ratio = 0.0f;
    if (ratio > 1.0f) ratio = 1.0f;
    fill_rect(r.x, r.y, r.w, r.h, theme::WHITE);
    stroke_rect(r.x, r.y, r.w, r.h, theme::BLACK, 2);
    int fw = static_cast<int>((r.w - 4) * ratio);
    if (fw > 0) {
        fill_rect(r.x + 2, r.y + 2, fw, r.h - 4, theme::BLACK);
    }
}

} // namespace pm
