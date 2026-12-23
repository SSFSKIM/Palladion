// Is a layer that only moves worth drawing once? Each LAYER.wire is one, back to front, as `pld-vector package --fit`
// writes a group of an SVG file. They pan at their own rates, or are zoomed into together, and every frame is made
// twice: exactly, as one step of the 2D function, and from pictures of the layers that were drawn once, each on a grid of
// its own space, and are only read. Says how far the two are apart, and writes frames to look at.
//
//   pld-n5-layers OUT HEIGHT FRAMES pan|zoom|turn LAYER.wire...     turn: 20 degrees each way, once a second
//   pld-n5-layers count HEIGHT FRAMES pan|zoom LAYER.wire...    what the pictures at 2 cells a pixel hold, and a frame reads
//   pld-n5-layers keep:FILE HEIGHT FRAMES pan|zoom LAYER.wire...  and that frame's pictures, for pld-n5-layers-gpu
//
// A picture's grid has `f` cells a pixel (at its coarsest use, in a zoom), and a pixel takes the mean over itself of what
// the cells are read as: flat; straight between their middles (`tent`); or a slope or a parabola in each that keeps its
// mean.
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "palladion/render/coverage2d/soft.h"
#include "palladion/scene/pictures.h"
#include "layers_file.h"
#include "wire_file.h"

namespace {
using namespace palladion;
using namespace render::coverage2d;
using scene::Affine2d;
using Pixels = std::vector<std::array<float, 4>>;

struct Layer {
  std::string name;
  testing::WireFrame wire;
  std::vector<scene::Draw2> draws;
  std::vector<scene::DrawGroup> groups;
  double rate = 0;  // of the frame's width a second
};

// m after n; n takes a point first.
Affine2d after(const Affine2d& m, const Affine2d& n) {
  return {m[0] * n[0] + m[2] * n[1], m[1] * n[0] + m[3] * n[1], m[0] * n[2] + m[2] * n[3],
          m[1] * n[2] + m[3] * n[3], m[0] * n[4] + m[2] * n[5] + m[4], m[1] * n[4] + m[3] * n[5] + m[5]};
}

Layer read_layer(const std::string& file) {
  Layer l;
  l.name = file.substr(file.rfind('/') + 1);
  l.name = l.name.substr(0, l.name.rfind('.'));
  l.wire = testing::read_wire(file);
  const auto& step = *l.wire.frame->overlay.at(0);
  l.groups = step.groups;
  size_t blends = 0;
  for (const auto* d : step.draws) {
    scene::Draw2 own = *d;
    if (d->place == scene::Place::Own) throw std::runtime_error("a draw with a map of its own");
    if (d->place == scene::Place::InView) {
      const auto& h = *step.header;
      const Affine2d t = after(h.transform, d->placement);
      for (size_t k = 0; k < 6; ++k) own.transform[k] = float(t[k]);
      if (own.stroke) own.stroke->width = float(d->width_in_view * h.stroke_scale);
      own.place = scene::Place::Direct, own.placement = {}, own.width_in_view = 0;
    }
    blends += own.blend != schema::BlendMode::Normal;
    l.draws.push_back(std::move(own));
  }
  std::printf("%-14s %4zu draws, %3zu groups, %zu draws blend otherwise\n", l.name.c_str(), l.draws.size(), l.groups.size(), blends);
  return l;
}

// The mean over [a, b), in cells, of cells read as `way`: their weights from cell `first` on.
enum class Way { Flat, Tent, Slope, Parabola };
double total(Way way, double x) {  // the integral of the kernel of cell 0, whose middle is 0, up to x
  const auto in = [](double x, double lo) { return std::clamp(x - lo, 0., 1.); };
  const double u = in(x, -.5);
  switch (way) {
    case Way::Flat: return u;
    case Way::Tent: return x <= -1 ? 0 : x >= 1 ? 1 : x < 0 ? .5 * (x + 1) * (x + 1) : 1 - .5 * (1 - x) * (1 - x);
    case Way::Slope: {  // the cells beside slope by a half of it, up on the left and down on the right
      const auto line = [](double t) { return .5 * (t * t - t) * .5; };  // of (t - 1/2) / 2 from 0 to t
      return u + line(in(x, -1.5)) - line(in(x, .5));
    }
    case Way::Parabola: {  // edges from four cells, 7/12 and -1/12, and a parabola in each that has them and its mean
      double sum = 0;
      for (int c = -2; c <= 2; ++c) {
        const double t = in(x, c - .5), own = c == 0;
        const auto edge = [](int k) { return k == 0 || k == 1 ? 7 / 12. : k == -1 || k == 2 ? -1 / 12. : 0.; };  // of the edge right of cell k - 1
        const double l = edge(1 - c - 0) , r = edge(-c);
        // l + t (r - l + 6 (own - (l + r) / 2) (1 - t)), integrated
        const double curve = 6 * (own - .5 * (l + r));
        sum += l * t + (r - l) * t * t / 2 + curve * (t * t / 2 - t * t * t / 3);
      }
      return sum;
    }
  }
  return 0;
}
struct Weights {
  int first;
  std::vector<float> of;
};
Weights weights(Way way, double a, double b) {
  const double reach = way == Way::Flat ? .5 : way == Way::Tent ? 1 : way == Way::Slope ? 1.5 : 2.5;
  Weights w{int(std::floor(a - reach)), {}};
  for (int c = w.first; c <= int(std::ceil(b + reach)); ++c) w.of.push_back(float((total(way, b - c - .5) - total(way, a - c - .5)) / (b - a)));
  while (w.of.size() > 1 && std::fabs(w.of.back()) < 1e-7f) w.of.pop_back();
  size_t skip = 0;
  while (skip + 1 < w.of.size() && std::fabs(w.of[skip]) < 1e-7f) ++skip;
  w.of.erase(w.of.begin(), w.of.begin() + long(skip)), w.first += int(skip);
  return w;
}

struct Kept {
  Cells cells;
  double scale = 1, x0 = 0, y0 = 0;  // cells a unit, y down, and the first cell's corner
};

struct View {  // where a layer lies: content units to pixels, y down, turned by an angle about its origin first
  double scale, x, y, c = 1, n = 0;
};

// What a turned pixel takes: every cell by the straight one's weight along both of the pixel's axes, over their sum. The
// cells are the tile's that its middle lies in, and `border` more on each side. Or the mean of four values straight
// between cells, at the middles of its quarters.
enum class Turned { Slope, Flat, Quarters };
void lay_turned(Pixels& to, int W, int H, const Kept& k, const View& v, Turned way, int border) {
  const double r = k.scale / v.scale;  // cells a pixel
  constexpr double kReach = 5;
  constexpr int kTable = 8192;
  static thread_local std::vector<float> weight;
  weight.assign(kTable + 2, 0);
  for (int i = 0; i <= kTable; ++i) {
    const double u = kReach * i / kTable;
    const Way w = way == Turned::Slope ? Way::Slope : Way::Flat;
    weight[size_t(i)] = float(total(w, r / 2 - u) - total(w, -r / 2 - u));
  }
  const auto of = [&](float u) {
    const float at = std::fabs(u) * float(kTable / kReach);
    if (at >= kTable) return 0.f;
    const int i = int(at);
    return weight[size_t(i)] + (at - float(i)) * (weight[size_t(i) + 1] - weight[size_t(i)]);
  };
  const int cw = int(k.cells.width), ch = int(k.cells.height), T = 16;
  const int reach = int(std::ceil(r / 2 * 1.4143 + (way == Turned::Slope ? 1.5 : .5) * 1.4143));
  for (int y = 0; y < H; ++y)
    for (int x = 0; x < W; ++x) {
      const double dx = (x + .5 - v.x) / v.scale, dy = (v.y - y - .5) / v.scale;
      const double cu = (v.c * dx + v.n * dy) * k.scale - k.x0, cv = (v.n * dx - v.c * dy) * k.scale - k.y0;
      if (cu < -4 || cv < -4 || cu > cw + 4 || cv > ch + 4) continue;
      const int tx = int(std::floor(cu / T)) * T, ty = int(std::floor(cv / T)) * T;
      std::array<float, 4> c{};
      const auto add = [&](int a, int b, float w) {
        if (a < 0 || b < 0 || a >= cw || b >= ch) return;
        for (uint32_t i = 0; i < 4; ++i) c[i] += w * float(k.cells.at(uint32_t(a), uint32_t(b), i)) / 65535.f;
      };
      if (way == Turned::Quarters) {
        for (int q = 0; q < 4; ++q) {
          const double px = r * (q & 1 ? .25 : -.25), py = r * (q & 2 ? .25 : -.25);
          const double u = cu + v.c * px - v.n * py - .5, w = cv + v.n * px + v.c * py - .5;
          const int a = int(std::floor(u)), b = int(std::floor(w));
          const float fu = float(u - a), fw = float(w - b);
          add(a, b, .25f * (1 - fu) * (1 - fw)), add(a + 1, b, .25f * fu * (1 - fw)), add(a, b + 1, .25f * (1 - fu) * fw), add(a + 1, b + 1, .25f * fu * fw);
        }
      } else {
        float sum = 0;
        for (int b = std::max(int(std::floor(cv)) - reach, ty - border); b <= std::min(int(std::floor(cv)) + reach, ty + T - 1 + border); ++b)
          for (int a = std::max(int(std::floor(cu)) - reach, tx - border); a <= std::min(int(std::floor(cu)) + reach, tx + T - 1 + border); ++a) {
            const float ou = float(a + .5 - cu), ov = float(b + .5 - cv);
            const float w = of(float(v.c) * ou + float(v.n) * ov) * of(float(v.c) * ov - float(v.n) * ou);
            if (w == 0) continue;
            sum += w, add(a, b, w);
          }
        for (float& f : c) f /= sum;
      }
      c[3] = std::clamp(c[3], 0.f, 1.f);
      auto& p = to[size_t(y) * size_t(W) + size_t(x)];
      for (size_t i = 0; i < 4; ++i) p[i] = std::clamp(c[i], 0.f, c[3]) + p[i] * (1 - c[3]);
    }
}

void lay(Pixels& to, int W, int H, const Kept& k, const View& v, Way way, bool eight) {
  const double r = k.scale / v.scale;  // cells a pixel
  std::vector<Weights> across, down;
  const auto axis = [&](int n, double at, double first) {
    std::vector<Weights> all;
    for (int i = 0; i < n; ++i) {
      const double a = (i - at) * r - first;
      all.push_back(weights(way, a, a + r));
    }
    return all;
  };
  across = axis(W, v.x, k.x0), down = axis(H, v.y, k.y0);
  const int cw = int(k.cells.width), ch = int(k.cells.height);
  std::map<int, std::vector<std::array<float, 4>>> rows;  // resampled along x
  const auto row = [&](int y) -> const std::vector<std::array<float, 4>>& {
    auto [it, fresh] = rows.try_emplace(y);
    if (!fresh) return it->second;
    auto& out = it->second;
    out.assign(size_t(W), {});
    if (y < 0 || y >= ch) return out;
    for (int x = 0; x < W; ++x)
      for (size_t t = 0; t < across[size_t(x)].of.size(); ++t) {
        const int c = across[size_t(x)].first + int(t);
        if (c < 0 || c >= cw) continue;
        for (uint32_t ch4 = 0; ch4 < 4; ++ch4) {
          float s = float(k.cells.at(uint32_t(c), uint32_t(y), ch4)) / 65535.f;
          if (eight) s = std::round(s * 255.f) / 255.f;
          out[size_t(x)][ch4] += across[size_t(x)].of[t] * s;
        }
      }
    return out;
  };
  for (int y = 0; y < H; ++y) {
    const Weights& w = down[size_t(y)];
    rows.erase(rows.begin(), rows.lower_bound(w.first));
    std::vector<const std::vector<std::array<float, 4>>*> from;
    for (size_t t = 0; t < w.of.size(); ++t) from.push_back(&row(w.first + int(t)));
    for (int x = 0; x < W; ++x) {
      std::array<float, 4> c{};
      for (size_t t = 0; t < w.of.size(); ++t)
        for (size_t i = 0; i < 4; ++i) c[i] += w.of[t] * (*from[t])[size_t(x)][i];
      c[3] = std::clamp(c[3], 0.f, 1.f);
      auto& p = to[size_t(y) * size_t(W) + size_t(x)];
      for (size_t i = 0; i < 4; ++i) p[i] = std::clamp(c[i], 0.f, c[3]) + p[i] * (1 - c[3]);
    }
  }
}

Pixels plain(const Cells& c) {
  Pixels out(size_t(c.width) * c.height);
  for (uint32_t y = 0; y < c.height; ++y)
    for (uint32_t x = 0; x < c.width; ++x)
      for (uint32_t i = 0; i < 4; ++i) out[size_t(y) * c.width + x][i] = float(c.at(x, y, i)) / 65535.f;
  return out;
}

struct Error {
  double sum = 0, beat = 0;
  float most = 0;
  uint64_t over[3]{}, n = 0;
};
constexpr float kOver[3] = {1.5f, 4.f, 12.f};
}  // namespace

int main(int argc, char** argv) try {
  if (argc < 6) throw std::runtime_error("OUT HEIGHT FRAMES pan|zoom LAYER.wire...");
  const std::string out = argv[1];
  const int H = std::stoi(argv[2]), frames = std::stoi(argv[3]);
  const bool zoom = std::string(argv[4]) == "zoom", turn = std::string(argv[4]) == "turn";
  std::vector<Layer> layers;
  for (int a = 5; a < argc; ++a) layers.push_back(read_layer(argv[a]));
  const int W = layers[0].wire.width(H);
  const double unit = double(H) / layers[0].wire.frame->view->frame_size[1];
  const CpuResources resources = [&](const ir::Hash& h) {
    for (const Layer& l : layers)
      if (const auto r = l.wire.scene->evaluator().resource(h)) return r.value();
    throw std::runtime_error("a resource that no layer has");
  };
  // The nearer the faster: the last 0.12 of the width in a second, the first a tenth of it.
  for (size_t k = 0; k < layers.size(); ++k) layers[k].rate = -.12 * std::pow(.1, 1 - double(k + 1) / double(layers.size()));
  const auto view = [&](size_t k, int f) {
    const double t = double(f) / 60, z = zoom ? std::pow(1.6, double(f) / std::max(1, frames - 1)) : 1;
    if (turn) {  // about a point a quarter of the height below the middle, each layer at its own time
      const double a = 20 * M_PI / 180 * std::sin(2 * M_PI * (t + double(k) / double(layers.size())));
      return View{unit, .5 * W - std::sin(a) * .25 * H, .5 * H + (1 - std::cos(a)) * .25 * H, std::cos(a), std::sin(a)};
    }
    return View{unit * z, .5 * W + layers[k].rate * W * t * (zoom ? 0 : 1), .5 * H};
  };
  SoftStore store;

  struct Variant {
    const char* name;
    double f;
    Way way;
    bool eight = false, written = false;
    Turned turned = Turned::Slope;
    int border = 3;
  };
  const bool one = out == "count" || out.starts_with("keep:");
  const std::vector<Variant> variants = one ? std::vector<Variant>{{"2x slope", 2, Way::Slope}} : turn ? std::vector<Variant>{
                                         {"2x slope, border 3", 2, Way::Slope, false, true}, {"2x slope, border 5", 2, Way::Slope, false, false, Turned::Slope, 5},
                                         {"2.83x slope, border 3", 2.828, Way::Slope}, {"2.83x slope, border 4", 2.828, Way::Slope, false, false, Turned::Slope, 4},
                                         {"2.83x slope, border 5", 2.828, Way::Slope, false, false, Turned::Slope, 5},
                                         {"2x flat", 2, Way::Flat, false, false, Turned::Flat}, {"2x quarters", 2, Way::Tent, false, true, Turned::Quarters},
                                         {"2.83x quarters", 2.828, Way::Tent, false, false, Turned::Quarters}, {"1.5x slope", 1.5, Way::Slope, false, false, Turned::Slope, 3}} : std::vector<Variant>{{"1x tent", 1, Way::Tent},      {"1x slope", 1, Way::Slope},  {"1x parabola", 1, Way::Parabola, false, true},
                                         {"1.5x flat", 1.5, Way::Flat},   {"1.5x slope", 1.5, Way::Slope}, {"1.5x parabola", 1.5, Way::Parabola},
                                         {"2x flat", 2, Way::Flat},       {"2x tent", 2, Way::Tent},    {"2x slope", 2, Way::Slope, false, true},
                                         {"2x parabola", 2, Way::Parabola}, {"2x slope, 8 bits", 2, Way::Slope, true}};
  // Of each layer a picture at each density, and in a zoom by the ladder of the square root of 2.
  const double step = std::sqrt(2.);
  std::map<std::pair<size_t, long>, Kept> kept;  // by layer and 1000 x cells a pixel at zoom 1
  const auto density = [&](double f, double z) { return zoom ? f * std::pow(step, std::ceil(std::log2(z) * 2 - 1e-9)) : f; };
  for (const Variant& v : variants)
    for (size_t k = 0; k < layers.size(); ++k)
      for (int f = 0; f < frames; ++f) kept.try_emplace({k, std::lround(1000 * density(v.f, view(k, f).scale / unit))});
  std::vector<std::pair<const std::pair<size_t, long>, Kept>*> jobs;
  for (auto& j : kept) jobs.push_back(&j);
  const unsigned workers = std::clamp(std::thread::hardware_concurrency() / 2, 1u, 12u);
  const auto parallel = [&](size_t n, auto&& each) {
    std::atomic<size_t> next = 0;
    std::vector<std::thread> pool;
    for (unsigned w = 0; w < workers; ++w)
      pool.emplace_back([&] { for (size_t i; (i = next++) < n;) each(i); });
    for (auto& t : pool) t.join();
  };
  std::vector<std::shared_ptr<const scene::PictureContent>> contents;
  for (const Layer& l : layers) contents.push_back(scene::make_picture_content(l.draws, l.groups));
  std::atomic<uint64_t> bytes = 0;
  parallel(jobs.size(), [&](size_t i) {
    const size_t k = jobs[i]->first.first;
    Kept& to = jobs[i]->second;
    to.scale = unit * double(jobs[i]->first.second) / 1000;
    const auto box = content_box(*contents[k], resources);
    if (!box) return;
    // What the frames see of it.
    std::array<double, 4> b{INFINITY, INFINITY, -INFINITY, -INFINITY};
    for (int f = 0; f < frames; ++f) {
      const View v = view(k, f);
      for (int q = 0; q < 4; ++q) {
        const double dx = ((q & 1 ? W : 0) - v.x) / v.scale, dy = (v.y - (q & 2 ? H : 0)) / v.scale, X = v.c * dx + v.n * dy, Y = v.n * dx - v.c * dy;
        b = {std::min(b[0], X), std::min(b[1], Y), std::max(b[2], X), std::max(b[3], Y)};
      }
    }
    const double x0 = std::floor(std::max(b[0], (*box)[0]) * to.scale) - 4, y0 = std::floor(std::max(b[1], -(*box)[3]) * to.scale) - 4;
    const double x1 = std::ceil(std::min(b[2], (*box)[2]) * to.scale) + 4, y1 = std::ceil(std::min(b[3], -(*box)[1]) * to.scale) + 4;
    if (!(x1 > x0 && y1 > y0)) return;
    CellsJob job{contents[k], {to.scale, 0, 0, -to.scale, -x0, -y0}, uint32_t(x1 - x0), uint32_t(y1 - y0), {true, false, 0}, {}, {}};
    to.cells = draw_cells(job, resources, store);
    to.x0 = x0, to.y0 = y0;
    bytes += uint64_t(job.width) * job.height * 8;
  });
  for (const auto& [key, k] : kept) std::printf("%-14s %.3f cells a pixel: %u x %u\n", layers[key.first].name.c_str(), double(key.second) / 1000, k.cells.width, k.cells.height);

  if (out == "count" || out.starts_with("keep:")) {
    // Tiles of 16 x 16 cells (layers_file.h). What a tile is said to be holds for the kBorder cells around it too, so a
    // pixel whose middle is in it reads no other. A tile is of one value, or straight between every eighth, fourth or
    // second cell to a quarter of a 10-bit step, or none of that.
    using layers_file::kEmpty, layers_file::kOne, layers_file::kEighth, layers_file::kFourth, layers_file::kSecond, layers_file::kFull, layers_file::LayerRow, layers_file::LayersFile;
    static constexpr const char* names[] = {"empty", "one value", "an 8th", "a 4th", "a half", "full"};
    constexpr int T = layers_file::kTile, B = layers_file::kBorder;
    struct Tiles {
      uint32_t across = 0, down = 0;
      std::vector<uint32_t> words;  // as in the file, their cells from the layer's own first
      std::vector<std::array<uint16_t, 4>> cells;
    };
    const int shown = zoom ? frames / 2 : frames - 1;
    std::vector<Tiles> all(layers.size());
    const auto of = [&](size_t k) -> const Kept& { return kept.at({k, std::lround(1000 * density(2, view(k, shown).scale / unit))}); };
    parallel(layers.size(), [&](size_t k) {
      const Cells& c = of(k).cells;
      Tiles& t = all[k];
      t.across = (c.width + T - 1) / T, t.down = (c.height + T - 1) / T;
      const auto at = [&](int x, int y, uint32_t i) { return x >= 0 && y >= 0 && x < int(c.width) && y < int(c.height) ? float(c.at(uint32_t(x), uint32_t(y), i)) : 0.f; };
      for (int ty = 0; ty < int(t.down); ++ty)
        for (int tx = 0; tx < int(t.across); ++tx) {
          float lo[4] = {1e9f, 1e9f, 1e9f, 1e9f}, hi[4] = {};
          for (int y = -B; y < T + B; ++y)
            for (int x = -B; x < T + B; ++x)
              for (uint32_t i = 0; i < 4; ++i) lo[i] = std::min(lo[i], at(tx * T + x, ty * T + y, i)), hi[i] = std::max(hi[i], at(tx * T + x, ty * T + y, i));
          const float near = 65535.f / 4092;
          uint32_t kind = kFull;
          const auto fits = [&](int h) {
            for (uint32_t i = 0; i < 4; ++i)
              for (int y = -B; y < T + B; ++y)
                for (int x = -B; x < T + B; ++x) {
                  const int xa = std::clamp(x / h * h, 0, T - h), ya = std::clamp(y / h * h, 0, T - h);
                  const float u = float(x - xa) / float(h), v = float(y - ya) / float(h);
                  const auto p = [&](int a, int b) { return at(tx * T + a, ty * T + b, i); };
                  if (std::fabs((1 - v) * ((1 - u) * p(xa, ya) + u * p(xa + h, ya)) + v * ((1 - u) * p(xa, ya + h) + u * p(xa + h, ya + h)) - p(x, y)) > near) return false;
                }
            return true;
          };
          if (hi[3] == 0 && hi[0] == 0 && hi[1] == 0 && hi[2] == 0) kind = kEmpty;
          else if (hi[0] - lo[0] <= near && hi[1] - lo[1] <= near && hi[2] - lo[2] <= near && hi[3] - lo[3] <= near) kind = kOne;
          else if (fits(8)) kind = kEighth;
          else if (fits(4)) kind = kFourth;
          else if (fits(2)) kind = kSecond;
          t.words.push_back(kind | (lo[3] == 65535.f ? 8u : 0u) | uint32_t(t.cells.size()) << 4);
          const auto keep = [&](int x, int y) {
            std::array<uint16_t, 4> v;
            for (uint32_t i = 0; i < 4; ++i) v[i] = uint16_t(at(tx * T + x, ty * T + y, i));
            t.cells.push_back(v);
          };
          if (kind == kOne) keep(T / 2, T / 2);
          else if (kind == kFull) { for (int y = -B; y < T + B; ++y) for (int x = -B; x < T + B; ++x) keep(x, y); }
          else if (kind != kEmpty) { const int h = 16 >> (kind - 1); for (int y = 0; y <= T; y += h) for (int x = 0; x <= T; x += h) keep(x, y); }
        }
    });
    std::printf("\ntiles of 16 x 16 cells at 2 cells a pixel, over all that %d frames see; MB whole and by kind; and in frame %d the pixels that read each kind, of all\n%-14s", frames, shown, "");
    for (const char* n : names) std::printf(" %9s", n);
    std::printf("    opaque     whole   by kind\n");
    // What a pixel reads, down to the first tile that is opaque.
    std::vector<std::array<uint64_t, 6>> reads(layers.size());
    std::vector<LayerRow> rows;
    for (size_t k = 0; k < layers.size(); ++k) {
      const Kept& from = of(k);
      const View v = view(k, shown);
      const double r = from.scale / v.scale;
      rows.push_back({{float(-v.x * r - from.x0), float(-v.y * r - from.y0)}, float(r), all[k].across, all[k].down, 0, {}});
    }
    uint64_t looked = 0;
    for (int y = 0; y < H; ++y)
      for (int x = 0; x < W; ++x)
        for (size_t k = layers.size(); k-- > 0;) {
          const LayerRow& l = rows[k];
          const float cx = (float(x) + .5f) * l.r + l.at[0], cy = (float(y) + .5f) * l.r + l.at[1];
          if (cx < 0 || cy < 0 || cx >= float(T * l.across) || cy >= float(T * l.down)) continue;
          ++looked;
          const uint32_t w = all[k].words[size_t(uint32_t(cy) / T) * l.across + uint32_t(cx) / T];
          ++reads[k][w & 7];
          if (w & 8) break;
        }
    double whole = 0, sparse = 0;
    std::array<uint64_t, 6> sum{};
    for (size_t k = 0; k < layers.size(); ++k) {
      std::array<uint64_t, 6> n{};
      uint64_t opaque = 0;
      for (const uint32_t w : all[k].words) ++n[w & 7], opaque += w >> 3 & 1;
      const Cells& c = of(k).cells;
      const double mine = 8e-6 * double(all[k].cells.size()) + 4e-6 * double(all[k].words.size());
      for (size_t i = 0; i < 6; ++i) sum[i] += reads[k][i];
      std::printf("%-14s", layers[k].name.c_str());
      for (const uint64_t v : n) std::printf(" %9llu", (unsigned long long)v);
      std::printf(" %9llu %9.1f %9.1f\n%-14s", (unsigned long long)opaque, double(c.width) * c.height * 8e-6, mine, "");
      for (const uint64_t v : reads[k]) std::printf("  %7.4f", double(v) / (double(W) * H)), std::printf(" ");
      std::printf("\n");
      whole += double(c.width) * c.height * 8e-6, sparse += mine;
    }
    std::printf("all: %.1f MB whole, %.1f by kind; a pixel looks at %.2f layers and reads", whole, sparse, double(looked) / (double(W) * H));
    for (size_t i = 1; i < 6; ++i) std::printf(" %.3f of %s%s", double(sum[i]) / (double(W) * H), names[i], i < 5 ? "," : "\n");
    if (out == "count") return 0;
    LayersFile file;
    file.width = uint32_t(W), file.height = uint32_t(H);
    for (size_t k = 0; k < layers.size(); ++k) {
      rows[k].tiles = uint32_t(file.words.size());
      const auto first = uint32_t(file.cells.size());
      for (const uint32_t w : all[k].words) file.words.push_back(w + (first << 4));
      file.cells.insert(file.cells.end(), all[k].cells.begin(), all[k].cells.end());
    }
    file.rows = rows;
    Pixels to(size_t(W) * size_t(H));
    for (size_t k = 0; k < layers.size(); ++k)
      if (of(k).cells.width) lay(to, W, H, of(k), view(k, shown), Way::Slope, false);
    for (const auto& p : to) {
      auto& v = file.expected.emplace_back();
      for (size_t i = 0; i < 4; ++i) v[i] = uint16_t(std::lround(p[i] * 65535));
    }
    file.write(out.substr(5));
    return 0;
  }
  // By frame: the exact one, the layers exact and laid over one another, and the variants.
  const size_t cases = variants.size() + 1;
  constexpr int kBlock = 8;  // frames a worker takes at once, and one more before them
  std::vector<Error> errors(cases);
  std::mutex lock;
  const auto file = [&](size_t c, int f) {  // 0: the exact one
    std::string n = c ? variants[c - 1].name : "exact";
    std::ranges::replace(n, ' ', '-');
    char at[32];
    std::snprintf(at, sizeof at, "-%04d.ppm", f);
    return out + "/" + n + at;
  };
  const auto put = [&](const Pixels& p, const std::string& name) {
    std::ofstream o(name, std::ios::binary);
    o << "P6\n" << W << " " << H << "\n255\n";
    std::vector<uint8_t> row;
    for (const auto& c : p)
      for (size_t i = 0; i < 3; ++i) row.push_back(uint8_t(std::lround(std::clamp(c[i], 0.f, 1.f) * 255)));
    o.write(reinterpret_cast<const char*>(row.data()), long(row.size()));
  };
  const auto frame = [&](size_t f, Pixels& exact, std::vector<Pixels>& seen) {
    std::vector<scene::Draw2> all;
    std::vector<scene::DrawGroup> groups;
    std::vector<Pixels*> to;
    for (size_t c = 0; c < cases; ++c) to.push_back(&(seen[c] = Pixels(size_t(W) * size_t(H))));
    for (size_t k = 0; k < layers.size(); ++k) {
      const View v = view(k, int(f));
      const double z = v.scale / unit;
      const Affine2d move{z * v.c, z * v.n, -z * v.n, z * v.c, (v.x - .5 * W) / unit, (.5 * H - v.y) / unit};
      std::vector<scene::Draw2> own = layers[k].draws;
      for (auto& d : own) {
        Affine2d t;
        for (size_t i = 0; i < 6; ++i) t[i] = d.transform[i];
        t = after(move, t);
        for (size_t i = 0; i < 6; ++i) d.transform[i] = float(t[i]);
        if (d.stroke) d.stroke->width = float(d.stroke->width * v.scale / unit);
      }
      auto own_groups = layers[k].groups;
      const auto draw = [&](std::vector<scene::Draw2> draws, std::vector<scene::DrawGroup> g) {
        CellsJob job{scene::make_picture_content(std::move(draws), std::move(g)), {unit, 0, 0, -unit, .5 * W, .5 * H}, uint32_t(W), uint32_t(H), {true, false, 0}, {}, {}};
        return plain(draw_cells(job, resources, store));
      };
      const Pixels alone = draw(own, own_groups);
      for (size_t i = 0; i < alone.size(); ++i)
        for (size_t c = 0; c < 4; ++c) (*to[0])[i][c] = alone[i][c] + (*to[0])[i][c] * (1 - alone[i][3]);
      for (auto& g : own_groups) g.first += uint32_t(all.size()), g.last += uint32_t(all.size()), g.mask_first += uint32_t(all.size()), groups.push_back(g);
      all.insert(all.end(), own.begin(), own.end());
      if (k + 1 == layers.size()) exact = draw(all, groups);
      for (size_t c = 1; c < cases; ++c) {
        const Kept& from = kept.at({k, std::lround(1000 * density(variants[c - 1].f, v.scale / unit))});
        if (from.cells.width && turn) lay_turned(*to[c], W, H, from, v, variants[c - 1].turned, variants[c - 1].border);
        else if (from.cells.width) lay(*to[c], W, H, from, v, variants[c - 1].way, variants[c - 1].eight);
      }
    }
  };
  parallel(size_t((frames + kBlock - 1) / kBlock), [&](size_t b) {
    Pixels exact, before;
    std::vector<Pixels> seen(cases), was(cases);
    std::vector<Error> own(cases);
    const int first = int(b) * kBlock;
    for (int f = std::max(0, first - 1); f < std::min(frames, first + kBlock); ++f) {
      std::swap(exact, before), std::swap(seen, was);
      frame(size_t(f), exact, seen);
      if (f < first) continue;
      put(exact, file(0, f));
      for (size_t c = 1; c < cases; ++c)
        if (variants[c - 1].written) put(seen[c], file(c, f));
      for (size_t c = 0; c < cases; ++c) {
        Error& e = own[c];
        for (size_t i = 0; i < exact.size(); ++i) {
          float off = 0, beat = 0;
          for (size_t j = 0; j < 3; ++j) {
            const float d = 255 * (seen[c][i][j] - exact[i][j]);
            off = std::max(off, std::fabs(d));
            if (f) beat = std::max(beat, std::fabs(d - 255 * (was[c][i][j] - before[i][j])));
          }
          e.sum += off, e.beat += beat, e.most = std::max(e.most, off), ++e.n;
          for (size_t o = 0; o < 3; ++o) e.over[o] += off > kOver[o];
        }
      }
    }
    std::lock_guard hold(lock);
    for (size_t c = 0; c < cases; ++c) {
      Error& e = errors[c];
      e.sum += own[c].sum, e.beat += own[c].beat, e.n += own[c].n, e.most = std::max(e.most, own[c].most);
      for (size_t o = 0; o < 3; ++o) e.over[o] += own[c].over[o];
    }
  });

  std::printf("\nof 255, against the exact frames: the mean, the most, the share of pixels off by more than 1.5, 4 and 12; and the mean of what changes from frame to frame and shouldn't\n");
  for (size_t c = 0; c < cases; ++c) {
    const Error& e = errors[c];
    std::printf("%-22s %7.4f %6.1f  %7.4f%% %7.4f%% %7.4f%%  %7.4f\n", c ? variants[c - 1].name : "layers, exact", e.sum / double(e.n), double(e.most), 100 * double(e.over[0]) / double(e.n),
                100 * double(e.over[1]) / double(e.n), 100 * double(e.over[2]) / double(e.n), e.beat / double(e.n));
  }
  std::printf("%zu pictures, %.0f MB at 16 bits a channel, all densities together\n", kept.size(), double(bytes) / 1e6);
} catch (const std::exception& e) {
  std::fprintf(stderr, "%s\n", e.what());
  return 1;
}
