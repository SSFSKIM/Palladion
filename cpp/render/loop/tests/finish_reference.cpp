#include "finish_reference.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <thread>

#include "palladion/render/loop/outputs.h"

namespace palladion::render::loop::reference {
namespace {

using U = std::uint32_t;
using Field = std::vector<Glowing>;
struct Grid {
  int width = 0, height = 0;
  Field v;
  Grid(int w, int h) : width(w), height(h), v(std::size_t(w) * h) {}
  Glowing& at(int x, int y) { return v[std::size_t(y) * width + x]; }
  // Nothing past its edge.
  Glowing read(int x, int y) const { return x < 0 || y < 0 || x >= width || y >= height ? Glowing{} : v[std::size_t(y) * width + x]; }
  // Its edge goes on.
  Glowing held(int x, int y) const { return read(std::clamp(x, 0, width - 1), std::clamp(y, 0, height - 1)); }
};
void add(Glowing& to, const Glowing& v, double w) {
  for (int c = 0; c < 4; ++c) to[c] += w * v[c];
}
void round(Glowing& v) {
  for (double& x : v) x = half(x);
}
void rows(int n, const std::function<void(int)>& f) {
  const int threads = int(std::clamp(std::thread::hardware_concurrency(), 1u, 16u));
  std::vector<std::thread> all;
  for (int t = 0; t < threads; ++t)
    all.emplace_back([&, t] {
      for (int y = t; y < n; y += threads) f(y);
    });
  for (auto& t : all) t.join();
}

// The B-spline of `degree` at x, by its recurrence; and its derivatives by the splines below it.
double spline(int degree, double x) {
  if (degree == 0) return x >= -0.5 && x < 0.5 ? 1 : 0;
  const double h = (degree + 1) / 2.0;
  return ((x + h) * spline(degree - 1, x + 0.5) + (h - x) * spline(degree - 1, x - 0.5)) / degree;
}
double slope(int degree, double x) { return spline(degree - 1, x + 0.5) - spline(degree - 1, x - 0.5); }
double bend(int degree, double x) { return slope(degree - 1, x + 0.5) - slope(degree - 1, x - 0.5); }

int over(int n, int by) { return (n + by - 1) / by; }

constexpr double kTint[3] = {1.0, 0.22, 0.04};

// What is left of light that is `over` above white, where a screen has `room` there.
double bent(double over, double room) { return over / std::pow(1 + std::pow(over / room, 4), 0.25); }
// Light above white on a screen whose brightest is `peak` times white.
Rgb3 shown(Rgb3 light, double peak) {
  const double most = std::max({light[0], light[1], light[2]}), over = most - 1, room = peak - 1;
  if (over <= 0) return light;
  const double top = room > 0 ? 1 + bent(over, room) : 1, share = 0.5 * std::exp(-over / 3);
  for (double& x : light) {
    const double r = std::max(x, 0.0) / most;
    double each = std::max(x, 0.0) + 0.035 * over * std::exp(-over / 40);
    if (each > 1) each = room > 0 ? 1 + bent(each - 1, room) : 1;
    const double held = top * (1 - (1 - r) * std::exp(-0.35 * (most / top - 1)));  // its colour, paler the brighter it is
    x = (1 - share) * each + share * held;
  }
  return light;
}

// How much of `far` a narrower width's mean bears out (finish_spread.slang).
double found(double near, double far) {
  const double t = far != 0 ? std::clamp(near / far, 0., 1.) : 0;
  return t * (2 - t);
}
double inside(double x, double extent, double width) { return 0.5 * (std::erf(x / width / std::sqrt(2.0)) + std::erf((extent - x) / width / std::sqrt(2.0))); }

}  // namespace

U half_bits(double v) {
  const U sign = std::signbit(v) ? 0x8000u : 0;
  const double a = std::min(std::abs(v), 65504.0);
  if (a < std::ldexp(1.0, -14)) return sign | U(std::nearbyint(std::ldexp(a, 24)));  // to even
  int e;
  const double m = std::frexp(a, &e);  // [1/2, 1), eleven bits of which stay; a carry goes on into the exponent
  return sign | ((U(e + 13) << 10) + U(std::nearbyint(std::ldexp(m, 11))));
}
double half_value(U h) {
  const double m = h & 1023;
  const int e = int(h >> 10 & 31);
  const double v = e ? std::ldexp(1024 + m, e - 25) : std::ldexp(m, -24);
  return h & 0x8000 ? -v : v;
}
double half(double v) { return half_value(half_bits(v)); }

std::vector<U> halves_of(const Light& l) {
  std::vector<U> out;
  out.reserve(l.px.size() * 2);
  for (const Rgb3& p : l.px) out.push_back(half_bits(p[0]) | half_bits(p[1]) << 16), out.push_back(half_bits(p[2]) | half_bits(1) << 16);
  return out;
}
void round_to_halves(Light& l) {
  for (Rgb3& p : l.px)
    for (double& c : p) c = half(c);
}

Glowing glowing(const Rgb3& l, double level, bool lit) {
  const double m = std::max({l[0], l[1], l[2]}), over = m - level;
  if (!(m > level)) return {};
  const double k = (lit ? over * over / (over + 4) : over) / m;
  return {l[0] * k, l[1] * k, l[2] * k, std::max(m - std::max(level, 1.0), 0.0)};
}
std::vector<Glowing> glowing(const Light& l, double level, bool lit) {
  std::vector<Glowing> out;
  out.reserve(l.px.size());
  for (const Rgb3& p : l.px) out.push_back(glowing(p, level, lit));
  return out;
}

std::vector<U> records_of(U width, U height, const Field& px) {
  std::vector<U> out;
  for (U cy = 0; cy < height; cy += 4)
    for (U cx = 0; cx < width; cx += 4) {
      Glowing sum{};
      double w = 0, x = 0, y = 0, xx = 0, yy = 0, xy = 0;
      for (U j = 0; j < 4; ++j)
        for (U i = 0; i < 4; ++i) {
          if (cx + i >= width || cy + j >= height) continue;
          const Glowing& g = px[std::size_t(cy + j) * width + cx + i];
          const double k = std::max({g[0], g[1], g[2], 0.0}) + g[3], dx = i - 1.5, dy = j - 1.5;
          add(sum, g, 1.0 / 16);
          w += k, x += k * dx, y += k * dy, xx += k * dx * dx, yy += k * dy * dy, xy += k * dx * dy;
        }
      out.push_back(half_bits(sum[0]) | half_bits(sum[1]) << 16);
      out.push_back(half_bits(sum[2]) | half_bits(sum[3]) << 16);
      U place = 0;
      if (w > 0) {
        x /= w, y /= w;
        const auto step = [](double v, double of, double most) { return int(std::floor(std::clamp(v / of, -most, most) + 0.5)); };
        const double centre = 1.5 / 127, spread = 2.25 / 31;
        place = (U(step(x, centre, 127)) & 255) | (U(step(y, centre, 127)) & 255) << 8 | U(step(std::max(xx / w - x * x, 0.0), spread, 31)) << 16 |
                U(step(std::max(yy / w - y * y, 0.0), spread, 31)) << 21 | (U(step(xy / w - x * y, spread, 31)) & 63) << 26;
      }
      out.push_back(place);
    }
  return out;
}

Light glow_defined(U width, U height, const Field& px, double bloom, double halation) {
  const double tall = height / 1080.0;
  // One Gaussian, across and down, and its share of the frame at each place.
  const auto spread = [&](double sigma) {
    const int reach = int(std::ceil(4.5 * sigma));
    std::vector<double> k;
    double sum = 0;
    for (int i = -reach; i <= reach; ++i) k.push_back(std::exp(-i * i / (2 * sigma * sigma))), sum += k.back();
    for (double& w : k) w /= sum;
    Grid a{int(width), int(height)}, b = a;
    rows(int(height), [&](int y) {
      for (int x = 0; x < int(width); ++x)
        for (int i = std::max(-reach, -x); i <= std::min(reach, int(width) - 1 - x); ++i) add(a.at(x, y), px[std::size_t(y) * width + std::size_t(x + i)], k[std::size_t(i + reach)]);
    });
    rows(int(height), [&](int y) {
      for (int i = std::max(-reach, -y); i <= std::min(reach, int(height) - 1 - y); ++i)
        for (int x = 0; x < int(width); ++x) add(b.at(x, y), a.at(x, y + i), k[std::size_t(i + reach)]);
    });
    return b;
  };
  std::vector<Grid> of;
  std::vector<double> sigma, share;
  for (const SpreadWidth& w : kBloomWidths) sigma.push_back(w.width * tall), share.push_back(w.share), of.push_back(spread(w.width * tall));
  for (const SpreadWidth& w : kHalationWidths) sigma.push_back(w.width * tall), share.push_back(w.share), of.push_back(spread(w.width * tall));
  Light out(width, height);
  for (U y = 0; y < height; ++y)
    for (U x = 0; x < width; ++x) {
      std::array<double, 5> in;
      for (std::size_t i = 0; i < 5; ++i) in[i] = std::max(inside(x + 0.5, width, sigma[i]) * inside(y + 0.5, height, sigma[i]), 1e-3);
      const auto at = [&](std::size_t i, std::size_t c) { return of[i].at(int(x), int(y))[c]; };
      const double far = at(4, 3) / in[4], near = far * found(at(3, 3) / in[3], far);
      const double hot = share[3] * (at(3, 3) + (1 - in[3]) * near) + share[4] * (at(4, 3) + (1 - in[4]) * near);
      for (std::size_t c = 0; c < 3; ++c) {
        const double wide = at(2, c) / in[2], past = wide * found(at(0, c) / in[0], wide) * found(at(1, c) / in[1], wide);
        double v = 0;
        for (std::size_t i = 0; i < 3; ++i) v += share[i] * (at(i, c) + (1 - in[i]) * past);
        out.at(x, y)[c] = bloom * v + halation * hot * kTint[c];
      }
    }
  return out;
}

Light veil_defined(const Light& l, double glare, double half_height, U every) {
  struct One {
    std::array<double, 3> to;
    Rgb3 light;
  };
  const double per = 2 * half_height / l.height;
  const auto direction = [&](U x, U y) {
    const std::array<double, 3> v{(x + 0.5 - l.width / 2.0) * per, (y + 0.5 - l.height / 2.0) * per, 1};
    const double n = std::sqrt(v[0] * v[0] + v[1] * v[1] + 1);
    return std::array{v[0] / n, v[1] / n, 1 / n};
  };
  std::vector<One> lights;
  for (U y = 0; y < l.height; ++y)
    for (U x = 0; x < l.width; ++x) {
      Rgb3 v = l.at(x, y);
      const double m = std::max({v[0], v[1], v[2]});
      if (m <= 1) continue;
      const auto to = direction(x, y);
      for (double& c : v) c *= (m - 1) / m * per * per * std::pow(to[2], 3);
      lights.push_back({to, v});
    }
  Light out(l.width, l.height);
  rows(int(l.height), [&](int y) {
    if (U(y) % every) return;
    for (U x = 0; x < l.width; x += every) {
      const auto at = direction(x, U(y));
      for (const One& o : lights) {
        const double chord = std::hypot(at[0] - o.to[0], at[1] - o.to[1], at[2] - o.to[2]), a = 2 * std::asin(chord / 2) * 57.29577951308232;
        for (std::size_t c = 0; c < 3; ++c) out.at(x, U(y))[c] += glare * 10 * o.light[c] / (a * a + 0.0625);
      }
    }
  });
  return out;
}

Light glow_gridded(U width, U height, const std::vector<U>& records, double bloom, double halation) {
  constexpr int kPad = 2;
  const double tall = height / 1080.0;
  int cell = 2;
  for (double at = 0.9; tall >= at && cell < 16; at *= 2) cell *= 2;
  const int source = 4, from[2] = {over(int(width), source), over(int(height), source)};
  const int narrow[2] = {over(int(width), cell), over(int(height), cell)}, middle[2] = {over(narrow[0], 4), over(narrow[1], 4)}, wide[2] = {over(middle[0], 4), over(middle[1], 4)};
  const auto padded = [](const int (&n)[2]) { return Grid(n[0] + 2 * kPad, n[1] + 2 * kPad); };

  // The cells brought together to the splat's scale: their light, its centre in the frame (px), its spread.
  struct Taken {
    Glowing light{};
    double x = 0, y = 0, xx = 0, yy = 0, xy = 0;
  };
  const double scale = std::max(cell, source);
  const int ratio = int(scale) / source, tw = over(from[0], ratio), th = over(from[1], ratio);
  std::vector<Taken> taken(std::size_t(tw) * th);
  for (int cy = 0; cy < th; ++cy)
    for (int cx = 0; cx < tw; ++cx) {
      Taken& t = taken[std::size_t(cy) * tw + cx];
      double w = 0;
      for (int j = 0; j < ratio; ++j)
        for (int i = 0; i < ratio; ++i) {
          const int sx = cx * ratio + i, sy = cy * ratio + j;
          if (sx >= from[0] || sy >= from[1]) continue;
          const U* r = &records[3 * (std::size_t(sy) * from[0] + sx)];
          const Glowing g{half_value(r[0] & 0xffff), half_value(r[0] >> 16), half_value(r[1] & 0xffff), half_value(r[1] >> 16)};
          const auto low = [&](U shift) { return double(std::int8_t(r[2] >> shift & 255)) * 1.5 / 127; };
          const double x = sx * 4 + 2 + low(0), y = sy * 4 + 2 + low(8), sp = 2.25 / 31;
          const double k = std::max({g[0], g[1], g[2], 0.0}) + g[3];
          add(t.light, g, 1.0 / (ratio * ratio));
          w += k, t.x += k * x, t.y += k * y;
          t.xx += k * ((r[2] >> 16 & 31) * sp + x * x), t.yy += k * ((r[2] >> 21 & 31) * sp + y * y), t.xy += k * ((std::int32_t(r[2]) >> 26) * sp + x * y);
        }
      if (w > 0) {
        t.x /= w, t.y /= w;
        t.xx = t.xx / w - t.x * t.x, t.yy = t.yy / w - t.y * t.y, t.xy = t.xy / w - t.x * t.y;
      }
    }
  Grid first = padded(narrow);
  rows(first.height, [&](int gy) {
    for (int gx = 0; gx < first.width; ++gx) {
      const double x = (gx - kPad + 0.5) * cell, y = (gy - kPad + 0.5) * cell;
      Glowing sum{};
      const int at_x = int(std::floor(x / scale)), at_y = int(std::floor(y / scale));
      for (int j = std::max(at_y - 4, 0); j <= std::min(at_y + 4, th - 1); ++j)
        for (int i = std::max(at_x - 4, 0); i <= std::min(at_x + 4, tw - 1); ++i) {
          const Taken& t = taken[std::size_t(j) * tw + i];
          const double dx = (x - t.x) / scale, dy = (y - t.y) / scale, per = 1 / (scale * scale);
          add(sum, t.light, spline(4, dx) * spline(4, dy) + per * (0.5 * t.xx * bend(4, dx) * spline(4, dy) + 0.5 * t.yy * spline(4, dx) * bend(4, dy) + t.xy * slope(4, dx) * slope(4, dy)));
        }
      round(first.at(gx, gy) = sum);
    }
  });
  // 1 3 3 1 twice: the first over the grid's cells, the second over every other of them.
  std::array<double, 10> down{};
  for (int i = 0; i < 4; ++i)
    for (int j = 0; j < 4; ++j) down[std::size_t(i + 2 * j)] += std::array{1., 3., 3., 1.}[std::size_t(i)] * std::array{1., 3., 3., 1.}[std::size_t(j)] / 64;
  const auto coarser = [&](const Grid& of, const int (&n)[2]) {
    Grid to = padded(n);
    rows(to.height, [&](int y) {
      for (int x = 0; x < to.width; ++x) {
        Glowing sum{};
        for (int j = 0; j < 10; ++j)
          for (int i = 0; i < 10; ++i) add(sum, of.read((x - kPad) * 4 + kPad - 3 + i, (y - kPad) * 4 + kPad - 3 + j), down[std::size_t(i)] * down[std::size_t(j)]);
        round(to.at(x, y) = sum);
      }
    });
    return to;
  };
  const Grid second = coarser(first, middle), third = coarser(second, wide);
  const abi::SpreadBlock design = design_spread(width, height, 0, 0);
  const auto blurred = [&](const Grid& of, const abi::SpreadKernel& k, bool round_between) {
    Grid a = of, b = of;
    const int reach = int(k.reach);
    const auto weigh = [&](Glowing& to, const Glowing& v, int i) {
      const float* w = k.at[std::abs(i)];
      for (int c = 0; c < 4; ++c) to[std::size_t(c)] += double(w[c == 3]) * v[std::size_t(c)];
    };
    rows(of.height, [&](int y) {
      for (int x = 0; x < of.width; ++x) {
        Glowing sum{};
        for (int i = -reach; i <= reach; ++i) weigh(sum, of.read(x + i, y), i);
        if (round_between) round(sum);
        a.at(x, y) = sum;
      }
    });
    rows(of.height, [&](int y) {
      for (int x = 0; x < of.width; ++x) {
        Glowing sum{};
        for (int i = -reach; i <= reach; ++i) weigh(sum, a.read(x, y + i), i);
        if (!round_between) round(sum);
        b.at(x, y) = sum;
      }
    });
    return b;
  };
  const Grid n = blurred(first, design.narrow, true), m = blurred(second, design.middle, false), w = blurred(third, design.wide, false);
  const auto up = [&](const Grid& of, double x, double y) {  // at a place in cells of its own, the first at 1/2 past the pad
    const double ax = x - 0.5 + kPad, ay = y - 0.5 + kPad;
    const int ix = int(std::floor(ax)), iy = int(std::floor(ay));
    // Four cells along each axis, whose weights have the moments 1, 0, 5/12 and 0 about the place.
    const auto weights = [](double t) {
      std::array<double, 4> w;
      for (int i = 0; i < 4; ++i) {
        double sum = 0, product = 1, under = 1;
        for (int j = 0; j < 4; ++j) {
          if (j == i) continue;
          const double a = j - 1 - t;
          sum += a, product *= a, under *= i - j;
        }
        w[std::size_t(i)] = (-sum * 5 / 12 - product) / under;
      }
      return w;
    };
    const auto wx = weights(ax - ix), wy = weights(ay - iy);
    Glowing sum{};
    for (int j = 0; j < 4; ++j)
      for (int i = 0; i < 4; ++i) add(sum, of.held(ix - 1 + i, iy - 1 + j), wx[std::size_t(i)] * wy[std::size_t(j)]);
    return sum;
  };
  Grid glow = padded(narrow);
  const double extent[2] = {double(width) / cell, double(height) / cell};
  rows(glow.height, [&](int gy) {
    for (int gx = 0; gx < glow.width; ++gx) {
      const double x = gx - kPad + 0.5, y = gy - kPad + 0.5;
      std::array<double, 5> in;
      for (std::size_t i = 0; i < 5; ++i) {
        const double s = 1 / (design.across[i][0] * std::sqrt(2.0));
        in[i] = std::max(inside(x, extent[0], s) * inside(y, extent[1], s), 1e-3);
      }
      const Glowing a = n.read(gx, gy), b = up(m, x / 4, y / 4), c = up(w, x / 16, y / 16);
      const double far = b[3] / in[4], near = far * found(a[3] / in[3], far);
      const double hot = kHalationWidths[0].share * (a[3] + (1 - in[3]) * near) + kHalationWidths[1].share * (b[3] + (1 - in[4]) * near);
      Glowing& to = glow.at(gx, gy);
      for (std::size_t k = 0; k < 3; ++k) {
        const double wide = c[k] / in[2], past = wide * found(a[k] / in[0], wide) * found(b[k] / in[1], wide);
        const double v = kBloomWidths[0].share * (a[k] + (1 - in[0]) * past) + kBloomWidths[1].share * (b[k] + (1 - in[1]) * past) + kBloomWidths[2].share * (c[k] + (1 - in[2]) * past);
        to[k] = half(bloom * v + halation * hot * kTint[k]);
      }
    }
  });
  Light out(width, height);
  rows(int(height), [&](int y) {
    for (U x = 0; x < width; ++x) {
      const Glowing v = up(glow, (x + 0.5) / cell, (y + 0.5) / cell);
      out.at(x, U(y)) = {v[0], v[1], v[2]};
    }
  });
  return out;
}

double encode(double x) {
  const double a = std::abs(x), e = a <= 0.0031308 ? 12.92 * a : 1.055 * std::pow(a, 1 / 2.4) - 0.055;
  return x < 0 ? -e : e;
}
double decode(double x) {
  const double a = std::abs(x), d = a <= 0.04045 ? a / 12.92 : std::pow((a + 0.055) / 1.055, 2.4);
  return x < 0 ? -d : d;
}

namespace {
std::array<U, 3> pcg3(std::array<U, 3> v) {
  for (U& x : v) x = x * 1664525u + 1013904223u;
  const auto mix = [&] { v[0] += v[1] * v[2], v[1] += v[2] * v[0], v[2] += v[0] * v[1]; };
  mix();
  for (U& x : v) x ^= x >> 16;
  mix();
  return v;
}
}  // namespace

Rgb3 grain(U x, U y, U height, std::uint64_t seed64) {
  const U seed = U(seed64 ^ seed64 >> 32);
  const auto h = pcg3({x / 64, y / 64, seed});
  U px = x % 64, py = y % 64;
  if (h[2] & 1) px = 63 - px;
  if (h[2] & 2) py = 63 - py;
  if (h[2] & 4) std::swap(px, py);
  px += (h[0] >> 8) % 193, py += (h[1] >> 8) % 193;
  // Noise on a grid whose cell is a grain, through a cubic spline.
  const GrainScale of = design_grain(height);
  const double ax = (px + 0.5) * double(of.cells) + 1.5, ay = (py + 0.5) * double(of.cells) + 1.5;
  Rgb3 sum{};
  for (int j = int(std::floor(ay)) - 1; j <= int(std::floor(ay)) + 2; ++j)
    for (int i = int(std::floor(ax)) - 1; i <= int(std::floor(ax)) + 2; ++i) {
      const auto w = pcg3({U(i), U(j), seed});
      double v[3], all = 0;
      for (int c = 0; c < 3; ++c) {
        const U b = w[std::size_t(c)];
        v[c] = (double((b & 255) + (b >> 8 & 255) + (b >> 16 & 255) + (b >> 24)) - 510) / std::sqrt(65535.0 / 3);
        all += v[c] / 3;
      }
      for (int c = 0; c < 3; ++c) sum[std::size_t(c)] += spline(3, ax - i) * spline(3, ay - j) * (0.75 * 1.7 * all + 0.25 * v[c]);
    }
  for (double& v : sum) v = std::floor(std::clamp(v * double(of.gain) * 511 / 4, -511.0, 511.0) + 0.5) * 4 / 511;
  return sum;
}

Light finished(const Light& light, const Light& glow, const std::vector<U>& fixed, const Finish& f, const FinishFrame& frame) {
  Light out = light;
  const auto luma = [](const Rgb3& v) { return 0.2126 * v[0] + 0.7152 * v[1] + 0.0722 * v[2]; };
  const bool srgb = frame.output == ir::OutputTransform::Srgb;
  double to[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, peak = 1;
  if (!srgb) {
    const auto block = output_block(frame.output);
    for (int i = 0; i < 9; ++i) to[i / 3][i % 3] = double(block[std::size_t(i)]);
    peak = double(block[9]);
  }
  // From the output's primaries back, by Cramer's rule.
  const auto solved = [&](const Rgb3& own) {
    const auto det = [](const double (&m)[3][3]) {
      return m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) + m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
    };
    Rgb3 v;
    for (int j = 0; j < 3; ++j) {
      double m[3][3];
      for (int a = 0; a < 3; ++a)
        for (int b = 0; b < 3; ++b) m[a][b] = b == j ? own[std::size_t(a)] : to[a][b];
      v[std::size_t(j)] = det(m) / det(to);
    }
    return v;
  };
  rows(int(light.height), [&](int row) {
    const U y = U(row);
    for (U x = 0; x < light.width; ++x) {
      Rgb3 v = light.at(x, y);
      if (!glow.px.empty()) {
        const Glowing own = glowing(v, f.bloom_from);
        for (std::size_t c = 0; c < 3; ++c) v[c] += glow.at(x, y)[c] - double(f.bloom) * own[c];
      }
      if (f.vignette > 0) {
        const double across = 2 * (x + .5) / light.width - 1, down = 2 * (y + .5) / light.height - 1;
        const double t = std::clamp((across * across + down * down - .35) / 1.55, 0., 1.);
        for (double& c : v) c *= std::max(1 - double(f.vignette) * t * t * (3 - 2 * t), 0.);
      }
      if (f.contrast > 1) {
        // The odds of its code, t to 1 - t, to the power, with the pivot's kept.
        const double top = encode(peak), q = std::clamp(encode(double(f.pivot)) / top, 1e-4, .999);
        const Rgb3 was = v;
        for (double& c : v)
          if (const double t = encode(c) / top; t > 0 && t < 1) {
            const double odds = q / (1 - q) * std::pow(t / (1 - t) / (q / (1 - q)), double(f.contrast));
            c = decode(top * odds / (1 + odds));
          }
        // As bright, of the colour that it was, which pales where a channel would come out above all of these.
        const auto shown = [&](const Rgb3& c) { return luma({std::max(c[0], 0.), std::max(c[1], 0.), std::max(c[2], 0.)}); };
        if (const double before = shown(was), most = std::max({v[0], v[1], v[2]}), now = std::min(shown(v), most); before > 1e-6) {  // a grey's sum could round to above its channels
          const double own = std::max({was[0], was[1], was[2]}) * now / before;
          const double keeps = own > most ? (most - now) / (own - now) : 1;
          for (std::size_t c = 0; c < 3; ++c) v[c] = std::lerp(now + keeps * (was[c] * now / before - now), v[c], double(f.contrast_color));
        }
      } else if (f.contrast < 1) {
        const double by = std::pow(std::max(luma(v), 1e-6) / double(f.pivot), double(f.contrast) - 1);
        for (double& c : v) c *= by;
      }
      const double l = luma(v);
      double more = f.saturation;
      if (more > 1) {
        const double most = std::max({v[0], v[1], v[2]}), least = std::min({v[0], v[1], v[2]});
        more = 1 + (more - 1) * (1 - (1 - double(f.contrast_color)) * std::clamp((most - least) / std::max(most, 1e-6), 0., 1.));
      }
      for (double& c : v) c = l + more * (c - l);
      if (f.shadows != std::array<float, 3>{} || f.lights != std::array<float, 3>{}) {
        Rgb3 e{encode(v[0]), encode(v[1]), encode(v[2])};
        const double k = std::clamp(luma(e), 0.0, 1.0);
        for (std::size_t c = 0; c < 3; ++c) v[c] = decode(e[c] + std::pow(1 - k, 3) * double(f.shadows[c]) + k * k * double(f.lights[c]));
      }
      // The bend, in the output's primaries.
      Rgb3 own{};
      for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) own[std::size_t(i)] += to[i][j] * v[std::size_t(j)];
      if (std::max({own[0], own[1], own[2]}) > 1 + 1e-6) {
        own = shown(own, peak);
        v = solved(own);
      }
      Rgb3 e{encode(v[0]), encode(v[1]), encode(v[2])};
      if (f.grain > 0) {
        const double mean = std::clamp((e[0] + e[1] + e[2]) / 3, 0.0, 1.0);
        const Rgb3 g = grain(x, y, light.height, frame.grain_seed);
        for (std::size_t c = 0; c < 3; ++c) e[c] += 0.8 * double(f.grain) * (0.35 + 2.6 * mean * (1 - mean)) * g[c];
      }
      const float place = float(x) * 0.06711056f + float(y) * 0.00583715f, w = 52.9829189f * (place - std::floor(place));
      if (!f.none())
        for (double& c : e) c += 0.9 / double((1u << frame.bits) - 1) * (double(w - std::floor(w)) - 0.5);
      if (!fixed.empty()) {
        const U* r = &fixed[4 * (std::size_t(y) * light.width + x)];
        const double o[3] = {half_value(r[0] & 0xffff), half_value(r[0] >> 16), half_value(r[1] & 0xffff)}, a = half_value(r[1] >> 16);
        if (o[0] != 0 || o[1] != 0 || o[2] != 0 || a != 0) {
          // It lies over what the screen shows: nothing below 0 or past the peak, in the output's primaries.
          Rgb3 lin{decode(e[0]), decode(e[1]), decode(e[2])}, over{};
          for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) over[std::size_t(i)] += to[i][j] * lin[std::size_t(j)];
          for (double& c : over) c = std::clamp(c, 0.0, peak);
          lin = solved(over);
          e = {encode(lin[0]), encode(lin[1]), encode(lin[2])};
        }
        const bool adds = o[0] > a || o[1] > a || o[2] > a;
        for (std::size_t c = 0; c < 3; ++c) {
          const double sum = o[c] + (1 - a) * e[c];
          e[c] = adds ? std::min(sum, std::max(e[c], 1.0)) : sum;
        }
      }
      for (std::size_t c = 0; c < 3; ++c) out.at(x, y)[c] = half(decode(e[c]));
    }
  });
  return out;
}

}  // namespace palladion::render::loop::reference
