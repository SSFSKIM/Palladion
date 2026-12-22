// What P costs on real videos, and how much of it lies in tiles the
// frame before already holds. "check" compares both frames of every pair
// with F and reports no time. "cost" requires a booked, locked, quiet host.
#include "cpu_quiet.h"

#include <flatbuffers/flatbuffers.h>

#include <sstream>

#include "palladion/eval/scene.h"
#include "palladion/render/coverage2d/cpu.h"
#include "palladion/render/coverage2d/oracle.h"
#include "palladion/render/tier0/overlay.h"
#include "palladion/scene/bridge.h"
#include "palladion/scene/frame_program.h"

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

void measure(const std::string& dir, const Pair& pair, bool timed, std::ostream& out) {
  ir::Diagnostics diag;
  const auto opened = scene::OpenedScene::open_file(dir + "/" + pair.scene + ".pldn", diag);
  require(opened != nullptr, "cannot open the package");
  scene::Worker worker(opened);
  const CpuResources resources = [&](const ir::Hash& h) { return opened->evaluator().resource(h).value(); };
  const auto before = worker.describe(pair.frame - 1, 1, diag), now = worker.describe(pair.frame, 1, diag);
  require(before && now && !diag.has_errors() && now->overlay.size() == 1, "cannot describe the frames");

  t0::ThreadPool pool(timed ? int(std::thread::hardware_concurrency()) : 4);
  Model oracle(pool);
  CpuExecutor exec;
  // From N1 through the snapshot and the display list: independent of P.
  auto expected = [&](const std::shared_ptr<const scene::FrameDescription>& f) {
    const auto bytes = scene::to_snapshot(*f);
    t0::OverlayLists lists;
    t0::overlay_lists(*flatbuffers::GetRoot<schema::FrameSnapshot>(bytes.data()), kWidth, kHeight, [&](const schema::Hash256& h) {
      ir::Hash hash;
      std::copy_n(h.bytes()->data(), hash.bytes.size(), hash.bytes.data());
      return resources(hash);
    }, .05f, lists);
    Output ref;
    oracle.render(lists.steps.at(0), ref);
    for (Keys keys : {Keys::Write, Keys::Skip}) {
      CpuFrame frame(f, kWidth, kHeight, resources, .05f, keys);
      const auto& step = frame.sizes(0, exec);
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
  label() << " exact=1 draws=" << draws << " clear=" << clear << " strokes=" << strokes << " tiles=" << index.size()
          << " busy=" << busy_tiles << " same_key=" << same << " whole_frame_same=" << whole << '\n';

  Guard guard;
  if (timed) guard.begin();
  for (int lap = 0; lap < (timed ? 15 : 1); ++lap) {  // check runs the same code, and reports no time
    // The worker comes from the frame before, as in a run of frames.
    auto build = [&](Keys keys, CpuProfile* profile, auto&& read) {
      CpuFrame last(before, kWidth, kHeight, resources, .05f, keys);
      last.sizes(0, exec);
      CpuFrame frame(now, kWidth, kHeight, resources, .05f, keys);
      const auto start = Clock::now();
      const auto& step = frame.sizes(0, exec, profile);
      const auto ns = elapsed(start);
      read(step);
      return ns;
    };
    uint64_t ns[2];
    for (int arm : {lap % 2, 1 - lap % 2}) ns[arm] = build(arm ? Keys::Skip : Keys::Write, nullptr, [](auto&) {});
    CpuProfile p;
    uint64_t all = 0, hit = 0;
    build(Keys::Write, &p, [&](const CpuStep& step) {
      for (size_t t = 0; t < index.size(); ++t) {
        require(step.view().index[t].key == index[t].key, "P key mismatch");
        all += p.tile_ns[t];
        if (held[t].key == index[t].key) hit += p.tile_ns[t];
      }
    });
    require(all > 0 && hit <= all && (!whole || hit == all), "bad tile times");
    if (!timed) continue;
    label() << " lap=" << lap << " sizes_ns=" << ns[0] << " keyless_ns=" << ns[1] << " geometry_ns=" << p.geometry_ns
            << " lists_ns=" << p.lists_ns << " tiles_ns=" << p.tiles_ns << " pack_ns=" << p.pack_ns
            << " key_replay_ns=" << p.key_replay_ns << " tile_sum_ns=" << all << " same_key_tile_ns=" << hit << '\n';
  }
  if (timed) guard.check();
}
}  // namespace

int main(int argc, char** argv) try {
  require(argc == 3, "usage: check|cost PACKAGES");
  const bool timed = std::string(argv[1]) == "cost";
  require(timed || std::string(argv[1]) == "check", "unknown mode");
  std::ostringstream report;  // nothing is printed from a refused run
  if (timed) report << "load_start=" << preflight() << '\n';
  for (const auto& pair : kPairs) measure(argv[2], pair, timed, report);
  if (timed) report << "load_end=" << load() << '\n';
  std::cout << report.str();
} catch (const std::exception& e) {
  std::cerr << "n5-pairs: " << e.what() << '\n';
  return 1;
}
