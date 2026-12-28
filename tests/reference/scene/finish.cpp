#include "finish.h"
#include "sample.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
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
Vec gives_bloom(const Vec& h, double from, double drawn) {
  const double m = top(h), t = m - (from < 1 ? from + (1 - from) * drawn : from);
  return m > 0 && t > 0 ? h * (t / m * (t + 4 * drawn) / (t + 4)) : Vec{};
}
double drawn_part(double over, double written, double lit) {
  const double o = std::max(written, 0.0), s = std::max(lit, 0.0), a = std::clamp(over, 0.0, 1.0);
  return a + (1 - a) * (o + s > 0 ? o / (o + s) : 0);
}
Vec gives_glare(const Vec& n, const Vec& h) {
  const double m = top(h);
  return m > 1 ? each(n, [](double v) { return std::max(v, 0.0); }) * (1 - 1 / m) : Vec{};
}

namespace {
/// The cell of what a place shows, by the bits of its seven numbers in turn: cells whose names follow each other lie near.
std::uint64_t cell_of(const std::array<float, Places::kNumbers>& row) {
  std::uint64_t name = 0;
  for (std::size_t k = 0; k < 7; ++k) {
    const double v = double(row[k + 1]);
    const std::uint64_t at = std::uint64_t(std::clamp(std::floor((k < 6 ? encode(v) : v) * 48) + 64, 0.0, 511.0));  // up to 230 times white
    for (std::uint64_t bit = 0; bit < 9; ++bit) name |= (at >> bit & 1) << (bit * 7 + (6 - k));
  }
  return name;
}
}  // namespace
bool Places::Some::fewer(std::size_t most) {
  std::vector<std::pair<std::uint64_t, std::size_t>> order(rows.size());
  std::uint64_t mixed = chance;
  for (std::size_t i = 0; i < rows.size(); ++i) {
    order[i] = {cell_of(rows[i]), i};
    mixed = mix(mixed ^ std::bit_cast<std::uint32_t>(rows[i][1]) ^ (std::uint64_t(std::bit_cast<std::uint32_t>(rows[i][5])) << 32));  // each pixel its own
  }
  chance = mixed;
  std::sort(order.begin(), order.end());
  std::vector<Row> out;
  std::size_t cells = 0;
  for (std::size_t i = 0; i < order.size(); ++i) cells += i == 0 || order[i].first != order[i - 1].first;
  if (cells <= most) {
    for (std::size_t i = 0; i < order.size();) {
      std::array<double, kNumbers> sum{};
      const std::uint64_t cell = order[i].first;
      for (; i < order.size() && order[i].first == cell; ++i) {
        const Row& r = rows[order[i].second];
        sum[0] += double(r[0]);
        for (std::size_t k = 1; k < kNumbers; ++k) sum[k] += double(r[0]) * double(r[k]);
      }
      Row& r = out.emplace_back();
      r[0] = float(sum[0]);
      for (std::size_t k = 1; k < kNumbers; ++k) r[k] = float(sum[k] / sum[0]);
    }
    rows = std::move(out);
    return false;
  }
  double all = 0, so_far = 0;
  for (const Row& r : rows) all += double(r[0]);
  const double step = all / double(most);
  double next = double(mix(chance ^ 0xD4A3) >> 11) * 0x1p-53 * step;
  for (const auto& [_, i] : order) {
    so_far += double(rows[i][0]);
    int times = 0;
    for (; next < so_far; next += step) ++times;
    if (times) out.push_back(rows[i]), out.back()[0] = float(times * step);
  }
  rows = std::move(out);
  return true;
}
void Places::Some::add(const Shows& p, float places) {
  rows.push_back({places, float(p.x.x), float(p.x.y), float(p.x.z), float(p.y.x), float(p.y.y), float(p.y.z), float(p.drawn)});
  if (rows.size() >= kHeld) fewer(kHeld / 2);
}
void Places::add(const Shows& place, const std::array<Shows, 2>* halves) {
  ++many_;
  whole_.add(place, 1);
  if (!halves) return halves_.add(place, 1);
  const auto differ = [](const Vec& a, const Vec& b) {  // by half a code
    double off = 0;
    for (int k = 0; k < 3; ++k) off = std::max(off, std::fabs(encode(a[k]) - encode(b[k])));
    return off * 255 > 0.5;
  };
  for (const Shows& h : *halves) halves_.add(h, 0.5f), told_apart_ = told_apart_ || differ(h.x, place.x) || differ(h.y, place.y) || std::fabs(h.drawn - place.drawn) > 0.5 / 255;
}
void Places::add(const Places& more) {
  many_ += more.many_, told_apart_ = told_apart_ || more.told_apart_;
  for (const auto& [to, from] : {std::pair{&whole_, &more.whole_}, {&halves_, &more.halves_}}) to->rows.insert(to->rows.end(), from->rows.begin(), from->rows.end()), to->chance ^= from->chance;
}
void Places::write(std::vector<float>& to) const {
  if (!(many_ > 0)) return;
  const auto put = [&](Some of, std::size_t most, float sign) {
    const bool drawn = of.fewer(most);
    for (Row& r : of.rows) r[0] = sign * (r[0] / float(many_) + (drawn ? 2 : 0)), to.insert(to.end(), r.begin(), r.end());
  };
  put(whole_, kDrawn, 1);
  if (told_apart_) put(halves_, kDrawnHalves, -1);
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

Vec placed(const Shoulder& shoulder, const Finish& f, const Vec& x, const Vec& y, double drawn, const Vec& comes) {
  const Vec own = gives_bloom(y, f.bloom_from, drawn) * f.bloom + kRed * (f.halation * gives_halation(y, f.bloom_from));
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
    const Vec made = each(x, [&](double v) {
      const double a = encode(v) / t;
      if (!(a > 0 && a < 1)) return v;
      const double o = std::pow(a / (1 - a), f.contrast) * std::pow(j / (1 - j), 1 - f.contrast);
      return std::isfinite(o) ? decode(t * o / (1 + o)) : decode(t);
    });
    Vec own = made;
    const auto shown = [](const Vec& c) { return luminance(each(c, [](double v) { return std::max(v, 0.0); })); };
    if (const double from = shown(x), y = std::min(shown(made), top(made)); from > 0.000001) {  // a grey's sum could round to above its channels
      own = x * (y / from);
      if (const double held = top(made), most = top(own); most > held) own = Vec{y, y, y} + (own - Vec{y, y, y}) * ((held - y) / (most - y));
    }
    x = f.contrast_color == 1 ? made : own + (made - own) * f.contrast_color;
  } else if (f.contrast < 1) x = x * std::pow(std::max(luminance(x), 0.000001) / f.contrast_around, f.contrast - 1);
  if (f.saturation != 1) {
    const double y = luminance(x);
    const double most = top(x), least = -top(x * -1.0), strong = std::clamp((most - least) / std::max(most, 0.000001), 0.0, 1.0);
    x = Vec{y, y, y} + (x - Vec{y, y, y}) * (f.saturation > 1 ? 1 + (f.saturation - 1) * (1 - (1 - f.contrast_color) * strong) : f.saturation);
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
/// How far a colour may be off by what each channel of `error` may be: were they off together, or each by itself. `change` tells
/// what comes of one way of it.
template <class F>
Vec off_by(const Vec& error, F&& change) {
  Vec together, squares;
  for (const double sign : {1.0, -1.0}) {
    const Vec d = change(error * sign);
    for (std::size_t k = 0; k < 3; ++k) (k == 0 ? together.x : k == 1 ? together.y : together.z) = std::max(together[int(k)], std::fabs(d[int(k)]));
  }
  for (const Vec& one : {Vec{error.x, 0, 0}, Vec{0, error.y, 0}, Vec{0, 0, error.z}})
    if (largest(one) > 0) {
      const Vec d = change(one), e = change(one * -1);
      for (int k = 0; k < 3; ++k) (k == 0 ? squares.x : k == 1 ? squares.y : squares.z) += std::pow(std::max(std::fabs(d[k]), std::fabs(e[k])), 2);
    }
  return {std::max(together.x, std::sqrt(squares.x)), std::max(together.y, std::sqrt(squares.y)), std::max(together.z, std::sqrt(squares.z))};
}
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
    std::vector<Spread> came, alike_came;
    for (const Width& width : widths) {
      came.push_back(spread(of, n, u.width, u.height, u.cells, width.of_height * u.height, threads, &error));
      alike_came.push_back(spread(alike, n, u.width, u.height, 1, width.of_height * u.height, threads));
    }
    in_rows(u.height, threads, [&](int y) {
      for (std::size_t p = std::size_t(y) * w; p < (std::size_t(y) + 1) * w; ++p)
        for (std::size_t i = 0; i < std::size_t(n); ++i) {
          const std::size_t at = p * std::size_t(n) + i;
          // What lies past the edge is as bright as the widest width's mean near there, as far as the narrower ones find as much.
          const std::size_t last = widths.size() - 1;
          const auto mean = [&](std::size_t k, double alike) { return (came[k].light[at] + alike * alike_came[k].light[at]) / came[k].inside[p]; };
          const auto beside = [&](double alike) {
            const double far = mean(last, alike);
            double near = far;
            for (std::size_t k = 0; k < last; ++k) {
              const double t = far != 0 ? std::clamp(mean(k, alike) / far, 0.0, 1.0) : 0;
              near *= t * (2 - t);
            }
            return near;
          };
          const double far = mean(last, 0), near = beside(0), if_more = beside(1) - near, if_less = beside(-1) - near;
          // By chance: t (2 - t) far for t = m / far changes by at most 2 for each of m, by less where t is near 1, and by at most 1 for each of far.
          const auto off_by = [&](std::size_t k) { return std::sqrt(came[k].squares[at]) / came[k].inside[p]; };
          double near_off = off_by(last);
          for (std::size_t k = 0; k < last; ++k) {
            const double t = far != 0 ? std::clamp(mean(k, 0) / far, 0.0, 1.0) : 0, about = far != 0 ? (off_by(k) + off_by(last)) / std::fabs(far) : 1;
            near_off += 2 * (1 - std::max(t - about, 0.0)) * off_by(k);
          }
          near_off = std::min(near_off, std::fabs(far) + off_by(last));
          for (std::size_t k = 0; k <= last; ++k) {
            const double missing = std::max(0.0, 1 - came[k].inside[p]), alike_off = alike_came[k].light[at];
            add(p, i, widths[k].share * (came[k].light[at] + missing * near),
                widths[k].share * (std::sqrt(came[k].squares[at]) + missing * near_off + std::max(std::fabs(alike_off + missing * if_more), std::fabs(missing * if_less - alike_off))));
          }
        }
    });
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
        else more[p] += glare_look(veil), out.error[p] += off_by(error, [&](const Vec& e) { return glare_look(veil + e) - glare_look(veil); });
      }
    });
  }
  return out;
}

Finished finished(const Unfinished& u, const Finish& f, int threads, const Screens* solids, const Output& output, const Effects& effects) {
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
    struct Told {
      Vec halves, squares;  // and over the places, the mean of its squares
      Vec by_chance;        // the variance of 1.5 times the one less 0.5 times the other, by which places stand for their cells
    };
    const auto change = [&](const Vec& comes, double brighter, Told* told) {
      Vec whole, half, last;
      float before = 0;
      for (std::size_t k = from[p]; k < from[p + 1]; ++k) {
        const float* c = &u.seen[k * Places::kNumbers];
        const bool drawn = std::fabs(c[0]) >= 2;
        const double share = std::fabs(double(c[0])) - (drawn ? 2 : 0);
        Vec px{c[1], c[2], c[3]}, py{c[4], c[5], c[6]};
        if (brighter != 1) {  // the light of what is seen, and what is written alike
          const double dim = solids->shoulder.up(top(px)), bright = solids->shoulder.up(top(px) * brighter);
          px = px * brighter, py = py * (dim > 0 ? bright / dim : 1);
        }
        const Vec own = placed(solids->shoulder, f, px, py, double(c[7]), comes) - px;
        (c[0] < 0 ? half : whole) += own * share;
        if (told && c[0] > 0) told->squares += own * own * share;
        if (told && drawn && before * c[0] > 0) {  // a step from one to the next: either may stand where the other does
          const Vec apart = (own - last) / double(c[0] < 0 ? Places::kDrawnHalves : Places::kDrawn);
          told->by_chance += apart * apart * (0.5 * (c[0] < 0 ? 0.25 : 2.25));
        }
        last = own, before = c[0];
      }
      const bool halved = before < 0;
      if (told) told->halves = halved ? half : whole;
      return whole;
    };
    Told all;
    const Vec whole = change(t, 1, &all), &halves = all.halves, &squares = all.squares, bias = (whole - halves) * 0.5, now = x + whole + bias;
    // What it is off by: by the light that comes; by its own light, which is as if all of it were so much brighter or darker; by which
    // places were asked, as if they lay by chance, and which stand for others; and by what the look of few points may leave.
    Vec error;
    const Vec by_light = largest(t_error) > 0 ? off_by(t_error, [&](const Vec& e) { return change(each(t + e, [](double v) { return std::max(v, 0.0); }), 1, nullptr) - whole; }) : Vec{};
    const double much = largest(x_error), part = much > 0 ? std::min(much / std::max(top(x), much), 0.5) : 0;
    const Vec own = part > 0 ? size(x * part + change(t, 1 + part, nullptr) - whole) : Vec{};
    for (std::size_t k = 0; k < 3; ++k) {
      const int i = int(k);
      const double spread = std::sqrt(std::max(0.0, squares[i] - whole[i] * whole[i]) / std::max(1.0, double(u.seen_from[p])));
      channel(error, k) = by_light[i] + std::hypot(std::max(own[i], x_error[i]), std::hypot(spread, std::sqrt(all.by_chance[i])), bias[i]);
    }
    return {now, error};
  };
  Finished out;
  out.value.resize(pixels * 3), out.error.resize(pixels * 3);
  const auto on_screen = [&](Vec c) {  // in codes
    if (output.rec2020) c = to_rec2020(c);
    if (output.bends) c = bent(c, output.peak);
    return each(c, [&](double v) { return 255 * encode(std::clamp(v, 0.0, output.peak)); });
  };
  in_rows(u.height, threads, [&](int y) {
    const double j = 2 * (y + 0.5) / u.height - 1;
    for (std::size_t x = 0; x < w; ++x) {
      const std::size_t p = std::size_t(y) * w + x;
      const double left = corner(2 * (double(x) + 0.5) / u.width - 1, j, f.corners);
      const auto shows = [&](const Vec& light) {
        const Vec c = graded(f, light * left, output.peak);
        return effects ? c : on_screen(c);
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
      for (int i = 0; i < 3; ++i) out.value[p * 3 + std::size_t(i)] = float(effects ? c[i] : c[i] / 255), out.error[p * 3 + std::size_t(i)] = float(std::sqrt(squares[i]));
    }
  });
  if (!effects) return out;
  // An effect may read any pixel, so what a pixel is off by comes of others too: as the whole frame changes when each is off by its own error,
  // all to the same side, or each to one that chance picks, its channels together or each by itself and by so much as chance picks.
  const std::vector<float> light = std::move(out.value), off = std::move(out.error);
  const auto shown = [&](const std::vector<float>& given) {
    std::vector<float> made = effects(given);
    told(made, pixels * 3, "what its effects make");
    in_rows(u.height, threads, [&](int y) {
      for (std::size_t p = std::size_t(y) * w; p < (std::size_t(y) + 1) * w; ++p) {
        const Vec c = on_screen({made[p * 3], made[p * 3 + 1], made[p * 3 + 2]});
        for (int i = 0; i < 3; ++i) made[p * 3 + std::size_t(i)] = float(c[i]);
      }
    });
    return made;
  };
  const std::vector<float> made = shown(light);
  constexpr int kTogether = 6, kApart = 6;
  std::vector<float> most(pixels * 3), together(pixels * 3), apart(pixels * 3), given(pixels * 3);
  for (int k = 0; k < 2 + kTogether + kApart; ++k) {
    for (std::size_t i = 0; i < pixels * 3; ++i) {
      const std::uint64_t chance = mix(mix(k < 2 + kTogether ? i / 3 : i) ^ std::uint64_t(k));
      // Apart they are off by different shares too, whose squares' mean is 1: what two that are off alike do may cancel.
      const double by = k < 2 ? 1 - 2 * k : k < 2 + kTogether ? chance & 1 ? -1 : 1 : (double(chance >> 11) * 0x1p-52 - 1) * std::sqrt(3.);
      given[i] = float(light[i] + by * off[i]);
    }
    const std::vector<float> then = shown(given);
    for (std::size_t i = 0; i < pixels * 3; ++i) {
      const float by = std::fabs(then[i] - made[i]);
      if (k < 2) most[i] = std::max(most[i], by);
      else (k < 2 + kTogether ? together : apart)[i] += by * by;
    }
  }
  out.value.resize(pixels * 3), out.error.resize(pixels * 3);
  for (std::size_t i = 0; i < pixels * 3; ++i) {
    // The mean of so few squares may come out too small: by a third of the error in one of a hundred pixels.
    out.value[i] = made[i] / 255, out.error[i] = std::max(most[i], 1.5f * std::sqrt(std::max(together[i] / kTogether, apart[i] / kApart)));
  }
  return out;
}

void lay_fixed(Finished& to, std::size_t pixel, std::span<const Fixed> instants, double error, const Output& output) {
  if (std::all_of(instants.begin(), instants.end(), [](const Fixed& p) { return p.alpha == 0 && p.color == Vec{}; })) return;
  const auto shows = [&](const Vec& below) {
    // What the screen shows below it, and the mix over sRGB's primaries.
    const Vec held = each(below, [&](double v) { return decode(std::clamp(v, 0.0, encode(output.peak))); });
    const Vec e = each(output.rec2020 ? from_rec2020(held) : held, [](double v) { return encode(v); });
    Vec light;
    for (const Fixed& p : instants) {
      Vec sum = p.color + e * (1 - p.alpha);
      if (top(p.color) > p.alpha) sum = {std::min(sum.x, std::max(e.x, 1.0)), std::min(sum.y, std::max(e.y, 1.0)), std::min(sum.z, std::max(e.z, 1.0))};
      light += decode(sum) / double(instants.size());
    }
    return each(output.rec2020 ? to_rec2020(light) : light, [&](double v) { return encode(std::clamp(v, 0.0, output.peak)); });
  };
  const auto at = [&](const std::vector<float>& v) { return Vec{v[pixel * 3], v[pixel * 3 + 1], v[pixel * 3 + 2]}; };
  // The mean is of light, and what little light is left open of a dark caption shows most.
  const Vec below = at(to.value), now = shows(below), off = off_by(at(to.error) / 255, [&](const Vec& e) { return shows(below + e) - now; });
  for (std::size_t k = 0; k < 3; ++k) to.value[pixel * 3 + k] = float(now[int(k)]), to.error[pixel * 3 + k] = float(255 * off[int(k)] + error);
}

std::string written_out(const Finish& f) {
  char text[1024];
  std::snprintf(text, sizeof text,
                "finish-3\nexposure %.17g\nbloom %.17g\nbloom_from %.17g\nhalation %.17g\nglare %.17g\ncorners %.17g\ncontrast %.17g\ncontrast_around %.17g\nsaturation %.17g\n"
                "darks %.17g %.17g %.17g\nlights %.17g %.17g %.17g\ngrain %.17g\ncontrast_color %.17g\n",
                f.exposure, f.bloom, f.bloom_from, f.halation, f.glare, f.corners, f.contrast, f.contrast_around, f.saturation, f.darks.x, f.darks.y, f.darks.z, f.lights.x, f.lights.y, f.lights.z, f.grain, f.contrast_color);
  return text;
}
Finish read_finish(const std::string& text) {
  std::istringstream in(text);
  std::string word;
  if (!(in >> word) || (word != "finish-3" && word != "finish-2" && word != "finish-1")) throw std::runtime_error("no finish-3 is written there");
  const bool says_colour = word == "finish-3";
  Finish f;
  const auto number = [&](const char* name, double& to) {
    if (!(in >> word) || word != name || !(in >> to)) throw std::runtime_error(std::string("a finish without its ") + name);
  };
  const auto numbers = [&](const char* name, Vec& to) { number(name, to.x), in >> to.y >> to.z; };
  number("exposure", f.exposure), number("bloom", f.bloom), number("bloom_from", f.bloom_from), number("halation", f.halation), number("glare", f.glare), number("corners", f.corners);
  number("contrast", f.contrast), number("contrast_around", f.contrast_around), number("saturation", f.saturation), numbers("darks", f.darks), numbers("lights", f.lights), number("grain", f.grain);
  if (says_colour) number("contrast_color", f.contrast_color);
  if (!in) throw std::runtime_error("a finish that breaks off");
  return f;
}

}  // namespace palladion::reference::scene
