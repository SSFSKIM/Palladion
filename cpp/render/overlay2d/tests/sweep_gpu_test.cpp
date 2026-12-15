// pld-overlay2d-sweep: the overlay resolve's timed sweep (D21: apple_tile's row from measurement, not a proxy) and its
// judge. Run through cpp/gpu/testkit/run_battery.sh by the n4-2d-sweep and n4-2d-judge jobs (check.sh's sweep and
// judge harnesses), Metal only on the mini; on the trace devices it lowers, records and prints its lines, its
// timestamps answered by the trace device (2 ns a bracket), so nothing there is a measurement.
//
// Overlay2dSweep: synthetic frames that vary each count of the row on its own (tests/finest.h's counts): groups (the
// frame's size and the wide-tile width), commands (`solid`: n translucent full-frame fills, one fill command a tile a
// layer and no data word) and data words (`stripes`: n layers of a half-pixel stripe on every pixel row, so a tile's
// command reads coverage data across its width), at n of 1, 8 and 32, `mixed` (stripes over the top two fifths, fills
// below: chunks across the simple/complex boundary, both lists' dispatches in one bracket; at least one must be
// measured) and `crossing` (rows and columns of shifted stripes: every layer splits fragments again up to the overflow
// merge, at stripes' counts), each at n of 8 and 32, plus `dot` (one pixel-sized square in a corner: every other group
// has no command, so a chunk away from the corner varies groups alone; an empty frame builds no section). The chunk
// size is forced through a named fixture cost only, never production's row: 1 ns a group (kSweepUnitPs, no fixed term,
// two dispatches as production's), with dispatch_ns = k in the case's preset, gives chunks of k groups; k runs from the
// least the device's timestamps answer for the frame (each dispatch is bracketed on its own) by fours to the whole, and
// stops before a k whose largest chunk would pass 6 ms (kChunkCapPs; decided in the first timed pass, kept in the
// rest).
// Each point (pattern, n, size, width, k) is run 1 + 7 times per pass (the warm-up discarded, as the judge takes it),
// over PLD_OVERLAY2D_SWEEP_PASSES passes (2), and every chunk of every pass prints one line: its own counts per list
// (from the section's strips for its group range [begin, end)), the dispatches it records, its fixture estimate, its
// seven samples and their median. sweep_fit.py turns the lines into the row.
// - Validated: every point once, validated (fails on any validation error, any unanswered bracket, any refusal).
// - Timed: the points, unvalidated (PALLADION_GPU_NO_VALIDATION; refused under validation), with the lines and, once
//   every point ran, the summary that closes them. Lines and summary carry the class, executor and validation, and
//   are marked diagnostic unless the run is Metal on apple_tile: sweep_fit.py fits nothing else.
//
// Overlay2dJudge: production's rows over the corpus (check_corpus.h: the fixtures, PLD_OVERLAY2D_PACKAGES, the W-math
// capture; PLD_OVERLAY2D_FRAMES picks every frame or the covering subset), at the production width (64), each frame
// 1 + 7 times, the resolve's chunks judged by N3's rule over the runs.
// - Validated: each frame once, validated.
// - Timed: unvalidated; every frame's runs handed to the judge.
#include "check_corpus.h"
#include "finest.h"
#include "palladion/graph/check/dispatch_timing.h"
#include "palladion/graph/registry.h"
#include "palladion/render/tier0/pattern.h"

namespace palladion::render::overlay2d::test {
namespace {

using namespace graph;
namespace tk = gpu::testkit;

// ---- (f)'s call sites. N3's shared judged form (dispatch_timing.h, (f)) replaces this block's two calls by name: one
// sample, dispatch_times(device, instance, unit_index, recording, name, keep), and the judgement over the runs,
// judge_dispatches(device, name, executions). Until it lands the sample is today's Unit form, and nothing judges. ----
check::DispatchTimes sample(const gpu::Device& dev, const Instance& inst, std::uint32_t ui, const gpu::Recording& rec,
                            std::string_view name, const check::DispatchFilter& keep) {
  return check::dispatch_times(dev, inst.units[ui], rec, name, keep);  // (f): dispatch_times(dev, inst, ui, rec, ...)
}
constexpr bool kJudgeLanded = false;  // (f): judge_dispatches(dev, name, executions) and DispatchJudgement::failed()
// ---- end of (f)'s call sites ----

constexpr std::uint32_t kWarmups = 1, kRepeats = 7;  // (f): kTimingWarmups, kTimingRepeats
constexpr std::uint64_t kSweepUnitPs = 1000;         // the sweep's fixture: 1 ns a group, so dispatch_ns = k cuts at k

/// The synthetic frames read no resource (their paths are generated).
const Resources kNoResources = [](const ir::Hash&) { return std::span<const std::uint8_t>{}; };

const char* class_name(gpu::DeviceClass c) { return c == gpu::DeviceClass::AppleTile ? "apple_tile" : "vulkan_core"; }

std::uint32_t env_count(const char* name, std::uint32_t fallback) {
  const char* v = std::getenv(name);
  return v && *v ? std::uint32_t(std::stoul(v)) : fallback;
}

/// The sweep's fixture rows: both classes, a STAND-IN never taken by production.
Options sweep_costs() {
  Cost c;
  c.unit_ps = kSweepUnitPs;
  c.dispatches = 2;
  Options o;
  o.costs = {{gpu::DeviceClass::AppleTile, c}, {gpu::DeviceClass::VulkanCore, c}};
  return o;
}

/// `crossing`'s shift of layer i, in eighths of a pixel: 0 for the first pair (rows, then columns), then 1, 2, 3 in
/// turn. Never 4 or more: a stripe shifted by 4 / 8 covers the complement of the first pair's halves (and from 5 / 8
/// wraps into the next pixel, which the top and left edges lack), and one shifted by 0 again repeats them; neither
/// cuts a fragment the first three layers left (a merge changes colours only, never a fragment's samples).
std::uint32_t crossing_shift(std::uint32_t i) { return i < 2 ? 0 : 1 + (i / 2 - 1) % 3; }

/// Per layer of `crossing` at n layers, on one interior pixel of the standard sample pattern: the fragments it cuts
/// that find a free slot (splits) and that find none (merges), following Fragments::applyMask's non-opaque path
/// (tier0_resolve_common.slang:162-186) on the samples alone.
struct Cuts {
  std::uint32_t splits = 0, merges = 0;
};
std::vector<Cuts> crossing_cuts(std::uint32_t n) {
  constexpr std::uint32_t kFragments = 6;  // KF
  const tier0::SamplePattern& sp = tier0::standard_pattern();
  std::vector<std::uint64_t> fm(kFragments, 0);
  fm[0] = ~std::uint64_t(0);
  std::vector<Cuts> out;
  for (std::uint32_t i = 0; i < n; ++i) {
    const float lo = float(crossing_shift(i)) / 8.f, hi = lo + 0.5f;
    std::uint64_t m = 0;
    for (int k = 0; k < tier0::kSamples; ++k) {
      const float v = i % 2 ? sp.x[std::size_t(k)] : sp.y[std::size_t(k)];
      if (v >= lo && v < hi) m |= std::uint64_t(1) << k;
    }
    Cuts c;
    std::uint32_t taken = 0;
    for (std::uint32_t f = 0; f < kFragments; ++f) taken |= (fm[f] ? 1u : 0u) << f;
    const std::uint32_t occupied = taken;
    for (std::uint32_t f = 0; f < kFragments; ++f) {
      if (!((occupied >> f) & 1u)) continue;
      const std::uint64_t in = fm[f] & m, rest = fm[f] & ~m;
      if (!in || !rest) continue;  // missed, or covered whole: no cut
      std::uint32_t g = 0;
      while (g < kFragments && ((taken >> g) & 1u)) ++g;
      if (g < kFragments) {
        taken |= 1u << g;
        fm[g] = in;
        fm[f] = rest;
        ++c.splits;
      } else {
        ++c.merges;
      }
    }
    out.push_back(c);
  }
  return out;
}

/// The synthetic frames (the header's patterns), at `height` pixels (stripes follow the pixel rows).
std::shared_ptr<const scene::FrameDescription> pattern(const std::string& kind, std::uint32_t n, std::uint32_t width,
                                                       std::uint32_t height) {
  const float fw = 8.f, fh = 4.5f, px = fh / float(height), pxw = fw / float(width);  // view()'s frame: 8 x 4.5
  // Half-pixel stripes on pixel rows [r0, r1) (or columns, `vertical`, over the top `rows` pixel rows), each shifted by
  // `shift` of a pixel.
  const auto stripes_of = [&](std::uint32_t r0, std::uint32_t r1, bool vertical, float shift, std::uint32_t rows = 0) {
    std::vector<std::uint8_t> verbs;
    std::vector<scene::Vec2> points;
    for (std::uint32_t r = r0; r < r1; ++r) {
      verbs.insert(verbs.end(), {M, L, L, L, Z});
      if (vertical) {
        const float left = -fw / 2 + (float(r) + shift) * pxw, right = left + 0.5f * pxw;
        const float bottom = fh / 2 - float(rows) * px;
        points.insert(points.end(), {{left, bottom}, {right, bottom}, {right, fh}, {left, fh}});
      } else {
        const float top = fh / 2 - (float(r) + shift) * px, bottom = top - 0.5f * px;
        points.insert(points.end(), {{-fw, bottom}, {fw, bottom}, {fw, top}, {-fw, top}});
      }
    }
    return scene::make_path32(verbs, points);
  };
  const scene::Affine2 id{1, 0, 0, 1, 0, 0};  // a default Affine2 is all zeros: every path would collapse to a point
  std::vector<Draw2> draws;
  if (kind == "dot") {
    const float x0 = -fw / 2, y0 = fh / 2;
    const auto dot = scene::make_path32({M, L, L, L, Z}, {{x0, y0 - px}, {x0 + px, y0 - px}, {x0 + px, y0}, {x0, y0}});
    draws.push_back(fill(dot, id, {0.2f, 0.5f, 0.8f, 1.f}, 1, 10));
  } else if (kind == "solid") {
    const auto full = scene::make_path32({M, L, L, L, Z}, {{-fw, -fh}, {fw, -fh}, {fw, fh}, {-fw, fh}});
    for (std::uint32_t i = 0; i < n; ++i) draws.push_back(fill(full, id, {0.2f, 0.5f, 0.8f, 0.3f}, 1, 10 + i));
  } else if (kind == "stripes") {
    const auto stripes = stripes_of(0, height, false, 0.f);
    for (std::uint32_t i = 0; i < n; ++i) draws.push_back(fill(stripes, id, {0.8f, 0.4f, 0.2f, 0.3f}, 1, 10 + i));
  } else if (kind == "mixed") {
    // Stripes over the top two fifths (the complex list at n >= 8), translucent fills over the rest (the simple list):
    // a chunk across the lists' boundary records both lists' dispatches in one bracket, as production's node does.
    const std::uint32_t split = height * 2 / 5;
    const auto stripes = stripes_of(0, split, false, 0.f);
    const float y = fh / 2 - float(split) * px;
    const auto rest = scene::make_path32({M, L, L, L, Z}, {{-fw, -fh}, {fw, -fh}, {fw, y}, {-fw, y}});
    for (std::uint32_t i = 0; i < n; ++i) {
      draws.push_back(fill(stripes, id, {0.8f, 0.4f, 0.2f, 0.3f}, 1, 10 + 2 * i));
      draws.push_back(fill(rest, id, {0.2f, 0.5f, 0.8f, 0.3f}, 1, 11 + 2 * i));
    }
  } else if (kind == "crossing") {
    // Over the top fifth of the frame (the rest empty: the band holds the heaviest groups, at a fifth of the strip
    // building), layers alternate rows (even i) and columns (odd i) of half-pixel stripes, shifted by crossing_shift(i)
    // eighths of a pixel (0 for the first pair, then 1, 2, 3 in turn). Every 4 x 4 tile of the band holds edges of
    // every layer, so it is complex and each layer reaches each pixel as a 64-sample MASK (strips.h); a translucent
    // MASK goes through Fragments::applyMask's non-opaque path (tier0_resolve_common.slang:162-186). The pattern
    // (pattern.h) puts one sample in each cell of an 8 x 8 grid, sample k in row k, so a row stripe shifted by j / 8
    // covers grid rows j..j+3 (j <= 3: no wrap) and a column stripe grid columns j..j+3. Layer 0 (rows 0-3) cuts the
    // one fragment: split (:169-171 the cut test, :174 the free-slot search), two fragments. Layer 1 (columns 0-3) cuts
    // both: four, the grid's quadrants. Layer 2 (rows 1-4) cuts all four (rows 1-3 of the top ones, row 4 of the bottom
    // ones): the first two take the last free slots (KF = 6, :34), the other two find none and merge (:183-184, the
    // sample-weighted mean). A translucent layer never frees a fragment (a split keeps outM, :180-182) and a merge
    // changes only a colour, so from layer 2 on every fragment a layer cuts merges, and every later layer (rows or
    // columns 1-4, 2-5, 3-6) cuts one: 6 of the 8 layers merge at n = 8, 30 of 32 at n = 32, each at stripes' command
    // and data-word counts (Overlay2dSweep.CrossingMergesFromItsThirdLayer checks it on the sample pattern).
    const std::uint32_t band = std::max<std::uint32_t>(4, height / 5);
    std::vector<std::shared_ptr<const scene::Path32>> rows(8), cols(8);
    for (std::uint32_t i = 0; i < n; ++i) {
      const std::uint32_t j = crossing_shift(i);
      auto& p = i % 2 ? cols[j] : rows[j];
      if (!p) p = i % 2 ? stripes_of(0, width, true, float(j) / 8.f, band) : stripes_of(0, band, false, float(j) / 8.f);
      draws.push_back(fill(p, id, {0.3f + 0.02f * float(i % 16), 0.4f, 0.6f, 0.3f}, 1, 10 + i));
    }
  }
  scene::DescriptionBuilder b;
  b.view(view());
  b.overlay_step(std::move(draws));
  return b.finish();
}

/// One run's resolve chunks: per bracketed resolve pass, its site and its counts.
struct Chunk {
  std::uint32_t pass = 0, step = 0;
  graph::Chunk chunk;
  ListWork simple, complex;  // worst_*: the heaviest group's, per list
  ListWork simple_tile, complex_tile;  // worst_*: the heaviest tile's (a thread's depth below width 64), per list
  std::uint32_t dispatches = 0;
  std::optional<std::uint64_t> estimate_ps;
};
struct Run {
  std::string error;
  std::size_t stamps = 0;  // the unit's Timestamp passes
  bool over = false;       // more stamps than the device answers: not run
  std::vector<Chunk> chunks;
  check::DispatchTimes times;
  std::uint64_t bound_ps = 0;
};

bool is_resolve(const Instance& inst, const PassSite& s) {
  if (s.kind != PassSite::Kind::Work) return false;
  const graph::Work& w = inst.works[s.work];
  return w.fragment && s.tmpl < w.fragment->passes.size() && w.fragment->passes[s.tmpl].name == kResolvePass;
}

/// Instantiates `d` with each dispatch bracketed on its own, records, submits and waits, and samples the resolve's
/// brackets. `stamp_limit`: a unit with more Timestamp passes is not run (`over`).
Run run_once(gpu::Device& dev, std::shared_ptr<const RegistrySnapshot> reg,
             const std::shared_ptr<const graph::Pipelines>& warmed, const std::shared_ptr<const scene::FrameDescription>& d,
             const Resources& resources, std::uint32_t steps, std::uint32_t width, std::uint32_t height, int wide_w,
             std::vector<std::pair<std::string, std::uint64_t>> tuning, std::size_t stamp_limit, const std::string& name) {
  Run r;
  FrameSetup f(dev, std::move(reg), d, resources, true, Answer::Keep, steps, width, height, std::move(tuning), warmed,
               wide_w);
  if (!f.error.empty()) return r.error = f.error, r;
  f.ic.time_each_dispatch = true;
  const Instantiated in = instantiate(f.ic);
  if (!in.instance) return r.error = in.error, r;
  if (in.instance->units.size() != 1) return r.error = "expected one unit", r;
  const Instance& inst = *in.instance;
  const Unit& u = inst.units[0];
  for (const PassSite& s : u.passes) r.stamps += s.kind == PassSite::Kind::Timestamp;
  if (r.stamps > stamp_limit) return r.over = true, r;
  for (std::uint32_t p = 0; p < u.passes.size(); ++p) {
    const PassSite& s = u.passes[p];
    if (!is_resolve(inst, s)) continue;
    const graph::Work& w = inst.works[s.work];
    const Section* sec = f.data->find(w.nodes.front()->params[0].hash);  // the node's step (node.cpp's values)
    if (!sec) return r.error = "a resolve with no built section", r;
    Chunk c{p, sec->step, s.chunk};
    for (const ListRange& lr : chunk_ranges(sec->work, s.chunk.begin, s.chunk.end)) {
      (lr.complex ? c.complex : c.simple) = range_work(sec->strips, lr, sec->work.tiles_per_group);
      (lr.complex ? c.complex_tile : c.simple_tile) = range_work(sec->strips, lr, 1);  // one tile a "group"
      ++c.dispatches;
    }
    if (s.estimated) c.estimate_ps = s.estimate_ps;
    r.chunks.push_back(c);
  }
  auto a = dev.admit(dev.frameBudget(), u.reservation);
  if (!a.frame) return r.error = "not admitted: " + a.what, r;
  if (!prepare(inst, 0, *a.frame, f.ic, &r.error)) return a.frame->release(), r;
  auto rec = dev.record(a.frame, u.graph, u.bindings, u.labels);
  if (rec->state() != gpu::RecordingState::Recording) return a.frame->release(), r.error = "refused: " + rec->refusal(), r;
  if (!record(inst, 0, *rec, dev, f.ic, &r.error)) return a.frame->release(), r;
  gpu::Serial last = 0;
  for (std::uint32_t s = 0; s < u.graph.segments.size(); ++s) {
    const gpu::SegmentRef seg{rec, s};
    last = dev.submit({&seg, 1});
    if (!last) r.error = "submit refused: " + rec->refusal();
  }
  try {
    const gpu::Completion done = dev.wait(last);
    if (done.outcome != gpu::Outcome::Completed) r.error = "not completed: " + done.what;
  } catch (const std::exception& x) {
    r.error = std::string("not completed: ") + x.what();
  }
  if (r.error.empty())
    r.times = sample(dev, inst, 0, *rec, name, [&inst](const PassSite& s) { return is_resolve(inst, s); });
  a.frame->release();
  return r;
}

/// The groups of `d`'s sections at `wide_w` (one probe, whole: the fixture with the ceiling as its bound).
std::uint64_t section_groups(gpu::Device& dev, const std::shared_ptr<const RegistrySnapshot>& reg,
                             const std::shared_ptr<const graph::Pipelines>& warmed,
                             const std::shared_ptr<const scene::FrameDescription>& d, std::uint32_t width,
                             std::uint32_t height, int wide_w, std::uint64_t& most, std::string& error) {
  FrameSetup f(dev, reg, d, kNoResources, true, Answer::Keep, 1, width, height, {{"dispatch_ns", kDispatchNsCeiling}},
               warmed, wide_w);
  if (!f.error.empty()) return error = f.error, 0;
  const Instantiated in = instantiate(f.ic);
  if (!in.instance) return error = in.error, 0;
  std::uint64_t total = 0;
  most = 0;
  for (const auto& st : d->overlay)
    if (const Section* sec = st ? f.data->find(st->hash) : nullptr) {
      const std::uint64_t g = std::uint64_t(sec->work.simple.groups) + sec->work.complex.groups;
      total += g;
      most = std::max(most, g);
    }
  return total;
}

/// The k a point sweeps: from the least whose chunks the device's timestamps answer (two stamps a bracketed dispatch,
/// with room for the frame's other dispatches) by fours, then the whole.
std::vector<std::uint64_t> sweep_ks(std::uint64_t total, std::uint64_t most, std::size_t stamp_limit) {
  const std::uint64_t brackets = stamp_limit / 2 > 4 ? stamp_limit / 2 - 4 : 1;
  std::uint64_t k = std::max<std::uint64_t>(1, (total + brackets - 1) / brackets);
  std::vector<std::uint64_t> out;
  for (; k < most; k *= 4) out.push_back(k);
  out.push_back(std::max<std::uint64_t>(most, 1));
  return out;
}

struct Point {
  std::string pattern;
  std::uint32_t n = 0, width = 0, height = 0;
  int wide_w = 64;
};

std::vector<Point> sweep_points() {
  std::vector<Point> out;
  for (auto [w, h] : {std::pair{160u, 90u}, {640u, 360u}, {1920u, 1080u}})
    for (int wide_w : {64, 8}) {
      out.push_back({"dot", 1, w, h, wide_w});
      for (const char* kind : {"solid", "stripes"})
        for (std::uint32_t n : {1u, 8u, 32u}) out.push_back({kind, n, w, h, wide_w});
      for (const char* kind : {"mixed", "crossing"})
        for (std::uint32_t n : {8u, 32u}) out.push_back({kind, n, w, h, wide_w});
    }
  return out;
}

/// The median of the samples, in picoseconds, as N3's judge takes it ((f), DispatchVerdict::median_ps): the middle
/// sample, or with an even count the mean of the two middle ones.
std::uint64_t median_ps(std::vector<std::uint64_t> ns) {
  if (ns.empty()) return 0;
  std::sort(ns.begin(), ns.end());
  const std::size_t m = ns.size() / 2;
  return ns.size() % 2 ? ns[m] * 1000 : (ns[m - 1] + ns[m]) * 1000 / 2;
}

/// No chunk is timed above 6 ms (production never forms one past the bound, and M3 caps its sweep the same): before
/// a k is run, its largest chunk is predicted from the previous k's, linearly in groups. Time grows no faster than
/// its groups at a fixed pattern (a depth term is constant), so the prediction errs high.
constexpr std::uint64_t kChunkCapPs = 6'000'000'000;
bool predicted_over_cap(std::uint64_t prev_max_ps, std::uint64_t prev_groups, std::uint64_t next_groups) {
  if (!prev_groups) return false;
  return double(prev_max_ps) * double(next_groups) / double(prev_groups) > double(kChunkCapPs);
}

/// The sweep, `timed` with its lines over its passes, or validated once a point.
void sweep(bool timed) {
  PLD_GPU_OPEN(d, tk::options());
  say_validation(*d);
  const auto reg = harness_registry(sweep_costs());
  std::string error;
  const auto warmed = graph::Pipelines::warm(*reg, *d, nullptr, &error);
  ASSERT_TRUE(warmed) << error;
  const std::size_t stamp_limit = d->facts().limits.timestampsPerSubmission;
  ASSERT_GT(stamp_limit, 4u) << "the device answers no timestamps";
  const std::uint32_t passes = timed ? env_count("PLD_OVERLAY2D_SWEEP_PASSES", 2) : 1;
  const std::uint32_t runs = timed ? kWarmups + kRepeats : 1;
  const char* cls = class_name(d->deviceClass());
  const auto start = Clock::now();
  std::uint64_t points = 0, chunks_printed = 0, unanswered = 0, mixed_brackets = 0;
  const gpu::ValidationState validation = d->validationState();
  // Only unvalidated Metal on apple_tile measures the row; anything else (trace answers 2 ns a bracket) is diagnostic.
  const bool diagnostic = d->deviceClass() != gpu::DeviceClass::AppleTile || tk::executor() != "metal";
  if (timed) ASSERT_FALSE(validation.on()) << "the timed sweep runs unvalidated (PALLADION_GPU_NO_VALIDATION): "
                                           << validation.detail;
  // The largest k each point times, decided in the first timed pass (the 6 ms cap) and kept in every later one, so
  // every pass runs the same points.
  const std::vector<Point> all = sweep_points();
  std::vector<std::uint64_t> k_limit(all.size(), ~std::uint64_t(0));
  for (std::uint32_t pass = 0; pass < passes; ++pass)
    for (std::size_t pi = 0; pi < all.size(); ++pi) {
      const Point& pt = all[pi];
      const auto desc = pattern(pt.pattern, pt.n, pt.width, pt.height);
      std::uint64_t most = 0;
      const std::uint64_t total = section_groups(*d, reg, warmed, desc, pt.width, pt.height, pt.wide_w, most, error);
      ASSERT_TRUE(error.empty()) << pt.pattern << ": " << error;
      std::uint64_t prev_max_ps = 0, prev_groups = 0;
      for (std::uint64_t k : sweep_ks(total, most, stamp_limit)) {
        const std::string name = pt.pattern + " " + std::to_string(pt.n) + " " + std::to_string(pt.width) + "x" +
                                 std::to_string(pt.height) + " w" + std::to_string(pt.wide_w) + " k" + std::to_string(k);
        if (k > k_limit[pi]) break;
        if (timed && pass == 0 && predicted_over_cap(prev_max_ps, prev_groups, std::min(k, total))) {
          k_limit[pi] = k - 1;
          std::printf("{\"sweep\": \"capped\", \"pattern\": \"%s\", \"n\": %u, \"size\": \"%ux%u\", "
                      "\"width\": %d, \"k\": %llu, \"predicted_ps\": %.0f}\n", pt.pattern.c_str(), pt.n, pt.width,
                      pt.height, pt.wide_w, (unsigned long long)k,
                      double(prev_max_ps) * double(std::min(k, total)) / double(prev_groups));
          break;
        }
        std::vector<Run> done;
        for (std::uint32_t i = 0; i < runs; ++i) {
          Run r = run_once(*d, reg, warmed, desc, kNoResources, 1, pt.width, pt.height, pt.wide_w,
                           {{"dispatch_ns", k * kSweepUnitPs / 1000}}, stamp_limit, name);
          ASSERT_FALSE(r.over) << name << ": " << r.stamps << " stamps, over the device's " << stamp_limit;
          ASSERT_TRUE(r.error.empty()) << name << ": " << r.error;
          ASSERT_TRUE(r.times.error.empty()) << name << ": " << r.times.error;
          unanswered += r.times.unanswered;
          EXPECT_EQ(r.times.unanswered, 0u) << name << ": the device did not answer " << r.times.unanswered << " of "
                                            << r.times.dispatches.size() << " brackets; lower the dispatch count";
          done.push_back(std::move(r));
        }
        {
          // The pattern does vary what it is there to vary (a degenerate frame would fit a row to nothing).
          std::uint64_t cmds = 0, words = 0;
          for (const Chunk& ch : done.front().chunks) {
            cmds += ch.simple.commands + ch.complex.commands;
            words += ch.simple.data_words + ch.complex.data_words;
          }
          ASSERT_FALSE(done.front().chunks.empty()) << name << ": no resolve chunk";
          ASSERT_GE(cmds, pt.n) << name << ": the pattern built fewer commands than its layers";
          if (pt.pattern != "solid" && pt.pattern != "dot") ASSERT_GT(words, 0u) << name << ": no coverage data";
          std::uint64_t simple = 0, complex = 0;
          for (const Chunk& ch : done.front().chunks) {
            simple += ch.simple.groups;
            complex += ch.complex.groups;
            // A bracket over both lists' dispatches (node.cpp records a chunk across the boundary so), measured.
            if (ch.simple.groups && ch.complex.groups) ++mixed_brackets;
          }
          if (pt.pattern == "mixed") ASSERT_TRUE(simple && complex) << name << ": not both lists";
          if (pt.pattern == "crossing") ASSERT_GT(complex, 0u) << name << ": no complex tile";
        }
        if (!timed) {
          ++points;
          continue;
        }
        // Per chunk: its samples over the runs after the warm-up, matched by its pass in the unit (one instance's
        // lowering each run, so the same pass is the same chunk; (f) matches by DispatchKey).
        const Run& first = done.front();
        std::vector<std::string> lines;
        std::uint64_t max_ps = 0, max_groups = 0;
        for (std::size_t c = 0; c < first.chunks.size(); ++c) {
          const Chunk& ch = first.chunks[c];
          std::vector<std::uint64_t> samples;
          std::optional<std::uint64_t> warm;
          for (std::uint32_t i = 0; i < runs; ++i)
            for (const check::DispatchTime& t : done[i].times.dispatches)
              if (t.pass == ch.pass && t.measured_ns) {
                if (i < kWarmups) warm = t.measured_ns;
                else samples.push_back(*t.measured_ns);
              }
          std::string list;
          for (std::uint64_t v : samples) list += (list.empty() ? "" : ", ") + std::to_string(v);
          if (samples.size() == kRepeats && median_ps(samples) > max_ps) {
            max_ps = median_ps(samples);
            max_groups = ch.chunk.end - ch.chunk.begin;
          }
          char line[4096];
          std::snprintf(line, sizeof line, "{\"sweep\": \"timed\", \"pass\": %u, \"class\": \"%s\", \"executor\": \"%s\", "
                      "\"validation\": \"%s\", \"diagnostic\": %s, \"pattern\": \"%s\", "
                      "\"n\": %u, \"size\": \"%ux%u\", \"width\": %d, \"k\": %llu, \"chunk\": %llu, \"chunks\": %llu, "
                      "\"begin\": %llu, \"end\": %llu, "
                      "\"simple_groups\": %u, \"simple_commands\": %llu, \"simple_data_words\": %llu, "
                      "\"complex_groups\": %u, \"complex_commands\": %llu, \"complex_data_words\": %llu, "
                      "\"simple_worst_group_commands\": %llu, \"simple_worst_group_data_words\": %llu, "
                      "\"complex_worst_group_commands\": %llu, \"complex_worst_group_data_words\": %llu, "
                      "\"simple_worst_tile_commands\": %llu, \"simple_worst_tile_data_words\": %llu, "
                      "\"complex_worst_tile_commands\": %llu, \"complex_worst_tile_data_words\": %llu, "
                      "\"dispatches\": %u, \"estimate_ps\": %llu, \"warmup_ns\": %s, \"samples_ns\": [%s], "
                      "\"median_ps\": %s}\n",
                      pass, cls, tk::executor().c_str(), validation.on() ? "on" : "off",
                      diagnostic ? "true" : "false", pt.pattern.c_str(), pt.n, pt.width, pt.height, pt.wide_w,
                      (unsigned long long)k, (unsigned long long)ch.chunk.index, (unsigned long long)ch.chunk.count,
                      (unsigned long long)ch.chunk.begin, (unsigned long long)ch.chunk.end,
                      ch.simple.groups, (unsigned long long)ch.simple.commands,
                      (unsigned long long)ch.simple.data_words, ch.complex.groups,
                      (unsigned long long)ch.complex.commands, (unsigned long long)ch.complex.data_words,
                      (unsigned long long)ch.simple.worst_commands, (unsigned long long)ch.simple.worst_data_words,
                      (unsigned long long)ch.complex.worst_commands, (unsigned long long)ch.complex.worst_data_words,
                      (unsigned long long)ch.simple_tile.worst_commands,
                      (unsigned long long)ch.simple_tile.worst_data_words,
                      (unsigned long long)ch.complex_tile.worst_commands,
                      (unsigned long long)ch.complex_tile.worst_data_words,
                      ch.dispatches, (unsigned long long)ch.estimate_ps.value_or(0),
                      warm ? std::to_string(*warm).c_str() : "null", list.c_str(),
                      samples.size() == kRepeats ? std::to_string(median_ps(samples)).c_str() : "null");
          lines.push_back(line);
        }
        if (pass == 0 && max_ps > kChunkCapPs) {
          // Over the cap although predicted under it (or the point's first k): its lines are dropped, and no later
          // pass runs it.
          k_limit[pi] = k - 1;
          std::printf("{\"sweep\": \"over_cap\", \"pattern\": \"%s\", \"n\": %u, \"size\": \"%ux%u\", "
                      "\"width\": %d, \"k\": %llu, \"max_median_ps\": %llu}\n", pt.pattern.c_str(), pt.n, pt.width,
                      pt.height, pt.wide_w, (unsigned long long)k, (unsigned long long)max_ps);
          std::fflush(stdout);
          break;
        }
        for (const std::string& l : lines) std::fputs(l.c_str(), stdout);
        chunks_printed += lines.size();
        ++points;
        prev_max_ps = max_ps;
        prev_groups = max_groups;
        std::fflush(stdout);
      }
    }
  // The summary closes a whole sweep (sweep_fit.py refuses a log without it): printed only when every point ran.
  ASSERT_GT(mixed_brackets, 0u) << "no measured chunk across the lists' boundary";
  std::printf("{\"sweep\": \"%s\", \"class\": \"%s\", \"executor\": \"%s\", \"validation\": \"%s\", "
              "\"diagnostic\": %s, \"passes\": %u, \"points\": %llu, \"chunk_lines\": %llu, \"mixed_brackets\": %llu, "
              "\"unanswered\": %llu, \"timestamps\": %s, \"seconds\": %.1f}\n",
              timed ? "timed-summary" : "validated-summary", cls, tk::executor().c_str(),
              validation.on() ? "on" : "off", diagnostic ? "true" : "false", passes, (unsigned long long)points,
              (unsigned long long)chunks_printed, (unsigned long long)mixed_brackets, (unsigned long long)unanswered,
              d->facts().timestamps ? "true" : "false", since(start));
  std::fflush(stdout);
  EXPECT_TRUE(tk::noErrors(*d));
}

// The crossing pattern's argument on the standard sample pattern (no device): layers 0-2 split to the six fragments,
// and every layer from the third merges, at both n the sweep runs.
TEST(Overlay2dSweep, CrossingMergesFromItsThirdLayer) {
  for (std::uint32_t n : {8u, 32u}) {
    const std::vector<Cuts> cuts = crossing_cuts(n);
    std::uint32_t merging = 0, splits = 0;
    for (std::uint32_t i = 0; i < n; ++i) {
      splits += cuts[i].splits;
      if (i >= 2) {
        EXPECT_GT(cuts[i].merges, 0u) << "n " << n << ", layer " << i << " (shift " << crossing_shift(i) << ")";
        merging += cuts[i].merges > 0;
      }
    }
    EXPECT_EQ(splits, 5u) << "n " << n << ": one fragment split to six";
    EXPECT_EQ(merging, n - 2) << "n " << n;
    std::printf("{\"crossing\": %u, \"layers_merging\": %u, \"splits\": %u}\n", n, merging, splits);
  }
}

// The cap on the mini's run 20261215-035603-...-64775 (stripes n32 at 1080p, width 64): k 66's largest chunk (0.751
// ms over 66 groups) lets k 264 run (3.0 ms predicted; 2.46 measured), k 264's (2.463 ms over 264) stops k 1,056 (9.9
// ms predicted; 8.9 measured); crossing n32 at 360p: k 128's (3.753 ms) stops k 512 (15.0 ms predicted at 512
// groups; its largest chunk, 388 groups where the lists meet, measured 6.1).
TEST(Overlay2dSweep, TheCapPredictsEachKFromTheLastLinearlyInGroups) {
  EXPECT_FALSE(predicted_over_cap(0, 0, 66));  // a point's first k: nothing to predict from
  EXPECT_FALSE(predicted_over_cap(751'000'000, 66, 264));
  EXPECT_TRUE(predicted_over_cap(2'463'000'000, 264, 1056));
  EXPECT_TRUE(predicted_over_cap(3'753'000'000, 128, 512));
  EXPECT_FALSE(predicted_over_cap(kChunkCapPs, 100, 100));  // at the cap, not over it
}

TEST(Overlay2dSweep, Validated) { sweep(false); }
TEST(Overlay2dSweep, Timed) { sweep(true); }

/// The judge: production's rows over the corpus at width 64, each frame `timed` 1 + 7 times, or validated once.
void judge(bool timed) {
  PLD_GPU_OPEN(d, tk::options());
  say_validation(*d);
  const auto reg = harness_registry();
  std::string error;
  const auto warmed = graph::Pipelines::warm(*reg, *d, nullptr, &error);
  ASSERT_TRUE(warmed) << error;
  const std::size_t stamp_limit = d->facts().limits.timestampsPerSubmission;
  const std::uint32_t runs = timed ? kWarmups + kRepeats : 1;
  const char* cls = class_name(d->deviceClass());
  PathStore store;
  const auto start = Clock::now();
  std::uint64_t frames = 0, over = 0, judged_chunks = 0;
  const gpu::ValidationState validation = d->validationState();
  const bool diagnostic = d->deviceClass() != gpu::DeviceClass::AppleTile || tk::executor() != "metal";
  if (timed) ASSERT_FALSE(validation.on()) << "the timed judge runs unvalidated (PALLADION_GPU_NO_VALIDATION): "
                                           << validation.detail;
  for (const Entry& e : corpus(store, d->deviceClass()))
    for (std::uint32_t i : e.pick) {
      const std::string name = e.name + " frame " + std::to_string(i);
      std::vector<check::DispatchTimes> executions;
      for (std::uint32_t k = 0; k < runs; ++k) {
        Run r = run_once(*d, reg, warmed, e.frames[i], e.resources, e.steps, e.width, e.height, 64, {}, stamp_limit, name);
        ASSERT_TRUE(r.error.empty()) << name << ": " << r.error;
        if (r.over) {
          // Production's chunks of this frame are more than the device's timestamps answer bracketed one by one: the
          // frame is counted and left unjudged (said on a line), never judged on its first chunks alone.
          ++over;
          std::printf("{\"judge\": \"unbracketable\", \"entry\": \"%s\", \"frame\": %u, \"stamps\": %zu, "
                      "\"answered\": %zu}\n", e.name.c_str(), i, r.stamps, stamp_limit);
          break;
        }
        EXPECT_EQ(r.times.unanswered, 0u) << name << ": the device did not answer " << r.times.unanswered
                                          << " brackets; lower the dispatch count";
        executions.push_back(std::move(r.times));
      }
      ++frames;
      if (!timed || executions.size() != runs) continue;
      judged_chunks += executions.front().dispatches.size();
      // (f): const check::DispatchJudgement j = judge_dispatches(*d, name, executions); print j.lines;
      //      EXPECT_FALSE(j.failed()) with j.envelope_failures and j.bound_failures named.
    }
  std::printf("{\"judge\": \"%s\", \"class\": \"%s\", \"executor\": \"%s\", \"validation\": \"%s\", "
              "\"diagnostic\": %s, \"frames\": %llu, \"unbracketable_frames\": %llu, "
              "\"chunks_per_run\": %llu, \"judged\": %s, \"seconds\": %.1f}\n",
              timed ? "timed-summary" : "validated-summary", cls, tk::executor().c_str(),
              validation.on() ? "on" : "off", diagnostic ? "true" : "false", (unsigned long long)frames,
              (unsigned long long)over, (unsigned long long)judged_chunks, kJudgeLanded ? "true" : "false",
              since(start));
  std::fflush(stdout);
  EXPECT_TRUE(tk::noErrors(*d));
  if (timed && !kJudgeLanded) GTEST_SKIP() << "N3's judge_dispatches ((f)) is not merged: the runs were taken, not judged";
}

TEST(Overlay2dJudge, Validated) { judge(false); }
TEST(Overlay2dJudge, Timed) { judge(true); }

}  // namespace
}  // namespace palladion::render::overlay2d::test
