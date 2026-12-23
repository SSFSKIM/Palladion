// pld-frame-stages: what each stage of a frame costs in the frame loop, for a package with a 3D scene (perf/workloads/debris).
//
//   pld-frame-stages cpu PACKAGE FIRST COUNT WIDTH HEIGHT STEPS
//       One thread, no GPU: per frame the milliseconds of describing it, of its graph and key, of the renderer's records
//       (view3d::prepare_view), of all its frame data (the records again, and each draw's mesh found), and for two views of
//       their motions; and what of describing is hashing (every draw sealed again and the section's hash); the bytes that a
//       frame's description, its records and the program hold.
//   pld-frame-stages rate|passes|held PACKAGE FIRST COUNT WIDTH HEIGHT STEPS [POOL WINDOW]
//       The frame loop on the GPU, the pictures staying there, as for an encoder that takes no time. `rate`: frames a second,
//       and per frame the pool's threads' time, the writing of what the passes read, the placing and the encoding of
//       commands. `held`: the same with every frame described and prepared before the clock starts, so without those stages.
//       `passes`: the GPU time of each pass, with a pair of timestamps round every one, in program order.
//   pld-frame-stages table COUNT STEPS
//       No package and no engine: the least that placing COUNT moving copies costs a processor, from a table of their places,
//       axes, sizes and rates, evaluated as the debris moves, into one 3 x 4 matrix a copy and step. The figure that a node
//       which states many copies is held against, on one thread and on all.
//
// STEPS is the shutter's: 1, 8, or 8v for eight steps from two views (view3d/shutter.h). One JSON object on standard output.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <numeric>
#include <set>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "../../../cpp/render/source/tests/loop_rate.h"
#include "palladion/eval/scene.h"
#include "palladion/gpu/trace.h"
#include "palladion/graph/key.h"
#include "palladion/ir/container.h"
#include "palladion/media/loop_sinks.h"
#include "palladion/render/coverage2d/bin.h"
#include "palladion/render/source/package.h"
#include "palladion/render/source/setup.h"
#include "palladion/render/view3d/shutter.h"
#include "palladion/render/view3d/view.h"
#include "palladion/scene/hashes.h"

namespace {
using namespace palladion;
using namespace palladion::render;
using U = std::uint32_t;
using Clock = std::chrono::steady_clock;

void require(bool ok, const std::string& why) {
  if (!ok) throw std::runtime_error(why);
}

double ms(Clock::duration d) { return std::chrono::duration<double, std::milli>(d).count(); }

double median(std::vector<double> v) {
  if (v.empty()) return 0;
  std::sort(v.begin(), v.end());
  return v.size() % 2 ? v[v.size() / 2] : (v[v.size() / 2 - 1] + v[v.size() / 2]) / 2;
}

double held_mb() {  // of this process, now
#ifdef __linux__
  std::ifstream f("/proc/self/statm");
  std::uint64_t all = 0, resident = 0;
  f >> all >> resident;
  return double(resident) * 4096 / 1e6;
#else
  return 0;
#endif
}

struct Row {
  std::ostringstream out;
  const char* comma = "{";
  void add(const std::string& name, double v) {
    char text[32];
    std::snprintf(text, sizeof text, "%.4g", v);
    out << comma << '"' << name << "\":" << text, comma = ",";
  }
  void add(const std::string& name, const std::string& v) { out << comma << '"' << name << "\":\"" << v << '"', comma = ","; }
  void print() { std::cout << out.str() << "}" << std::endl; }
};

struct Given {
  std::string mode, package;
  U first, count, width, height, steps;
  bool two_views;
  U pool = 0, window = 0;
};

// As the daemon draws a master: the same registry, preset and pipelines (daemon/jobs/src/loop_request.cpp).
loop::EngineJob job_of(gpu::Device& device, const Given& g, const source::SceneWorkers& workers, bool timed, bool pipelines) {
  source::Parts parts;
  parts.overlay = "coverage2d", parts.two_views = g.two_views;
  std::string why;
  const auto build = ir::blake3(ir::read_file("/proc/self/exe", why).value_or(std::vector<std::uint8_t>{1}));
  const auto base = source::make_registry(device.deviceClass(), parts);
  loop::EngineJob job;
  job.registry = source::add_kernels(*base, workers.brought.formulas);
  job.preset = source::make_preset("master-1080p", *job.registry, device, [&](schema::PresetT& preset) {
    preset.settings->output_width = g.width, preset.settings->output_height = g.height;
    preset.settings->shutter_steps = g.steps, preset.settings->shutter_angle = g.steps > 1 ? 180 : 360;
    if (timed) source::rate::time_nodes(preset);
  });
  if (pipelines) job.pipelines = source::warm_pipelines(*job.registry, *job.preset, device);
  job.renderEpoch = source::render_epoch(build, *base, device);
  return job;
}

void cpu(const Given& g, const std::shared_ptr<const scene::OpenedScene>& scene, double open_ms, Row& row) {
  auto device = gpu::trace::TraceDevice::running(gpu::DeviceClass::VulkanCore);
  const loop::EngineJob job = job_of(*device, g, source::SceneWorkers(scene), false, false);
  const auto& registry = job.registry;
  const auto& preset = job.preset;
  loop::Engine engine(*device, {});
  const auto& settings = *preset->table.settings;
  const auto shutter = eval::Shutter::of(settings);
  const view3d::ResourceFn resources = [&](const ir::Hash& id) {
    return scene->evaluator().resource(id).value_or(std::span<const std::uint8_t>{});
  };
  graph::PlanMemo plans;
  view3d::ShapeCache shapes;
  std::map<std::string, std::vector<double>> took;
  double description_mb = 0, records_mb = 0, described = 0, recorded = 0;
  const double before = held_mb();
  double worker_mb = 0;
  scene::Worker worker(scene);
  for (U i = 0; i < g.count + 1; ++i) {
    ir::Diagnostics diagnostics;
    const auto t0 = Clock::now();
    const auto d = worker.describe(g.first + i, shutter, diagnostics);
    const auto t1 = Clock::now();
    require(d && !diagnostics.has_errors(), "a frame is not described");
    graph::TodayRoots roots{{graph::OutputKind::Surface}, false, false};
    roots.two_views = g.two_views && view3d::shutter_draws(*d, g.width, g.height);
    auto built = graph::build_today(*d, *registry, roots);
    require(built.graph.has_value(), "no graph");
    const auto shaped = plans.get(*built.graph, *preset, *registry);
    require(bool(shaped.plan), shaped.error);
    require(!graph::frame_key(*built.graph).is_zero(), "no key");
    const auto t2 = Clock::now();
    { const auto p = view3d::prepare_view(*d, settings, resources, shapes); records_mb = double(p.records.size() * sizeof(p.records[0])) / 1e6, recorded = double(p.opaque.size() + p.translucent.size()); }
    const auto t3 = Clock::now();
    const auto data = std::make_shared<const view3d::FrameData>(d, settings, resources, *engine.residents());
    const auto t4 = Clock::now();
    if (i == 1) {
      const auto& p = data->view3d;
      double tris[2] = {}, kernels = 0, still = 0;
      std::set<ir::Hash> meshes;
      double one_sided = 0;
      for (const auto x : p.opaque) one_sided += p.double_sided[x] ? 0 : data->index_count(x) / 3;
      row.add("tri_opaque_one_sided", one_sided);
      for (int k = 0; k < 2; ++k) for (const auto x : k ? p.translucent : p.opaque) tris[k] += data->index_count(x) / 3;
      for (const auto& x : d->scene3->draws) { if (x.kind != scene::Draw3::Kind::Mesh) ++kernels; }
      double glyph_curves = double(p.curves.size()) / 8;
      row.add("n_opaque", double(p.opaque.size())), row.add("n_translucent", double(p.translucent.size()));
      row.add("tri_opaque", tris[0]), row.add("tri_translucent", tris[1]), row.add("n_formula_surfaces", kernels);
      row.add("n_cards", double(d->scene3->cards.size())), row.add("n_card_paths", double(p.glyphs.size())), row.add("card_curves", glyph_curves);
      double overlay_draws = 0; for (const auto& o : d->overlay) if (o) overlay_draws += double(o->draws.size());
      row.add("n_overlay_draws", overlay_draws);
    }
    if (roots.two_views) (void)view3d::ShutterData(data);
    const auto t5 = Clock::now();
    scene::Scene3 again = *d->scene3;
    const auto t6 = Clock::now();
    for (auto& x : again.draws) scene::seal(x);
    const auto t7 = Clock::now();
    require(scene::scene3_hash(again) == d->scene3->hash, "the section's hash differs");
    const auto t8 = Clock::now();
    described = double(d->scene3->draws.size());
    description_mb = double(d->scene3->draws.size() * sizeof(scene::Draw3)) / 1e6;
    for (const auto& x : d->scene3->draws) description_mb += double(x.model.capacity() * sizeof(scene::Mat4)) / 1e6;
    if (!i) {  // the first frame moves everything, and is no later one's cost
      row.add("first_describe_ms", ms(t1 - t0)), worker_mb = double(worker.state_bytes()) / 1e6;
      continue;
    }
    took["describe_ms"].push_back(ms(t1 - t0)), took["graph_ms"].push_back(ms(t2 - t1));
    took["prepare_ms"].push_back(ms(t3 - t2)), took["frame_data_ms"].push_back(ms(t4 - t3));
    took["motions_ms"].push_back(ms(t5 - t4)), took["seal_ms"].push_back(ms(t7 - t6)), took["section_hash_ms"].push_back(ms(t8 - t7));
  }
  for (const auto& [name, v] : took) row.add(name, median(v));
  row.add("objects_described", described), row.add("objects_recorded", recorded);
  row.add("open_ms", open_ms), row.add("description_mb", description_mb), row.add("records_mb", records_mb);
  row.add("worker_mb", worker_mb), row.add("opened_mb", before);
  require(engine.settle(std::chrono::seconds(30)), "the engine did not settle");
}

// Trial (scratch/old-bytes): what the 2D front passes are given at several tolerances: chords, segments in tiles, and one
// thread's least time of three to lay a frame out with nothing kept. No GPU.
void curves(const Given& g, const std::shared_ptr<const scene::OpenedScene>& scene) {
  const coverage2d::CpuResources resources = [&](const ir::Hash& id) { return scene->evaluator().resource(id).value_or(std::span<const std::uint8_t>{}); };
  scene::Worker worker(scene);
  std::vector<std::shared_ptr<const scene::FrameDescription>> frames;
  for (U f = 0; f < g.count; ++f) {
    ir::Diagnostics diagnostics;
    frames.push_back(worker.describe(g.first + f, eval::Shutter{}, diagnostics));
    require(frames.back() && !diagnostics.has_errors(), "a frame is not described");
  }
  for (const float tolerance : {.2f, .1f, .05f, .025f, .0125f, .00625f, .003f}) {
    double chords = 0, tile = 0, words = 0, took = 0, drawn = 0;
    for (const auto& d : frames) {
      if (d->overlay.empty() || !d->overlay[0]) continue;
      double least = 1e9;
      for (int k = 0; k < 3; ++k) {
        const auto t0 = Clock::now();
        const auto u = coverage2d::bin::build(*d, 0, int(g.width), int(g.height), resources, tolerance);
        least = std::min(least, ms(Clock::now() - t0));
        if (k) continue;
        require(u.refusal.empty(), u.refusal);
        const auto close = coverage2d::bin::build(*d, 0, int(g.width), int(g.height), resources, tolerance, nullptr, false);
        chords += close.bounds.chords, tile += close.bounds.incidences, words += close.path_words, ++drawn;
      }
      took += least;
    }
    std::printf("tolerance %.5f frames %g chords %.0f incidences %.0f path_kb %.0f build_ms %.3f\n", tolerance, drawn, chords / drawn, tile / drawn, words * 4 / 1024 / drawn, took / drawn);
  }
}

// The times of a job's deliveries, in milliseconds: a job begins one frame at a time and each thread of the pool makes a
// scene of its own, so what a long video costs a frame is read past its first third.
struct Deliveries {
  Clock::time_point begun;
  std::vector<double> at;
  void tick() { at.push_back(ms(Clock::now() - begun)); }
  double steady() const {
    const std::size_t from = at.size() / 3;
    return at.size() < 6 ? at.back() / double(at.size()) : (at.back() - at[from]) / double(at.size() - 1 - from);
  }
};

// What a frame's cards are, frame by frame: how many, their paths, the pixels each covers, how many entries of the
// see-through lists they make (what no opaque mesh hides is not judged), and which change their own content.
void cards(const Given& g, const std::shared_ptr<const scene::OpenedScene>& scene, Row& row) {
  const view3d::ResourceFn resources = [&](const ir::Hash& id) { return scene->evaluator().resource(id).value_or(std::span<const std::uint8_t>{}); };
  auto device = gpu::trace::TraceDevice::running(gpu::DeviceClass::VulkanCore);
  const loop::EngineJob job = job_of(*device, g, source::SceneWorkers(scene), false, false);
  const auto& settings = *job.preset->table.settings;
  const auto shutter = eval::Shutter::of(settings);
  view3d::ShapeCache shapes;
  scene::Worker worker(scene);
  constexpr int kDown = 4;
  const int W = int(g.width) / kDown, H = int(g.height) / kDown;
  struct Card {
    double frames = 0, paths = 0, curves = 0, covered = 0, entries = 0, opaque_entries = 0, content = 0, paint_only = 0, moved = 0, in_view = 0;
    ir::Hash was{};
    std::shared_ptr<const scene::CardContent> had;
    std::array<float, 16> mvp{};
  };
  std::map<std::uint32_t, Card> all;
  double frames = 0, seen = 0, entries = 0, layers = 0, over8 = 0, over32 = 0, over128 = 0, any = 0, change_frames = 0, changed_cards = 0, changed_px = 0, cover_px = 0, in_view = 0, paths = 0;
  double fewer8 = 0, most = 0, most_layers = 0;
  for (U f = 0; f < g.count; ++f) {
    ir::Diagnostics diagnostics;
    const auto d = worker.describe(g.first + f, shutter, diagnostics);
    require(d && !diagnostics.has_errors() && d->scene3, "a frame is not described");
    const auto v = view3d::prepare_view(*d, settings, resources, shapes);
    std::vector<std::uint16_t> list(std::size_t(W) * H), distinct(std::size_t(W) * H);
    bool change = false;
    for (std::size_t c = 0; c < d->scene3->cards.size(); ++c) {
      const auto& card = d->scene3->cards[c];
      Card& k = all[std::uint32_t(c)];
      const std::uint32_t draw = std::uint32_t(d->scene3->draws.size() + c);
      const float* m = v.records[draw].mvp;
      const bool content = k.had && card.content->hash != k.was;
      bool paint = content && k.had->draws.size() == card.content->draws.size();
      for (std::size_t i = 0; paint && i < card.content->draws.size(); ++i) {
        const auto &a = card.content->draws[i], &b = k.had->draws[i];
        paint = a.geometry.hash == b.geometry.hash && std::ranges::equal(a.transform, b.transform);
      }
      const bool moved = k.had && !std::equal(m, m + 16, k.mvp.begin());
      std::copy_n(m, 16, k.mvp.begin());
      k.was = card.content->hash, k.had = card.content;
      ++k.frames, k.content += content, k.paint_only += paint, k.moved += moved, k.paths = double(card.content->draws.size());
      const auto* own = [&]() -> const view3d::PreparedView::Card* {
        for (const auto& x : v.cards) if (x.draw == draw) return &x;
        return nullptr;
      }();
      if (!own) continue;
      std::vector<std::uint8_t> hit(std::size_t(W) * H);
      double curves = 0, mine = 0, opaque = 0;
      for (U gi = own->first_glyph; gi < own->first_glyph + own->glyphs; ++gi) {
        const auto& q = v.glyphs[gi];
        std::set<U> used;
        for (U b = 0; b < q.loc[2]; ++b) {
          const U n = v.words[q.loc[1] + 2 * b], at = v.words[q.loc[1] + 2 * b + 1];
          for (U i = 0; i < n; ++i) used.insert(v.words[q.loc[1] + at + i]);
        }
        curves += double(used.size());
        std::vector<std::array<double, 4>> lines;
        bool behind = false;
        const auto to = [&](double x, double y) -> std::array<double, 2> {
          const double px = q.xf[0] * x + q.xf[2] * y + q.xfe[0], py = q.xf[1] * x + q.xf[3] * y + q.xfe[1];
          const double w = m[3] * px + m[7] * py + m[15];
          if (!(w > 1e-9)) { behind = true; return {0, 0}; }
          return {((m[0] * px + m[4] * py + m[12]) / w * .5 + .5) * W, (.5 - (m[1] * px + m[5] * py + m[13]) / w * .5) * H};
        };
        for (const U cu : used) {
          const float* z = v.curves.data() + 8 * (std::size_t(q.loc[0]) + cu);
          auto last = to(z[0], z[1]);
          for (int i = 1; i <= 4; ++i) {
            const double t = i / 4., u = 1 - t;
            const auto next = to(u * u * z[0] + 2 * u * t * z[2] + t * t * z[4], u * u * z[1] + 2 * u * t * z[3] + t * t * z[5]);
            lines.push_back({last[0], last[1], next[0], next[1]}), last = next;
          }
        }
        if (behind) continue;
        std::vector<std::vector<std::pair<double, int>>> cross(static_cast<std::size_t>(H));
        for (const auto& l : lines) {
          const int dir = l[3] > l[1] ? 1 : -1;
          const double y0 = std::min(l[1], l[3]), y1 = std::max(l[1], l[3]);
          for (int y = std::max(0, int(std::ceil(y0 - .5))); y < H && y + .5 < y1; ++y)
            cross[std::size_t(y)].push_back({l[0] + (y + .5 - l[1]) / (l[3] - l[1]) * (l[2] - l[0]), dir});
        }
        for (int y = 0; y < H; ++y) {
          auto& x = cross[std::size_t(y)];
          std::sort(x.begin(), x.end());
          int wind = 0;
          for (std::size_t i = 0; i + 1 < x.size(); ++i) {
            wind += x[i].second;
            if (q.meta[2] ? !((i + 1) & 1) : !wind) continue;
            for (int c0 = std::max(0, int(std::ceil(x[i].first - .5))); c0 < W && c0 + .5 < x[i + 1].first; ++c0) {
              const auto at = std::size_t(y) * W + c0;
              ++list[at], hit[at] = 1, ++mine, opaque += q.color[3] >= .999f;
            }
          }
        }
      }
      double cover = 0;
      for (std::size_t i = 0; i < hit.size(); ++i) cover += hit[i], distinct[i] = std::uint16_t(distinct[i] + hit[i]);
      constexpr double px = kDown * kDown;
      k.curves = curves, k.covered += cover * px, k.entries += mine * px, k.opaque_entries += opaque * px, k.in_view += cover > 0;
      in_view += cover > 0, cover_px += cover * px, paths += cover > 0 ? double(own->glyphs) : 0;
      if (content && cover > 0) change = true, ++changed_cards, changed_px += cover * px;
    }
    ++frames, change_frames += change;
    for (std::size_t i = 0; i < list.size(); ++i) {
      seen += 1, entries += list[i], layers += distinct[i], any += list[i] > 0, fewer8 += list[i] > 0 && list[i] <= 8, over8 += list[i] > 8, over32 += list[i] > 32, over128 += list[i] > 128;
      most = std::max(most, double(list[i])), most_layers = std::max(most_layers, double(distinct[i]));
    }
  }
  row.add("frames", frames), row.add("cards", double(all.size())), row.add("cards_in_view", in_view / frames), row.add("paths_in_view", paths / frames);
  row.add("entries_a_pixel", entries / seen), row.add("most_entries", most), row.add("cards_a_pixel", layers / seen), row.add("most_cards", most_layers);
  row.add("share_1_to_8", fewer8 / seen), row.add("share_over_8", over8 / seen), row.add("share_over_32", over32 / seen), row.add("share_over_128", over128 / seen);
  row.add("covered_mpx", cover_px / frames / 1e6), row.add("changed_cards_a_frame", changed_cards / frames), row.add("changed_mpx_a_frame", changed_px / frames / 1e6);
  row.add("frames_with_a_change", change_frames / frames);
  row.out << ",\"each\":[";
  bool first = true;
  for (const auto& [c, k] : all) {
    char t[400];
    std::snprintf(t, sizeof t, "%s{\"card\":%u,\"paths\":%g,\"curves\":%g,\"covered_kpx\":%.1f,\"entries_kpx\":%.1f,\"opaque_share\":%.2f,\"content_changes\":%.3f,\"paint_only\":%.3f,\"moves_on_screen\":%.3f}",
                  first ? "" : ",", c, k.paths, k.curves, k.covered / k.frames / 1e3, k.entries / k.frames / 1e3, k.entries ? k.opaque_entries / k.entries : 0,
                  k.content / k.frames, k.paint_only / k.frames, k.moved / k.frames);
    row.out << t, first = false;
  }
  row.out << "]";
}

// Describing alone, as the plan of a video does it for every frame: in blocks on `pool` threads, each block's first
// frame apart from those after it.
void described(const Given& g, const std::shared_ptr<const scene::OpenedScene>& scene, double opened_ms, Row& row) {
  auto device = gpu::trace::TraceDevice::running(gpu::DeviceClass::VulkanCore);
  const loop::EngineJob job = job_of(*device, g, source::SceneWorkers(scene), false, false);
  const auto shutter = eval::Shutter::of(*job.preset->table.settings);
  const U threads = g.pool ? g.pool : 1, block = std::clamp<U>(g.count / (4 * threads), 8, 128);
  std::atomic<U> next{0}, holds{0};
  std::vector<double> firsts(threads), rests(threads);
  std::vector<U> blocks(threads);
  std::vector<std::thread> pool;
  const auto begun = std::chrono::steady_clock::now();
  const auto since = [](auto t) { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count(); };
  for (U t = 0; t < threads; ++t)
    pool.emplace_back([&, t] {
      scene::Worker worker(scene, {.memo_entries = 1024, .memo_bytes = std::size_t(8) << 20});
      ir::Diagnostics diagnostics;
      for (U first; (first = next.fetch_add(block)) < g.count; ++blocks[t])
        for (U i = first; i < std::min(first + block, g.count); ++i) {
          const auto at = std::chrono::steady_clock::now();
          if (i > first && scene->holds_between(g.first + i - 1, g.first + i, shutter)) { ++holds; continue; }
          require(bool(worker.describe(g.first + i, shutter, diagnostics)), "a frame is not described");
          (i == first ? firsts : rests)[t] += since(at);
        }
    });
  for (auto& t : pool) t.join();
  double first = 0, rest = 0, n = 0;
  for (U t = 0; t < threads; ++t) first += firsts[t], rest += rests[t], n += blocks[t];
  row.add("threads", threads), row.add("opened_ms", opened_ms), row.add("wall_ms", since(begun)), row.add("blocks", n), row.add("held", holds.load());
  row.add("a_blocks_first_ms", first / n), row.add("a_later_ms", rest / std::max(1., g.count - n - holds.load())), row.add("firsts_ms", first), row.add("rests_ms", rest);
}

// An encoder's surfaces without the encoder, as source::rate's: each is let go as its frame is committed.
class Stays final : public loop::Sink {
 public:
  Stays(gpu::Device& d, const media::VideoFormat& f, U ring, Deliveries& times) : times_(times) {
    gpu::PlaneDesc plane;
    plane.kind = gpu::SlotKind::Bytes;
    plane.bytes = loop::linear_surface_bytes(f.width, f.height);
    for (U i = 0; i < ring; ++i) {
      auto x = gpu::exportableSurface(d, {plane}, "debris ring");
      require(x.surface != nullptr, "no surface: " + x.what);
      surfaces_.push_back(std::move(x.surface));
    }
  }
  U ring() const override { return U(surfaces_.size()); }
  std::shared_ptr<gpu::Surface> surface(U i) override { return surfaces_.at(i); }
  void onRelease(std::function<void(U)> wake) override { wake_ = std::move(wake); }
  void commit(const loop::Output& o) override {
    times_.tick(), ++done_;
    surfaces_.at(U(o.surface))->released();
    if (wake_) wake_(U(o.surface));
  }
  bool drain() override { return false; }
  U finish() override { return done_; }

 private:
  Deliveries& times_;
  std::vector<std::shared_ptr<gpu::Surface>> surfaces_;
  std::function<void(U)> wake_;
  U done_ = 0;
};

// Every frame described before the clock starts.
class Held final : public loop::JobSource {
 public:
  Held(const std::shared_ptr<loop::JobSource>& from, U count) {
    for (U i = 0; i < count; ++i) {
      frames_.push_back(from->describe(0, i));
      require(frames_.back()->refusal.empty(), frames_.back()->refusal);
    }
  }
  std::shared_ptr<const loop::Described> describe(U, U pos) override { return frames_.at(pos); }

 private:
  std::vector<std::shared_ptr<const loop::Described>> frames_;
};

void drawn(const Given& g, const std::shared_ptr<const scene::OpenedScene>& scene, Row& row) {
  const bool passes = g.mode == "passes";
  gpu::DeviceOptions device_options;
  device_options.submissionTiming = true;
  if (const char* asked = std::getenv("PALLADION_GPU_ADAPTER")) device_options.adapter = asked;
  std::string why;
  auto device = gpu::Device::create(device_options, &why);
  require(device != nullptr, why);
  row.add("adapter", device->facts().adapter);
  auto workers = std::make_shared<source::SceneWorkers>(scene);
  const loop::EngineJob base = job_of(*device, g, *workers, passes, true);

  loop::EngineOptions options;
  options.poolThreads = g.pool;
  if (passes) options.onContext = [](graph::InstanceContext& c) { c.time_each_dispatch = !std::getenv("PASS"), c.time_each_pass = std::getenv("PASS"); };
  source::rate::GpuTimes times(*device);
  times.hook(options);
  std::optional<source::rate::PassTimes> spent;
  if (passes) spent.emplace(*device), spent->hook(options);
  std::uint64_t frame_bytes = 0;
  std::mutex m;
  options.onSubmitted = [&, before = std::move(options.onSubmitted)](gpu::Serial s, const auto& segments) {
    if (before) before(s, segments);
    std::lock_guard l(m);
    frame_bytes = std::max(frame_bytes, device->frameBudget().used());
  };
  source::rate::LoopThreads threads;
  loop::Engine engine(*device, options);
  threads.engine_made(engine.poolThreads());
  const media::VideoFormat format{g.width, g.height, {30, 1}};
  const bool stays = device->facts().backend != gpu::Backend::Metal && g.mode != "dump";  // DeviceSink's surfaces are Vulkan's: elsewhere the host reads them
  const U window = g.window ? g.window : loop::defaultWindow(engine.poolThreads(), 1);
  source::rate::Used used;
  const auto run = [&](U id, U n, bool measured) {
    std::vector<std::int64_t> frames(n);
    std::iota(frames.begin(), frames.end(), std::int64_t(g.first));
    loop::EngineJob job = base;
    job.renderEpoch = ir::blake3(std::span(base.renderEpoch.bytes).subspan(0, 31 - id));  // no product of another job's
    job.spec.id = id, job.spec.window = window;
    job.spec.streams.push_back({n, 0});
    std::shared_ptr<loop::JobSource> from = std::make_shared<source::PackageSource>(
        workers, std::move(frames), base.registry, base.preset, engine.residents(),
        graph::TodayRoots{{stays ? graph::OutputKind::Surface : graph::OutputKind::Rgba8}, false, false, g.two_views}, source::ViewBounds::Whole,
        source::Positions::Frames);
    if (g.mode == "held") from = std::make_shared<Held>(from, n);
    job.source = from;
    Deliveries delivered;
    if (stays) {
      job.sinks.push_back(std::make_shared<Stays>(*device, format, window + 4, delivered));
    } else {
      media::LoopRawSinkOptions raw;
      raw.format = format, raw.deliver = [&](U, std::span<const std::uint8_t> bytes) {
        delivered.tick();
        // Trial (scratch/old-bytes): the pictures themselves, one after another, RGBA, into PLD_DUMP.
        if (measured && g.mode == "dump") {
          static FILE* f = std::fopen(std::getenv("PLD_DUMP"), "wb");
          std::fwrite(bytes.data(), 1, bytes.size(), f), std::fflush(f);
        }
        return true;
      };
      job.sinks.push_back(media::createLoopRawSink(raw, &why));
      require(job.sinks.back() != nullptr, why);
    }
    from.reset();
    const auto records = engine.recordTimes();
    if (measured) used.start(), times.clear();
    if (measured && spent) spent->clear();
    const auto t0 = delivered.begun = Clock::now();
    engine.add(std::move(job));
    const bool ended = engine.wait(id, std::chrono::seconds(900));
    const double wall = ms(Clock::now() - t0);
    if (measured) used.stop();
    if (!ended || !engine.settle(std::chrono::seconds(300))) {
      std::cerr << "the job did not end and settle\n";
      std::_Exit(2);
    }
    require(engine.failure(id) == loop::Failure::None, engine.failureText(id));
    require(!device->errorCount(), "GPU errors");
    if (!measured) return;
    const auto now = engine.recordTimes();
    times.finish();
    row.add("frames", n), row.add("pool", engine.poolThreads()), row.add("window", window);
    require(delivered.at.size() == n, "a frame is missing");
    {
      std::string tenths;
      const std::size_t part = std::max<std::size_t>(1, n / 12);
      for (std::size_t a = 0; a + part < delivered.at.size(); a += part) {
        char t[32];
        std::snprintf(t, sizeof t, "%s%.1f", tenths.empty() ? "" : " ", (delivered.at[a + part] - delivered.at[a]) / double(part));
        tenths += t;
      }
      row.add("twelfths_ms", tenths);
    }
    row.add("frame_ms", delivered.steady()), row.add("first_ms", delivered.at.front()), row.add("whole_ms", wall / n);
    row.add("gpu_busy", double(times.busy()) / 1e6 / wall), row.add("gpu_ms", double(times.busy()) / 1e6 / n);
    row.add("write_ms", double(now.writeNs - records.writeNs) / 1e6 / n), row.add("place_ms", double(now.placeNs - records.placeNs) / 1e6 / n);
    row.add("encode_ms", double(now.encodeNs - records.encodeNs) / 1e6 / n), row.add("units", double(now.units - records.units) / n);
  };
  const U warm = std::min(g.count, std::max(4u, std::min(window, 12u)));
  run(1, warm, false);
  run(2, g.count, true);
  row.add("gpu_frames_mb", double(frame_bytes) / 1e6), row.add("gpu_meshes_mb", double(device->residentBudget().used()) / 1e6);
  row.add("gpu_products_mb", double(device->derivedBudget().used()) / 1e6), row.add("held_mb", held_mb());
  row.out << used.json();
  if (spent) {
    // By node kind and pass: "engine.x#12.pass" gives "engine.x.pass"; mean ms a frame.
    row.out << spent->sums(g.count);
  }
}
}  // namespace

// The debris field as columns: what a copy's place is made of, and its pose at a time.
void table(U count, U steps, Row& row) {
  std::vector<std::vector<float>> column(13, std::vector<float>(count));  // place, way, axis, size, phase, rate, spare
  for (U c = 0; c < column.size(); ++c)
    for (U i = 0; i < count; ++i) column[c][i] = float((i * 2654435761u + c * 40503u) % 10007) / 10007.f + .01f;
  std::vector<float> out(std::size_t(count) * steps * 12);
  const auto place = [&](double t, U step, U from, U to) {
    for (U i = from; i < to; ++i) {
      const auto at = [&](U c) { return column[c][i]; };
      const float a = at(10) + at(11) * float(t), s = std::sin(a), c = std::cos(a), d = 1 - c, size = at(9);
      const float x = at(6), y = at(7), z = at(8), swing = std::sin(at(11) * float(t) * .5f + at(10));
      const float m[12] = {size * (x * x * d + c), size * (x * y * d - z * s), size * (x * z * d + y * s), at(0) + at(3) * swing,
                           size * (x * y * d + z * s), size * (y * y * d + c), size * (y * z * d - x * s), at(1) + at(4) * swing,
                           size * (x * z * d - y * s), size * (y * z * d + x * s), size * (z * z * d + c), at(2) + at(5) * swing};
      std::copy_n(m, 12, out.data() + (std::size_t(step) * count + i) * 12);
    }
  };
  const auto timed = [&](U threads) {
    std::vector<double> took;
    for (U frame = 0; frame < 30; ++frame) {
      const auto from = Clock::now();
      std::vector<std::thread> pool;
      const auto part = [&](U k) {
        for (U s = 0; s < steps; ++s) place((frame + s / 16.) / 30., s, U(std::uint64_t(count) * k / threads), U(std::uint64_t(count) * (k + 1) / threads));
      };
      for (U k = 1; k < threads; ++k) pool.emplace_back(part, k);
      part(0);
      for (auto& t : pool) t.join();
      took.push_back(ms(Clock::now() - from));
    }
    return median(took);
  };
  row.add("count", double(count)), row.add("ms_1", timed(1)), row.add("wall_ms_all", timed(std::thread::hardware_concurrency()));
  row.add("mb", double(out.size() * sizeof(float)) / 1e6), row.add("columns_mb", double(count) * 12 * 4 / 1e6);
  float sum = 0;
  for (std::size_t i = 0; i < out.size(); i += 997) sum += out[i];
  row.add("sum", sum);
}

int main(int argc, char** argv) try {
  if (argc == 4 && std::string(argv[1]) == "table") {
    Row row;
    table(U(std::stoul(argv[2])), U(std::stoul(argv[3])), row);
    row.print();
    return 0;
  }
  require(argc == 8 || argc == 10, "usage: pld-frame-stages cpu|rate|held|passes|cards PACKAGE FIRST COUNT WIDTH HEIGHT 1|8|8v [POOL WINDOW]");
  const auto number = [](const char* s) { return U(std::stoul(s)); };
  const std::string steps = argv[7];
  Given g{argv[1], argv[2], number(argv[3]), number(argv[4]), number(argv[5]), number(argv[6]), number(argv[7]), steps.ends_with('v')};
  if (argc == 10) g.pool = number(argv[8]), g.window = number(argv[9]);
  require(g.mode == "cpu" || g.mode == "rate" || g.mode == "held" || g.mode == "passes" || g.mode == "cards" || g.mode == "plan" || g.mode == "dump" || g.mode == "curves", "no mode " + g.mode);
  Row row;
  row.add("mode", g.mode), row.add("steps", steps), row.add("width", g.width);
  ir::Diagnostics diagnostics;
  const auto t0 = Clock::now();
  const auto scene = scene::OpenedScene::open_file(g.package, diagnostics);
  const double open_ms = ms(Clock::now() - t0);
  for (const auto& item : diagnostics.items()) std::cerr << item.to_json() << '\n';
  require(scene && !diagnostics.has_errors() && g.first + g.count < scene->duration(), "no such package or frames");
  if (g.mode == "cpu") cpu(g, scene, open_ms, row);
  else if (g.mode == "curves") { curves(g, scene); return 0; }
  else if (g.mode == "cards") cards(g, scene, row);
  else if (g.mode == "plan") described(g, scene, open_ms, row);
  else drawn(g, scene, row);
  row.print();
  return 0;
} catch (const std::exception& e) {
  std::cerr << "pld-frame-stages: " << e.what() << '\n';
  return 1;
}
