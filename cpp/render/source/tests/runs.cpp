// A 2D package drawn three times through the loop: every frame a position of its own, then runs of equal frames as one,
// first those the scene proves and then those the descriptions' digests show, as the daemon passes them. The bytes and
// the frame key of every frame have to be the same. Prints the positions, the frames and the time of each, and how many
// frames equal the one before, by their bytes, that no run of either kind covers.
//   pld-source-runs PACKAGE WIDTH HEIGHT STEPS [FIRST COUNT]
#include <chrono>
#include <cstdio>
#include <iostream>
#include <numeric>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "fixed_store.h"
#include "palladion/eval/scene.h"
#include "palladion/graph/forms.h"
#include "palladion/graph/key.h"
#include "palladion/ir/container.h"
#include "palladion/media/loop_sinks.h"
#include "palladion/render/exprnodes/node.h"
#include "palladion/render/loop/fused_outputs.h"
#include "palladion/render/loop/outputs.h"
#include "palladion/render/overlay2d/node.h"
#include "palladion/render/source/package.h"
#include "palladion/render/view3d/raster_outputs.h"
#include "palladion/render/view3d/view.h"
#include "palladion/scene/math_identity.h"

namespace {
using namespace palladion;
using namespace palladion::render;
using namespace std::chrono_literals;
using U = std::uint32_t;

void require(bool ok, const std::string& message) {
  if (!ok) throw std::runtime_error(message);
}

loop::EngineJob prepare(gpu::Device& d, U width, U height, U steps, const ir::Hash& build) {
  loop::EngineJob job;
  graph::Registry registry;
  graph::register_today_kinds(registry);
  exprnodes::register_kind(registry);
  exprnodes::register_tape(registry);
  graph::register_engine_forms(registry);
  graph::register_graph_tuning(registry);
  view3d::register_view3d(registry);
  regions::register_composite(registry);
  overlay2d::register_overlay2d(registry);
  loop::register_output_kinds(registry);
  loop::register_fused_outputs(registry);
  view3d::register_raster_outputs(registry);
  job.registry = registry.freeze();
  auto preset = graph::builtin_preset("preview", *job.registry).value();
  preset.settings->output_width = width;
  preset.settings->output_height = height;
  preset.settings->shutter_steps = steps;
  std::string why;
  auto resolved = graph::resolve_preset(preset, *job.registry, d.deviceClass(), d.facts(), &why);
  require(resolved.has_value(), why);
  job.preset = std::make_shared<const graph::ResolvedPreset>(std::move(*resolved));
  job.pipelines = graph::Pipelines::warm(*job.registry, d, nullptr, &why);
  require(job.pipelines != nullptr, why);
  job.renderEpoch = graph::render_epoch({build, job.registry->content_hash(), build,
                                         graph::device_fingerprint_hash(d.facts()), scene::math_library_identity()});
  return job;
}

struct Frame {
  ir::Hash bytes;
  std::uint64_t key = 0;
  bool operator==(const Frame&) const = default;
};

// The raw sink, and the key each frame came with.
class Keyed final : public loop::Sink {
 public:
  Keyed(std::shared_ptr<loop::Sink> raw, std::vector<Frame>& out) : raw_(std::move(raw)), out_(out) {}
  U ring() const override { return raw_->ring(); }
  bool readsBytes() const override { return raw_->readsBytes(); }
  loop::BytesLayout bytesLayout() const override { return raw_->bytesLayout(); }
  std::shared_ptr<gpu::Surface> surface(U index) override { return raw_->surface(index); }
  void onRelease(std::function<void(U)> wake) override { raw_->onRelease(std::move(wake)); }
  void commit(const loop::Output& o) override {
    raw_->commit(o);
    if (o.position < out_.size()) out_[o.position].key = o.frameKey;
  }
  bool drain() override { return raw_->drain(); }
  U finish() override { return raw_->finish(); }
  std::string failure() const override { return raw_->failure(); }

 private:
  std::shared_ptr<loop::Sink> raw_;
  std::vector<Frame>& out_;
};

std::vector<Frame> draw(gpu::Device& device, const loop::EngineJob& base, const std::shared_ptr<source::SceneWorkers>& workers,
                        std::int64_t first, U count, U width, U height, source::Positions positions, const char* label,
                        U& drawn, std::span<const ir::Hash> keys = {}) {
  auto store = std::make_shared<source::test::FixedStore>(device);
  store->load(*workers->scene);
  loop::EngineOptions options;
  options.core.residentLimit = store->seal();
  loop::Engine engine(device, options);
  std::vector<std::int64_t> asked(count);
  std::iota(asked.begin(), asked.end(), first);
  auto source = std::make_shared<source::PackageSource>(workers, std::move(asked), base.registry, base.preset, store,
                                                        graph::TodayRoots{{graph::OutputKind::Rgba8}, false, false},
                                                        source::ViewBounds::Whole, positions, keys);
  std::vector<Frame> out(count);
  media::LoopRawSinkOptions raw;
  raw.format = {width, height, {30, 1}};
  raw.deliver = [&](U at, std::span<const std::uint8_t> bytes) {
    if (at >= out.size()) return false;
    out[at].bytes = ir::blake3(bytes);
    return true;
  };
  std::string why;
  auto sink = media::createLoopRawSink(raw, &why);
  require(sink != nullptr, why);
  loop::EngineJob job = base;
  job.spec.id = 1;
  job.spec.streams.push_back({source->positions(), 0});
  job.source = source;
  job.sinks.push_back(std::make_shared<Keyed>(std::move(sink), out));
  const auto start = std::chrono::steady_clock::now();
  engine.add(std::move(job));
  if (!engine.wait(1, 3600s) || !engine.settle(60s)) {
    std::cerr << "the job did not end\n";
    std::_Exit(2);
  }
  const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
  require(engine.failure(1) == loop::Failure::None, engine.failureText(1));
  require(!device.errorCount(), "GPU errors");
  drawn = source->positions();
  std::printf("%s: %u positions, %u frames, %.2f s\n", label, drawn, count, s);
  return out;
}
// What each frame shows, as the daemon keys frames.
std::vector<ir::Hash> digests(const scene::OpenedScene& scene, source::SceneWorkers& workers, std::int64_t first, U count, U steps) {
  std::vector<ir::Hash> out(count);
  for (U k = 0; k < count; ++k) {
    if (k && scene.holds_between(first + k - 1, first + k, steps)) {
      out[k] = out[k - 1];
      continue;
    }
    ir::Diagnostics diag;
    const auto shown = workers.describe(first + k, steps, diag);
    require(shown != nullptr, "a frame has no description");
    out[k] = scene::sections_digest(*shown);
  }
  return out;
}
}  // namespace

int main(int argc, char** argv) try {
  require(argc == 5 || argc == 7, "usage: pld-source-runs PACKAGE WIDTH HEIGHT STEPS [FIRST COUNT]");
  const auto number = [&](int i) { return std::stol(argv[i]); };
  ir::Diagnostics diag;
  auto scene = scene::OpenedScene::open_file(argv[1], diag);
  for (const auto& item : diag.items()) std::cerr << item.to_json() << '\n';
  require(scene != nullptr, "the package does not open");
  const std::int64_t first = argc == 7 ? number(5) : 0;
  const U count = U(argc == 7 ? number(6) : scene->duration());
  const U width = U(number(2)), height = U(number(3));
  std::string why;
  gpu::DeviceOptions options;
  options.validation = false;
  options.adapter = "llvmpipe";  // equal bytes are the claim, not a rate
  auto device = gpu::Device::create(options, &why);
  require(device != nullptr, why);
  const auto build = ir::blake3(ir::read_file(argv[0], why).value());
  const loop::EngineJob base = prepare(*device, width, height, U(number(4)), build);
  auto workers = std::make_shared<source::SceneWorkers>(scene);
  using enum source::Positions;
  U drawn = 0, proved = 0, keyed = 0, bytes = 0, keys = 0, same = 0;
  const auto frames = draw(*device, base, workers, first, count, width, height, Frames, "frames", drawn);
  const auto digest = digests(*scene, *workers, first, count, U(number(4)));
  for (const auto& runs : {draw(*device, base, workers, first, count, width, height, Runs, "runs", proved),
                           draw(*device, base, workers, first, count, width, height, Runs, "keyed", keyed, digest)})
    for (U k = 0; k < count; ++k) bytes += frames[k].bytes != runs[k].bytes, keys += frames[k].key != runs[k].key;
  for (U k = 1; k < count; ++k) same += frames[k].bytes == frames[k - 1].bytes;
  std::printf("%u frames: %u differ in bytes, %u in keys; %u equal the one before, %u of them in no run and %u in no keyed run\n",
              count, bytes, keys, same, same - (count - proved), same - (count - keyed));
  device->wait(device->mark());
  return bytes || keys;
} catch (const std::exception& e) {
  std::cerr << "runs: " << e.what() << '\n';
  return 1;
}
