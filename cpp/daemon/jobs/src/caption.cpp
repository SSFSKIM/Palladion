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
    {'A', {14, 17, 17, 17, 31, 17, 17}},   {'B', {30, 17, 17, 30, 17, 17, 30}},   {'C', {14, 17, 16, 16, 16, 17, 14}},
    {'D', {28, 18, 17, 17, 17, 18, 28}},   {'E', {31, 16, 16, 30, 16, 16, 31}},   {'F', {31, 16, 16, 30, 16, 16, 16}},
    {'G', {14, 17, 16, 23, 17, 17, 15}},   {'H', {17, 17, 17, 31, 17, 17, 17}},   {'I', {14, 4, 4, 4, 4, 4, 14}},
    {'J', {7, 2, 2, 2, 2, 18, 12}},        {'K', {17, 18, 20, 24, 20, 18, 17}},   {'L', {16, 16, 16, 16, 16, 16, 31}},
    {'M', {17, 27, 21, 21, 17, 17, 17}},   {'N', {17, 17, 25, 21, 19, 17, 17}},   {'O', {14, 17, 17, 17, 17, 17, 14}},
    {'P', {30, 17, 17, 30, 16, 16, 16}},   {'Q', {14, 17, 17, 17, 21, 18, 13}},   {'R', {30, 17, 17, 30, 20, 18, 17}},
    {'S', {15, 16, 16, 14, 1, 1, 30}},     {'T', {31, 4, 4, 4, 4, 4, 4}},         {'U', {17, 17, 17, 17, 17, 17, 14}},
    {'V', {17, 17, 17, 17, 17, 10, 4}},    {'W', {17, 17, 17, 21, 21, 21, 10}},   {'X', {17, 17, 10, 4, 10, 17, 17}},
    {'Y', {17, 17, 17, 10, 4, 4, 4}},      {'Z', {31, 1, 2, 4, 8, 16, 31}},       {'a', {0, 0, 14, 1, 15, 17, 15}},
    {'b', {16, 16, 22, 25, 17, 17, 30}},   {'c', {0, 0, 14, 16, 16, 17, 14}},     {'d', {1, 1, 13, 19, 17, 17, 15}},
    {'e', {0, 0, 14, 17, 31, 16, 14}},     {'g', {0, 15, 17, 17, 15, 1, 14}},     {'h', {16, 16, 22, 25, 17, 17, 17}},
    {'i', {4, 0, 12, 4, 4, 4, 14}},        {'j', {2, 0, 6, 2, 2, 18, 12}},        {'k', {16, 16, 18, 20, 24, 20, 18}},
    {'l', {12, 4, 4, 4, 4, 4, 14}},        {'m', {0, 0, 26, 21, 21, 17, 17}},     {'n', {0, 0, 22, 25, 17, 17, 17}},
    {'o', {0, 0, 14, 17, 17, 17, 14}},     {'p', {0, 0, 30, 17, 30, 16, 16}},     {'q', {0, 0, 13, 19, 15, 1, 1}},
    {'r', {0, 0, 22, 25, 16, 16, 16}},     {'s', {0, 0, 14, 16, 14, 1, 30}},      {'t', {8, 8, 28, 8, 8, 9, 6}},
    {'u', {0, 0, 17, 17, 17, 19, 13}},     {'v', {0, 0, 17, 17, 17, 10, 4}},      {'w', {0, 0, 17, 17, 21, 21, 10}},
    {'x', {0, 0, 17, 10, 4, 10, 17}},      {'y', {0, 0, 17, 17, 15, 1, 14}},      {'z', {0, 0, 31, 2, 4, 8, 31}},
    {'_', {0, 0, 0, 0, 0, 0, 31}},         {'-', {0, 0, 0, 31, 0, 0, 0}},     {'>', {8, 4, 2, 1, 2, 4, 8}},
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
    if ((c & 0xC0) == 0x80) continue;  // the rest of a UTF-8 character: one blank a character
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
