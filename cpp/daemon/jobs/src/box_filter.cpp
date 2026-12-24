#include "box_filter.h"

#include <algorithm>
#include <vector>

namespace palladion::daemon::jobs {
namespace {

// A cell pixel's source columns.
struct Column {
  std::uint32_t first, count;
};

// (sum + n / 2) / n by a multiplication. For sums of n bytes the numerator is below 256 n, and rounding the reciprocal
// up is exact while 256 n^2 <= 2^48; past n = 2^20 it divides.
struct Mean {
  std::uint32_t n;
  std::uint64_t reciprocal;
  explicit Mean(std::uint32_t count) : n(count), reciprocal((std::uint64_t(1) << 48) / count + 1) {}
  std::uint8_t operator()(std::uint32_t sum) const {
    const std::uint32_t a = sum + n / 2;
    return std::uint8_t(n <= (1u << 20) ? (a * reciprocal) >> 48 : a / n);
  }
};

// The source rows of one cell row summed value by value (a loop the compiler vectorizes), then each cell pixel's
// columns summed from that one row.
template <typename Sum>
void cell_row(const std::uint8_t* src, std::size_t stride, std::uint32_t rows, const std::vector<Column>& columns,
              std::vector<Sum>& sums, std::uint8_t* dst) {
  Sum* const acc = sums.data();
  for (std::size_t i = 0; i < stride; ++i) acc[i] = src[i];
  for (std::uint32_t y = 1; y < rows; ++y) {
    const std::uint8_t* const row = src + y * stride;
    for (std::size_t i = 0; i < stride; ++i) acc[i] = Sum(acc[i] + row[i]);
  }
  Mean mean(rows * columns[0].count);
  for (const Column& c : columns) {
    if (rows * c.count != mean.n) mean = Mean(rows * c.count);
    std::uint32_t r = 0, g = 0, b = 0;
    const Sum* s = acc + std::size_t(c.first) * 4;
    for (const Sum* const end = s + std::size_t(c.count) * 4; s != end; s += 4) r += s[0], g += s[1], b += s[2];
    dst[0] = mean(r), dst[1] = mean(g), dst[2] = mean(b);
    dst += 3;
  }
}

}  // namespace

void box_filter(std::span<const std::uint8_t> rgba, std::uint32_t width, std::uint32_t height, std::uint32_t cw,
                std::uint32_t ch, std::span<std::uint8_t> sheet, std::uint32_t sheet_w, std::uint32_t x0,
                std::uint32_t y0, std::uint32_t from, std::uint32_t to) {
  const auto edge = [](std::uint32_t i, std::uint32_t source, std::uint32_t cell) {
    return std::uint32_t(std::uint64_t(i) * source / cell);
  };
  std::vector<Column> columns(cw);
  for (std::uint32_t x = 0; x < cw; ++x) {
    const std::uint32_t first = edge(x, width, cw);
    columns[x] = {first, std::max(first + 1, edge(x + 1, width, cw)) - first};
  }
  const std::size_t stride = std::size_t(width) * 4;
  std::vector<std::uint16_t> narrow(stride);
  std::vector<std::uint32_t> wide;
  for (std::uint32_t y = from; y < std::min(ch, to); ++y) {
    const std::uint32_t first = edge(y, height, ch);
    const std::uint32_t rows = std::max(first + 1, edge(y + 1, height, ch)) - first;
    const std::uint8_t* const src = rgba.data() + first * stride;
    std::uint8_t* const dst = sheet.data() + (std::size_t(y0 + y) * sheet_w + x0) * 3;
    if (rows <= 257) {  // 257 bytes at most 255 fill 16 bits
      cell_row(src, stride, rows, columns, narrow, dst);
    } else {
      wide.resize(stride);
      cell_row(src, stride, rows, columns, wide, dst);
    }
  }
}

}  // namespace palladion::daemon::jobs
