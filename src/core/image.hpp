#pragma once

#include "core/types.hpp"
#include <cstdint>
#include <string>
#include <vector>

namespace pm {

// 8-bit grayscale image buffer (0 = black, 255 = white)
struct GrayImage {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> pixels;

    bool empty() const { return width <= 0 || height <= 0 || pixels.empty(); }
};

namespace img {

// Decodes JPEG, PNG, BMP (via stb_image) or WebP (via libwebp) directly to 8-bit grayscale
bool decode_to_gray(const uint8_t* data, size_t size, GrayImage& out);

// Auto-crop near-white margins
GrayImage auto_crop(const GrayImage& src, uint8_t white_threshold = 242);

// Resize grayscale image using stb_image_resize2
GrayImage resize_gray(const GrayImage& src, int dst_w, int dst_h);

// Fit image into target screen dimensions according to mode
// For SplitSpread/Webtoon, sub_index selects part (0..total_parts-1)
GrayImage render_for_screen(const GrayImage& src,
                            int screen_w,
                            int screen_h,
                            FitMode mode,
                            bool do_auto_crop,
                            bool do_dither,
                            int sub_index = 0,
                            int* out_sub_count = nullptr);

// Render a zoomed & panned viewport directly from the full-resolution source image.
// center_x_norm / center_y_norm are in [0, 1] and clamped in-place to valid bounds.
GrayImage render_zoomed_view(const GrayImage& src,
                             int screen_w,
                             int screen_h,
                             FitMode mode,
                             bool do_auto_crop,
                             bool do_dither,
                             int sub_index,
                             float zoom,
                             float& center_x_norm,
                             float& center_y_norm,
                             int* out_sub_count = nullptr);

// Create a cover thumbnail (aspect fill/fit) in grayscale
GrayImage make_cover_thumb(const GrayImage& src, int thumb_w, int thumb_h);

// Floyd-Steinberg dithering to 16 grayscale levels (E-Ink Carta)
void dither_16_levels(GrayImage& img);

// Save/load raw grayscale thumbnail format ("PMGR" + w + h + pixels) for zero-overhead cover cache
bool save_pmgr(const std::string& path, const GrayImage& img);
bool load_pmgr(const std::string& path, GrayImage& out);

// Re-encode grayscale image as compact JPEG (for compress-on-download option)
bool encode_gray_jpeg(const GrayImage& src, int quality, std::vector<uint8_t>& out);

// Helper to scale-down and encode downloaded page as compact grayscale JPEG
bool compress_page_for_pb618(const uint8_t* in_data, size_t in_size,
                             int max_w, int max_h,
                             std::vector<uint8_t>& out_jpeg);

} // namespace img
} // namespace pm
