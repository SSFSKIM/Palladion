#include "caption.h"

#include <array>
#include <cstdio>

namespace palladion::daemon::jobs {
namespace {

// Five columns by seven rows a letter, a row per byte, the leftmost column the highest of five bits.
struct Letter {
  char c;
  std::array<std::uint8_t, 7> rows;
};
constexpr Letter kFace[] = {
    {'0', {14, 17, 19, 21, 25, 17, 14}}, {'1', {4, 12, 4, 4, 4, 4, 14}},     {'2', {14, 17, 1, 2, 4, 8, 31}},
    {'3', {31, 2, 4, 2, 1, 17, 14}},     {'4', {2, 6, 10, 18, 31, 2, 2}},    {'5', {31, 16, 30, 1, 1, 17, 14}},
    {'6', {6, 8, 16, 30, 17, 17, 14}},   {'7', {31, 1, 2, 4, 8, 8, 8}},      {'8', {14, 17, 17, 14, 17, 17, 14}},
    {'9', {14, 17, 17, 15, 1, 2, 12}},   {'#', {10, 10, 31, 10, 31, 10, 10}}, {'f', {6, 9, 8, 28, 8, 8, 8}},
    {':', {0, 4, 4, 0, 4, 4, 0}},        {'.', {0, 0, 0, 0, 0, 12, 12}},
};
constexpr std::uint32_t kScale = 2, kAdvance = 6 * kScale, kPad = 4;

}  // namespace

std::uint32_t caption_height() { return 7 * kScale + 2 * kPad; }

std::string caption_text(std::uint32_t cell, std::int64_t frame, double seconds) {
  const auto tenths = static_cast<long long>(seconds * 10 + 1e-6);
  char b[80];
  std::snprintf(b, sizeof b, "#%u  f%lld  %lld:%02lld.%lld", cell, static_cast<long long>(frame), tenths / 600,
                tenths / 10 % 60, tenths % 10);
  return b;
}

void draw_caption(std::string_view text, std::span<std::uint8_t> sheet, std::uint32_t sheet_w, std::uint32_t x0,
                  std::uint32_t y0, std::uint32_t width) {
  std::uint32_t x = kPad;
  for (char c : text) {
    if (x + 5 * kScale > width) return;
    for (const Letter& l : kFace) {
      if (l.c != c) continue;
      for (std::uint32_t y = 0; y < 7 * kScale; ++y)
        for (std::uint32_t i = 0; i < 5 * kScale; ++i)
          if (l.rows[y / kScale] >> (4 - i / kScale) & 1)
            for (int channel = 0; channel < 3; ++channel)
              sheet[(std::size_t(y0 + kPad + y) * sheet_w + x0 + x + i) * 3 + std::size_t(channel)] = 230;
    }
    x += kAdvance;
  }
}

}  // namespace palladion::daemon::jobs
