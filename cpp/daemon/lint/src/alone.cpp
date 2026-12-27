#include "palladion/daemon/lint/alone.h"

#include <algorithm>
#include <cstdlib>

namespace palladion::daemon::lint {
namespace {

constexpr std::uint32_t kPlaceWidth = 128, kPlaceHeight = 16;  // row_hashes.h
// A place is out of line in a frame where it is this many codes from what it is in either frame beside it, and those two are
// within a third of that of each other.
constexpr int kOutOfLine = 8;
constexpr int kAlike = 3;
// What moves puts places out of line all the time: an edge that crosses one, a wheel's spokes, a wave. So a place counts
// only where, in the frames about this one, none beside it went out of line by a third as much...
constexpr std::int64_t kAbout = 10;  // frames to either side
constexpr int kFaint = 5;            // codes, from which one of those frames has it out of line
constexpr int kQuiet = 3;
// ... and only within a whole block of such places: a thin line that lies along another for one frame is one place wide.
constexpr std::uint32_t kBlocks[][2] = {{2, 4}, {4, 2}};  // across, down
// The codes of all that counts, added up, are at least this, and more than those of any frame about it, half as many again.
constexpr int kEnough = 100;

using Codes = std::vector<int>;  // by place, how far it is out of line, or 0

struct Look {
  explicit Look(const SmallFilm& f) : film(f), places(std::size_t(f.across) * f.down) {}
  const SmallFilm& film;
  const std::size_t places;

  // Empty where a frame that it takes isn't known.
  Codes out_of_line(std::int64_t n) const {
    if (n < 1 || n + 1 >= film.frames) return {};
    const auto before = film.frame(n - 1), it = film.frame(n), after = film.frame(n + 1);
    if (before.size() != 3 * places || it.size() != 3 * places || after.size() != 3 * places) return {};
    Codes out(places);
    for (std::size_t i = 0; i < places; ++i) {
      int off = 0, apart = 0;
      for (std::size_t c = i; c < 3 * places; c += places) {
        off = std::max(off, std::min(std::abs(it[c] - before[c]), std::abs(it[c] - after[c])));
        apart = std::max(apart, std::abs(before[c] - after[c]));
      }
      if (off >= kFaint && apart * kAlike <= off) out[i] = off;
    }
    return out;
  }

  // The most that any place beside each has.
  Codes spread(const Codes& of) const {
    Codes out(places);
    const std::int64_t w = film.across, h = film.down;
    for (std::int64_t y = 0; y < h; ++y)
      for (std::int64_t x = 0; x < w; ++x) {
        int most = 0;
        for (std::int64_t v = std::max<std::int64_t>(y - 1, 0); v < std::min(y + 2, h); ++v)
          for (std::int64_t u = std::max<std::int64_t>(x - 1, 0); u < std::min(x + 2, w); ++u) most = std::max(most, of[std::size_t(v * w + u)]);
        out[std::size_t(y * w + x)] = most;
      }
    return out;
  }

  // Keeps what lies in a whole block of either kind.
  void keep_blocks(Codes& of) const {
    std::vector<char> in(places);
    for (const auto& [w, h] : kBlocks)
      for (std::uint32_t y = 0; y + h <= film.down; ++y)
        for (std::uint32_t x = 0; x + w <= film.across; ++x) {
          const auto each = [&](auto&& f) {
            for (std::uint32_t v = y; v < y + h; ++v)
              for (std::uint32_t u = x; u < x + w; ++u) f(std::size_t(v) * film.across + u);
          };
          bool whole = of[std::size_t(y) * film.across + x] != 0;
          if (whole) each([&](std::size_t i) { whole &= of[i] != 0; });
          if (whole) each([&](std::size_t i) { in[i] = 1; });
        }
    for (std::size_t i = 0; i < places; ++i)
      if (!in[i]) of[i] = 0;
  }
};

int sum(const Codes& of) {
  int s = 0;
  for (const int v : of) s += v;
  return s;
}

}  // namespace

std::vector<Alone> frames_alone(const SmallFilm& film) {
  std::vector<Alone> found;
  const Look look(film);
  if (!look.places) return found;
  // Of the frames about the one that is looked at, by their number.
  std::vector<Codes> about(std::size_t(2 * kAbout + 1));
  const auto of = [&](std::int64_t n) -> Codes& { return about[std::size_t(n % std::int64_t(about.size()))]; };
  for (std::int64_t n = 0; n < std::min(kAbout, film.frames); ++n) of(n) = look.out_of_line(n);
  for (std::int64_t n = 0; n < film.frames; ++n) {
    of(n + kAbout) = look.out_of_line(n + kAbout);
    Codes it = of(n);
    for (int& v : it)
      if (v < kOutOfLine) v = 0;
    if (sum(it) < kEnough) continue;
    Codes near(look.places);
    int most = 0;
    for (std::int64_t k = std::max<std::int64_t>(n - kAbout, 0); k <= n + kAbout; ++k) {
      if (k == n || of(k).empty()) continue;
      for (std::size_t i = 0; i < look.places; ++i) near[i] = std::max(near[i], of(k)[i]);
      most = std::max(most, sum(of(k)));
    }
    near = look.spread(near);
    for (std::size_t i = 0; i < look.places; ++i)
      if (it[i] <= kQuiet * near[i]) it[i] = 0;
    look.keep_blocks(it);
    const int all = sum(it);
    if (all < kEnough || 2 * all <= 3 * most) continue;
    Alone a{.frame = n, .left = 1, .top = 1};
    int counted = 0;
    for (std::uint32_t y = 0; y < film.down; ++y)
      for (std::uint32_t x = 0; x < film.across; ++x) {
        if (!it[std::size_t(y) * film.across + x]) continue;
        ++counted;
        const auto part = [](std::uint32_t place, std::uint32_t size, std::uint32_t of) { return std::min(1.0, double(place) * size / of); };
        a.left = std::min(a.left, part(x, kPlaceWidth, film.width)), a.right = std::max(a.right, part(x + 1, kPlaceWidth, film.width));
        a.top = std::min(a.top, part(y, kPlaceHeight, film.height)), a.bottom = std::max(a.bottom, part(y + 1, kPlaceHeight, film.height));
      }
    a.by = double(all) / counted;
    found.push_back(a);
  }
  return found;
}

}  // namespace palladion::daemon::lint
