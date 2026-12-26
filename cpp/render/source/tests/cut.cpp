// The first frame after a cut to a picture with blurs: how long it waits for them, and how many of the loop's threads
// make them. The engine and its pipelines are warm, and nothing of the picture is known. Two arms in turn: the blurred
// pictures in resident memory, as the source keeps them, and all of them made and uploaded with the frame.
//   pld-source-cut LAPS HEIGHT FILE.wire...
// Then a job of all the files as shots of one frame each, whose frames are in line from the start as a master's are: by
// shot, when it is delivered, and when its pictures' first write starts and the last ends.
// A line a file and arm, medians in ms: the first frame and the same again once all is there; the ranges written, their MB,
// the threads that wrote, from the first write's start to the last one's end, and all writes' times together.
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <iostream>
#include <mutex>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "../../coverage2d/tests/wire_file.h"
#include "palladion/ir/container.h"
#include "palladion/media/loop_sinks.h"
#include "palladion/render/loop/engine.h"
#include "palladion/render/source/package.h"
#include "palladion/render/source/setup.h"

namespace {
using namespace palladion;
using namespace palladion::render;
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

void require(bool ok, const std::string& message) {
  if (!ok) throw std::runtime_error(message);
}

struct Write {
  Clock::time_point from, to;
  std::thread::id by;
  size_t bytes;
};
struct Log {
  std::mutex m;
  std::vector<Write> writes;
};
class Watched final : public loop::ResidentLoader {
 public:
  Watched(std::shared_ptr<const loop::ResidentLoader> of, std::shared_ptr<Log> log) : of_(std::move(of)), log_(std::move(log)) {}
  loop::ResidentLayout measure(const ir::Hash& h) const override { return of_->measure(h); }
  void write(const ir::Hash& h, const loop::ResidentLayout& l, std::span<std::byte> to) const override {
    const auto from = Clock::now();
    of_->write(h, l, to);
    std::lock_guard lock(log_->m);
    log_->writes.push_back({from, Clock::now(), std::this_thread::get_id(), to.size()});
  }

 private:
  std::shared_ptr<const loop::ResidentLoader> of_;
  std::shared_ptr<Log> log_;
};
class Store final : public loop::ResidentStore {
 public:
  Store(std::shared_ptr<loop::ResidentStore> of, bool keep) : of_(std::move(of)), keep_(keep) {}
  std::shared_ptr<const loop::ResidentSet> request(std::span<const loop::ResidentRequest> all) override {
    if (!keep_) return nullptr;
    std::vector<loop::ResidentRequest> own(all.begin(), all.end());
    for (auto& r : own) r.loader = std::make_shared<Watched>(r.loader, log);
    return of_->request(own);
  }
  std::uint64_t sampler(const gpu::SamplerDesc& s) const override { return of_->sampler(s); }
  std::shared_ptr<const loop::ResidentSet> join(std::span<const std::shared_ptr<const loop::ResidentSet>> parts) override { return of_->join(parts); }
  std::uint64_t limit() const override { return of_->limit(); }
  const std::shared_ptr<Log> log = std::make_shared<Log>();

 private:
  std::shared_ptr<loop::ResidentStore> of_;
  bool keep_;
};

// Shots of one frame each.
class Shots final : public loop::JobSource {
 public:
  std::vector<std::shared_ptr<source::PackageSource>> shots;
  std::shared_ptr<const loop::Described> describe(uint32_t, uint32_t pos) override { return shots.at(pos)->describe(0, 0); }
};

double ms(Clock::duration d) { return std::chrono::duration<double, std::milli>(d).count(); }
double median(std::vector<double> v) {
  std::ranges::sort(v);
  return v[v.size() / 2];
}
}  // namespace

int main(int argc, char** argv) try {
  require(argc > 3 && std::stoi(argv[1]) > 0, "usage: pld-source-cut LAPS HEIGHT FILE.wire...");
  const int laps = std::stoi(argv[1]);
  const uint32_t height = uint32_t(std::stoul(argv[2]));
  std::string why;
  gpu::DeviceOptions options;
  options.validation = false;
  const auto device = gpu::Device::create(options, &why);
  require(device != nullptr, why);
  source::Parts parts;
  parts.overlay = "coverage2d";
  auto registry = source::add_kernels(*source::make_registry(device->deviceClass(), parts), std::make_shared<const exprnodes::Package>());
  if (std::any_of(argv + 3, argv + argc, [](const char* file) { return coverage2d::testing::read_wire(file).scene->may_finish(); }))
    registry = source::add_finish(*registry);
  const graph::TodayRoots roots{{graph::OutputKind::Rgba8}, false, false};
  for (int f = 3; f < argc; ++f) {
    const std::string file = argv[f];
    const auto wire = coverage2d::testing::read_wire(file);
    const uint32_t width = uint32_t(wire.width(int(height))) / 2 * 2;
    loop::EngineJob base;
    base.registry = registry;
    base.preset = source::make_preset("preview", *registry, *device, [&](schema::PresetT& p) {
      p.settings->output_width = width, p.settings->output_height = height, p.settings->shutter_steps = 1;
    });
    base.pipelines = source::warm_pipelines(*registry, *base.preset, *device);
    base.renderEpoch = source::render_epoch(ir::blake3(ir::read_file(argv[0], why).value()), *registry, *device);
    struct Got {
      std::vector<double> first, again, span, sum, threads, ranges, bytes;
    };
    std::array<Got, 2> got;
    for (int lap = -1; lap < laps; ++lap)
      for (const bool keep : {bool(lap & 1), !(lap & 1)}) {
        loop::Engine engine(*device, {});
        const auto store = std::make_shared<Store>(engine.residents(), keep);
        const auto kept = source::OverlayStores::make();
        std::array<double, 2> took{};
        for (uint32_t turn = 0; turn < 2; ++turn) {
          media::LoopRawSinkOptions raw;
          raw.format = {width, height, {30, 1}};
          const auto start = Clock::now();
          raw.deliver = [&](uint32_t, std::span<const std::uint8_t>) { return took[turn] = ms(Clock::now() - start), true; };
          loop::EngineJob job = base;
          job.spec.id = turn + 1;
          job.spec.streams.push_back({1, 0});
          job.source = std::make_shared<source::PackageSource>(std::make_shared<source::SceneWorkers>(wire.scene), std::vector<std::int64_t>{0}, base.registry, base.preset, store, roots,
                                                               source::ViewBounds::Swept, source::Positions::Frames, std::span<const ir::Hash>{}, kept);
          auto sink = media::createLoopRawSink(raw, &why);
          require(sink != nullptr, why);
          job.sinks.push_back(std::move(sink));
          engine.add(std::move(job));
          require(engine.wait(turn + 1, 60s) && engine.settle(60s), "the job did not end");
          require(engine.failure(turn + 1) == loop::Failure::None, engine.failureText(turn + 1));
        }
        if (lap < 0) continue;
        Got& g = got[keep];
        g.first.push_back(took[0]), g.again.push_back(took[1]);
        const auto& w = store->log->writes;
        std::set<std::thread::id> by;
        double sum = 0, bytes = 0;
        Clock::time_point from = Clock::time_point::max(), to{};
        for (const Write& x : w) by.insert(x.by), sum += ms(x.to - x.from), bytes += double(x.bytes) * 1e-6, from = std::min(from, x.from), to = std::max(to, x.to);
        g.threads.push_back(double(by.size())), g.sum.push_back(sum), g.bytes.push_back(bytes), g.ranges.push_back(double(w.size()));
        g.span.push_back(w.empty() ? 0 : ms(to - from));
      }
    for (const bool keep : {false, true}) {
      const Got& g = got[keep];
      std::printf("%-28s %u %-8s first %7.1f again %6.1f | ranges %3.0f MB %6.1f threads %2.0f span %6.1f sum %6.1f\n", file.substr(file.rfind('/') + 1).c_str(), height,
                  keep ? "resident" : "upload", median(g.first), median(g.again), median(g.ranges), median(g.bytes), median(g.threads), median(g.span), median(g.sum));
    }
    std::fflush(stdout);
  }
  if (argc < 5) return 0;
  const uint32_t width = height * 16 / 9, n = uint32_t(argc - 3);
  loop::EngineJob base;
  base.registry = registry;
  base.preset = source::make_preset("preview", *registry, *device, [&](schema::PresetT& p) {
    p.settings->output_width = width, p.settings->output_height = height, p.settings->shutter_steps = 1;
  });
  base.pipelines = source::warm_pipelines(*registry, *base.preset, *device);
  base.renderEpoch = source::render_epoch(ir::blake3(ir::read_file(argv[0], why).value()), *registry, *device);
  std::vector<std::array<std::vector<double>, 5>> got(n);  // delivered, writes from, to, their sum, their threads
  for (int lap = -1; lap < laps; ++lap) {
    loop::Engine engine(*device, {});
    if (lap < 0) std::printf("a job of %u shots, %u threads\n", n, engine.poolThreads());
    const auto kept = source::OverlayStores::make();
    const auto shots = std::make_shared<Shots>();
    std::vector<std::shared_ptr<Store>> stores;
    for (int f = 3; f < argc; ++f) {
      stores.push_back(std::make_shared<Store>(engine.residents(), true));
      shots->shots.push_back(std::make_shared<source::PackageSource>(std::make_shared<source::SceneWorkers>(coverage2d::testing::read_wire(argv[f]).scene), std::vector<std::int64_t>{0},
                                                                      base.registry, base.preset, stores.back(), roots, source::ViewBounds::Swept, source::Positions::Frames,
                                                                      std::span<const ir::Hash>{}, kept));
    }
    std::vector<double> at(n);
    media::LoopRawSinkOptions raw;
    raw.format = {width, height, {30, 1}};
    const auto start = Clock::now();
    raw.deliver = [&](uint32_t pos, std::span<const std::uint8_t>) { return at.at(pos) = ms(Clock::now() - start), true; };
    loop::EngineJob job = base;
    job.spec.id = 1;
    job.spec.streams.push_back({n, 0});
    job.source = shots;
    auto sink = media::createLoopRawSink(raw, &why);
    require(sink != nullptr, why);
    job.sinks.push_back(std::move(sink));
    engine.add(std::move(job));
    require(engine.wait(1, 60s) && engine.settle(60s), "the job did not end");
    require(engine.failure(1) == loop::Failure::None, engine.failureText(1));
    if (lap < 0) continue;
    for (uint32_t k = 0; k < n; ++k) {
      std::set<std::thread::id> by;
      double from = 1e9, to = 0, sum = 0;
      for (const Write& w : stores[k]->log->writes) by.insert(w.by), from = std::min(from, ms(w.from - start)), to = std::max(to, ms(w.to - start)), sum += ms(w.to - w.from);
      const std::array now{at[k], by.empty() ? 0 : from, to, sum, double(by.size())};
      for (size_t i = 0; i < now.size(); ++i) got[k][i].push_back(now[i]);
    }
  }
  for (uint32_t k = 0; k < n; ++k) {
    const std::string file = argv[3 + k];
    std::printf("%-28s %u shot %u delivered %7.1f | writes from %7.1f to %7.1f sum %6.1f threads %2.0f\n", file.substr(file.rfind('/') + 1).c_str(), height, k, median(got[k][0]),
                median(got[k][1]), median(got[k][2]), median(got[k][3]), median(got[k][4]));
  }
} catch (const std::exception& e) {
  std::cerr << "cut: " << e.what() << '\n';
  return 1;
}
