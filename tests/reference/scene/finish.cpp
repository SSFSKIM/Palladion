#include "finish.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <span>
#include <sstream>
#include <stdexcept>
#include <thread>

namespace palladion::reference::scene {
namespace {

struct Width {
  double of_height, share;
};
constexpr std::array<Width, 3> kBloom{{{5.0 / 1080, 0.40}, {22.0 / 1080, 0.33}, {95.0 / 1080, 0.27}}};
constexpr std::array<Width, 2> kHalation{{{7.0 / 1080, 0.7}, {20.0 / 1080, 0.3}}};
const Vec kRed{1, 0.22, 0.04};

double top(const Vec& c) { return std::max({c.x, c.y, c.z}); }
template <class F>
Vec each(const Vec& c, F&& f) { return {f(c.x), f(c.y), f(c.z)}; }

template <class F>
void in_rows(int rows, int threads, F&& f) {
  std::atomic<int> next = 0;
  std::vector<std::jthread> pool;
  for (int i = 0; i < std::max(1, std::min(threads, rows)); ++i)
    pool.emplace_back([&] {
      for (int y; (y = next++) < rows;) f(y);
    });
}

/// How much of a part's light comes to each pixel along one side: by how many parts the pixel begins after it.
class Along {
 public:
  Along(int cells, double sigma) : cells_(cells), reach_(int(std::ceil(9 * sigma + 2)) * cells) {
    // Of the Gaussian between two stretches: its second integral at their ends' distances.
    const auto twice = [&](double x) { return x * 0.5 * std::erfc(-x / (sigma * std::numbers::sqrt2)) + sigma * std::exp(-x * x / (2 * sigma * sigma)) / std::sqrt(2 * kPi); };
    const double part = 1.0 / cells;
    for (int k = -reach_; k <= reach_; ++k) {
      const double x = double(k) / cells;
      of_.push_back(std::max(0.0, twice(x + 1) - twice(x) - twice(x + 1 - part) + twice(x - part)));
    }
  }
  int from(int pixel) const { return pixel * cells_ - reach_; }
  int to(int pixel) const { return pixel * cells_ + reach_; }  // with it
  double operator()(int pixel, int part) const { return of_[std::size_t(pixel * cells_ - part + reach_)]; }

 private:
  int cells_, reach_;
  std::vector<double> of_;
};

double late(double v, double room) { return room > 0 ? v / std::pow(1 + std::pow(v / room, 4), 0.25) : 0; }

}  // namespace

Vec gives_bloom(const Vec& h, double from) {
  const double m = top(h);
  return m > from && m > 0 ? h * ((m - from) / m) : Vec{};
}
double gives_halation(const Vec& h, double from) { return std::max(top(h) - std::max(from, 1.0), 0.0); }
Vec gives_glare(const Vec& n, const Vec& h) {
  const double m = top(h);
  return m > 1 ? each(n, [](double v) { return std::max(v, 0.0); }) * (1 - 1 / m) : Vec{};
}

void Places::put(std::map<Key, Sum>& to, double step, const Sum& of) {
  Key key;
  for (int k = 0; k < 3; ++k) {
    key[std::size_t(k)] = std::int32_t(std::floor(encode(of.x[k] / of.places) / step));
    key[std::size_t(k) + 3] = std::int32_t(std::floor(encode(of.y[k] / of.places) / step));
  }
  Sum& s = to[key];
  s.places += of.places, s.x += of.x, s.y += of.y;
}
namespace {
constexpr double kStep = 1.0 / 48;
}
void Places::add(const Vec& x, const Vec& y, const std::array<std::pair<Vec, Vec>, 2>* halves) {
  ++many_;
  put(whole_, kStep, {1, x, y});
  if (!halves) return put(halves_, kStep, {1, x, y});
  const auto differ = [](const Vec& a, const Vec& b) { return std::fabs(a.x - b.x) + std::fabs(a.y - b.y) + std::fabs(a.z - b.z) > 1e-5; };
  for (const auto& [hx, hy] : *halves) put(halves_, kStep, {0.5, hx * 0.5, hy * 0.5}), told_apart_ |= differ(hx, x) || differ(hy, y);
}
void Places::add(const Places& more) {
  many_ += more.many_, told_apart_ |= more.told_apart_;
  for (const auto& [_, s] : more.whole_) put(whole_, kStep, s);
  for (const auto& [_, s] : more.halves_) put(halves_, kStep, s);
}
void Places::write(std::vector<float>& to) const {
  const auto put_all = [&](std::map<Key, Sum> of, double sign) {
    for (double step = 2 * kStep; of.size() > 96; step *= 2) {
      std::map<Key, Sum> fewer;
      for (const auto& [_, s] : of) put(fewer, step, s);
      of = std::move(fewer);
    }
    for (const auto& [_, s] : of) {
      const Vec x = s.x / s.places, y = s.y / s.places;
      for (const double v : {sign * s.places / many_, x.x, x.y, x.z, y.x, y.y, y.z}) to.push_back(float(v));
    }
  };
  if (!(many_ > 0)) return;
  put_all(whole_, 1);
  if (told_apart_) put_all(halves_, -1);
}

Shoulder::Shoulder(const std::function<double(double)>& own, const std::function<double(double)>& bright, double peak) {
  constexpr int kStop = 512, kFrom = -14, kTo = 50;
  const double most = own(std::exp2(kTo));
  const bool ends = own(std::exp2(20)) >= most * (1 - 1e-9);
  double last = std::exp2(kTo);
  if (ends) {  // the least light that shows as much as any
    double low = std::exp2(kFrom), high = std::exp2(20);
    for (int i = 0; i < 200; ++i) {
      const double middle = std::sqrt(low * high);
      (own(middle) >= most * (1 - 1e-13) ? high : low) = middle;
    }
    last = high;
  }
  bool alike = true;
  for (int i = kFrom * kStop; i <= kTo * kStop; ++i) {
    const double l = std::exp2(double(i) / kStop);
    if (l >= last) break;
    const double u = own(l), v = bright(l);
    if (alike && std::fabs(u - v) <= 1e-12 * std::max(1.0, u)) {
      same_ = u;
      continue;
    }
    if (alike) own_.push_back(same_), bright_.push_back(same_);
    alike = false;
    if (u > own_.back() && v > bright_.back()) own_.push_back(u), bright_.push_back(v);
  }
  if (alike) {
    same_ = INFINITY;  // a look that knows no screen
    return;
  }
  own_.push_back(ends ? most : peak), bright_.push_back(ends ? bright(last) : 100);
}
namespace {
double between(const std::vector<double>& from, const std::vector<double>& to, double v) {
  const std::size_t i = std::size_t(std::upper_bound(from.begin(), from.end(), v) - from.begin());
  if (i == 0) return to.front();
  if (i == from.size()) return to.back();
  return to[i - 1] + (to[i] - to[i - 1]) * (v - from[i - 1]) / (from[i] - from[i - 1]);
}
}  // namespace
double Shoulder::up(double s) const { return s <= same_ ? s : std::max(between(own_, bright_, s), s); }
double Shoulder::down(double h) const { return h <= same_ ? h : between(bright_, own_, h); }

Vec placed(const Shoulder& shoulder, const Finish& f, const Vec& x, const Vec& y, const Vec& comes) {
  const Vec own = gives_bloom(y, f.bloom_from) * f.bloom + kRed * (f.halation * gives_halation(y, f.bloom_from));
  const double s = top(x), most = top(own), t = top(comes), a = std::max(shoulder.up(s), top(y));
  const Vec more = most < t ? comes * (1 - most / t) : s > 0 ? x * ((t - most) / s) : Vec{};
  const Vec h = (s > 0 ? x * (a / s) : x) + more;
  const double m = top(h);
  return m > 0 ? h * (std::max(s + shoulder.down(m) - shoulder.down(a), 0.0) / m) : h;
}

int cells_for(int height) { return std::max(1, int(std::ceil(5 / (kBloom[0].of_height * height) - 1e-9))); }

Spread spread(const std::vector<float>& of, int n, int width, int height, int cells, double sigma, int threads, const std::vector<float>* error) {
  const std::size_t w = std::size_t(width), h = std::size_t(height), s = std::size_t(cells), k = std::size_t(n);
  if (of.size() != w * h * s * s * k) throw std::invalid_argument("light that spreads is told for each part of each pixel");
  Spread out;
  const Along by(cells, sigma);
  std::vector<double> across(w * h * s * k), in_x(w), in_y(h);  // a row of parts by pixels
  const auto inside = [&](std::vector<double>& in, int many) {
    for (int p = 0; p < many; ++p)
      for (int c = std::max(0, by.from(p)); c <= std::min(many * cells - 1, by.to(p)); ++c) in[std::size_t(p)] += by(p, c);
  };
  inside(in_x, width), inside(in_y, height);
  in_rows(height * cells, threads, [&](int row) {
    const std::size_t y = std::size_t(row) / s, j = std::size_t(row) % s;
    for (int x = 0; x < width; ++x)
      for (int c = std::max(0, by.from(x)); c <= std::min(width * cells - 1, by.to(x)); ++c) {
        const double much = by(x, c) * cells;
        const std::size_t from = ((y * w + std::size_t(c) / s) * s * s + j * s + std::size_t(c) % s) * k;
        for (std::size_t i = 0; i < k; ++i) across[(std::size_t(row) * w + std::size_t(x)) * k + i] += much * double(of[from + i]);
      }
  });
  out.light.assign(w * h * k, 0), out.inside.assign(w * h, 0);
  in_rows(height, threads, [&](int y) {
    for (int c = std::max(0, by.from(y)); c <= std::min(height * cells - 1, by.to(y)); ++c) {
      const double much = by(y, c) * cells;
      for (std::size_t i = 0; i < w * k; ++i) out.light[std::size_t(y) * w * k + i] += much * across[std::size_t(c) * w * k + i];
    }
    for (std::size_t x = 0; x < w; ++x) out.inside[std::size_t(y) * w + x] = in_x[x] * in_y[std::size_t(y)];
  });
  if (!error) return out;
  // Pixels err each by itself: the squares add by the squares of what comes of each.
  const Along whole(1, sigma);
  std::vector<double> squares(w * h * k);
  out.squares.assign(w * h * k, 0);
  in_rows(height, threads, [&](int y) {
    for (int x = 0; x < width; ++x)
      for (int c = std::max(0, whole.from(x)); c <= std::min(width - 1, whole.to(x)); ++c)
        for (std::size_t i = 0; i < k; ++i) squares[(std::size_t(y) * w + std::size_t(x)) * k + i] += std::pow(whole(x, c) * double((*error)[(std::size_t(y) * w + std::size_t(c)) * k + i]), 2);
  });
  in_rows(height, threads, [&](int y) {
    for (int c = std::max(0, whole.from(y)); c <= std::min(height - 1, whole.to(y)); ++c) {
      const double much = std::pow(whole(y, c), 2);
      for (std::size_t i = 0; i < w * k; ++i) out.squares[std::size_t(y) * w * k + i] += much * squares[std::size_t(c) * w * k + i];
    }
  });
  return out;
}

double corner(double i, double j, double corners) {
  const double t = std::clamp((i * i + j * j - 0.35) / 1.55, 0.0, 1.0);
  return std::max(1 - corners * t * t * (3 - 2 * t), 0.0);
}

Vec graded(const Finish& f, const Vec& light, double peak) {
  Vec x = light;
  if (f.contrast > 1) {
    const double t = encode(peak), j = std::clamp(encode(f.contrast_around) / t, 0.0001, 0.999);
    x = each(x, [&](double v) {
      const double a = encode(v) / t;
      if (!(a > 0 && a < 1)) return v;
      const double o = std::pow(a / (1 - a), f.contrast) * std::pow(j / (1 - j), 1 - f.contrast);
      return std::isfinite(o) ? decode(t * o / (1 + o)) : decode(t);
    });
  } else if (f.contrast < 1) x = x * std::pow(std::max(luminance(x), 0.000001) / f.contrast_around, f.contrast - 1);
  if (f.saturation != 1) {
    const double y = luminance(x);
    x = Vec{y, y, y} + (x - Vec{y, y, y}) * f.saturation;
  }
  if (f.darks != Vec{} || f.lights != Vec{}) {
    const Vec e = each(x, [](double v) { return encode(v); });
    const double l = std::clamp(luminance(e), 0.0, 1.0);
    x = decode(e + f.darks * std::pow(1 - l, 3) + f.lights * (l * l));
  }
  return x;
}

Vec bent(const Vec& u, double peak) {
  const double m = top(u), room = peak - 1, o = m - 1;
  if (!(o > 0)) return u;
  const Vec shown = each(u, [](double v) { return std::max(v, 0.0); });
  const Vec by_itself = each(shown, [&](double v) {
    const double a = v + 0.035 * o * std::exp(-o / 40);
    return a <= 1 ? a : 1 + late(a - 1, room);
  });
  const double high = 1 + late(o, room), pale = std::exp(-0.35 * (m / high - 1)), y = 0.5 * std::exp(-o / 3);
  const Vec held = each(shown, [&](double v) { return high * (1 - (1 - v / m) * pale); });
  return by_itself * (1 - y) + held * y;
}

namespace {
void told(const std::vector<float>& v, std::size_t n, const char* what) {
  if (v.size() != n) throw std::invalid_argument(std::string("a frame without ") + what + " is not finished");
}
}  // namespace

Added added(const Unfinished& u, const Finish& f, int threads, const std::function<Vec(const Vec&)>& glare_look) {
  const std::size_t w = std::size_t(u.width), pixels = w * std::size_t(u.height), parts = std::size_t(u.cells) * std::size_t(u.cells);
  // What comes to each pixel, and how far that may be off: the widths of one light come from the same pixels, so their errors add.
  Added out{std::vector<Vec>(pixels), std::vector<Vec>(pixels)};
  std::vector<Vec>&more = out.light, &off = out.error;
  const auto comes = [&](const std::vector<float>& of, const std::vector<float>& error, const std::vector<float>& alike, int n, std::span<const Width> widths, auto&& add) {
    told(of, pixels * parts * std::size_t(n), "the light that spreads"), told(error, pixels * std::size_t(n), "that light's error"), told(alike, pixels * std::size_t(n), "what is off alike in that light");
    const Spread last = spread(of, n, u.width, u.height, u.cells, widths.back().of_height * u.height, threads, &error);
    const auto off_by = [&](const Width& width) { return spread(alike, n, u.width, u.height, 1, width.of_height * u.height, threads); };
    const Spread last_off = off_by(widths.back());
    for (const Width& width : widths) {
      const Spread own_off = off_by(width);
      const bool same = &width == &widths.back();
      const Spread own = same ? Spread{} : spread(of, n, u.width, u.height, u.cells, width.of_height * u.height, threads, &error);
      const Spread& s = same ? last : own;
      in_rows(u.height, threads, [&](int y) {
        for (std::size_t p = std::size_t(y) * w; p < (std::size_t(y) + 1) * w; ++p) {
          // What lies past the edge is as bright as the widest width's mean near there.
          const double beyond = std::max(0.0, 1 - s.inside[p]) / last.inside[p];
          for (std::size_t i = 0; i < std::size_t(n); ++i) {
            const std::size_t at = p * std::size_t(n) + i;
            add(p, i, width.share * (s.light[at] + beyond * last.light[at]), width.share * (std::sqrt(s.squares[at]) + beyond * std::sqrt(last.squares[at]) + std::fabs(own_off.light[at] + beyond * last_off.light[at])));
          }
        }
      });
    }
  };
  const auto channel = [](Vec& v, std::size_t i) -> double& { return i == 0 ? v.x : i == 1 ? v.y : v.z; };
  if (f.bloom > 0) {
    comes(u.bloom, u.bloom_error, u.bloom_off, 3, kBloom, [&](std::size_t p, std::size_t i, double light, double error) { channel(more[p], i) += f.bloom * light, channel(off[p], i) += f.bloom * error; });
  }
  if (f.halation > 0) comes(u.halation, u.halation_error, u.halation_off, 1, kHalation, [&](std::size_t p, std::size_t, double light, double error) { more[p] += kRed * (f.halation * light), off[p] += kRed * (f.halation * error); });
  if (f.glare > 0) {
    told(u.glare, pixels * parts * 3, "the light that glares"), told(u.glare_error, pixels * 3, "the error of the light that glares");
    told(u.glare_off, pixels * 3, "what is off alike in the light that glares");
    // By the angle from each part that glares to each pixel. Near by both are seen as wide as they are: by the way from every place
    // of the part to every place of the pixel, on a grid of a thirtieth of a degree, which needs their differences alone.
    struct Source {
      double x, y;
      Vec way, light, error, off;
    };
    constexpr double kNear = 8;  // pixels; the mean of 1 / a^2 over a pixel so far away is what it is at its middle to a two hundredth
    const double c = 2 * u.half_tan / u.height;
    const int fine = std::max(1, int(std::ceil(c * 180 / kPi / u.cells / 0.03))), all = fine * u.cells, wide = all + fine - 1;
    std::vector<double> at, share(std::size_t(wide), 0.0);  // of the pixel's middle, where the part's is held
    for (int d = 0; d < wide; ++d) at.push_back(double(d - fine + 1) / all - 0.5 + 0.5 / u.cells);
    for (int i = 0; i < all; ++i)
      for (int j = 0; j < fine; ++j) share[std::size_t(i - j + fine - 1)] += 1.0 / (all * fine);
    const auto way = [&](double x, double y) { return unit(Vec{c * (x - u.width / 2.0), c * (y - u.height / 2.0), 1}); };
    const auto falls = [](const Vec& a, const Vec& b) {
      const double degrees = 2 * std::asin(std::min(1.0, length(a - b) / 2)) * 180 / kPi;
      return 1 / (degrees * degrees + 0.0625);
    };
    const auto told_at = [&](const std::vector<float>& v, std::size_t p) { return Vec{v[p * 3], v[p * 3 + 1], v[p * 3 + 2]}; };
    std::vector<Source> from;
    for (std::size_t p = 0; p < pixels; ++p) {
      const std::size_t before = from.size();
      for (std::size_t k = 0; k < parts; ++k) {
        const float* e = &u.glare[(p * parts + k) * 3];
        if (!(std::max({e[0], e[1], e[2]}) > 0)) continue;
        const double x = double(p % w) + (double(k % std::size_t(u.cells)) + 0.5) / u.cells, y = double(p / w) + (double(k / std::size_t(u.cells)) + 0.5) / u.cells;
        const Vec to = way(x, y);
        from.push_back({x, y, to, Vec{e[0], e[1], e[2]} * (10 * c * c * std::pow(to.z, 3)), {}, {}});
      }
      // The pixel's errors, on its first part alone.
      if (from.size() == before) continue;
      const double much = 10 * c * c * std::pow(from[before].way.z, 3);
      from[before].error = told_at(u.glare_error, p) * much, from[before].off = told_at(u.glare_off, p) * much;
    }
    in_rows(from.empty() ? 0 : u.height, threads, [&](int y) {
      std::vector<Vec> places(at.size() * at.size());
      for (std::size_t x = 0; x < w; ++x) {
        const double mx = double(x) + 0.5, my = y + 0.5;
        const Vec to = way(mx, my);
        bool placed = false;
        Vec veil, squares, off;
        for (const Source& s : from) {
          double much = 0;
          if (std::fabs(s.x - mx) > kNear || std::fabs(s.y - my) > kNear) much = falls(to, s.way);
          else {
            if (!placed)
              for (std::size_t j = 0; j < at.size(); ++j)
                for (std::size_t i = 0; i < at.size(); ++i) places[j * at.size() + i] = way(mx + at[i], my + at[j]);
            placed = true;
            for (std::size_t j = 0; j < at.size(); ++j)
              for (std::size_t i = 0; i < at.size(); ++i) much += share[i] * share[j] * falls(places[j * at.size() + i], s.way);
          }
          veil += s.light * much, squares += s.error * s.error * (much * much), off += s.off * much;
        }
        veil = veil * f.glare;
        Vec error;
        for (std::size_t i = 0; i < 3; ++i) channel(error, i) = f.glare * (std::sqrt(squares[int(i)]) + std::fabs(off[int(i)]));
        const std::size_t p = std::size_t(y) * w + x;
        if (!glare_look) more[p] += veil, out.error[p] += error;
        else more[p] += glare_look(veil), out.error[p] += each(glare_look(veil + error) - glare_look(veil), [](double v) { return std::fabs(v); });
      }
    });
  }
  return out;
}

Finished finished(const Unfinished& u, const Finish& f, int threads, const Screens* solids, const Output& output) {
  const std::size_t w = std::size_t(u.width), pixels = w * std::size_t(u.height);
  told(u.value, pixels * 3, "its picture"), told(u.value_error, pixels * 3, "its picture's error");
  const Added more = added(u, f, threads, solids ? solids->bright : std::function<Vec(const Vec&)>{});
  const bool by_places = solids && f.spreads();
  std::vector<std::size_t> from(by_places ? pixels + 1 : 0);
  if (by_places) {
    told(u.seen_count, pixels, "what its places show"), told(u.seen_from, pixels, "how many its places are");
    for (std::size_t p = 0; p < pixels; ++p) from[p + 1] = from[p] + std::size_t(u.seen_count[p]);
    told(u.seen, from[pixels] * Places::kNumbers, "what each of its places shows");
  } else if (f.bloom > 0) told(u.taken, pixels * 3, "what its bloom takes"), told(u.taken_error, pixels * 3, "the error of what its bloom takes");
  const auto channel = [](Vec& v, std::size_t i) -> double& { return i == 0 ? v.x : i == 1 ? v.y : v.z; };
  const auto size = [](const Vec& v) { return each(v, [](double x) { return std::fabs(x); }); };
  /// What a pixel is before the corners, and how far that may be off, by channel.
  const auto comes_to = [&](std::size_t p) -> std::pair<Vec, Vec> {
    const Vec x{u.value[p * 3], u.value[p * 3 + 1], u.value[p * 3 + 2]}, x_error{u.value_error[p * 3], u.value_error[p * 3 + 1], u.value_error[p * 3 + 2]};
    const Vec &t = more.light[p], &t_error = more.error[p];
    if (!by_places) {
      if (!(f.bloom > 0)) return {x + t, x_error + t_error};
      const auto at = [&](const std::vector<float>& v) { return Vec{v[p * 3], v[p * 3 + 1], v[p * 3 + 2]} * f.bloom; };
      return {x - at(u.taken) + t, x_error + at(u.taken_error) + t_error};
    }
    // The mean over the places of how each changes: as they are, and as halves of their points have them.
    const auto change = [&](const Vec& comes, double brighter, Vec* halves, Vec* squares) {
      Vec whole, half;
      double told_half = 0;
      for (std::size_t k = from[p]; k < from[p + 1]; ++k) {
        const float* c = &u.seen[k * Places::kNumbers];
        Vec px{c[1], c[2], c[3]}, py{c[4], c[5], c[6]};
        if (brighter != 1) {  // the light of what is seen, and what is written alike
          const double before = solids->shoulder.up(top(px)), after = solids->shoulder.up(top(px) * brighter);
          px = px * brighter, py = py * (before > 0 ? after / before : 1);
        }
        const Vec d = (placed(solids->shoulder, f, px, py, comes) - px) * std::fabs(double(c[0]));
        if (c[0] < 0) half += d, told_half -= double(c[0]);
        else {
          whole += d;
          if (squares) *squares += d * d / double(c[0]);
        }
      }
      if (halves) *halves = told_half > 0 ? half : whole;
      return whole;
    };
    Vec halves, squares;
    const Vec whole = change(t, 1, &halves, &squares), bias = (whole - halves) * 0.5, now = x + whole + bias;
    // What it is off by: by the light that comes; by its own light, which is as if all of it were so much brighter or darker; by which
    // places were asked, as if they lay by chance; and by what the look of few points may leave.
    Vec error;
    const Vec bright = size(change(t + t_error, 1, nullptr, nullptr) - whole), dim = size(change(each(t - t_error, [](double v) { return std::max(v, 0.0); }), 1, nullptr, nullptr) - whole);
    double part = 0;
    for (int k = 0; k < 3; ++k)
      if (x_error[k] > 0) part = std::max(part, x_error[k] / std::max(std::fabs(x[k]), x_error[k]));
    part = std::min(part, 0.5);
    const Vec own = part > 0 ? size(x * part + change(t, 1 + part, nullptr, nullptr) - whole) : Vec{};
    for (std::size_t k = 0; k < 3; ++k) {
      const int i = int(k);
      const double spread = std::sqrt(std::max(0.0, squares[i] - whole[i] * whole[i]) / std::max(1.0, double(u.seen_from[p])));
      channel(error, k) = std::max(bright[i], dim[i]) + std::hypot(std::max(own[i], x_error[i]), spread, bias[i]);
    }
    return {now, error};
  };
  Finished out;
  out.value.resize(pixels * 3), out.error.resize(pixels * 3);
  in_rows(u.height, threads, [&](int y) {
    const double j = 2 * (y + 0.5) / u.height - 1;
    for (std::size_t x = 0; x < w; ++x) {
      const std::size_t p = std::size_t(y) * w + x;
      const double left = corner(2 * (double(x) + 0.5) / u.width - 1, j, f.corners);
      const auto shows = [&](const Vec& light) {
        Vec c = graded(f, light * left, output.peak);
        if (output.rec2020) c = to_rec2020(c);
        if (output.bends) c = bent(c, output.peak);
        return each(c, [&](double v) { return 255 * encode(std::clamp(v, 0.0, output.peak)); });
      };
      const auto [light, light_error] = comes_to(p);
      const Vec c = shows(light);
      Vec squares;
      for (std::size_t i = 0; i < 3; ++i) {
        // Each channel's error, by what it does to all three.
        Vec by;
        channel(by, i) = light_error[int(i)];
        const Vec d = (shows(light + by) - shows(light - by)) * 0.5;
        squares += d * d;
      }
      for (int i = 0; i < 3; ++i) out.value[p * 3 + std::size_t(i)] = float(c[i] / 255), out.error[p * 3 + std::size_t(i)] = float(std::sqrt(squares[i]));
    }
  });
  return out;
}

void lay_fixed(Finished& to, std::size_t pixel, std::span<const Fixed> instants, double error) {
  for (std::size_t k = 0; k < 3; ++k) {
    const auto shows = [&](double below) {
      double light = 0;
      for (const Fixed& p : instants) light += decode(std::clamp(p.color[int(k)] + (1 - p.alpha) * std::clamp(below, 0.0, 1.0), 0.0, 1.0)) / double(instants.size());
      return encode(light);
    };
    const double below = to.value[pixel * 3 + k], off = to.error[pixel * 3 + k] / 255, now = shows(below);
    // The mean is of light, and what little light is left open of a dark caption shows most.
    to.value[pixel * 3 + k] = float(now), to.error[pixel * 3 + k] = float(255 * std::max(shows(below + off) - now, now - shows(below - off)) + error);
  }
}

std::string written_out(const Finish& f) {
  char text[1024];
  std::snprintf(text, sizeof text,
                "finish-1\nexposure %.17g\nbloom %.17g\nbloom_from %.17g\nhalation %.17g\nglare %.17g\ncorners %.17g\ncontrast %.17g\ncontrast_around %.17g\nsaturation %.17g\n"
                "darks %.17g %.17g %.17g\nlights %.17g %.17g %.17g\ngrain %.17g\n",
                f.exposure, f.bloom, f.bloom_from, f.halation, f.glare, f.corners, f.contrast, f.contrast_around, f.saturation, f.darks.x, f.darks.y, f.darks.z, f.lights.x, f.lights.y, f.lights.z, f.grain);
  return text;
}
Finish read_finish(const std::string& text) {
  std::istringstream in(text);
  std::string word;
  if (!(in >> word) || word != "finish-1") throw std::runtime_error("no finish-1 is written there");
  Finish f;
  const auto number = [&](const char* name, double& to) {
    if (!(in >> word) || word != name || !(in >> to)) throw std::runtime_error(std::string("a finish without its ") + name);
  };
  const auto numbers = [&](const char* name, Vec& to) { number(name, to.x), in >> to.y >> to.z; };
  number("exposure", f.exposure), number("bloom", f.bloom), number("bloom_from", f.bloom_from), number("halation", f.halation), number("glare", f.glare), number("corners", f.corners);
  number("contrast", f.contrast), number("contrast_around", f.contrast_around), number("saturation", f.saturation), numbers("darks", f.darks), numbers("lights", f.lights), number("grain", f.grain);
  if (!in) throw std::runtime_error("a finish that breaks off");
  return f;
}

}  // namespace palladion::reference::scene
