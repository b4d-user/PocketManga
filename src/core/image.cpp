#include "core/image.hpp"
#include "core/fs_util.hpp"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_NO_GIF
#define STBI_NO_PSD
#define STBI_NO_TGA
#define STBI_NO_PIC
#define STBI_NO_PNM
#include "stb_image.h"

#define STB_IMAGE_RESIZE_IMPLEMENTATION
#include "stb_image_resize.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#include "webp/decode.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace pm {
namespace img {

namespace {
bool is_webp(const uint8_t* data, size_t size) {
    return size >= 12 &&
           std::memcmp(data, "RIFF", 4) == 0 &&
           std::memcmp(data + 8, "WEBP", 4) == 0;
}

void stbi_vec_write(void* context, void* data, int size) {
    std::vector<uint8_t>* out = static_cast<std::vector<uint8_t>*>(context);
    const uint8_t* p = static_cast<const uint8_t*>(data);
    out->insert(out->end(), p, p + size);
}
} // namespace

bool decode_to_gray(const uint8_t* data, size_t size, GrayImage& out) {
    out = GrayImage();
    if (!data || size == 0) return false;

    if (is_webp(data, size)) {
        int w = 0, h = 0;
        uint8_t* rgb = WebPDecodeRGB(data, size, &w, &h);
        if (!rgb || w <= 0 || h <= 0) {
            if (rgb) WebPFree(rgb);
            return false;
        }
        out.width = w;
        out.height = h;
        out.pixels.resize(static_cast<size_t>(w) * static_cast<size_t>(h));
        for (int i = 0; i < w * h; ++i) {
            int r = rgb[i * 3 + 0];
            int g = rgb[i * 3 + 1];
            int b = rgb[i * 3 + 2];
            out.pixels[static_cast<size_t>(i)] = static_cast<uint8_t>((r * 77 + g * 150 + b * 29) >> 8);
        }
        WebPFree(rgb);
        return true;
    }

    int w = 0, h = 0, ch = 0;
    unsigned char* raw = stbi_load_from_memory(data, static_cast<int>(size), &w, &h, &ch, 1);
    if (!raw || w <= 0 || h <= 0) {
        if (raw) stbi_image_free(raw);
        return false;
    }
    out.width = w;
    out.height = h;
    out.pixels.assign(raw, raw + static_cast<size_t>(w) * static_cast<size_t>(h));
    stbi_image_free(raw);
    return true;
}

GrayImage auto_crop(const GrayImage& src, uint8_t white_threshold) {
    if (src.empty() || src.width < 16 || src.height < 16) return src;

    int min_x = src.width, max_x = -1;
    int min_y = src.height, max_y = -1;
    const int margin_allow = std::max(1, src.width / 200);

    // Find rows with non-white pixels
    for (int y = 0; y < src.height; ++y) {
        const uint8_t* row = &src.pixels[static_cast<size_t>(y) * src.width];
        int dark = 0;
        for (int x = 0; x < src.width; ++x) {
            if (row[x] < white_threshold) ++dark;
        }
        if (dark >= margin_allow) {
            if (y < min_y) min_y = y;
            if (y > max_y) max_y = y;
        }
    }
    // Find columns with non-white pixels
    for (int x = 0; x < src.width; ++x) {
        int dark = 0;
        for (int y = 0; y < src.height; ++y) {
            if (src.pixels[static_cast<size_t>(y) * src.width + x] < white_threshold) ++dark;
        }
        if (dark >= margin_allow) {
            if (x < min_x) min_x = x;
            if (x > max_x) max_x = x;
        }
    }

    if (max_x <= min_x || max_y <= min_y) return src;

    // Add small breathing padding
    int pad = 6;
    min_x = std::max(0, min_x - pad);
    min_y = std::max(0, min_y - pad);
    max_x = std::min(src.width - 1, max_x + pad);
    max_y = std::min(src.height - 1, max_y + pad);

    int cw = max_x - min_x + 1;
    int ch = max_y - min_y + 1;
    // Don't over-crop if image is mostly blank
    if (cw < src.width / 3 || ch < src.height / 3) return src;
    if (cw >= src.width - 8 && ch >= src.height - 8) return src;

    GrayImage out;
    out.width = cw;
    out.height = ch;
    out.pixels.resize(static_cast<size_t>(cw) * static_cast<size_t>(ch));
    for (int y = 0; y < ch; ++y) {
        std::memcpy(&out.pixels[static_cast<size_t>(y) * cw],
                    &src.pixels[static_cast<size_t>(min_y + y) * src.width + min_x],
                    static_cast<size_t>(cw));
    }
    return out;
}

GrayImage resize_gray(const GrayImage& src, int dst_w, int dst_h) {
    if (src.empty() || dst_w <= 0 || dst_h <= 0) return GrayImage();
    if (src.width == dst_w && src.height == dst_h) return src;

    GrayImage out;
    out.width = dst_w;
    out.height = dst_h;
    out.pixels.resize(static_cast<size_t>(dst_w) * static_cast<size_t>(dst_h));
    stbir_resize_uint8(src.pixels.data(), src.width, src.height, 0,
                       out.pixels.data(), dst_w, dst_h, 0, 1);
    return out;
}

void dither_16_levels(GrayImage& img) {
    if (img.empty()) return;
    int w = img.width;
    int h = img.height;
    std::vector<int16_t> err_cur(static_cast<size_t>(w) + 2, 0);
    std::vector<int16_t> err_nxt(static_cast<size_t>(w) + 2, 0);

    for (int y = 0; y < h; ++y) {
        std::fill(err_nxt.begin(), err_nxt.end(), 0);
        uint8_t* row = &img.pixels[static_cast<size_t>(y) * w];
        for (int x = 0; x < w; ++x) {
            int val = static_cast<int>(row[x]) + err_cur[static_cast<size_t>(x) + 1];
            if (val < 0) val = 0;
            if (val > 255) val = 255;
            // Quantize to 16 evenly spaced levels (0, 17, 34, ..., 255)
            int q = ((val + 8) / 17) * 17;
            if (q > 255) q = 255;
            row[x] = static_cast<uint8_t>(q);
            int e = val - q;
            err_cur[static_cast<size_t>(x) + 2] += static_cast<int16_t>((e * 7) / 16);
            err_nxt[static_cast<size_t>(x) + 0] += static_cast<int16_t>((e * 3) / 16);
            err_nxt[static_cast<size_t>(x) + 1] += static_cast<int16_t>((e * 5) / 16);
            err_nxt[static_cast<size_t>(x) + 2] += static_cast<int16_t>(e - (e * 7) / 16 - (e * 3) / 16 - (e * 5) / 16);
        }
        err_cur.swap(err_nxt);
    }
}

namespace {

GrayImage prepare_work_image(const GrayImage& src,
                             int screen_w,
                             int screen_h,
                             FitMode mode,
                             bool do_auto_crop,
                             int sub_index,
                             int* out_sub_count) {
    if (out_sub_count) *out_sub_count = 1;
    GrayImage work = do_auto_crop ? auto_crop(src) : src;

    if (mode == FitMode::SplitSpread && work.width > work.height * 1.15f) {
        if (out_sub_count) *out_sub_count = 2;
        int half_w = work.width / 2;
        // sub_index 0 = right half (for manga RTL reading order)
        int start_x = (sub_index == 0) ? (work.width - half_w) : 0;
        GrayImage half;
        half.width = half_w;
        half.height = work.height;
        half.pixels.resize(static_cast<size_t>(half_w) * static_cast<size_t>(work.height));
        for (int y = 0; y < work.height; ++y) {
            std::memcpy(&half.pixels[static_cast<size_t>(y) * half_w],
                        &work.pixels[static_cast<size_t>(y) * work.width + start_x],
                        static_cast<size_t>(half_w));
        }
        work = std::move(half);
    } else if (mode == FitMode::Webtoon && work.height > work.width * 1.8f) {
        double scale = static_cast<double>(screen_w) / static_cast<double>(work.width);
        int slice_src_h = std::max(1, static_cast<int>(screen_h / scale));
        int step = std::max(1, static_cast<int>(slice_src_h * 0.92));
        int parts = std::max(1, (work.height + step - 1) / step);
        if (out_sub_count) *out_sub_count = parts;
        int idx = std::max(0, std::min(sub_index, parts - 1));
        int sy = idx * step;
        if (sy + slice_src_h > work.height) sy = std::max(0, work.height - slice_src_h);
        int sh = std::min(slice_src_h, work.height - sy);
        GrayImage slice;
        slice.width = work.width;
        slice.height = sh;
        slice.pixels.resize(static_cast<size_t>(work.width) * static_cast<size_t>(sh));
        std::memcpy(slice.pixels.data(),
                    &work.pixels[static_cast<size_t>(sy) * work.width],
                    static_cast<size_t>(work.width) * static_cast<size_t>(sh));
        work = std::move(slice);
    }
    return work;
}

} // namespace

GrayImage render_for_screen(const GrayImage& src,
                            int screen_w,
                            int screen_h,
                            FitMode mode,
                            bool do_auto_crop,
                            bool do_dither,
                            int sub_index,
                            int* out_sub_count) {
    if (out_sub_count) *out_sub_count = 1;
    if (src.empty() || screen_w <= 0 || screen_h <= 0) return GrayImage();

    GrayImage work = prepare_work_image(src, screen_w, screen_h, mode, do_auto_crop, sub_index, out_sub_count);

    double sx = static_cast<double>(screen_w) / static_cast<double>(work.width);
    double sy = static_cast<double>(screen_h) / static_cast<double>(work.height);
    double scale = (mode == FitMode::FitWidth) ? sx : std::min(sx, sy);

    int dw = std::max(1, static_cast<int>(std::lround(work.width * scale)));
    int dh = std::max(1, static_cast<int>(std::lround(work.height * scale)));
    GrayImage scaled = resize_gray(work, dw, dh);

    if (do_dither) {
        dither_16_levels(scaled);
    }

    // Center onto white screen canvas (clip vertically if FitWidth exceeds height)
    GrayImage canvas;
    canvas.width = screen_w;
    canvas.height = screen_h;
    canvas.pixels.assign(static_cast<size_t>(screen_w) * static_cast<size_t>(screen_h), 255);

    int ox = (screen_w - dw) / 2;
    int oy = (dh < screen_h) ? (screen_h - dh) / 2 : 0;
    int copy_w = std::min(dw, screen_w);
    int copy_h = std::min(dh, screen_h);
    int src_ox = (ox < 0) ? -ox : 0;
    if (ox < 0) ox = 0;

    for (int y = 0; y < copy_h; ++y) {
        std::memcpy(&canvas.pixels[static_cast<size_t>(oy + y) * screen_w + ox],
                    &scaled.pixels[static_cast<size_t>(y) * dw + src_ox],
                    static_cast<size_t>(copy_w));
    }
    return canvas;
}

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
                             int* out_sub_count) {
    if (zoom <= 1.01f) {
        center_x_norm = 0.5f;
        center_y_norm = 0.5f;
        return render_for_screen(src, screen_w, screen_h, mode, do_auto_crop, do_dither, sub_index, out_sub_count);
    }
    if (out_sub_count) *out_sub_count = 1;
    if (src.empty() || screen_w <= 0 || screen_h <= 0) return GrayImage();

    float z = std::max(1.0f, std::min(zoom, 4.0f));
    GrayImage work = prepare_work_image(src, screen_w, screen_h, mode, do_auto_crop, sub_index, out_sub_count);

    double sx = static_cast<double>(screen_w) / static_cast<double>(work.width);
    double sy = static_cast<double>(screen_h) / static_cast<double>(work.height);
    double base_scale = (mode == FitMode::FitWidth) ? sx : std::min(sx, sy);
    double total_scale = base_scale * static_cast<double>(z);

    double virt_w = static_cast<double>(work.width) * total_scale;
    double virt_h = static_cast<double>(work.height) * total_scale;

    int ix0 = 0, iy0 = 0;
    int iw = work.width, ih = work.height;
    int dw = screen_w, dh = screen_h;

    if (virt_w <= screen_w) {
        center_x_norm = 0.5f;
        ix0 = 0;
        iw = work.width;
        dw = std::max(1, std::min(screen_w, static_cast<int>(std::lround(virt_w))));
    } else {
        double vis_w = static_cast<double>(screen_w) / total_scale;
        float half_x = static_cast<float>((vis_w * 0.5) / static_cast<double>(work.width));
        center_x_norm = std::max(half_x, std::min(1.0f - half_x, center_x_norm));
        double fx0 = static_cast<double>(center_x_norm) * work.width - vis_w * 0.5;
        ix0 = std::max(0, std::min(work.width - 1, static_cast<int>(std::floor(fx0))));
        iw = std::max(1, std::min(work.width - ix0, static_cast<int>(std::ceil(vis_w))));
        dw = screen_w;
    }

    if (virt_h <= screen_h) {
        center_y_norm = 0.5f;
        iy0 = 0;
        ih = work.height;
        dh = std::max(1, std::min(screen_h, static_cast<int>(std::lround(virt_h))));
    } else {
        double vis_h = static_cast<double>(screen_h) / total_scale;
        float half_y = static_cast<float>((vis_h * 0.5) / static_cast<double>(work.height));
        center_y_norm = std::max(half_y, std::min(1.0f - half_y, center_y_norm));
        double fy0 = static_cast<double>(center_y_norm) * work.height - vis_h * 0.5;
        iy0 = std::max(0, std::min(work.height - 1, static_cast<int>(std::floor(fy0))));
        ih = std::max(1, std::min(work.height - iy0, static_cast<int>(std::ceil(vis_h))));
        dh = screen_h;
    }

    // Crop only the visible source rectangle to keep RAM and CPU minimal on PB618
    GrayImage crop;
    crop.width = iw;
    crop.height = ih;
    crop.pixels.resize(static_cast<size_t>(iw) * static_cast<size_t>(ih));
    for (int y = 0; y < ih; ++y) {
        std::memcpy(&crop.pixels[static_cast<size_t>(y) * iw],
                    &work.pixels[static_cast<size_t>(iy0 + y) * work.width + ix0],
                    static_cast<size_t>(iw));
    }

    GrayImage scaled = resize_gray(crop, dw, dh);
    if (do_dither) {
        dither_16_levels(scaled);
    }

    GrayImage canvas;
    canvas.width = screen_w;
    canvas.height = screen_h;
    canvas.pixels.assign(static_cast<size_t>(screen_w) * static_cast<size_t>(screen_h), 255);

    int ox = (screen_w - dw) / 2;
    int oy = (screen_h - dh) / 2;
    for (int y = 0; y < dh; ++y) {
        std::memcpy(&canvas.pixels[static_cast<size_t>(oy + y) * screen_w + ox],
                    &scaled.pixels[static_cast<size_t>(y) * dw],
                    static_cast<size_t>(dw));
    }
    return canvas;
}

GrayImage make_cover_thumb(const GrayImage& src, int thumb_w, int thumb_h) {
    if (src.empty() || thumb_w <= 0 || thumb_h <= 0) return GrayImage();
    double sx = static_cast<double>(thumb_w) / static_cast<double>(src.width);
    double sy = static_cast<double>(thumb_h) / static_cast<double>(src.height);
    double scale = std::max(sx, sy);
    int sw = std::max(thumb_w, static_cast<int>(std::lround(src.width * scale)));
    int sh = std::max(thumb_h, static_cast<int>(std::lround(src.height * scale)));
    GrayImage scaled = resize_gray(src, sw, sh);

    GrayImage out;
    out.width = thumb_w;
    out.height = thumb_h;
    out.pixels.resize(static_cast<size_t>(thumb_w) * static_cast<size_t>(thumb_h));
    int ox = (sw - thumb_w) / 2;
    int oy = (sh - thumb_h) / 2;
    for (int y = 0; y < thumb_h; ++y) {
        std::memcpy(&out.pixels[static_cast<size_t>(y) * thumb_w],
                    &scaled.pixels[static_cast<size_t>(oy + y) * sw + ox],
                    static_cast<size_t>(thumb_w));
    }
    dither_16_levels(out);
    return out;
}

bool save_pmgr(const std::string& path, const GrayImage& img) {
    if (img.empty()) return false;
    std::vector<uint8_t> buf;
    buf.resize(12 + img.pixels.size());
    std::memcpy(&buf[0], "PMGR", 4);
    uint32_t w = static_cast<uint32_t>(img.width);
    uint32_t h = static_cast<uint32_t>(img.height);
    std::memcpy(&buf[4], &w, 4);
    std::memcpy(&buf[8], &h, 4);
    std::memcpy(&buf[12], img.pixels.data(), img.pixels.size());
    return fs::write_file_bytes(path, buf.data(), buf.size());
}

bool load_pmgr(const std::string& path, GrayImage& out) {
    out = GrayImage();
    std::vector<uint8_t> buf;
    if (!fs::read_file_bytes(path, buf)) return false;
    if (buf.size() < 12 || std::memcmp(&buf[0], "PMGR", 4) != 0) return false;
    uint32_t w = 0, h = 0;
    std::memcpy(&w, &buf[4], 4);
    std::memcpy(&h, &buf[8], 4);
    if (w == 0 || h == 0 || w > 4096 || h > 4096) return false;
    size_t expected = static_cast<size_t>(w) * static_cast<size_t>(h);
    if (buf.size() != 12 + expected) return false;
    out.width = static_cast<int>(w);
    out.height = static_cast<int>(h);
    out.pixels.assign(buf.begin() + 12, buf.end());
    return true;
}

bool encode_gray_jpeg(const GrayImage& src, int quality, std::vector<uint8_t>& out) {
    out.clear();
    if (src.empty()) return false;
    return stbi_write_jpg_to_func(stbi_vec_write, &out, src.width, src.height, 1,
                                  src.pixels.data(), quality) != 0;
}

bool compress_page_for_pb618(const uint8_t* in_data, size_t in_size,
                             int max_w, int max_h,
                             std::vector<uint8_t>& out_jpeg) {
    GrayImage g;
    if (!decode_to_gray(in_data, in_size, g)) return false;
    if (g.width > max_w || g.height > max_h) {
        double sx = static_cast<double>(max_w) / static_cast<double>(g.width);
        double sy = static_cast<double>(max_h) / static_cast<double>(g.height);
        double s = std::min(sx, sy);
        int nw = std::max(1, static_cast<int>(std::lround(g.width * s)));
        int nh = std::max(1, static_cast<int>(std::lround(g.height * s)));
        g = resize_gray(g, nw, nh);
    }
    return encode_gray_jpeg(g, 82, out_jpeg);
}

} // namespace img
} // namespace pm
