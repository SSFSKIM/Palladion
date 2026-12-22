// Tile reuse over whole scenes, on every frame whose overlay changes, taken
// in order by WORKERS threads as the loop's CPU stage does. Each frame is
// also drawn in full, and the two must be the same bytes. Modes:
//   copy   reuse as shipped, against drawing without keys; CPU time of both
//   evict  the kept step is dropped before every fifth frame, which then
//          copies nothing (certain only with one worker)
//   check  every reused tile is drawn as well and compared
// The last two also hold the node's streams of each frame to a plain walk of
// its records.
// The time is a thread's own CPU time, for direction and not as a result.
#include <atomic>
#include <cstdlib>
#include <ctime>
#include <iostream>
#include <thread>

#include "palladion/eval/scene.h"
#include "palladion/render/coverage2d/cpu.h"
#include "palladion/scene/frame_program.h"
#include "streams_check.h"

namespace {
using namespace palladion;
using namespace render::coverage2d;

void require(bool ok, const char* what) {
  if (!ok) throw std::runtime_error(what);
}

uint64_t cpu_ns() {
  timespec t;
  clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
  return uint64_t(t.tv_sec) * 1'000'000'000 + uint64_t(t.tv_nsec);
}

struct Sum {
  uint64_t with = 0, without = 0, bytes = 0, most = 0, tiles = 0, copied = 0, held = 0, lists = 0;
};

void measure(const std::string& file, const std::string& mode, int w, int h, int workers) {
  ir::Diagnostics diag;
  const auto opened = scene::OpenedScene::open_file(file, diag);
  require(opened != nullptr, "cannot open the package");
  std::vector<int64_t> changed;
  {
    scene::Worker worker(opened);
    ir::Hash last{};
    for (int64_t i = 0, end = std::max<int64_t>(opened->duration(), 1); i < end; ++i) {
      const auto f = worker.describe(i, {1}, diag);
      require(f && !diag.has_errors(), "cannot describe a frame");
      if (!changed.empty() && last == f->overlay.at(0)->hash) continue;
      last = f->overlay[0]->hash;
      changed.push_back(i);
    }
  }
  const auto reuse = std::make_shared<CpuReuse>(mode == "check" ? CpuReuse::Mode::Check : CpuReuse::Mode::Copy);
  const auto kept = std::make_shared<OutlineStore>(), other = std::make_shared<OutlineStore>();
  std::atomic<size_t> next{0};
  std::vector<Sum> sums(size_t(workers), Sum{});
  std::vector<std::string> errors(sums.size());
  std::vector<std::thread> team;
  for (size_t id = 0; id < sums.size(); ++id)
    team.emplace_back([&, id] {
      try {
        ir::Diagnostics own;
        scene::Worker worker(opened);
        const CpuResources resources = [&](const ir::Hash& hash) { return opened->evaluator().resource(hash).value(); };
        CpuExecutor a(1, kept), b(1, other);
        auto& sum = sums[id];
        for (size_t i; (i = next++) < changed.size();) {
          const auto f = worker.describe(changed[i], {1}, own);
          require(f && !own.has_errors(), "cannot describe a frame");
          const bool evict = mode == "evict" && i % 5 == 0;
          CpuFrame with(f, w, h, resources, .05f, Keys::Write, reuse);
          CpuFrame without(f, w, h, resources, .05f, mode == "copy" ? Keys::Skip : Keys::Write);
          const auto time = [&](CpuFrame& frame, CpuExecutor& by) {
            const auto start = cpu_ns();
            frame.sizes(0, by);
            return cpu_ns() - start;
          };
          if (evict) reuse->clear();
          if (evict || i % 2) sum.with += time(with, a), sum.without += time(without, b);
          else sum.without += time(without, b), sum.with += time(with, a);
          const auto &x = with.prepared(0), &y = without.prepared(0);
          require(std::ranges::equal(x.view().words, y.view().words), "reuse changed the records");
          require(std::ranges::equal(x.view().index, y.view().index, [&](const Index& p, const Index& q) {
            return p.offset == q.offset && p.length == q.length && (!y.keyed() || p.key == q.key);
          }), "reuse changed the directory");
          require(!evict || workers > 1 || x.reused() == 0, "a dropped step was used");
          const auto began = cpu_ns();
          const auto lists = tile_lists(x);
          sum.lists += cpu_ns() - began;
          if (mode != "copy") testing::check_streams(x);
          const auto n = x.bytes();
          const uint64_t bytes = n.index + n.words + n.paint;
          sum.bytes += bytes, sum.most = std::max(sum.most, bytes), sum.copied += x.reused(), sum.held += x.reused_draws();
          for (const auto& ix : x.view().index) sum.tiles += ix.length != 0;
        }
      } catch (const std::exception& e) {
        errors[id] = e.what();
        next = changed.size();
      }
    });
  for (auto& t : team) t.join();
  for (const auto& e : errors) require(e.empty(), e.c_str());
  Sum all;
  for (const auto& s : sums)
    all.with += s.with, all.without += s.without, all.bytes += s.bytes, all.most = std::max(all.most, s.most), all.tiles += s.tiles, all.copied += s.copied, all.held += s.held, all.lists += s.lists;
  require(changed.size() < 2 || all.copied > 0, "nothing was reused");
  std::cout << "scene=" << file << " mode=" << mode << " height=" << h << " workers=" << workers << " changed_frames=" << changed.size()
            << " tiles=" << all.tiles << " copied=" << all.copied << " held_draws=" << all.held << " kept_bytes=" << reuse->bytes() << " with_ns=" << all.with / changed.size()
            << " without_ns=" << all.without / changed.size() << " lists_ns=" << all.lists / changed.size() << " mean_bytes=" << all.bytes / changed.size()
            << " most_bytes=" << all.most << " same_bytes=1" << std::endl;
}
}  // namespace

int main(int argc, char** argv) try {
  require(argc >= 5, "usage: copy|evict|check HEIGHT WORKERS PACKAGE...");
  const std::string mode = argv[1];
  const int h = std::atoi(argv[2]), workers = std::atoi(argv[3]);
  require((mode == "copy" || mode == "evict" || mode == "check") && h > 0 && workers > 0, "a mode, a positive height and worker count");
  for (int i = 4; i < argc; ++i) measure(argv[i], mode, h * 16 / 9, h, workers);
} catch (const std::exception& e) {
  std::cerr << "n5-reuse: " << e.what() << '\n';
  return 1;
}
