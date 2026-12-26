// The trial of rule 3: the light of a sheet on cells in its own coordinates against the light at each pixel.
//
//   cells SCENES still  OUT SCENE|all [VARIANT,...]        errors, splits, places; pictures of the worst place in OUT
//   cells SCENES motion OUT SCENE|all camera|back|light FRAMES VARIANT[,...]    how the error changes from frame to frame
//   cells SCENES shutter OUT                               a sheet that crosses a shadow in the shutter, by moments
//
// A variant is words joined by dots; see `variant`. Every line of results is a JSON object.
#include <chrono>
#include <unordered_map>

#include "sheet.h"

struct Variant {
  std::string name;
  int target = 4;               // pixels a cell's side, by a ladder of 2: between target / 1.41 and target * 1.41
  std::string test = "even";    // even, bends: study 10's; spread: its trial's (a lamp's shares differ by more than `limit`)
  double limit = 1;             // steps, or a share
  bool met = false;             // and: a cell some of whose rays met something whose edge is narrower than `edge` cells is split
  double edge = 1;
  bool ring = false;            // and so are the cells about a split one
  bool whole = false;           // a place asks over its whole cell and not over a pixel about its middle
  int rays = 0;                 // a place's own rays, turned from place to place; 0: 1,024 of everybody's
  bool straight = false;        // from the first cells to the pixel at once
  bool sheetEnd = false;        // the end is a cell of a pixel's size on the sheet, and not the pixel
  bool light = false;           // cells keep the light and not the share of it
};
static Variant variant(const std::string& s) {
  Variant v;
  v.name = s;
  std::istringstream in(s);
  for (std::string w; std::getline(in, w, '.');) {
    const auto num = [&](size_t n) { return std::stod(w.substr(n)); };
    if (w[0] == 'c' && isdigit(w[1])) v.target = int(num(1));
    else if (w.rfind("even", 0) == 0) v.test = "even", v.limit = w.size() > 4 ? num(4) : 1;
    else if (w.rfind("bends", 0) == 0) v.test = "bends", v.limit = w.size() > 5 ? num(5) : 1;
    else if (w.rfind("spread", 0) == 0) v.test = "spread", v.limit = num(6) / 100;
    else if (w.rfind("met", 0) == 0) v.met = true, v.edge = w.size() > 3 ? num(3) : 1;
    else if (w == "ring") v.ring = true;
    else if (w == "whole") v.whole = true;
    else if (w[0] == 'r' && isdigit(w[1])) v.rays = int(num(1));
    else if (w == "straight") v.straight = true;
    else if (w == "sheet") v.sheetEnd = true;
    else if (w == "light") v.light = true;
    else std::cerr << "variant? " << w << "\n", std::exit(2);
  }
  return v;
}

struct Frame {
  Scene s;
  int W, H;
  std::vector<int> px;                 // pixels with cover
  std::vector<float> u, v, lu, lv, dx; // place; pixels to a metre along u and v
  std::vector<int> at;                 // pixel -> its number in px
  std::vector<std::vector<float>> e, share;
  std::vector<float> truth;            // three a pixel, light
};
static Frame frame(const Scene& s, bool truths = true) {
  Frame f{s, s.W, s.H, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}};
  std::vector<uint8_t> has(size_t(f.W) * f.H);
  each(f.H, 4, [&](int64_t y) {
    for (int x = 0; x < f.W; ++x)
      for (int k = 0; k < 16 && !has[y * f.W + x]; ++k) {
        double a, b;
        if (s.place(x + (k % 4 + .5) / 4, y + (k / 4 + .5) / 4, a, b) && s.drawn(a, b)) has[y * f.W + x] = 1;
      }
  });
  f.at.assign(has.size(), -1);
  for (size_t i = 0; i < has.size(); ++i) if (has[i]) f.at[i] = int(f.px.size()), f.px.push_back(int(i));
  const size_t n = f.px.size();
  f.u.resize(n), f.v.resize(n), f.lu.resize(n), f.lv.resize(n);
  f.e.assign(s.lamps.size(), std::vector<float>(n)), f.share = f.e;
  f.truth.assign(3 * n, 0);
  each(int64_t(n), 256, [&](int64_t i) {
    const double x = f.px[i] % f.W + .5, y = f.px[i] / f.W + .5;
    double u, v, a, b, c, d;
    s.place(x, y, u, v), s.place(x + .5, y, a, b), s.place(x - .5, y, c, d);
    const double ux = a - c, vx = b - d;
    s.place(x, y + .5, a, b), s.place(x, y - .5, c, d);
    const double uy = a - c, vy = b - d, det = std::abs(ux * vy - uy * vx);
    f.u[i] = float(u), f.v[i] = float(v), f.lu[i] = float(std::hypot(vy, vx) / det), f.lv[i] = float(std::hypot(uy, ux) / det);
    if (!truths) return;
    for (size_t l = 0; l < s.lamps.size(); ++l) {
      const Seen o = s.light(s.lamps[l], s.world(u, v), s.U * ux + s.V * vx, s.U * uy + s.V * vy, 1024);
      f.e[l][i] = float(o.e * s.lamps[l].k), f.share[l][i] = float(o.e > 0 ? o.v / o.e : 1);
      for (int k = 0; k < 3; ++k) f.truth[3 * i + k] += s.lamps[l].colour[k] * f.e[l][i] * f.share[l][i];
    }
  });
  return f;
}

using Key = uint64_t;
static Key pack(int ku, int kv, int64_t i, int64_t j) { return Key(ku + 32) << 58 | Key(kv + 32) << 52 | Key(i + (1 << 25)) << 26 | Key(j + (1 << 25)); }
struct Cell { int ku, kv; int64_t i, j; };
static Cell unpack(Key k) { return {int(k >> 58) - 32, int(k >> 52 & 63) - 32, int64_t(k >> 26 & ((1 << 26) - 1)) - (1 << 25), int64_t(k & ((1 << 26) - 1)) - (1 << 25)}; }
static void unique(std::vector<Key>& v) { std::sort(v.begin(), v.end()), v.erase(std::unique(v.begin(), v.end()), v.end()); }
static int64_t find(const std::vector<Key>& v, Key k) { const auto i = std::lower_bound(v.begin(), v.end(), k); return i != v.end() && *i == k ? i - v.begin() : -1; }

struct Level { std::vector<Key> cells, nodes; std::vector<Seen> seen; std::vector<uint8_t> split; };
struct Counts { int64_t first = 0, split = 0, places[4] = {}, pixels = 0, groups = 0; };
struct Result { std::vector<float> rgb; std::vector<uint8_t> read; std::vector<Counts> counts; };

static Result run(const Frame& f, const Variant& c) {
  const Scene& s = f.s;
  const size_t n = f.px.size(), L = s.lamps.size();
  Result out;
  out.rgb.assign(3 * n, 0), out.read.assign(n, 0), out.counts.resize(L);
  const auto step_of = [&](float pixels) { return int(std::lround(std::log2(pixels / c.target))); };
  const auto cell = [&](size_t i, int lev) {
    const int ku = step_of(f.lu[i]) + lev, kv = step_of(f.lv[i]) + lev;
    return pack(ku, kv, int64_t(std::floor(double(f.u[i]) * std::exp2(ku))), int64_t(std::floor(double(f.v[i]) * std::exp2(kv))));
  };
  const auto ask = [&](size_t l, Level& a, int lev, bool whole) {
    a.nodes.reserve(a.cells.size() * 2);
    for (const Key k : a.cells) { const Cell q = unpack(k); for (int m = 0; m < 4; ++m) a.nodes.push_back(pack(q.ku, q.kv, q.i + (m & 1), q.j + (m >> 1))); }
    unique(a.nodes);
    a.seen.resize(a.nodes.size());
    each(int64_t(a.nodes.size()), 64, [&](int64_t i) {
      const Cell q = unpack(a.nodes[i]);
      const double su = std::exp2(-q.ku), sv = std::exp2(-q.kv), part = whole ? 1 : std::exp2(lev) / c.target;
      a.seen[i] = s.light(s.lamps[l], s.world(q.i * su, q.j * sv), s.U * (su * part), s.V * (sv * part), c.rays ? c.rays : 1024, c.rays ? a.nodes[i] * 4 + l + 1 : 0);
    });
  };
  std::vector<Level> first(L);
  std::vector<Key> where(n);
  each(int64_t(n), 4096, [&](int64_t i) { where[i] = cell(i, 0); });
  std::vector<Key> cells = where;
  unique(cells);
  for (size_t l = 0; l < L; ++l) first[l].cells = cells, ask(l, first[l], 0, c.whole);
  std::vector<Key> groups = cells;
  for (Key& k : groups) { const Cell q = unpack(k); k = pack(q.ku, q.kv, q.i >> 3, q.j >> 3); }
  unique(groups);

  int deepest = 0;
  for (int t = c.target; t > 2; t /= 2) ++deepest;
  if (c.straight) deepest = 0;
  for (size_t l = 0; l < L; ++l) {
    Counts& count = out.counts[l];
    count.groups = int64_t(groups.size());
    const double k = s.lamps[l].k;
    std::vector<int> open(n);
    for (size_t i = 0; i < n; ++i) open[i] = int(i);
    std::vector<float> share(n), whole(n, -1);
    for (int lev = 0; !open.empty() && lev <= deepest + (c.sheetEnd ? 1 : 0); ++lev) {
      const bool end = lev > deepest;
      Level fine, &a = lev ? fine : first[l];
      std::vector<Key> of(open.size());
      const int down = end ? int(std::lround(std::log2(c.target))) : lev;
      each(int64_t(open.size()), 4096, [&](int64_t i) { of[i] = down ? cell(open[i], down) : where[open[i]]; });
      if (lev) a.cells = of, unique(a.cells), ask(l, a, down, c.whole || end);
      count.places[lev] = int64_t(a.nodes.size());
      a.split.assign(a.cells.size(), 0);
      const auto value = [&](int64_t at) { return c.light ? a.seen[at].v : a.seen[at].e > 0 ? a.seen[at].v / a.seen[at].e : 1; };
      if (!end) {
        each(int64_t(a.cells.size()), 256, [&](int64_t q) {
          const Cell w = unpack(a.cells[q]);
          int64_t at[4];
          double e = 0, lo = 1e9, hi = -1e9;
          int hits = 0, asked = 0;
          double narrow = kFar;
          for (int m = 0; m < 4; ++m) {
            at[m] = find(a.nodes, pack(w.ku, w.kv, w.i + (m & 1), w.j + (m >> 1)));
            const Seen& o = a.seen[at[m]];
            e += o.e / 4, lo = std::min(lo, value(at[m])), hi = std::max(hi, value(at[m]));
            hits += o.hits, asked += o.asked, narrow = std::min(narrow, o.narrow);
          }
          // The other lamps' light there, by their first cells: a step in a dark place is a step in light, not in a lamp.
          double base = 0;
          const Cell p{w.ku - down, w.kv - down, w.i >> down, w.j >> down};
          for (size_t m = 0; m < L; ++m) if (m != l) { const int64_t b = find(first[m].nodes, pack(p.ku, p.kv, p.i, p.j)); if (b >= 0) base += first[m].seen[b].v * s.lamps[m].k; }
          const auto codes = [&](double x) { return step(base + k * (c.light ? x : x * e)); };
          bool split;
          if (c.test == "even") split = codes(hi) - codes(lo) >= c.limit;
          else if (c.test == "spread") split = (c.light ? (hi - lo) / std::max(e, 1e-12) : hi - lo) > c.limit;
          else {
            double way[2] = {};
            bool known[2] = {};
            for (int d = 0; d < 2; ++d) for (int r = 0; r < 2; ++r) for (int e2 = 0; e2 < 2; ++e2) {
              // Three places in a row about one of the four.
              const auto node = [&](int t) { return find(a.nodes, d ? pack(w.ku, w.kv, w.i + r, w.j + e2 + t) : pack(w.ku, w.kv, w.i + e2 + t, w.j + r)); };
              const int64_t x = node(-1), y = node(0), z = node(1);
              if (x < 0 || y < 0 || z < 0) continue;
              known[d] = true;
              way[d] = std::max(way[d], std::abs(codes(value(x)) + codes(value(z)) - 2 * codes(value(y))) / 8);
            }
            split = way[0] + way[1] > .5 * c.limit;
            if (!known[0] || !known[1]) split = split || codes(hi) - codes(lo) >= c.limit;
          }
          if (c.met && hits > 0 && hits < asked && s.lamps[l].kind != Lamp::Round) {
            split = split || narrow < c.edge * std::max(std::exp2(-w.ku), std::exp2(-w.kv));
          }
          a.split[q] = split;
        });
        if (c.ring) {
          const std::vector<uint8_t> was = a.split;
          each(int64_t(a.cells.size()), 256, [&](int64_t q) {
            if (was[q]) return;
            const Cell w = unpack(a.cells[q]);
            for (int m = 0; m < 9 && !a.split[q]; ++m) { const int64_t b = find(a.cells, pack(w.ku, w.kv, w.i + m % 3 - 1, w.j + m / 3 - 1)); if (b >= 0 && was[b]) a.split[q] = 1; }
          });
        }
      }
      if (lev == 0) { count.first = int64_t(a.cells.size()); for (const uint8_t b : a.split) count.split += b; }
      std::vector<uint8_t> done(open.size());
      each(int64_t(open.size()), 1024, [&](int64_t i) {
        const int64_t q = find(a.cells, of[i]);
        if (a.split[q]) return;
        done[i] = 1;
        const Cell w = unpack(of[i]);
        const double x = double(f.u[open[i]]) * std::exp2(w.ku) - w.i, y = double(f.v[open[i]]) * std::exp2(w.kv) - w.j;
        double v[4];
        for (int m = 0; m < 4; ++m) v[m] = value(find(a.nodes, pack(w.ku, w.kv, w.i + (m & 1), w.j + (m >> 1))));
        const double r = (v[0] * (1 - x) + v[1] * x) * (1 - y) + (v[2] * (1 - x) + v[3] * x) * y;
        if (c.light) whole[open[i]] = float(r * k); else share[open[i]] = float(r);
        out.read[open[i]] = std::max(out.read[open[i]], uint8_t(end ? 3 : down));
      });
      std::vector<int> rest;
      for (size_t i = 0; i < open.size(); ++i) if (!done[i]) rest.push_back(open[i]);
      open = rest;
    }
    count.pixels = int64_t(open.size());
    for (const int i : open) share[i] = f.share[l][i], out.read[i] = 3;
    for (size_t i = 0; i < n; ++i) for (int m = 0; m < 3; ++m) out.rgb[3 * i + m] += s.lamps[l].colour[m] * (c.light && whole[i] >= 0 ? whole[i] : f.e[l][i] * share[i]);
  }
  return out;
}

struct Errors { std::vector<float> codes; double over[4] = {}, squares = 0, ok_mean = 0, ok_hundredth = 0, ok_most = 0, ok_over = 0, most = 0; int worst = 0; };
static Errors errors(const Frame& f, const std::vector<float>& rgb) {
  const size_t n = f.px.size();
  Errors r;
  r.codes.resize(n);
  std::vector<float> ok(n), most(n);
  each(int64_t(n), 4096, [&](int64_t i) {
    double a[3] = {f.truth[3 * i], f.truth[3 * i + 1], f.truth[3 * i + 2]}, b[3] = {rgb[3 * i], rgb[3 * i + 1], rgb[3 * i + 2]}, x[3], y[3], p[3], q[3];
    look(a, x), look(b, y), oklab(x, p), oklab(y, q);
    most[i] = float(std::max({std::abs(x[0] - y[0]), std::abs(x[1] - y[1]), std::abs(x[2] - y[2])}));
    r.codes[i] = float(y[1] - x[1]);
    ok[i] = float(100 * std::sqrt((p[0] - q[0]) * (p[0] - q[0]) + (p[1] - q[1]) * (p[1] - q[1]) + (p[2] - q[2]) * (p[2] - q[2])));
  });
  for (size_t i = 0; i < n; ++i) {
    for (int k = 0; k < 4; ++k) r.over[k] += most[i] > (2 << k);
    r.ok_mean += ok[i], r.ok_over += ok[i] > 2, r.most = std::max(r.most, double(most[i]));
  }
  for (double& v : r.over) v *= 100. / n;
  r.ok_mean /= n, r.ok_over *= 100. / n;
  std::vector<float> sorted = ok;
  std::sort(sorted.begin(), sorted.end());
  r.ok_hundredth = sorted[size_t(.99 * (n - 1))], r.ok_most = sorted.back();
  // Squares of 2 by 2 by more than 4 codes, and the tile of 12 that is worst by its error's square.
  int64_t squares = 0, off = 0;
  for (int y = 0; y + 1 < f.H; y += 2) for (int x = 0; x + 1 < f.W; x += 2) {
    const int a[4] = {f.at[y * f.W + x], f.at[y * f.W + x + 1], f.at[(y + 1) * f.W + x], f.at[(y + 1) * f.W + x + 1]};
    if (a[0] < 0 || a[1] < 0 || a[2] < 0 || a[3] < 0) continue;
    ++squares, off += std::abs(r.codes[a[0]] + r.codes[a[1]] + r.codes[a[2]] + r.codes[a[3]]) / 4 > 4;
  }
  r.squares = 100. * off / std::max<int64_t>(squares, 1);
  std::vector<double> tile(size_t(f.W / 12 + 1) * (f.H / 12 + 1));
  for (size_t i = 0; i < n; ++i) tile[f.px[i] / f.W / 12 * (f.W / 12 + 1) + f.px[i] % f.W / 12] += double(r.codes[i]) * r.codes[i];
  r.worst = int(std::max_element(tile.begin(), tile.end()) - tile.begin());
  return r;
}

static void ppm(const std::string& path, int w, int h, const std::vector<uint8_t>& d) {
  FILE* o = fopen(path.c_str(), "wb");
  fprintf(o, "P6 %d %d 255\n", w, h), fwrite(d.data(), 1, d.size(), o), fclose(o);
}
static double cover(const Frame& f, int x, int y) {
  int c = 0;
  for (int k = 0; k < 16; ++k) { double a, b; c += f.s.place(x + (k % 4 + .5) / 4, y + (k / 4 + .5) / 4, a, b) && f.s.drawn(a, b); }
  return c / 16.;
}
static void shown(const Frame& f, const std::vector<float>& rgb, int x, int y, double* out) {
  const double under[3] = {.05, .06, .08};
  double c[3] = {under[0], under[1], under[2]};
  if (x >= 0 && y >= 0 && x < f.W && y < f.H) if (const int i = f.at[y * f.W + x]; i >= 0) {
    const double a = cover(f, x, y);
    for (int k = 0; k < 3; ++k) c[k] = a * rgb[3 * i + k] + (1 - a) * under[k];
  }
  look(c, out);
}
// The worst place, 8 times: the truth | cells | their difference 8 times over grey | who answered (grey 0, blue 1, green 2, orange the pixel).
static void strip(const std::string& path, const Frame& f, const Result& r, const Errors& e, int x0 = -1, int y0 = -1, int size = 60, int big = 8) {
  if (x0 < 0) x0 = e.worst % (f.W / 12 + 1) * 12 + 6 - size / 2, y0 = e.worst / (f.W / 12 + 1) * 12 + 6 - size / 2;
  x0 = std::clamp(x0, 0, f.W - size), y0 = std::clamp(y0, 0, f.H - size);
  const int gap = 8, w = 4 * size * big + 3 * gap, h = size * big;
  std::vector<uint8_t> d(size_t(w) * h * 3, 255);
  for (int y = 0; y < size; ++y) for (int x = 0; x < size; ++x) {
    double a[3], b[3];
    shown(f, f.truth, x0 + x, y0 + y, a), shown(f, r.rgb, x0 + x, y0 + y, b);
    const int i = f.at[(y0 + y) * f.W + x0 + x];
    const uint8_t who[4][3] = {{90, 90, 90}, {70, 110, 200}, {80, 170, 90}, {240, 150, 40}};
    for (int p = 0; p < 4; ++p) for (int k = 0; k < 3; ++k) {
      const double v = p == 0 ? a[k] : p == 1 ? b[k] : p == 2 ? 128 + 8 * (b[k] - a[k]) : i < 0 ? 20 : who[r.read[i]][k];
      for (int q = 0; q < big * big; ++q) d[(size_t(y * big + q / big) * w + p * (size * big + gap) + x * big + q % big) * 3 + k] = uint8_t(std::clamp(v + .5, 0., 255.));
    }
  }
  ppm(path, w, h, d);
}
static void whole(const std::string& path, const Frame& f, const std::vector<float>& rgb, int half = 3) {
  const int w = f.W / half, h = f.H / half;
  std::vector<uint8_t> d(size_t(w) * h * 3);
  each(h, 4, [&](int64_t y) {
    for (int x = 0; x < w; ++x) {
      double m[3] = {};
      for (int k = 0; k < half * half; ++k) { double a[3]; shown(f, rgb, x * half + k % half, int(y) * half + k / half, a); for (int c = 0; c < 3; ++c) m[c] += a[c] / (half * half); }
      for (int c = 0; c < 3; ++c) d[(y * w + x) * 3 + c] = uint8_t(m[c] + .5);
    }
  });
  ppm(path, w, h, d);
}

static void say(const Frame& f, const Variant& c, const Result& r, const Errors& e) {
  printf("{\"scene\":\"%s\",\"variant\":\"%s\",\"cover\":%zu,\"over2\":%.4f,\"over4\":%.4f,\"over8\":%.4f,\"over16\":%.4f,\"squares4\":%.4f,\"most\":%.1f,\"ok_mean\":%.4f,\"ok_p99\":%.3f,\"ok_most\":%.1f,\"ok_over2\":%.4f,\"lamps\":[",
         f.s.name.c_str(), c.name.c_str(), f.px.size(), e.over[0], e.over[1], e.over[2], e.over[3], e.squares, e.most, e.ok_mean, e.ok_hundredth, e.ok_most, e.ok_over);
  for (size_t l = 0; l < r.counts.size(); ++l) {
    const Counts& k = r.counts[l];
    printf("%s{\"kind\":\"%s\",\"cells\":%ld,\"split\":%.2f,\"places\":[%ld,%ld,%ld,%ld],\"pixels\":%ld,\"all\":%ld,\"groups\":%ld}", l ? "," : "",
           (const char*[]){"rect", "ball", "sun", "round"}[f.s.lamps[l].kind], long(k.first), 100. * k.split / std::max<int64_t>(k.first, 1), long(k.places[0]), long(k.places[1]), long(k.places[2]), long(k.places[3]),
           long(k.pixels), long(k.places[0] + k.places[1] + k.places[2] + k.places[3] + k.pixels), long(k.groups));
  }
  printf("]}\n"), fflush(stdout);
}
static std::vector<Variant> variants(const std::string& s) {
  std::vector<Variant> v;
  std::istringstream in(s);
  for (std::string w; std::getline(in, w, ',');) v.push_back(variant(w));
  return v;
}

struct Change { double pixel = 0, four = 0, twelve = 0, most = 0; int64_t n = 0, n4 = 0, n12 = 0; std::vector<uint8_t> ever; };
static void change(const Frame& was, const Frame& is, const std::vector<float>& a, const std::vector<float>& b, Change& c) {
  if (c.ever.empty()) c.ever.assign(size_t(is.W / 12) * (is.H / 12), 0);
  const auto d = [&](int x, int y, bool& ok) { const int i = was.at[y * is.W + x], j = is.at[y * is.W + x]; ok = i >= 0 && j >= 0; return ok ? double(b[j] - a[i]) : 0; };
  for (int size : {1, 4, 12}) for (int y = 0; y + size <= is.H; y += size) for (int x = 0; x + size <= is.W; x += size) {
    double sum = 0;
    int n = 0;
    for (int k = 0; k < size * size; ++k) { bool ok; sum += d(x + k % size, y + k / size, ok), n += ok; }
    if (n < size * size / 2 || !n) continue;
    sum /= n;
    if (size == 1) c.pixel += sum * sum, ++c.n;
    if (size == 4) c.four += sum * sum, ++c.n4;
    if (size == 12) { c.twelve += sum * sum, ++c.n12, c.most = std::max(c.most, std::abs(sum)); if (std::abs(sum) > 4) c.ever[y / 12 * (is.W / 12) + x / 12] = 1; }
  }
}

// A sheet that goes over a shadow, or a shadow over a sheet, within the shutter. 64 instants of 64 samples; light kept at n of them.
static void shutter(const std::vector<Scene>& all, const std::string& out) {
  struct Case { const char *name, *scene, *what; };
  for (const Case q : {Case{"sheet past a small lamp's shadow", "column_small_lamp", "sheet"}, {"sheet past a large lamp's shadow", "column_large_lamp", "sheet"}, {"sheet past a hand's sun shadow", "hand_sun", "sheet"},
                       {"sheet past the hand's edge of 7 mm", "hand_large_lamp", "sheet"}, {"the lamp goes, the sheet rests", "column_small_lamp", "lamp"}}) {
    Scene s;
    for (const Scene& a : all) if (a.name == q.scene) s = a;
    s.settle(), s.strengths(false);
    s.lamps.resize(1);
    const double fill = .1;
    for (const double way : {2., 4., 8., 16., 32., 64., 128.}) {  // pixels in the shutter, of 1 mm
      // A window of 480 x 200 pixels about the shadow's edge.
      const int W = 480, H = 200;
      const V3 toLamp = s.lamps[0].kind == Lamp::Sun ? s.lamps[0].at * 1000 : s.lamps[0].at;
      const V3 c = s.casters[0].kind == Caster::Capsule && s.casters.size() == 1 ? s.casters[0].p : V3{0, -.028, .55};
      const double t = -toLamp.y / (c.y - toLamp.y);
      const bool side = std::string(q.scene) == "column_small_lamp";  // at the side of the column's shadow, whose middle is too dark to tell
      const double middle = toLamp.x + (c.x - toLamp.x) * t + (side ? .1385 : 0), high = s.casters.size() == 1 ? .55 : toLamp.z + (c.z - toLamp.z) * t;
      const std::vector<int> ns{1, 2, 4, 8, 16, 32};
      std::vector<std::array<double, 14>> pic(size_t(W) * H);
      each(int64_t(W) * H, 64, [&](int64_t i) {
        const double x = middle + (double(i % W) - W / 2 + .5) * .001, z = high - (double(i / W) - H / 2 + .5) * .001;
        std::array<double, 14> sum{};
        Scene& r = [&]() -> Scene& { static thread_local Scene mine; static thread_local std::string of; if (of != q.name) mine = s, of = q.name; return mine; }();
        for (int j = 0; j < 64; ++j) {
          const auto offset = [&](double at) { return (at - .5) * way * .001; };  // of the sheet, or of the shadow, in metres
          const double now = (j + .5) / 64;
          // The narrow figure: an arm of 24 mm, by the instant's own place; it stands over dark.
          for (int m = 0; m < 16; ++m) {
            const double px = x + (((m * 7) % 16 + .5) / 16 - .5) * .001, pz = z + ((m + .5) / 16 - .5) * .001;
            const double u = q.what[0] == 's' ? px - offset(now) : px;  // where on the sheet
            const auto lit = [&](double at) {
              // One sample of the lamp at the place of the sheet at that moment.
              const double wx = q.what[0] == 's' ? u + offset(at) : px;
              Lamp& L = r.lamps[0];
              if (q.what[0] == 'l') { const double far = (toLamp.y - c.y) / (c.y - 0); L.at = s.lamps[0].at + V3{offset(at) * far, 0, 0}; }
              const int k = (j * 16 + m) & 1023;
              static thread_local Rays R;
              const double a = kPoints.c[k], b = kPoints.d[k];
              V3 o{wx, 0, pz}, to;
              if (L.kind == Lamp::Rect) to = L.at + L.a * (a - .5) + L.b * (b - .5) - o;
              else {
                const V3 z0 = L.kind == Lamp::Sun ? L.at : unit(L.at - o), e1 = unit(cross(z0, {0, 0, 1})), e2 = cross(z0, e1);
                const double sn = std::sqrt(a) * (L.kind == Lamp::Sun ? std::sin(L.r) : L.r / len(L.at - o));
                to = (z0 * std::sqrt(1 - sn * sn) + e1 * (sn * std::cos(2 * M_PI * b)) + e2 * (sn * std::sin(2 * M_PI * b))) * 20;
              }
              const V3 dn = unit(to);
              R.ox[0] = o.x, R.oy[0] = o.y, R.oz[0] = o.z, R.dx[0] = dn.x, R.dy[0] = dn.y, R.dz[0] = dn.z, R.most[0] = len(to), R.t[0] = kFar;
              for (const Caster& k2 : r.casters) { k2.hit(R, 1); if (R.t[0] != kFar) return 0.; }
              return s.lamps[0].level;
            };
            const bool arm = std::abs(u - middle) < .012;
            const double exact = lit(now);
            sum[0] += (exact + fill) / 1024, sum[7] += (arm ? exact + fill : .05) / 1024;
            for (size_t e = 0; e < ns.size(); ++e) {
              const double v = lit((std::floor(now * ns[e]) + .5) / ns[e]);
              sum[1 + e] += (v + fill) / 1024, sum[8 + e] += (arm ? v + fill : .05) / 1024;
            }
          }
        }
        pic[i] = sum;
      });
      for (int form = 0; form < 2; ++form) {
        printf("{\"case\":\"%s\",\"form\":\"%s\",\"way\":%g", q.name, form ? "an arm of 24 px" : "wide", way);
        for (size_t e = 0; e < ns.size(); ++e) {
          double most = 0, sum = 0;
          int off = 0;
          for (const auto& p : pic) {
            double a[3] = {p[7 * form], p[7 * form], p[7 * form]}, b[3] = {p[7 * form + 1 + e], p[7 * form + 1 + e], p[7 * form + 1 + e]}, x[3], y[3];
            look(a, x), look(b, y);
            const double v = std::abs(x[1] - y[1]);
            most = std::max(most, v), sum += v * v, off += v > 8;
          }
          printf(",\"n%d\":[%.1f,%.1f,%.2f]", ns[e], most, double(off) / H, std::sqrt(sum / pic.size()));  // worst, pixels a row off by more than 8, rms
        }
        printf("}\n"), fflush(stdout);
      }
      if (way == 32 || way == 128) for (int form = 0; form < 2; ++form) {
        // Rows: exact, 1, 2, 4, 8, 16, 32 moments; 480 x 40 of the window each, twice.
        const int h = 40;
        std::vector<uint8_t> d(size_t(W) * 2 * 7 * (2 * h + 4) * 3, 255);
        for (int e = 0; e < 7; ++e) for (int y = 0; y < 2 * h; ++y) for (int x = 0; x < 2 * W; ++x) {
          const double v = pic[size_t(H / 2 - h / 2 + y / 2) * W + x / 2][7 * form + e];
          double a[3] = {v, v, v}, b[3];
          look(a, b);
          for (int k = 0; k < 3; ++k) d[(size_t(e * (2 * h + 4) + y) * 2 * W + x) * 3 + k] = uint8_t(b[k] + .5);
        }
        std::string name = std::string(q.scene) + "_" + q.what + (form ? "_arm_" : "_wide_") + std::to_string(int(way));
        ppm(out + "/shutter_" + name + ".ppm", 2 * W, 7 * (2 * h + 4), d);
      }
    }
  }
}

int main(int argc, char** argv) {
  if (argc < 4) return std::cerr << "cells SCENES still|motion|shutter OUT ...\n", 2;
  if (const char* t = getenv("THREADS")) kThreads = atoi(t);
  auto all = read(argv[1]);
  const std::string what = argv[2], out = argv[3];
  if (what == "shutter") return shutter(all, out), 0;
  const std::string only = argv[4];
  for (Scene& s : all) {
    if (only != "all" && ("," + only + ",").find("," + s.name + ",") == std::string::npos) continue;
    s.settle(), s.strengths(what == "still");
    if (what == "still") {
      const auto began = std::chrono::steady_clock::now();
      const Frame f = frame(s);
      fprintf(stderr, "%s: %zu pixels, %.1f s\n", s.name.c_str(), f.px.size(), std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count());
      whole(out + "/" + s.name + "_whole.ppm", f, f.truth);
      for (const Variant& v : variants(argv[5])) {
        const Result r = run(f, v);
        const Errors e = errors(f, r.rgb);
        say(f, v, r, e);
        strip(out + "/" + s.name + "__" + v.name + ".ppm", f, r, e);
      }
    } else {
      const std::string by = argv[5];
      const int frames = atoi(argv[6]);
      const auto vs = variants(argv[7]);
      std::vector<Change> c(vs.size());
      std::vector<std::vector<float>> was(vs.size());
      Frame before;
      std::vector<std::pair<int, int>> spot(vs.size(), {-1, -1});
      for (int t = 0; t < frames; ++t) {
        Frame f = frame(s.moved(by, t));
        for (size_t k = 0; k < vs.size(); ++k) {
          const Result r = run(f, vs[k]);
          const Errors e = errors(f, r.rgb);
          if (t) change(before, f, was[k], e.codes, c[k]);
          if (t == 0) spot[k] = {e.worst % (f.W / 12 + 1) * 12 + 6 - 30, e.worst / (f.W / 12 + 1) * 12 + 6 - 30};
          if (t < 6) strip(out + "/" + s.name + "_" + by + "_" + std::to_string(t) + "__" + vs[k].name + ".ppm", f, r, e, std::max(0, spot[k].first), std::max(0, spot[k].second));
          was[k] = e.codes;
        }
        before = std::move(f);
      }
      for (size_t k = 0; k < vs.size(); ++k) {
        int64_t ever = 0;
        for (const uint8_t b : c[k].ever) ever += b;
        printf("{\"scene\":\"%s\",\"by\":\"%s\",\"variant\":\"%s\",\"frames\":%d,\"pixel\":%.3f,\"four\":%.3f,\"twelve\":%.3f,\"most12\":%.2f,\"ever\":%ld}\n", s.name.c_str(), by.c_str(), vs[k].name.c_str(), frames,
               std::sqrt(c[k].pixel / std::max<int64_t>(c[k].n, 1)), std::sqrt(c[k].four / std::max<int64_t>(c[k].n4, 1)), std::sqrt(c[k].twelve / std::max<int64_t>(c[k].n12, 1)), c[k].most, long(ever));
        fflush(stdout);
      }
    }
  }
}
