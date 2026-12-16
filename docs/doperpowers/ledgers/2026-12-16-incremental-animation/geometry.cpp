// Hybrid64 only. A placement edit within one immutable set of draw
// slots. No PDL positions, changed-object hints or pixel reads in plan().
#include "packed.h"
#include "transport.h"
#include "palladion/perf/pdl.h"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <optional>
#include <string_view>
#include <bit>
#include <vector>

#ifdef NDEBUG
#error The study requires assertions.
#endif

namespace {
using namespace palladion;
using namespace render::tier0;
using curve::Affine;
using packed::occupied;
using packed::pack;

struct Box {
  int l, t, r, b;  // half open, in wide tiles
  bool hits(Box o) const {
    return std::max(l, o.l) < std::min(r, o.r) && std::max(t, o.t) < std::min(b, o.b);
  }
};

struct Work {
  size_t headers = 0, points = 0, intersections = 0, grid_visits = 0;
  size_t frames = 0, fallback = 0, builds = 0, draws = 0, segments = 0, fresh = 0;
  size_t tiles = 0, all = 0, cleared = 0, changed = 0, max_patch = 0, grid = 0;
};

Box bounds(const Draw& d, Box limit, int width, Work& w) {
  if (!d.color[3] || d.path->empty()) return {};
  curve::Bounds b;
  for (auto q : d.path->points()) {
    ++w.points;
    auto p = d.transform.apply(q);
    if (!(std::abs(p.x) <= 16384 && std::abs(p.y) <= 16384)) return limit;
    b.add(p.x, p.y);
  }
  // Bucket y range is the builder's own control bounds. In x, allow a
  // full pixel for rounded vertices, piece interpolation and j0/j1 guards.
  // See README for the range restriction and the closed-winding argument.
  auto edge = [](float v, int n, int last) {
    return std::clamp(int(std::floor(v / n)), 0, last);
  };
  return {edge(b.x0 - 1, width, limit.r), edge(b.y0, 4, limit.b),
          edge(b.x1 + 1 + width, width, limit.r), edge(b.y1 + 4, 4, limit.b)};
}

struct Frame {
  DisplayList list;
  Affine camera;  // composed into every draw already; invalidate as a unit
};

struct Plan {
  DisplayList selected;
  std::vector<unsigned> dirty;
};

// One immutable base, all comparisons to that same source. The footprint
// table is lazy, so uniform motion never asks for it. Draw positions carry
// ordinals, not persistent entity numbers.
struct Planner {
  Frame base;
  std::vector<Box> saved;
  int width;
  Work w;

  std::optional<Plan> plan(const Frame& next) {
    auto& a = base.list;
    auto& b = next.list;
    if (base.camera != next.camera || a.width != b.width || a.height != b.height ||
        a.draws.size() != b.draws.size()) return {};
    Box screen{0, 0, (a.width + width - 1) / width, (a.height + 3) / 4};
    std::vector<size_t> changed;
    for (size_t i = 0; i < a.draws.size(); ++i) {
      ++w.headers;
      auto& x = a.draws[i];
      auto& y = b.draws[i];
      if (x.entity != y.entity) return {}; // bind new IDs separately outside this model
      if (x.transform != y.transform || x.path != y.path || x.color != y.color || x.rule != y.rule)
        changed.push_back(i);
    }
    if (changed.size() == a.draws.size()) return {};
    Plan result{{a.width, a.height, {}}, {}};
    if (changed.empty()) return result;
    if (saved.empty())
      for (auto& d : a.draws) saved.push_back(bounds(d, screen, width, w));

    std::vector<Box> damage;
    auto current = saved;
    for (auto i : changed) {
      current[i] = bounds(b.draws[i], screen, width, w);
      damage.push_back(saved[i]);
      damage.push_back(current[i]);
    }
    // No quadratic tail under distributed edits. Spend at most one full
    // header grid plus one draw scan on overlap probes; only refuse on
    // exhaustion. This is a work budget, never an equivalence test.
    size_t cells = size_t(screen.r) * screen.b;
    size_t probes = cells + current.size();
    for (auto box : damage) {
      size_t area = size_t(box.r - box.l) * (box.b - box.t);
      if (area > cells) return {};
      cells -= area;
    }
    for (size_t i = 0; i < current.size(); ++i) {
      for (auto box : damage) {
        if (!probes--) return {};
        ++w.intersections;
        if (current[i].hits(box)) {
          result.selected.draws.push_back(b.draws[i]);
          break;
        }
      }
    }
    if (result.selected.draws.size() == b.draws.size()) return {};
    for (auto box : damage)
      for (int y = box.t; y < box.b; ++y)
        for (int x = box.l; x < box.r; ++x) result.dirty.push_back(y * screen.r + x);
    auto& v = result.dirty;
    w.grid_visits += v.size();
    std::sort(v.begin(), v.end());
    v.erase(std::unique(v.begin(), v.end()), v.end());
    return result;
  }
};

// Commands may disappear: a dirty tile with no new command must override
// its old payload with transparent, not fall back to the old layer.
struct Sparse {
  std::vector<unsigned> ids;
  Overlay pixels;
  int find(unsigned tile) const {
    auto it = std::lower_bound(ids.begin(), ids.end(), tile);
    return it != ids.end() && *it == tile ? int(it - ids.begin()) : -1;
  }
  bool same(int i, const Sparse& rhs, int j, unsigned n) const {
    // Absence represents a complete zero tile, including all point alphas.
    auto zero = [n](const Overlay& o, int k) {
      auto clear = [](const auto* p, unsigned count) {
        for (unsigned z = 0; z < count; ++z) if (std::bit_cast<uint32_t>(p[z]) != 0) return false;
        return true;
      };
      return clear(o.rgba.data() + 4*n*k, 4*n) && clear(o.alpha_at.data() + 4*n*k, 4*n)
          && clear(o.entity.data() + n*k, n);
    };
    if (i < 0) return j < 0 || zero(rhs.pixels, j);
    if (j < 0) return zero(pixels, i);
    size_t x = n*i, y = n*j;
    return !std::memcmp(&pixels.rgba[4*x], &rhs.pixels.rgba[4*y], 16*n)
        && !std::memcmp(&pixels.alpha_at[4*x], &rhs.pixels.alpha_at[4*y], 16*n)
        && !std::memcmp(&pixels.entity[x], &rhs.pixels.entity[y], 4*n);
  }
};

struct Run {
  std::optional<transport::Count> traffic;
  ThreadPool pool{1};
  StripBuilder builder{pool};
  Config cfg;
  Planner planner;
  StripBuffer actual, oracle;
  Sparse base, patch, answer;

  explicit Run(int width) {
    cfg.wide_w = planner.width = width;
  }
  void step(Frame f) {
    auto& w = planner.w;
    auto plan = w.frames ? planner.plan(f) : std::nullopt;
    if (!plan) {
      w.fallback += w.frames != 0;
      planner.saved.clear();
    }
    ++w.frames;
    Sparse& out = plan ? patch : base;
    if (!plan || !plan->dirty.empty()) {
      const auto& selected = plan ? plan->selected : f.list;
      builder.build(selected, cfg, actual);
      w.grid += actual.tiles.size() / kTileWords;
      ++w.builds;
      w.draws += selected.draws.size();
      w.segments += actual.stats.segments;
      out.ids = plan ? std::move(plan->dirty) : occupied(actual);
      if (plan) {
        for (auto i : out.ids)
          w.cleared += base.find(i) >= 0 && !actual.tiles[kTileWords*i+1];
        w.max_patch = std::max(w.max_patch, out.ids.size());
      }
      pack(actual, out.ids, pool, out.pixels);
      w.tiles += out.ids.size();
    } else {
      patch.ids.clear();
    }
    // Independent rebuild of all draws. Check every tile, including old
    // locations and explicit clears, not just the reference's live set.
    builder.build(f.list, cfg, oracle);
    if (traffic) traffic->add(actual, oracle, bool(plan), patch.ids, patch.pixels, false, pool);
    w.fresh += oracle.stats.segments;
    answer.ids = occupied(oracle);
    pack(oracle, answer.ids, pool, answer.pixels);
    w.all += answer.ids.size();
    bool changed = false;
    for (unsigned i = 0; i < oracle.tiles.size() / kTileWords; ++i) {
      int pi = plan ? patch.find(i) : -1, bi = base.find(i), ai = answer.find(i);
      unsigned n = cfg.wide_w * 4;
      if (pi >= 0) {
        assert(patch.same(pi, answer, ai, n));
        changed |= !base.same(bi, answer, ai, n);
      } else assert(base.same(bi, answer, ai, n));
    }
    w.changed += changed;
    if (!plan) planner.base = std::move(f);
  }
  void print(const char* name) const {
    const auto& w = planner.w;
    std::printf("%s wide=%d frames=%zu fresh_fallbacks=%zu changed_from_pin=%zu "
                "headers=%zu points=%zu intersections=%zu grid_visits=%zu "
                "builds=%zu full_grid_cells=%zu selected=%zu segments=%zu/%zu tiles=%zu/%zu clears=%zu max_patch=%zu\n",
                name, cfg.wide_w, w.frames, w.fallback, w.changed, w.headers, w.points, w.intersections,
                w.grid_visits, w.builds, w.grid, w.draws, w.segments, w.fresh, w.tiles, w.all, w.cleared, w.max_patch);
  }
};

void controls() {
  // Joint edge counting matters even if a participating draw is
  // translucent. Include a winding hole, a ragged edge and an independent
  // fourth draw which must not be selected just because it shares a row.
  curve::Path back, hole, over, far;
  back.move_to({-2,-2}).line_to({330,-2}).line_to({330,70}).line_to({-2,70}).close();
  hole.move_to({55,2}).line_to({72,2}).line_to({72,17}).line_to({55,17}).close()
      .move_to({61,5}).line_to({65,5}).line_to({65,12}).line_to({61,12});
  over.move_to({44,5}).cubic_to({48,15},{81,-1},{83,13}).line_to({60,18}).close();
  far.move_to({161,8}).line_to({173,19}).line_to({168,1}).close();
  Frame f{{321, 67, {
    {&back, {}, {.3f,0,0,1}, FillRule::NonZero, 1},
    {&hole, {}, {0,.4f,0,.6f}, FillRule::EvenOdd, 2},
    {&over, {}, {0,0,.7f,.8f}, FillRule::NonZero, 3},
    {&far, {}, {0,0,1,1}, FillRule::NonZero, 4}
  }}, {}};
  Run r(64);
  r.step(f);
  for (float x : {.125f, -54.99f, -100.f, 259.5f, 500.f, 0.f}) {
    f.list.draws[1].transform.e = x;
    r.step(f);
  }
  assert(r.planner.w.changed == 5 && !r.planner.w.fallback);
  f.list.draws[1].color = {};
  r.step(f);
  assert(r.planner.w.changed == 6 && !r.planner.w.fallback);
  f.list.draws[1].entity = 45;
  r.step(f);
  assert(r.planner.w.fallback == 1);
}

void trial(const DisplayList& list, int width, size_t moving, bool pan, const char* name, bool measure) {
  Run run(width);
  if (measure) run.traffic.emplace();
  // Fixture only: subpixel, boundary crossings, disocclusion, return to
  // base. Identical motion applied to one glyph, a group, or the camera.
  for (auto [x, y] : std::vector<curve::Point>{{0,0},{.125f,0},{.5f,1},{2,3.999f},{4,4},
        {17,12},{-33,-21},{65,27},{-180,-112},{0,0}}) {
    Frame f{list, {}};
    auto motion = Affine::translate(x, y);
    if (pan) f.camera = motion;
    for (size_t i = pan ? 0 : list.draws.size() - moving; i < list.draws.size(); ++i)
      f.list.draws[i].transform = motion * list.draws[i].transform;
    run.step(std::move(f));
  }
  run.print(name);
  if (measure) run.traffic->print(name, width);
  auto& w = run.planner.w;
  if (pan) assert(w.fallback == w.frames - 1 && !w.points && !w.headers && w.tiles == w.all);
  else assert(w.changed == 8 && w.cleared);
}
} // namespace

int main(int argc, char** argv) {
  controls();
  bool measure = argc == 3 && std::string_view(argv[2]) == "--bytes";
  if (argc != 2 && !measure) return 2;
  auto f = perf::pdl::read(argv[1]);
  auto list = perf::pdl::frame(f, 0, 1);
  assert(list.draws.size() >= 6);
  for (int width : {64, 16}) {
    trial(list, width, 1, false, "single", measure);
    trial(list, width, 6, false, "group", measure);
    trial(list, width, 0, true, "pan", measure);
  }
}
