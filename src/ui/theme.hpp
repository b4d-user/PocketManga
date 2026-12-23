#pragma once

#include <cstdint>

namespace pm {
namespace theme {

// High-contrast monochrome palette for E-Ink Carta (16 grays)
static const uint8_t BLACK = 0;
static const uint8_t DARK_GRAY = 68;
static const uint8_t MID_GRAY = 136;
static const uint8_t LIGHT_GRAY = 204;
static const uint8_t PALE_GRAY = 238;
static const uint8_t WHITE = 255;

static const int HEADER_H = 58;
static const int NAVBAR_H = 64;
static const int PAD = 16;

// Font sizes (px at 212 DPI)
static const int FONT_TITLE = 26;
static const int FONT_BODY = 20;
static const int FONT_SMALL = 16;
static const int FONT_TINY = 14;

} // namespace theme
} // namespace pm
