// A package drawn three times through the loop: every frame a position of its own, then runs of equal frames as one,
// first those the scene proves and then those the descriptions' digests show, as the daemon passes them. The bytes and
// the frame key of every frame have to be the same. Prints the positions, the frames and the time of each, and how many
// frames equal the one before, by their bytes, that no run of either kind covers.
//   pld-source-runs PACKAGE WIDTH HEIGHT STEPS[/ANGLE[/two]] [FIRST COUNT [RGBA]]
// ANGLE: the shutter's length in degrees, 360 when not given; `two`: from two views, where the 3D moves (engine.shutter).
// RGBA: a file for the bytes of the first drawing, one frame after another. On Mesa's CPU driver, or the device that
// $PALLADION_GPU_ADAPTER names, and by the 2D function that $PALLADION_2D names, as in the daemon.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <numeric>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "keys.h"
#include "palladion/eval/scene.h"
#include "palladion/ir/container.h"
#include "palladion/media/loop_sinks.h"
#include "palladion/render/coverage2d/frame_data.h"
#include "palladion/render/source/package.h"
#include "palladion/render/source/setup.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/shutter.h"

namespace {
using namespace palladion;
using namespace palladion::render;
using namespace std::chrono_literals;
using U = std::uint32_t;

void require(bool ok, const std::string& message) {
  if (!ok) throw std::runtime_error(message);
}

loop::EngineJob prepare(gpu::Device& d, U width, U height, const eval::Shutter& shutter, bool two_views, const ir::Hash& build, bool finish) {
  const char* overlay = std::getenv("PALLADION_2D");
  const auto change = [&](schema::PresetT& preset) {
    preset.settings->output_width = width;
    preset.settings->output_height = height;
    preset.settings->shutter_steps = shutter.steps;
    preset.settings->shutter_angle = shutter.angle;
    for (auto& line : preset.class_preferences)
      if (view3d::cleans(line->node)) line->implementations.clear();  // edges by samples, as the daemon's where nobody asks (set_edges)
  };
  loop::EngineJob job = source::make_job(d, build, "preview", change, {.two_views = two_views, .overlay = overlay && *overlay ? overlay : coverage2d::kGroup});
  if (finish) {  // as the daemon's
    job.registry = source::add_finish(*job.registry);
    job.preset = source::make_preset("preview", *job.registry, d, change);
    job.pipelines = source::warm_pipelines(*job.registry, *job.preset, d, job.pipelines.get());
  }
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
                        U& drawn, std::span<const ir::Hash> keys = {}, std::FILE* rgba = nullptr) {
  loop::Engine engine(device, {});
  std::vector<std::int64_t> asked(count);
  std::iota(asked.begin(), asked.end(), first);
  auto source = std::make_shared<source::PackageSource>(workers, std::move(asked), base.registry, base.preset, engine.residents(),
                                                        graph::TodayRoots{{graph::OutputKind::Rgba8}, false, false, !base.preset->group(view3d::kShutter).empty()},
                                                        source::ViewBounds::Whole, positions, keys);
  std::vector<Frame> out(count);
  media::LoopRawSinkOptions raw;
  raw.format = {width, height, {30, 1}};
  raw.deliver = [&](U at, std::span<const std::uint8_t> bytes) {
    if (at >= out.size()) return false;
    out[at].bytes = ir::blake3(bytes);
    return !rgba || std::fwrite(bytes.data(), 1, bytes.size(), rgba) == bytes.size();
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
}  // namespace

int main(int argc, char** argv) try {
  require(argc == 5 || argc == 7 || argc == 8, "usage: pld-source-runs PACKAGE WIDTH HEIGHT STEPS[/ANGLE[/two]] [FIRST COUNT [RGBA]]");
  const auto number = [&](int i) { return std::stol(argv[i]); };
  ir::Diagnostics diag;
  auto scene = scene::OpenedScene::open_file(argv[1], diag);
  for (const auto& item : diag.items()) std::cerr << item.to_json() << '\n';
  require(scene != nullptr, "the package does not open");
  const std::int64_t first = argc > 5 ? number(5) : 0;
  const U count = U(argc > 5 ? number(6) : scene->duration());
  const char* slash = std::strchr(argv[4], '/');
  const eval::Shutter shutter{U(number(4)), slash ? U(std::stoul(slash + 1)) : 360};
  const U width = U(number(2)), height = U(number(3));
  std::string why;
  gpu::DeviceOptions options;
  options.validation = false;
  const char* asked = std::getenv("PALLADION_GPU_ADAPTER");
  options.rays = true;  // where it has them, as the daemon's
  options.adapter = asked && *asked ? asked : "llvmpipe";  // equal bytes are the claim, not a rate
  auto device = gpu::Device::create(options, &why);
  require(device != nullptr, why);
  const auto build = ir::blake3(ir::read_file(argv[0], why).value());
  auto workers = std::make_shared<source::SceneWorkers>(scene);
  const loop::EngineJob base = prepare(*device, width, height, shutter, std::string_view(argv[4]).ends_with("/two"), build, workers->brought.finish);
  using enum source::Positions;
  std::FILE* rgba = argc == 8 ? std::fopen(argv[7], "wb") : nullptr;
  require(argc < 8 || rgba, "cannot write the frames");
  U drawn = 0, proved = 0, keyed = 0, bytes = 0, keys = 0, same = 0;
  const auto frames = draw(*device, base, workers, first, count, width, height, Frames, "frames", drawn, {}, rgba);
  require(!rgba || std::fclose(rgba) == 0, "cannot write the frames");
  const auto digest = source::digests(*workers, first, count, shutter);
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
