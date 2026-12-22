// Tile reuse over whole scenes, on every frame whose overlay changes, taken
// in order by WORKERS threads as the loop's CPU stage does. Each frame is
// also drawn in full, and the two must be the same bytes. Modes:
//   copy   reuse as shipped, against drawing without keys; CPU time of both
//   evict  the kept step is dropped before every fifth frame, which then
//          copies nothing (certain only with one worker)
//   check  every reused tile is drawn as well and compared
//   front  the front passes' input (bin.h) instead, laid out and copied out
//          with paths kept across frames, against laying them out afresh;
//          the time of the first, and a digest of what was laid out, which a
//          change that is only faster keeps
//   choice what the group's choice between its members goes by (node.h): a
//          line a frame, "frame points records_ns front_ns count_ns
//          describe_ns rows_from_tiles_ns rows_from_draws_ns", in order
//   reopen the front passes' input of the scene's fullest frame after an edit:
//          with nothing kept, and in the package opened again beside what
//          the frame ten before it left
// The two before it also hold the node's streams of each frame to a plain walk of
// its records.
// The time is a thread's own CPU time, for direction and not as a result.
#include <array>
#include <atomic>
#include <bit>
#include <cstdlib>
#include <ctime>
#include <iostream>
#include <thread>

#include "palladion/eval/scene.h"
#include "palladion/render/coverage2d/bin.h"
#include "palladion/render/coverage2d/rows.h"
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
  uint64_t refused = 0, with = 0, without = 0, bytes = 0, most = 0, tiles = 0, copied = 0, held = 0, lists = 0, digest = 0;
};

void measure(const std::string& file, const std::string& mode, int w, int h, int workers) {
  ir::Diagnostics diag;
  const auto opened = scene::OpenedScene::open_file(file, diag);
  require(opened != nullptr, "cannot open the package");
  if (mode == "reopen") {
    const auto again = scene::OpenedScene::open_file(file, diag);
    require(again != nullptr, "cannot open the package");
    const auto lay_out = [&](const std::shared_ptr<const scene::OpenedScene>& in, int64_t frame, OutlineStore& outlines, bin::PathStore& paths) {
      scene::Worker worker(in);
      const auto f = worker.describe(frame, 1, diag);
      require(f && !diag.has_errors(), "cannot describe a frame");
      const CpuResources resources = [&](const ir::Hash& hash) { return in->evaluator().resource(hash).value(); };
      const auto start = cpu_ns();
      const auto u = bin::build(*f, 0, w, h, outlines, resources, .05f, &paths);
      std::vector<uint32_t> words(size_t(u.path_words) + 1);
      write_paths(u, std::as_writable_bytes(std::span(words)));
      return std::pair{cpu_ns() - start, words};
    };
    int64_t fullest = 0;
    uint64_t most = 0;
    scene::Worker worker(opened);
    for (int64_t i = 0; i < opened->duration(); i += 10) {
      const auto f = worker.describe(i, 1, diag);
      const auto points = bin::drawn_points(*f, 0, [&](const ir::Hash& hash) { return opened->evaluator().resource(hash).value(); });
      if (points > most) most = points, fullest = i;
    }
    std::vector<uint64_t> fresh, warm;
    for (int k = 0; k < 9; ++k) {
      OutlineStore none, outlines;
      bin::PathStore empty, paths;
      const auto a = lay_out(again, fullest, none, empty);
      lay_out(opened, std::max<int64_t>(fullest - 10, 0), outlines, paths);
      const auto b = lay_out(again, fullest, outlines, paths);
      require(a.second == b.second, "what was kept changed the input");
      fresh.push_back(a.first), warm.push_back(b.first);
    }
    std::ranges::sort(fresh), std::ranges::sort(warm);
    std::cout << "scene=" << file << " mode=reopen height=" << h << " frame=" << fullest << " points=" << most
              << " fresh_ns=" << fresh[4] << " kept_ns=" << warm[4] << '\n';
    return;
  }
  std::vector<int64_t> changed;
  {
    scene::Worker worker(opened);
    ir::Hash last{};
    for (int64_t i = 0, end = std::max<int64_t>(opened->duration(), 1); i < end; ++i) {
      const auto f = worker.describe(i, 1, diag);
      require(f && !diag.has_errors(), "cannot describe a frame");
      if (!changed.empty() && last == f->overlay.at(0)->hash) continue;
      last = f->overlay[0]->hash;
      changed.push_back(i);
    }
  }
  const auto reuse = std::make_shared<CpuReuse>(mode == "check" ? CpuReuse::Mode::Check : CpuReuse::Mode::Copy);
  const auto kept = std::make_shared<OutlineStore>(), other = std::make_shared<OutlineStore>();
  const auto paths = std::make_shared<bin::PathStore>();
  std::atomic<size_t> next{0};
  std::vector<Sum> sums(size_t(workers), Sum{});
  std::vector<std::array<uint64_t, 7>> lines(mode == "choice" ? changed.size() : 0);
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
        std::vector<uint32_t> words;
        for (size_t i; (i = next++) < changed.size();) {
          const auto began_at = cpu_ns();
          const auto f = worker.describe(changed[i], 1, own);
          const auto described = cpu_ns() - began_at;
          require(f && !own.has_errors(), "cannot describe a frame");
          if (mode == "front") {
            const auto start = cpu_ns();
            const auto u = bin::build(*f, 0, w, h, *kept, resources, .05f, paths.get());
            words.resize(size_t(u.path_words) + 1);
            write_paths(u, std::as_writable_bytes(std::span(words)));
            const auto took = cpu_ns() - start;
            sum.with += took, sum.most = std::max(sum.most, took), sum.bytes += 4ull * u.path_words, sum.refused += !u, sum.held += 4ull * u.bounds.work_words;
            uint64_t bits = 0xcbf29ce484222325u;
            words.back() = 0;
            for (uint32_t v : words) bits = (bits ^ v) * 0x100000001b3u;
            for (const auto& d : u.draws)
              for (uint32_t v : std::bit_cast<std::array<uint32_t, sizeof d / 4>>(d)) bits = (bits ^ v) * 0x100000001b3u;
            sum.digest ^= bits * (2 * i + 1);
            if (i % 16) continue;
            const auto v = bin::build(*f, 0, w, h, *other, resources, .05f, nullptr, false);
            std::vector<uint32_t> fresh(size_t(v.path_words) + 1);
            write_paths(v, std::as_writable_bytes(std::span(fresh)));
            fresh.back() = 0;
            require(u.refusal == v.refusal && u.draws.size() == v.draws.size() && words == fresh,
                    "a kept path changed the input");
            continue;
          }
          if (mode == "choice") {
            const auto time = [](auto&& work) {
              const auto start = cpu_ns();
              work();
              return cpu_ns() - start;
            };
            uint64_t points = 0;
            const auto counted = time([&] { points = bin::drawn_points(*f, 0, resources); });
            const auto front = time([&] {
              const auto u = bin::build(*f, 0, w, h, *kept, resources, .05f, paths.get());
              words.resize(size_t(u.path_words) + 1);
              write_paths(u, std::as_writable_bytes(std::span(words)));
            });
            CpuFrame records(f, w, h, resources, .05f, Keys::Write, reuse);
            const auto drawn = time([&] { tile_lists(records.sizes(0, a)); });
            const auto& step = records.prepared(0);
            const auto lists = tile_lists(step);
            const auto by_tiles = time([&] { row_hashes(lists, step, {}); });
            const auto by_draws = time([&] { row_hashes(*f, 0, w, h, resources, {}); });
            lines[i] = {points, drawn, front, counted, described, by_tiles, by_draws};
            continue;
          }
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
  if (mode == "choice") {
    std::cout << "scene=" << file << " mode=choice height=" << h << '\n';
    for (size_t i = 0; i < lines.size(); ++i)
      std::cout << changed[i] << ' ' << lines[i][0] << ' ' << lines[i][1] << ' ' << lines[i][2] << ' ' << lines[i][3] << ' ' << lines[i][4] << ' ' << lines[i][5] << ' ' << lines[i][6] << '\n';
    return;
  }
  Sum all;
  for (const auto& s : sums)
    all.with += s.with, all.without += s.without, all.bytes += s.bytes, all.most = std::max(all.most, s.most), all.tiles += s.tiles, all.copied += s.copied, all.held += s.held, all.lists += s.lists, all.refused += s.refused, all.digest ^= s.digest;
  if (mode == "front") {
    std::cout << "scene=" << file << " mode=front height=" << h << " workers=" << workers << " changed_frames=" << changed.size()
              << " refused=" << all.refused << " build_ns=" << all.with / changed.size() << " most_ns=" << all.most
              << " mean_work_bytes=" << all.held / changed.size() << " mean_path_bytes=" << all.bytes / changed.size() << " kept_bytes=" << paths->bytes()
              << " input=" << std::hex << all.digest << std::dec << std::endl;
    return;
  }
  require(changed.size() < 2 || all.copied > 0, "nothing was reused");
  std::cout << "scene=" << file << " mode=" << mode << " height=" << h << " workers=" << workers << " changed_frames=" << changed.size()
            << " tiles=" << all.tiles << " copied=" << all.copied << " held_draws=" << all.held << " kept_bytes=" << reuse->bytes() << " with_ns=" << all.with / changed.size()
            << " without_ns=" << all.without / changed.size() << " lists_ns=" << all.lists / changed.size() << " mean_bytes=" << all.bytes / changed.size()
            << " most_bytes=" << all.most << " same_bytes=1" << std::endl;
}
}  // namespace

int main(int argc, char** argv) try {
  require(argc >= 5, "usage: copy|evict|check|front|choice|reopen HEIGHT WORKERS PACKAGE...");
  const std::string mode = argv[1];
  const int h = std::atoi(argv[2]), workers = std::atoi(argv[3]);
  require((mode == "copy" || mode == "evict" || mode == "check" || mode == "front" || mode == "choice" || mode == "reopen") && h > 0 && workers > 0, "a mode, a positive height and worker count");
  for (int i = 4; i < argc; ++i) measure(argv[i], mode, h * 16 / 9, h, workers);
} catch (const std::exception& e) {
  std::cerr << "n5-reuse: " << e.what() << '\n';
  return 1;
}
