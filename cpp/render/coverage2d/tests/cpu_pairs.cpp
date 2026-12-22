// What P costs on real videos, and how much of it lies in tiles the
// frame before already holds. "check" compares both frames of every pair
// with F and reports no time. "cost" requires a booked, locked, quiet host.
// "loop" is cost on one scene without its guard: for direction, not a result.
#include "cpu_quiet.h"

#include <sstream>

#include "palladion/eval/scene.h"
#include "palladion/render/coverage2d/oracle.h"
#include "palladion/scene/frame_program.h"
#include "stroke_lists.h"

namespace {
using namespace palladion;
using namespace render::coverage2d;
using namespace quiet;
namespace t0 = render::tier0;
constexpr int kWidth = 1920, kHeight = 1080;

// (i-1, i), i the median and the 90th percentile (nearest rank) of the
// frames that differ from the one before, by segments x tiles after the
// opaque cut; counted at c92665a63. illustration has only the median.
struct Pair {
  const char* scene;
  int frame;
  const char* rank;
};
constexpr Pair kPairs[] = {
    {"linearity_native", 1203, "median"}, {"linearity_native", 2163, "p90"},   {"recap_native", 604, "median"},
    {"recap_native", 899, "p90"},         {"projectile_native", 1474, "median"}, {"projectile_native", 2628, "p90"},
    {"illustration", 173, "median"}};

void measure(const std::string& dir, const Pair& pair, int laps, bool guarded, std::ostream& out) {
  ir::Diagnostics diag;
  const auto opened = scene::OpenedScene::open_file(dir + "/" + pair.scene + ".pldn", diag);
  require(opened != nullptr, "cannot open the package");
  scene::Worker worker(opened);
  const CpuResources resources = [&](const ir::Hash& h) { return opened->evaluator().resource(h).value(); };
  const auto before = worker.describe(pair.frame - 1, {1}, diag), now = worker.describe(pair.frame, {1}, diag);
  require(before && now && !diag.has_errors() && now->overlay.size() == 1, "cannot describe the frames");

  const bool timed = laps > 0;
  t0::ThreadPool pool(guarded ? int(std::thread::hardware_concurrency()) : 4);
  Model oracle(pool);
  // As in a run of frames, the frame before has left its strokes' outlines
  // behind; `fresh` has no store and expands every stroke.
  auto store = std::make_shared<OutlineStore>();
  CpuExecutor exec(1, store), fresh;
  size_t outline_points = 0;
  // From N1 through the snapshot and the display list: independent of P,
  // but for the one definition of a stroke's outline and of the last map.
  auto expected = [&](const std::shared_ptr<const scene::FrameDescription>& f) {
    t0::OverlayLists lists;
    testing::tier0_lists(*f, kWidth, kHeight, resources, .05f, lists);
    std::vector<std::vector<LastMap>> maps;
    outline_points = testing::n5_lists(*f, kWidth, kHeight, resources, .05f, lists, maps);
    Output ref;
    oracle.render(lists.steps.at(0), ref, {}, .05f, maps.at(0));
    for (auto [keys, by] : {std::pair{Keys::Write, &exec}, {Keys::Skip, &exec}, {Keys::Write, &fresh}}) {
      CpuFrame frame(f, kWidth, kHeight, resources, .05f, keys);
      const auto& step = frame.sizes(0, *by);
      const bool keyed = keys == Keys::Write;
      require(step.keyed() == keyed && step.view().index.size() == ref.index.size(), "wrong mode or tile count");
      for (size_t t = 0; t < ref.index.size(); ++t)
        require(step.view().index[t].key == (keyed ? ref.index[t].key : Key{}) &&
                canonical(step.view().tile(t)) == canonical(ref.view().tile(t)), "P differs from F");
      const auto y = step.finish();
      require(y.pixels == ref.pixels && y.entity == ref.entity, "P's pixels differ from F's");
    }
    return ref.index;
  };
  const auto held = expected(before), index = expected(now);

  size_t draws = 0, clear = 0, strokes = 0, busy_tiles = 0, same = 0;
  bool whole = true;
  for (const auto* d : now->overlay[0]->draws) {
    ++draws;
    if (d->color[3] * d->opacity == 0) ++clear;
    else strokes += d->stroke.has_value();
  }
  for (size_t t = 0; t < index.size(); ++t) {
    const bool hit = held[t].key == index[t].key;
    whole &= hit;
    busy_tiles += index[t].length != 0;
    same += hit && index[t].length;
  }
  auto label = [&]() -> std::ostream& {
    return out << "pair=" << pair.scene << " frame=" << pair.frame << " rank=" << pair.rank;
  };
  label() << " exact=1 draws=" << draws << " clear=" << clear << " strokes=" << strokes << " outline_points=" << outline_points << " tiles=" << index.size()
          << " busy=" << busy_tiles << " same_key=" << same << " whole_frame_same=" << whole << '\n';

  Guard guard;
  if (guarded) guard.begin();
  for (int lap = 0; lap < std::max(laps, 1); ++lap) {  // check runs the same code, and reports no time
    // The worker, and the store if it has one, come from the frame before.
    auto build = [&](Keys keys, bool keep, CpuProfile* profile, auto&& read, std::shared_ptr<CpuReuse> reuse = nullptr) {
      CpuExecutor by(1, keep ? std::make_shared<OutlineStore>() : nullptr);
      // Twice, so that reuse has seen every draw of it in two steps.
      for (int i = 0; i < (reuse ? 2 : 1); ++i) {
        CpuFrame last(before, kWidth, kHeight, resources, .05f, keys, reuse);
        last.sizes(0, by);
      }
      CpuFrame frame(now, kWidth, kHeight, resources, .05f, keys, reuse);
      const auto start = Clock::now();
      const auto& step = frame.sizes(0, by, profile);
      const auto ns = elapsed(start);
      read(step);
      return ns;
    };
    // kept outlines with keys, the same without keys, no store with keys,
    // and the first with what the frame before holds taken over
    uint64_t ns[4];
    size_t held_draws = 0;
    for (int i = 0; i < 4; ++i) {
      const int arm = (lap + i) % 4;
      ns[arm] = build(arm == 1 ? Keys::Skip : Keys::Write, arm != 2, nullptr, [&](const CpuStep& step) {
        require(step.reused() == (arm == 3 ? same : 0), "wrong number of reused tiles");
        held_draws += step.reused_draws();
      }, arm == 3 ? std::make_shared<CpuReuse>() : nullptr);
    }
    CpuProfile p, f;
    uint64_t all = 0, hit = 0;
    build(Keys::Write, true, &p, [&](const CpuStep& step) {
      for (size_t t = 0; t < index.size(); ++t) {
        require(step.view().index[t].key == index[t].key, "P key mismatch");
        all += p.tile_ns[t];
        if (held[t].key == index[t].key) hit += p.tile_ns[t];
      }
    });
    build(Keys::Write, false, &f, [](auto&) {});
    require(all > 0 && hit <= all && (!whole || hit == all), "bad tile times");
    require(p.strokes == f.strokes && f.outlines_built == f.strokes && f.strokes <= strokes, "wrong stroke count");
    if (lap == 0) label() << " expanded_strokes=" << p.strokes << " outlines_built=" << p.outlines_built << " held_draws=" << held_draws << '\n';
    if (!timed) continue;
    label() << " lap=" << lap << " sizes_ns=" << ns[0] << " keyless_ns=" << ns[1] << " no_store_ns=" << ns[2] << " reuse_ns=" << ns[3]
            << " geometry_ns=" << p.geometry_ns << " no_store_geometry_ns=" << f.geometry_ns << " lists_ns=" << p.lists_ns
            << " tiles_ns=" << p.tiles_ns << " pack_ns=" << p.pack_ns << " key_replay_ns=" << p.key_replay_ns
            << " tile_sum_ns=" << all << " same_key_tile_ns=" << hit << '\n';
  }
  if (guarded) guard.check();
}
}  // namespace

int main(int argc, char** argv) try {
  const std::string mode = argc > 2 ? argv[1] : "";
  const bool timed = mode == "cost", loop = mode == "loop";
  require((argc == 3 && (timed || mode == "check")) || (argc == 5 && loop),
          "usage: check|cost PACKAGES, or loop PACKAGES SCENE LAPS");
  std::ostringstream report;  // nothing is printed from a refused run
  if (timed) report << "load_start=" << preflight() << '\n';
  for (const auto& pair : kPairs)
    if (!loop || std::string(argv[3]) == pair.scene)
      measure(argv[2], pair, timed ? 15 : loop ? std::max(std::atoi(argv[4]), 1) : 0, timed, report);
  if (timed) report << "load_end=" << load() << '\n';
  std::cout << report.str();
} catch (const std::exception& e) {
  std::cerr << "n5-pairs: " << e.what() << '\n';
  return 1;
}
