// The trial of coverage2d_moving_trial.slang: a frame of solid drawings that change shape, drawn three ways in one program,
// and what each takes. For times: alone on the machine, with the clocks held and without validation.
//
//   pld-n5-moving-times LAPS WIDTHxHEIGHT FORMS.txt OUT
//
// FORMS.txt: `ground` and its colour, if it isn't cream; how many moments and drawings; by drawing its colour, verbs and how many points; by moment the points of all, in px.
// OUT-<way>.f32 gets each way's picture, RGB in encoded values, and OUT-exact.f32 the mean of 1,024 moments with exact areas,
// where there is none yet. With 0 laps that is all, and no GPU is needed.
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <map>
#include <stdexcept>
#include <string>

#include "../../../gpu/tests/builder.h"
#include "palladion/curve/flatten.h"
#include "palladion/gpu/testkit.h"
#include "palladion/render/coverage2d/moving.h"
#include "palladion/render/coverage2d/oracle.h"
#include "palladion/render/coverage2d/transfer.h"
#include "palladion/render/tier0/fixed.h"
#include "palladion/shaders/pld_coverage2d_moving_trial_shaders.h"

using namespace palladion;
using namespace render::coverage2d;
namespace tk = gpu::testkit;
namespace {
using U = uint32_t;
constexpr int kSteps = 8;
constexpr float kTile = 16;

constexpr C4 kCream{uint32_t(.953 * 0x1p24), uint32_t(.902 * 0x1p24), uint32_t(.812 * 0x1p24), t0::kFixedOne};
C4 fixed(const std::array<float, 3>& c) { return {uint32_t(c[0] * 0x1p24f), uint32_t(c[1] * 0x1p24f), uint32_t(c[2] * 0x1p24f), t0::kFixedOne}; }
C4 ground = kCream;

struct Forms {
  int moments = 0;
  struct Form {
    std::array<float, 3> color{};
    std::vector<curve::Verb> verbs;
    size_t points = 0;
    std::vector<curve::Point> at;  // moments x points
  };
  std::vector<Form> all;
  curve::Path path(size_t f, double t) const {  // t of the frame's open shutter, 0 to 1
    const Form& form = all[f];
    const double u = t * moments - .5;
    const int k = std::clamp(int(std::floor(u)), 0, moments - 2);
    const double w = u - k;
    std::vector<curve::Point> p(form.points);
    for (size_t i = 0; i < p.size(); ++i) {
      const auto a = form.at[size_t(k) * form.points + i], b = form.at[size_t(k + 1) * form.points + i];
      p[i] = {float(a.x + (double(b.x) - a.x) * w), float(a.y + (double(b.y) - a.y) * w)};
    }
    return curve::Path::from(form.verbs, p);
  }
};
Forms read(const char* name) {
  std::ifstream in(name);
  Forms out;
  size_t n = 0;
  if (in.peek() == 'g') {
    std::string word;
    std::array<float, 3> c{};
    in >> word >> c[0] >> c[1] >> c[2];
    ground = fixed(c);
  }
  if (!(in >> out.moments >> n)) throw std::runtime_error(std::string("cannot read ") + name);
  out.all.resize(n);
  for (auto& f : out.all) {
    size_t verbs = 0;
    in >> f.color[0] >> f.color[1] >> f.color[2] >> verbs;
    f.verbs.resize(verbs);
    for (auto& v : f.verbs) {
      int k = 0;
      in >> k, v = curve::Verb(k);
    }
    in >> f.points;
  }
  for (int t = 0; t < out.moments; ++t)
    for (auto& f : out.all)
      for (size_t i = 0; i < f.points; ++i) {
        curve::Point p;
        in >> p.x >> p.y;
        f.at.push_back(p);
      }
  if (!in) throw std::runtime_error("the forms end early");
  return out;
}

struct Frame {
  std::vector<int32_t> pieces;
  std::vector<U> of, inst, rows, head, level;
  U steps = 0;
};

struct Scene {
  Forms forms;
  U width, height;
  U tx() const { return (width + 15) / 16; }
  U ty() const { return (height + 15) / 16; }
  MovingDraw still(size_t f, double t) const {
    const auto p = forms.path(f, t);
    auto d = moving_draw(p, {}, p, {}, kCurveTolerance);
    d.color = fixed(forms.all[f].color);
    return d;
  }
  MovingDraw moving(size_t f, int step) const {
    auto d = moving_draw(forms.path(f, double(step) / kSteps), {}, forms.path(f, double(step + 1) / kSteps), {}, kCurveTolerance);
    d.color = fixed(forms.all[f].color);
    return d;
  }
  // The pieces of a form over a step, from its shapes at the begin, the middle and the end: the middle, the way and the bend.
  struct Bent {
    std::vector<std::array<int32_t, 12>> pieces;
    C4 color{};
  };
  Bent bent(size_t f, const std::array<curve::Path, 3>& at) const {
    Bent out;
    out.color = fixed(forms.all[f].color);
    using At = std::array<int32_t, 6>;
    const auto grid = [](const std::array<curve::Point, 3>& p) {
      At g;
      for (size_t k = 0; k < 3; ++k) g[2 * k] = int32_t(std::lround(p[k].x * kGrid)), g[2 * k + 1] = int32_t(std::lround(p[k].y * kGrid));
      return g;
    };
    At start{}, cur{};
    std::array<curve::Point, 3> pen{};
    std::array<const curve::Point*, 3> p;
    for (size_t k = 0; k < 3; ++k) p[k] = at[k].points().data();
    const auto line = [&](const At& n) {
      if (n == cur) return;
      std::array<int32_t, 12> o;
      for (size_t e = 0; e < 2; ++e)
        for (size_t x = 0; x < 2; ++x) {
          const At& a = e ? n : cur;
          o[2 * e + x] = a[2 + x], o[4 + 2 * e + x] = a[4 + x] - a[x], o[8 + 2 * e + x] = 2 * (a[4 + x] + a[x]) - 4 * a[2 + x];
        }
      out.pieces.push_back(o), cur = n;
    };
    const auto next = [&] {
      std::array<curve::Point, 3> q;
      for (size_t k = 0; k < 3; ++k) q[k] = *p[k]++;
      return q;
    };
    for (const curve::Verb v : at[0].verbs()) {
      if (v == curve::Verb::Close) line(start);
      else if (v == curve::Verb::Move) line(start), pen = next(), start = cur = grid(pen);
      else {
        const int np = curve::verb_points(v) + 1;
        std::array<std::array<curve::Point, 3>, 4> u{pen};
        for (int i = 1; i < np; ++i) u[size_t(i)] = next();
        int chords = 1;
        if (np > 2)
          for (size_t k = 0; k < 3; ++k) {
            const curve::Point one[4] = {u[0][k], u[1][k], u[2][k], u[size_t(np) - 1][k]};
            chords = std::max(chords, int(curve::curve_steps(one, np, kCurveTolerance)));
          }
        for (int i = 1; i <= chords; ++i) {
          auto w = u;
          const float s = float(i) / float(chords);
          for (int m = np - 1; m > 0; --m)
            for (int j = 0; j < m; ++j)
              for (size_t k = 0; k < 3; ++k) {
                auto &a = w[size_t(j)][k], &b = w[size_t(j) + 1][k];
                a = {a.x + (b.x - a.x) * s, a.y + (b.y - a.y) * s};
              }
          line(grid(i == chords ? u[size_t(np) - 1] : w[0]));
        }
        pen = u[size_t(np) - 1];
      }
    }
    line(start);
    return out;
  }
  void add(Frame& out, const Bent& d, U step) const {
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for (const auto& p : d.pieces)
      for (size_t e = 0; e < 4; ++e) {
        const float h = .5f * std::fabs(float(p[4 + e])) + .25f * std::fabs(float(p[8 + e])) + 16, at = float(p[e]);
        (e & 1 ? y0 : x0) = std::min(e & 1 ? y0 : x0, at - h), (e & 1 ? y1 : x1) = std::max(e & 1 ? y1 : x1, at + h);
      }
    const auto tile = [](float v, U n) { return U(std::clamp(int(std::floor(v / (kTile * kGrid))), 0, int(n) - 1)); };
    if (d.pieces.empty() || x1 < 0 || y1 < 0 || x0 > float(width * kGrid) || y0 > float(height * kGrid)) return;
    const U a = tile(x0, tx()), b = tile(x1, tx()), c = tile(y0, ty()), e = tile(y1, ty()), bw = b - a + 1, bh = e - c + 1;
    const U instance = U(out.inst.size() / 12), first = out.head[3];
    out.inst.insert(out.inst.end(), {a, c, bw, bh, first, 0, step, d.color[0], d.color[1], d.color[2], 0, 0});
    for (U r = 0; r < bh; ++r) out.rows.insert(out.rows.end(), {first + r * bw, bw});
    out.head[3] += bw * bh;
    for (const auto& p : d.pieces) out.pieces.insert(out.pieces.end(), p.begin(), p.end()), out.of.push_back(instance);
  }
  // `only` a level: what no tile of that many moments needs is left out.
  void add(Frame& out, const MovingDraw& d, U step, bool ways, const std::vector<U>* levels = nullptr, U only = 0) const {
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f, most = 0;
    for (const auto& p : d.pieces)
      for (size_t e = 0; e < 4; e += 2) {
        const float hx = .5f * std::fabs(float(p.way[e])) + 16, hy = .5f * std::fabs(float(p.way[e + 1])) + 16;
        x0 = std::min(x0, float(p.mid[e]) - hx), x1 = std::max(x1, float(p.mid[e]) + hx);
        y0 = std::min(y0, float(p.mid[e + 1]) - hy), y1 = std::max(y1, float(p.mid[e + 1]) + hy);
        most = std::max(most, std::hypot(float(p.way[e]), float(p.way[e + 1])));
      }
    const auto tile = [](float v, U n) { return U(std::clamp(int(std::floor(v / (kTile * kGrid))), 0, int(n) - 1)); };
    if (d.pieces.empty() || x1 < 0 || y1 < 0 || x0 > float(width * kGrid) || y0 > float(height * kGrid)) return;
    const U a = tile(x0, tx()), b = tile(x1, tx()), c = tile(y0, ty()), e = tile(y1, ty()), bw = b - a + 1, bh = e - c + 1;
    std::vector<bool> row(bh, !levels);
    if (levels) {
      bool any = false;
      for (U r = 0; r < bh; ++r)
        for (U q = a; q <= b; ++q)
          if ((*levels)[(c + r) * tx() + q] == only) row[r] = any = true;
      if (!any) return;
    }
    const U instance = U(out.inst.size() / 12);
    const U first = out.head[3];
    out.inst.insert(out.inst.end(), {a, c, bw, bh, first, (d.even_odd ? 1u : 0u) | (most > kStill * kGrid ? 2u : 0u), step, d.color[0], d.color[1], d.color[2], 0, 0});
    for (U r = 0; r < bh; ++r) out.rows.insert(out.rows.end(), {first + r * bw, bw});
    out.head[3] += bw * bh;
    for (const auto& p : d.pieces) {
      if (levels) {
        bool wanted = false;
        const float hy = .5f * float(std::max(std::abs(p.way[1]), std::abs(p.way[3]))) + 16;
        for (U r = tile(float(std::min(p.mid[1], p.mid[3])) - hy, ty()); r <= tile(float(std::max(p.mid[1], p.mid[3])) + hy, ty()); ++r) wanted |= r >= c && r <= e && row[r - c];
        if (!wanted) continue;
      }
      out.pieces.insert(out.pieces.end(), p.mid.begin(), p.mid.end());
      if (ways) out.pieces.insert(out.pieces.end(), p.way.begin(), p.way.end());
      out.of.push_back(instance);
    }
  }
  Frame start() const {
    Frame f;
    f.head.assign(16, 0);
    f.level.assign(tx() * ty(), 0);
    return f;
  }
  void step(Frame& f, U level, const std::function<void(U)>& fill) const {
    const U first = U(f.inst.size() / 12);
    const U at = f.steps++;
    fill(at);
    f.head.insert(f.head.end(), {first, U(f.inst.size() / 12) - first, level, 0});
  }
  void finish(Frame& f, float codes, U room, U words) const {
    const size_t tiles = tx() * ty();
    std::vector<U> ends(tiles * f.steps + 1), of;
    for (int pass = 0; pass < 2; ++pass) {
      if (pass) {
        for (size_t k = 1; k < ends.size(); ++k) ends[k] += ends[k - 1];
        of.resize(ends.back());
      }
      std::vector<U> at(ends.begin(), ends.end() - (pass ? 1 : 0));
      for (size_t i = f.inst.size() / 12; i-- > 0;) {
        const U* box = &f.inst[12 * i];
        const U level = f.head[16 + 4 * box[6] + 2];
        for (U y = box[1]; y < box[1] + box[3]; ++y)
          for (U x = box[0]; x < box[0] + box[2]; ++x) {
            if (f.level[y * tx() + x] != level) continue;
            const size_t t = box[6] * tiles + y * tx() + x;
            if (pass) of[at[t]++] = U(i);
            else ++ends[t + 1];
          }
      }
    }
    f.level.insert(f.level.end(), ends.begin(), ends.end());
    f.level.insert(f.level.end(), of.begin(), of.end());
    f.head[0] = width, f.head[1] = height, f.head[2] = U(f.pieces.size() / words), f.head[4] = U(f.rows.size() / 2), f.head[5] = f.steps;
    f.head[6] = std::bit_cast<U>(codes), f.head[7] = room;
    for (size_t k = 0; k < 3; ++k) f.head[8 + k] = ground[k];
  }
};

struct Times {
  double bins = 0, cover = 0, fold = 0, reach = 0;
  double all() const { return bins + cover + fold; }
};
struct Got {
  Times times;
  std::vector<float> picture;
  std::vector<U> level;  // where pieces have ways: by tile, what the card finds that it needs
  U edged = 0, refused = 0;
};

constexpr U kRoom = 1u << 20, kSegs = 1u << 24;
struct Runner {
  gpu::Device& device;
  std::map<std::string, std::shared_ptr<gpu::Pipeline>> made;
  explicit Runner(gpu::Device& d) : device(d) {
    const auto make = [&](auto module, const char* entry, const std::string& name) {
      auto p = d.computePipeline({module, entry, name.c_str()});
      if (!p) throw std::runtime_error("pipeline " + name);
      made[name] = std::move(p);
    };
    for (const char* e : {"clearTiles", "countPieces", "sumRows", "sumBlocks", "scanBlocks", "scanTiles", "placePieces", "sortTiles", "drawTiles", "foldSteps"}) {
      make(shaders::moving_trial::coverage2d_moving_trial(), e, std::string("still ") + e);
    }
    for (const char* e : {"clearTiles", "countPieces", "sumRows", "sumBlocks", "scanBlocks", "scanTiles", "placePieces", "sortTiles", "drawTiles", "foldSteps"})
      make(shaders::moving_trial::coverage2d_moving_trial_times(), e, std::string("times ") + e);
    make(shaders::moving_trial::coverage2d_moving_trial_ways(), "reachTiles", "ways reachTiles");
  }
  enum Kind { Moments, Counts, Times };
  Got run(const Scene& scene, const Frame& f, Kind kind) {
    const bool ways = kind == Counts;
    using namespace gpu;
    using gpu::testing::Builder;
    Builder b;
    const auto bytes = [](const auto& v) { return std::max<uint64_t>(16, v.size() * 4); };
    const std::array<uint64_t, 6> in{bytes(f.pieces), bytes(f.of), bytes(f.inst), bytes(f.rows), bytes(f.head), bytes(f.level)};
    const std::array<const void*, 6> from{f.pieces.data(), f.of.data(), f.inst.data(), f.rows.data(), f.head.data(), f.level.data()};
    std::array<U, 6> up;
    std::array<U, 13> s;
    const U pts = f.head[3], tiles = scene.tx() * scene.ty(), pixels = scene.width * scene.height;
    for (size_t i = 0; i < 6; ++i) up[i] = b.stream(in[i]), s[i] = b.scratch(in[i]);
    std::array<uint64_t, 7> sizes{16ull * pts, uint64_t(kSegs / (kind == Times ? 4 : 1)) * (kind == Times ? 48 : 16), 4ull * (pts / 256 + 4), 4ull * tiles * f.steps, 4ull * (4 + kRoom), 12ull * pixels, 8ull * pixels};
    if (ways) sizes[1] = 16, sizes[5] = 16;
    for (size_t i = 0; i < 7; ++i) s[6 + i] = b.scratch(sizes[i]);
    const U out = b.readback(sizes[6]), told = b.readback(16), last = b.readback(16), full = b.readback(4);
    const U needs = ways ? b.readback(4ull * tiles) : 0;
    std::vector<std::function<bool(gpu::List&, U)>> record;
    for (size_t i = 0; i < 6; ++i) b.copy(up[i], s[i]), record.push_back([n = in[i]](gpu::List& l, U p) { return l.copy(p, 0, 0, n); });
    for (size_t i = 0; i < 7; ++i) b.fill(s[6 + i]), record.push_back([n = sizes[i]](gpu::List& l, U p) { return l.fill(p, 0, n, 0); });
    std::vector<U> marks;
    const auto mark = [&] { marks.push_back(b.timestamp()), record.push_back([](gpu::List& l, U p) { return l.timestamp(p); }); };
    // Every pass has every buffer: what is written by one is there for the next.
    const auto pass = [&](const std::string& kernel, U gx, U gy, int list = -1) {
      const U p = b.compute({});
      for (size_t i = 0; i < 13; ++i) {
        const bool reads = i < 6 || (list >= 0 && i == 10);
        const U stages = kStageCompute | (list >= 0 && i == 10 ? kStageIndirect : 0u);
        b.g.uses.push_back({s[i], reads || (list >= 0 && i == 6) ? Access::Read : Access::ReadWrite, stages}), ++b.g.passes[p].useCount;
      }
      Pipeline* with = made.at(kernel).get();
      record.push_back([=](gpu::List& l, U at) {
        auto* e = l.compute(at);
        if (!e) return false;
        std::array<uint64_t, 13> push;
        for (U i = 0; i < 13; ++i) push[i] = e->address(i);
        if (list < 0) e->dispatch(with, push.data(), sizeof push, gx, gy);
        else e->dispatchIndirect(with, push.data(), sizeof push, 10, 0);
        e->end();
        return true;
      });
    };
    const auto lanes = [&](const std::string& kernel, U n, U of) {  // 64 groups a row
      const U groups = std::max(1u, (n + of - 1) / of);
      pass(kernel, std::min(groups, 64u), (groups + 63) / 64);
    };
    if (ways) {
      mark();
      lanes("ways reachTiles", f.head[2], 64);
      mark();
      b.copy(s[9], needs), record.push_back([n = 4ull * tiles](gpu::List& l, U p) { return l.copy(p, 0, 0, n); });
    } else {
      const std::string w = kind == Times ? "times " : "still ";
      mark();
      lanes(w + "clearTiles", pts, 1024);
      lanes(w + "countPieces", f.head[2], 64);
      lanes(w + "sumRows", f.head[4], 64);
      lanes(w + "sumBlocks", pts, 256);
      pass(w + "scanBlocks", 1, 1);
      lanes(w + "scanTiles", pts, 256);
      lanes(w + "placePieces", f.head[2], 64);
      lanes(w + "sortTiles", tiles * f.steps, 64);
      mark();
      pass(w + "drawTiles", 0, 0, 0);
      mark();
      pass(w + "foldSteps", scene.tx(), scene.ty());
      mark();
    }
    b.copy(s[12], out), record.push_back([n = sizes[6]](gpu::List& l, U p) { return l.copy(p, 0, 0, n); });
    b.copy(s[10], told), record.push_back([n = uint64_t(16)](gpu::List& l, U p) { return l.copy(p, 0, 0, n); });
    b.copy(s[6], last), record.push_back([n = 16ull * (pts - 1)](gpu::List& l, U p) { return l.copy(p, n, 0, 16); });
    b.copy(s[8], full), record.push_back([n = 4ull * ((pts + 255) / 256 + 1)](gpu::List& l, U p) { return l.copy(p, n, 0, 4); });
    const auto graph = b.build();
    auto frame = tk::admit(device, graph);
    if (!frame) throw std::runtime_error("not admitted");
    for (size_t i = 0; i < 6; ++i) {
      const auto& slot = graph.slots[up[i]];
      const auto to = frame->stream(slot.key, slot.bytes).bytes;
      if (to.size() < in[i]) throw std::runtime_error("no stream");
      std::memcpy(to.data(), from[i], i == 0 ? f.pieces.size() * 4 : i == 1 ? f.of.size() * 4 : i == 2 ? f.inst.size() * 4 : i == 3 ? f.rows.size() * 4 : i == 4 ? f.head.size() * 4 : f.level.size() * 4);
    }
    auto rec = device.record(frame, graph);
    Got got;
    rec->onSegment([&, r = rec.get()](SegmentEvent&) {
      const auto words = [&](U slot) {
        const auto bytes = r->readback(slot);
        std::vector<U> v(bytes.size() / 4);
        std::memcpy(v.data(), bytes.data(), v.size() * 4);
        return v;
      };
      const auto p = words(out), t = words(told), end = words(last);
      if (ways) got.level = words(needs);
      got.edged = t[3], got.refused = ways ? 0 : words(full)[0];
      if (!ways && end[3] + end[0] > kSegs / (kind == Times ? 4 : 1)) got.refused = ~0u;
      got.picture.resize(size_t(pixels) * 3);
      for (size_t i = 0; i < pixels; ++i) got.picture[3 * i] = float(p[2 * i] & 0xffff) / 65535, got.picture[3 * i + 1] = float(p[2 * i] >> 16) / 65535, got.picture[3 * i + 2] = float(p[2 * i + 1]) / 65535;
    });
    auto* l = rec->list(0);
    if (!l) throw std::runtime_error("no list: " + std::string(rec->refusal()));
    for (U p = 0; p < record.size(); ++p)
      if (!record[p](*l, p)) throw std::runtime_error("pass " + std::to_string(p) + ": " + std::string(rec->refusal()));
    if (!l->end()) throw std::runtime_error(std::string(rec->refusal()));
    const SegmentRef sr{rec, 0};
    const auto serial = device.submit({&sr, 1});
    if (!serial) throw std::runtime_error("not submitted");
    device.wait(serial);
    std::array<double, 6> at{};
    for (size_t i = 0; i < marks.size(); ++i)
      if (const auto ns = rec->timestamp(marks[i])) at[i] = double(*ns) * 1e-6;
    if (ways) got.times.reach = at[1] - at[0];
    else got.times = {at[1] - at[0], at[2] - at[1], at[3] - at[2]};
    frame->release();
    return got;
  }
};

double decoded(double c) { return c <= .04045 ? c / 12.92 : std::pow((c + .055) / 1.055, 2.4); }
double encoded(double l) { return l <= .0031308 ? 12.92 * l : 1.055 * std::pow(l, 1 / 2.4) - .055; }

struct Off {
  double rms = 0, most = 0, over = 0;
};
// In codes of 255, over the pixels in which either isn't the ground.
Off apart(const std::vector<float>& a, const std::vector<float>& b) {
  Off o;
  size_t n = 0;
  for (size_t i = 0; i < a.size(); i += 3) {
    double w = 0, in = 0;
    for (size_t k = 0; k < 3; ++k) {
      w = std::max(w, 255 * std::fabs(double(a[i + k]) - b[i + k]));
      in = std::max(in, std::fabs(b[i + k] - double(ground[k]) * 0x1p-24));
    }
    if (in < .002 && w < .5) continue;
    ++n, o.rms += w * w, o.most = std::max(o.most, w), o.over += w > 4;
  }
  if (n) o.rms = std::sqrt(o.rms / double(n)), o.over *= 100. / double(n);
  return o;
}
void write(const std::string& name, const std::vector<float>& p) {
  std::ofstream(name, std::ios::binary).write(reinterpret_cast<const char*>(p.data()), std::streamsize(p.size() * 4));
}
}  // namespace

int main(int argc, char** argv) try {
  if (argc != 5) throw std::invalid_argument("LAPS WIDTHxHEIGHT FORMS.txt OUT");
  const int laps = std::stoi(argv[1]);
  Scene scene;
  if (std::sscanf(argv[2], "%ux%u", &scene.width, &scene.height) != 2) throw std::invalid_argument("WIDTHxHEIGHT");
  scene.forms = read(argv[3]);
  const std::string out = argv[4];
  const size_t n = scene.forms.all.size();
  t0::ThreadPool pool;

  // The exact picture: areas of 1,024 moments, the mean as light.
  std::vector<float> exact(size_t(scene.width) * scene.height * 3);
  if (std::ifstream kept(out + "-exact.f32", std::ios::binary); !kept.read(reinterpret_cast<char*>(exact.data()), std::streamsize(exact.size() * 4))) {
    exact.clear();
    constexpr int kMoments = 1024;
    std::vector<double> sum(size_t(scene.width) * scene.height * 3);
    for (int m = 0; m < kMoments; ++m) {
      std::vector<curve::Path> paths;
      for (size_t f = 0; f < n; ++f) paths.push_back(scene.forms.path(f, (m + .5) / kMoments));
      t0::DisplayList list{int(scene.width), int(scene.height), {}};
      std::vector<Paint> paints;
      for (size_t f = 0; f < n; ++f) {
        const auto& c = scene.forms.all[f].color;
        list.draws.push_back({&paths[f], {}, {c[0], c[1], c[2], 1}, t0::FillRule::NonZero, U(f) + 1}), paints.push_back({{c[0], c[1], c[2], 1}, U(f) + 1});
      }
      Paints with(paints);
      with.base = ground;
      Output picture;
      Model(pool).render(list, picture, {}, kCurveTolerance, {}, &with);
      for (size_t i = 0; i < picture.pixels.size(); ++i) {
        const Y5& v = picture.pixels[i];
        sum[3 * i] += decoded(from_half(uint16_t(v[0]))), sum[3 * i + 1] += decoded(from_half(uint16_t(v[0] >> 16))), sum[3 * i + 2] += decoded(from_half(uint16_t(v[1])));
      }
    }
    for (const double v : sum) exact.push_back(float(encoded(v / kMoments)));
    write(out + "-exact.f32", exact);
  }

  if (laps < 1) return 0;

  struct Way {
    std::string name;
    Frame frame;
    Runner::Kind kind;
  };
  std::vector<Way> all;
  Frame today = scene.start();
  for (int k = 0; k < kSteps; ++k) scene.step(today, 0, [&](U at) { for (size_t f = 0; f < n; ++f) scene.add(today, scene.still(f, (k + .5) / kSteps), at, false); });
  scene.finish(today, 0, kRoom, 4);
  Frame points = scene.start();
  std::vector<std::vector<MovingDraw>> steps(kSteps);
  for (int k = 0; k < kSteps; ++k) scene.step(points, 0, [&](U at) { for (size_t f = 0; f < n; ++f) steps[size_t(k)].push_back(scene.moving(f, k)), scene.add(points, steps[size_t(k)].back(), at, true); });
  scene.finish(points, 0, kRoom, 8);
  auto options = tk::options();
  options.timestampsPerList = 64;
  std::string why;
  const auto device = tk::open(options, &why);
  if (!device) throw std::runtime_error("no device: " + why);
  Runner runner(*device);
  // More moments by tile: as many as leave no border more than half a pixel apart, and a most. The card says how many.
  std::vector<Times> found;
  const auto needs_by = [&](float codes) {
    points.head[6] = std::bit_cast<U>(codes);
    std::vector<Got> got;
    for (int i = 0; i < laps + 2; ++i) got.push_back(runner.run(scene, points, Runner::Counts));
    std::ranges::sort(got, {}, [](const Got& g) { return g.times.reach; });
    std::printf("the tiles' counts, %s: found in %.3f ms from %u pieces;", codes > 0 ? (std::to_string(int(codes)) + " codes a moment").c_str() : "whatever the colours", got[got.size() / 2].times.reach, points.head[2]);
    std::array<size_t, 5> of{};
    for (const U l : got[0].level) ++of[std::min(l, 4u)];
    for (size_t l = 0; l < 5; ++l) std::printf(" %zu tiles of %d", of[l], 8 << l);
    std::printf("\n");
    return got[0].level;
  };
  const std::vector<U> any = needs_by(0), four = needs_by(4), two = needs_by(2);
  // Between two borders of a step a drawing goes straight, so the host evaluates the borders alone.
  const auto between = [&](const MovingDraw& d, double t) {
    MovingDraw out = d;
    for (auto& p : out.pieces)
      for (size_t i = 0; i < 4; ++i) p.mid[i] += int32_t(std::lround((t - .5) * p.way[i])), p.way[i] = 0;
    return out;
  };
  // Or on a curve through the four nearest of the borders, or of the moments that a drawing has today, point by point.
  std::vector<std::vector<curve::Path>> borders(kSteps + 1);
  for (int k = 0; k <= kSteps; ++k)
    for (size_t f = 0; f < n; ++f) borders[size_t(k)].push_back(scene.forms.path(f, double(k) / kSteps));
  std::vector<std::vector<curve::Path>> middles(kSteps);
  for (int k = 0; k < kSteps; ++k)
    for (size_t f = 0; f < n; ++f) middles[size_t(k)].push_back(scene.forms.path(f, (k + .5) / kSteps));
  enum class From { Straight, Borders, Middles };
  const auto shape = [&](size_t f, double at, From by) {  // `at` in steps
    const auto& known = by == From::Middles ? middles : borders;
    if (by == From::Middles) at -= .5;
    const int from = std::clamp(int(std::floor(at)) - 1, 0, int(known.size()) - 4);
    std::array<double, 4> w{1, 1, 1, 1};
    for (int i = 0; i < 4; ++i)
      for (int j = 0; j < 4; ++j)
        if (i != j) w[size_t(i)] *= (at - from - j) / (i - j);
    const Forms::Form& form = scene.forms.all[f];
    std::vector<curve::Point> p(form.points);
    for (size_t i = 0; i < p.size(); ++i) {
      double x = 0, y = 0;
      for (size_t j = 0; j < 4; ++j) {
        const auto q = known[size_t(from) + j][f].points()[i];
        x += w[j] * double(q.x), y += w[j] * double(q.y);
      }
      p[i] = {float(x), float(y)};
    }
    return curve::Path::from(form.verbs, p);
  };
  const auto curved = [&](size_t f, double at, From by) {
    const auto path = shape(f, at, by);
    auto d = moving_draw(path, {}, path, {}, kCurveTolerance);
    d.color = fixed(scene.forms.all[f].color);
    return d;
  };
  const auto more_moments = [&](const std::vector<U>& needs, U most, From by) {
    Frame more = scene.start();
    U top = 0;
    for (size_t i = 0; i < more.level.size(); ++i) more.level[i] = i < needs.size() ? std::min(needs[i], most) : 0, top = std::max(top, more.level[i]);
    for (U l = 0; l <= top; ++l)
      for (int k = 0; k < kSteps << l; ++k)
        scene.step(more, l, [&](U at) { if (std::ranges::find(more.level, l) != more.level.end()) for (size_t f = 0; f < n; ++f) scene.add(more, by != From::Straight ? curved(f, (k + .5) / (1 << l), by) : between(steps[size_t(k) >> l][f], ((k & ((1 << l) - 1)) + .5) / (1 << l)), at, false, &more.level, l); });
    scene.finish(more, 0, kRoom, 4);
    return more;
  };
  all.push_back({"8 moments", std::move(today), Runner::Moments});
  all.push_back({"to 128", more_moments(any, 4, From::Middles), Runner::Moments});
  all.push_back({"to 64", more_moments(any, 3, From::Middles), Runner::Moments});
  all.push_back({"to 128, 4 codes", more_moments(four, 4, From::Middles), Runner::Moments});
  all.push_back({"to 128, 2 codes", more_moments(two, 4, From::Middles), Runner::Moments});

  for (const int parts : {8, 4, 2, 1}) {
    Frame times = scene.start();
    const double each = double(kSteps) / parts;
    for (int k = 0; k < parts; ++k)
      scene.step(times, 0, [&](U at) { for (size_t f = 0; f < n; ++f) scene.add(times, scene.bent(f, {shape(f, k * each, From::Middles), shape(f, (k + .5) * each, From::Middles), shape(f, (k + 1) * each, From::Middles)}), at); });
    scene.finish(times, 0, kRoom, 12);
    times.head[12] = U(parts);
    all.push_back({"by pixel, " + std::to_string(parts), std::move(times), Runner::Times});
  }

  std::printf("%-16s %8s %8s %8s %8s   %8s %7s   from the exact: rms / largest / %% over 4\n", "", "bins", "cover", "fold", "all, ms", "pieces", "edged");
  std::vector<std::vector<Times>> taken(all.size());
  std::vector<Got> last(all.size());
  for (int lap = 0; lap < laps + 2; ++lap)  // in turn, so that what drifts is in all of them
    for (size_t i = 0; i < all.size(); ++i) {
      last[i] = runner.run(scene, all[i].frame, all[i].kind);
      if (lap >= 2) taken[i].push_back(last[i].times);
    }
  for (size_t i = 0; i < all.size(); ++i) {
    const auto median = [&](auto of) {
      std::vector<double> v;
      for (const auto& t : taken[i]) v.push_back(of(t));
      std::ranges::sort(v);
      return v[v.size() / 2];
    };
    const Off e = apart(last[i].picture, exact);
    std::printf("%-16s %8.3f %8.3f %8.3f %8.3f   %8u %7u   %6.2f %6.1f %6.2f", all[i].name.c_str(), median([](auto& t) { return t.bins; }), median([](auto& t) { return t.cover; }),
                median([](auto& t) { return t.fold; }), median([](auto& t) { return t.all(); }), all[i].frame.head[2], last[i].edged, e.rms, e.most, e.over);
    std::printf(last[i].refused ? "   REFUSED %u\n" : "\n", last[i].refused);
    write(out + "-" + std::string(1, char('a' + i)) + ".f32", last[i].picture);
  }
  return 0;
} catch (const std::exception& e) {
  std::fprintf(stderr, "%s\n", e.what());
  return 1;
}
