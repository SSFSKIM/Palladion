// Private eight-step CPU probe for regions/tests/grid_test.cpp. See no_view_fold.md.
// Read(k,p) returns all eight binary16 words from the independently built dense
// oracle. No view ports, eight nonempty steps, background as uploaded (linear).
#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <memory>
#include <ostream>
#include <sstream>
#include <stdexcept>
#include <string>

namespace no_view_fold {
using U = std::uint32_t;
using Count = std::uint64_t;
using Raw = std::array<std::uint16_t, 8>;
using RGB = std::array<float, 3>;

struct Sample {
  std::array<U, 3> linear;
  U rgba;
  U splits;  // bit k: raw[k-1] != raw[k], including point alpha
};

struct Traffic {
  Count y5 = 0, reads = 0, stores = 0, padding = 0, pictures = 0, map_words = 0;
  Count run_bytes = 0, map_bytes = 0;
};

struct Report {
  Count pixels = 0, active = 0, products = 0, live = 0, repeats = 0, point_only = 0;
  Traffic dense, serial, direct;

  friend std::ostream& operator<<(std::ostream& out, const Report& r) {
    const Count plane = r.pixels * sizeof(Raw);
    out << "pixels=" << r.pixels << " active_pixels=" << r.active << " keys=" << r.products
        << " interval_peak=" << r.live << " repeats=" << r.repeats << " point_only=" << r.point_only
        << " oracle_Y5_B=" << 8*plane << " distinct_Y5_B=" << r.products*plane;
    auto arm = [&](const char* name, const Traffic& t, Count stride) {
      const Count state = t.run_bytes + t.map_bytes;
      out << ' ' << name << "{Y5=" << t.y5 << " run_R=" << t.reads << " run_W=" << t.stores
          << " pad_in_W=" << t.padding << " pic_W=" << t.pictures << " tile_R=" << t.map_words
          << " Y5_run_IO_B=" << sizeof(Raw)*t.y5 + stride*(t.reads+t.stores)
          << " run_B=" << t.run_bytes << " map_B=" << t.map_bytes
          << " peak_8_B=" << 8*plane + state
          << " peak_distinct_B=" << r.products*plane + state;
      if (stride) out << " if_JIT_B=" << r.live*plane + state << " if_one_slot_B=" << plane + state;
      out << '}';
    };
    arm("dense64", r.dense, 64);
    arm("serial32", r.serial, 32);
    arm("direct", r.direct, 0);
    return out;
  }
};

namespace detail {
struct Run {
  std::array<float, 4> ow, s, closed;
  Raw raw;
};
struct Compact {
  Raw raw;
  RGB closed;
  float length;
};
static_assert(sizeof(Raw) == 16 && sizeof(Run) == 64 && sizeof(Compact) == 32 && sizeof(Sample) == 20);

[[noreturn]] inline void fail(const char* why, U p, U k) {
  throw std::runtime_error(std::string("no_view_fold: ") + why + " pixel=" + std::to_string(p) +
                           " step=" + std::to_string(k));
}

inline float encode(float x) {
  const float a = std::abs(x);
  const float e = a <= .0031308f ? 12.92f*a : 1.055f*std::pow(a, 1.f/2.4f) - .055f;
  return x < 0 ? -e : e;
}
inline float decode(float x) {
  const float a = std::abs(x);
  const float d = a <= .04045f ? a/12.92f : std::pow((a+.055f)/1.055f, 2.4f);
  return x < 0 ? -d : d;
}
inline float half(std::uint16_t word) { return float(std::bit_cast<_Float16>(word)); }

// compose.slang::closeRun where the accumulated scene weight is always zero.
inline float light(const Raw& raw, U c, float sum, float n) {
  const float a = half(raw[3]);
  if (a == 1) return decode(half(raw[c]));
  const float b = sum / n;
  if (a == 0) return b;
  return decode(half(raw[c]) + (1-a)*encode(b));
}

// Only the two candidates reconstruct background. Don't replace ordered
// addition by a multiply or cancel the division against the run weight.
inline void emit(RGB& closed, const Raw& raw, float n, const RGB& bg) {
  RGB sum = bg;
  for (U j = 1; j < U(n); ++j)
    for (U c = 0; c < 3; ++c) sum[c] += bg[c];
  for (U c = 0; c < 3; ++c) closed[c] += (n/8.f)*light(raw, c, sum[c], n);
}

inline Sample picture(const RGB& rgb, U splits, Traffic& t, U p) {
  Sample result{{}, 0xff000000u, splits};
  for (U c = 0; c < 3; ++c) {
    if (!std::isfinite(rgb[c])) fail("nonfinite linear", p, 7);
    result.linear[c] = std::bit_cast<U>(rgb[c]);
    const float e = encode(std::clamp(rgb[c], 0.f, 1.f));
    result.rgba |= U(std::floor(e*255.f + .5f)) << (8*c);
  }
  ++t.pictures;
  return result;
}

inline void check_color(const char* arm, U p, const Sample& got, const Sample& want) {
  if (got.linear == want.linear && got.rgba == want.rgba) return;
  std::ostringstream msg;
  msg << "no_view_fold: " << arm << " pixel=" << p << " step=7 hex actual/expected:";
  for (const auto& sample : {got, want})
    msg << std::hex << " [" << sample.linear[0] << ',' << sample.linear[1] << ',' << sample.linear[2]
        << " rgba=" << sample.rgba << ']';
  throw std::runtime_error(msg.str());
}

struct Ignore { void operator()(U, const Sample&) const {} };
}  // namespace detail

template<class Plan, class Read, class Verify = detail::Ignore>
Report compare(const Plan& plan, const RGB& bg, Read read, Verify verify = {}) {
  using namespace detail;
  const U w = plan.width(), h = plan.height();
  if (!w || !h || Count(w)*h > UINT32_MAX || plan.steps() != 8 || !plan.description ||
      plan.description->overlay.size() != 8 || plan.single_run())
    throw std::invalid_argument("no_view_fold: expected eight dense overlay inputs");
  const auto& scene = plan.description->scene3;
  if (scene && (!scene->draws.empty() || !scene->lights.empty() || !scene->cards.empty() ||
                scene->environment != RGB{}))
    throw std::invalid_argument("no_view_fold: scene port may be present");
  Report r;
  const auto& steps = plan.description->overlay;
  for (const auto& step : steps)
    if (!step || step->draws.empty()) throw std::invalid_argument("no_view_fold: absent step");
  // today.cpp uses the section hash and a common frame size. For a
  // just-in-time schedule without rebuilding, A,B,A needs two planes.
  std::array<Count, 8> live{};
  for (U k = 0; k < 8; ++k) {
    bool first = true;
    for (U j = 0; j < k; ++j)
      if (steps[j]->hash == steps[k]->hash) first = false;
    if (!first) continue;
    ++r.products;
    U last = k;
    for (U j = k+1; j < 8; ++j)
      if (steps[j]->hash == steps[k]->hash) last = j;
    for (U j = k; j <= last; ++j) ++live[j];
  }
  r.live = *std::max_element(live.begin(), live.end());
  const U pixels = w*h, cols = (w-1)/8+1, rows = (h-1)/8+1, tiles = cols*rows;
  const bool local = plan.local();
  const auto map = plan.tiles();
  const U active_tiles = local ? plan.active() : tiles;
  r.pixels = pixels;
  if (local && map.size() != Count(tiles)+active_tiles)
    throw std::invalid_argument("no_view_fold: wrong map size");
  // Verify the physical slot order independently of the middle-pass loop.
  U rank = 0;
  for (U t = 0; t < tiles; ++t) {
    if (local && !map[t]) continue;
    if (local && (rank >= active_tiles || map[t] != rank+1 || map[tiles+rank] != t))
      throw std::invalid_argument("no_view_fold: inconsistent tile list");
    ++rank;
    r.active += std::min(8u, w-t%cols*8) * std::min(8u, h-t/cols*8);
  }
  if (rank != active_tiles) throw std::invalid_argument("no_view_fold: wrong active count");

  // Only one result plane (test evidence). State allocations do not overlap.
  auto ref = std::make_unique_for_overwrite<Sample[]>(pixels);
  {
    auto& d = r.dense;
    d.run_bytes = sizeof(Run)*r.pixels;
    d.map_bytes = sizeof(U);  // common fragment dummy
    auto state = std::make_unique_for_overwrite<Run[]>(pixels);
    for (U k = 0; k < 8; ++k) {
      for (U p = 0; p < pixels; ++p) {
        const Raw raw = read(k, p);
        ++d.y5;
        Run run{{bg[0],bg[1],bg[2],0}, {0,0,0,1}, {}, raw};
        if (!k) ref[p].splits = 0;
        else {
          const Run prev = state[p];
          ++d.reads;
          run.closed = prev.closed;
          if (prev.raw == raw) {
            ++r.repeats;
            for (U c = 0; c < 4; ++c) {
              run.ow[c] = prev.ow[c] + run.ow[c];
              run.s[c] = prev.s[c] + run.s[c];
            }
          } else {
            if (local && !map[p/w/8*cols + p%w/8]) fail("raw changed on held tile", p, k);
            ref[p].splits |= 1u << k;
            r.point_only += std::equal(raw.begin(), raw.begin()+4, prev.raw.begin());
            for (U c = 0; c < 3; ++c)
              run.closed[c] += (prev.s[3]/8.f)*light(prev.raw, c, prev.ow[c], prev.s[3]);
          }
        }
        if (k == 7) {
          RGB color;
          for (U c = 0; c < 3; ++c)
            color[c] = run.closed[c] + (run.s[3]/8.f)*light(raw, c, run.ow[c], run.s[3]);
          ref[p] = picture(color, ref[p].splits, d, p);
          verify(p, static_cast<const Sample&>(ref[p]));
        } else {
          state[p] = run;
          ++d.stores;
        }
      }
    }
  }

  {
    auto& s = r.serial;
    const Count slots = local ? std::max<Count>(1, 64ull*active_tiles) : pixels;
    s.run_bytes = sizeof(Compact)*slots;
    s.map_bytes = local ? map.size_bytes() : sizeof(U);
    auto state = std::make_unique_for_overwrite<Compact[]>(slots);
    if (!active_tiles) {
      state[0] = {};
      ++s.stores;
      ++s.padding;
    }
    // Full-width passes: inverse at opening/last, compact list in the middle.
    // Held pixels read the last record once, not a retained opening plane.
    for (U k = 0; k < 8; ++k) {
      const bool middle = local && k && k != 7;
      for (U i = 0; i < (middle ? active_tiles : tiles); ++i) {
        const U t = middle ? map[tiles+i] : i;
        const U block = middle ? i+1 : local ? map[t] : 1;
        s.map_words += local;
        if (!block && k != 7) continue;
        for (U lane = 0; lane < 64; ++lane) {
          const U x = t%cols*8 + lane%8, y = t/cols*8 + lane/8;
          const Count slot = local && block ? Count(block-1)*64 + lane : Count(y)*w + x;
          if (x >= w || y >= h) {
            if (!k && local && block) {
              state[slot] = {};
              ++s.stores;
              ++s.padding;
            }
            continue;
          }
          const U p = y*w+x;
          const Raw raw = read(k, p);
          ++s.y5;
          Compact run{raw, {}, block ? 1.f : 8.f};
          if (block && k) {
            const Compact prev = state[slot];
            ++s.reads;
            run.closed = prev.closed;
            const bool split = prev.raw != raw;
            if (split != bool(ref[p].splits & (1u << k))) fail("serial boundary", p, k);
            if (split) emit(run.closed, prev.raw, prev.length, bg);
            else run.length = prev.length + 1;
          }
          if (k != 7) {
            state[slot] = run;
            ++s.stores;
          } else {
            emit(run.closed, run.raw, run.length, bg);
            // Active splits checked on every transition, not saved in the slot.
            if (!block && ref[p].splits) fail("serial held", p, k);
            check_color("serial", p, picture(run.closed, 0, s, p), ref[p]);
          }
        }
      }
    }
  }

  // Pixel-major scan. One live raw record plus incoming; no exposure array
  // or run spill. The prefix of the existing map alone is sufficient.
  auto& g = r.direct;
  g.map_bytes = local ? Count(tiles)*sizeof(U) : 0;
  for (U t = 0; t < tiles; ++t) {
    const bool held = local && !map[t];
    g.map_words += local;
    for (U lane = 0; lane < 64; ++lane) {
      const U x = t%cols*8 + lane%8, y = t/cols*8 + lane/8;
      if (x >= w || y >= h) continue;
      const U p = y*w+x;
      Raw open = read(0, p);
      ++g.y5;
      RGB color{};
      U begin = 0, splits = 0;
      if (!held) {
        for (U k = 1; k < 8; ++k) {
          const Raw next = read(k, p);
          ++g.y5;
          if (next == open) continue;
          splits |= 1u << k;
          emit(color, open, float(k-begin), bg);
          open = next;
          begin = k;
        }
      }
      emit(color, open, float(8-begin), bg);
      if (splits != ref[p].splits) fail("direct boundary", p, std::countr_zero(splits ^ ref[p].splits));
      check_color("direct", p, picture(color, splits, g, p), ref[p]);
    }
  }

  // Identities are assertions, not the source of instrumented counts.
  const auto& d = r.dense;
  const auto& s = r.serial;
  if (d.y5 != 8*r.pixels || d.reads != 7*r.pixels || d.stores != d.reads ||
      s.y5 != r.pixels + 7*r.active || g.y5 != s.y5 || s.reads != 7*r.active ||
      s.stores != s.reads+s.padding || s.padding+r.active != s.run_bytes/sizeof(Compact) ||
      d.pictures != pixels || s.pictures != pixels || g.pictures != pixels ||
      s.map_words != (local ? 2ull*tiles + 6ull*active_tiles : 0) ||
      g.map_words != (local ? tiles : 0) || plan.run_bytes() != 2*s.run_bytes)
    throw std::logic_error("no_view_fold: traffic or slot mismatch");
  return r;
}
}  // namespace no_view_fold
