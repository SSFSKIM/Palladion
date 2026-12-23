// A package's frames through the loop, as they are and under a passage that fades them to a colour (film.h).
//   pld-source-fade PACKAGE WIDTH HEIGHT STEPS FIRST COUNT check|rate
// check: each frame's bytes under the fade against the mix of the frame's own bytes and the colour, within one code but
// where the frame's light was cut at white or black. Under the API's validation. rate: both in turn, five times, each in an
// engine of its own: frames a second, and the GPU's time a frame with one in flight.
// On Mesa's CPU driver, or the device that $PALLADION_GPU_ADAPTER names.
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <map>
#include <numeric>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "keys.h"
#include "loop_rate.h"
#include "palladion/ir/container.h"
#include "palladion/media/loop_sinks.h"
#include "palladion/render/source/film.h"
#include "palladion/render/source/setup.h"
#include "works.h"

namespace {
using namespace palladion;
using namespace palladion::render;
using namespace std::chrono_literals;
using U = std::uint32_t;

void require(bool ok, const std::string& message) {
  if (!ok) throw std::runtime_error(message);
}

constexpr std::array<float, 3> kColour = {.1f, .6f, .9f};

struct Drawn {
  double seconds = 0;
  std::uint64_t gpu_ns = 0;             // all frames', where asked for
  std::map<std::string, U> works;       // by the implementations that ran
  std::vector<std::vector<std::uint8_t>> frames;  // where kept
};

class Program {
 public:
  Program(gpu::Device& device, const loop::EngineJob& plain, const loop::EngineJob& mixing, source::Shot shot, media::VideoFormat format)
      : device_(device), plain_(plain), mixing_(mixing), shot_(std::move(shot)), format_(format) {}

  // The shot's frames, then the same ones faded to the colour, or either alone.
  Drawn draw(bool own, bool faded, bool keep, bool timed) {
    Drawn out;
    source::Works works;
    loop::EngineOptions options;
    works.hook(options);
    std::optional<source::rate::GpuTimes> times;
    if (timed) times.emplace(device_), times->hook(options);
    loop::Engine engine(device_, options);
    const loop::EngineJob& base = faded ? mixing_ : plain_;
    const U count = U(shot_.frames.size());
    source::Shot shot = shot_;
    std::vector<source::Passage> passages;
    if (faded) {
      passages.push_back({1, {}});
      for (U k = 0; k < count; ++k) passages[0].frames.push_back({source::Mix::Frame{0, shot.frames[k]}, std::nullopt, kColour, k + 1, count + 1});
    }
    if (!own) shot.frames.clear(), shot.keys.clear();
    const auto film = std::make_shared<source::FilmSource>(
        std::vector{shot}, source::FilmSource::With{base.registry, base.preset, engine.residents(), {{graph::OutputKind::Rgba8}, false, false}}, passages);
    const U frames = (own ? count : 0) + (faded ? count : 0);
    U delivered = 0;
    media::LoopRawSinkOptions raw;
    raw.format = format_;
    raw.deliver = [&](U, std::span<const std::uint8_t> bytes) {
      if (keep) out.frames.emplace_back(bytes.begin(), bytes.end());
      return ++delivered, true;
    };
    std::string why;
    loop::EngineJob job = base;
    job.sinks.push_back(media::createLoopRawSink(raw, &why));
    require(job.sinks.back() != nullptr, why);
    job.spec.id = 1;
    if (timed) job.spec.window = 1;
    job.spec.streams.push_back({film->positions(), 0});
    job.source = film;
    const auto start = std::chrono::steady_clock::now();
    engine.add(std::move(job));
    if (!engine.wait(1, 3600s) || !engine.settle(60s)) {
      std::cerr << "the job did not end\n";
      std::_Exit(2);
    }
    out.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    require(engine.failure(1) == loop::Failure::None, engine.failureText(1));
    require(!device_.errorCount() && delivered == frames, "GPU errors, or frames missing");
    out.works = works.drawn();
    if (times) times->finish(), out.gpu_ns = times->busy();
    return out;
  }

 private:
  gpu::Device& device_;
  const loop::EngineJob &plain_, &mixing_;
  const source::Shot shot_;
  const media::VideoFormat format_;
};

void print(const Drawn& d) {
  for (const auto& [id, n] : d.works) std::printf("  %4u %s\n", n, id.c_str());
}

int check(Program& program, U count) {
  const Drawn both = program.draw(true, true, true, false);
  print(both);
  int worst = 0;
  std::uint64_t off = 0, cut = 0, all = 0;
  for (U k = 0; k < count; ++k) {
    const auto &own = both.frames[k], &got = both.frames[count + k];
    const double w = double(k + 1) / (count + 1);
    for (std::size_t i = 0; i < own.size(); ++i) {
      if (i % 4 == 3) continue;
      const int want = int(std::lround(own[i] + (255. * kColour[i % 4] - own[i]) * w)), d = int(got[i]) - want;
      ++all;
      if ((own[i] == 255 && d > 0) || (own[i] == 0 && d < 0)) cut += std::abs(d) > 1;
      else worst = std::max(worst, std::abs(d)), off += std::abs(d) > 1;
    }
  }
  std::printf("%u frames: at most %d codes from the mix of the frame's own bytes, %llu of %llu channels by more than one; %llu of light that the frame's bytes cut\n",
              count, worst, (unsigned long long)off, (unsigned long long)all, (unsigned long long)cut);
  return off != 0;
}

void rate(Program& program, U count) {
  std::array<std::vector<double>, 2> fps, ms;
  for (int turn = 0; turn < 6; ++turn)
    for (const bool faded : {bool(turn % 2), !(turn % 2)}) {
      const double s = program.draw(!faded, faded, false, false).seconds;
      const Drawn alone = program.draw(!faded, faded, false, true);
      if (!turn) {  // the first warms, and says what ran
        std::printf("%s\n", faded ? "faded" : "plain"), print(alone);
        continue;
      }
      fps[faded].push_back(count / s), ms[faded].push_back(double(alone.gpu_ns) / count / 1e6);
    }
  for (const bool faded : {false, true}) {
    std::ranges::sort(fps[faded]), std::ranges::sort(ms[faded]);
    std::printf("%s: %.1f frames/s (%.1f to %.1f); GPU %.3f ms a frame (%.3f to %.3f)\n", faded ? "faded" : "plain", fps[faded][2], fps[faded].front(),
                fps[faded].back(), ms[faded][2], ms[faded].front(), ms[faded].back());
  }
}
}  // namespace

int main(int argc, char** argv) try {
  const std::string mode = argc == 8 ? argv[7] : "";
  require(mode == "check" || mode == "rate", "usage: pld-source-fade PACKAGE WIDTH HEIGHT STEPS FIRST COUNT check|rate");
  const auto number = [&](int i) { return U(std::stoul(argv[i])); };
  ir::Diagnostics diag;
  auto scene = scene::OpenedScene::open_file(argv[1], diag);
  for (const auto& item : diag.items()) std::cerr << item.to_json() << '\n';
  require(scene != nullptr, "the package does not open");
  const U width = number(2), height = number(3), first = number(5), count = number(6);
  const eval::Shutter shutter{number(4)};
  std::string why;
  gpu::DeviceOptions options;
  options.validation = mode == "check";
  options.submissionTiming = mode == "rate";
  const char* asked = std::getenv("PALLADION_GPU_ADAPTER");
  options.adapter = asked ? asked : "llvmpipe";
  auto device = gpu::Device::create(options, &why);
  require(device != nullptr, why);
  const auto state = device->validationState();
  std::printf("%s on %s, validation: api=%d shader=%d\n", mode.c_str(), device->facts().adapter.c_str(), state.api, state.shader);
  require(state.api == options.validation, "a check needs validation, and a rate none");
  const auto change = [&](schema::PresetT& p) {
    p.settings->output_width = width, p.settings->output_height = height, p.settings->shutter_steps = shutter.steps;
  };
  const auto build = ir::blake3(ir::read_file(argv[0], why).value());
  const loop::EngineJob plain = source::make_job(*device, build, "preview", change);
  loop::EngineJob mixing = plain;  // the epoch too: its shots' own frames are the plain ones
  mixing.registry = source::add_mix(*plain.registry);
  mixing.preset = source::make_preset("preview", *mixing.registry, *device, change);
  mixing.pipelines = source::warm_pipelines(*mixing.registry, *mixing.preset, *device, plain.pipelines.get());
  source::Shot shot;
  shot.duration = scene->duration();
  shot.frames.resize(count);
  std::iota(shot.frames.begin(), shot.frames.end(), std::int64_t(first));
  source::SceneWorkers planning(scene);
  shot.keys = source::digests(planning, first, count, shutter);
  shot.open = [scene] { return std::make_shared<source::SceneWorkers>(scene); };
  U different = 1;
  for (U k = 1; k < count; ++k) different += shot.keys[k] != shot.keys[k - 1];
  std::printf("%ux%u, %u steps, frames %u to %u, %u of them unlike the one before\n", width, height, shutter.steps, first, first + count - 1, different);
  int bad = 0;
  {
    Program program(*device, plain, mixing, std::move(shot), {width, height, {30, 1}});
    if (mode == "check") bad = check(program, count);
    else rate(program, count);
  }
  device->wait(device->mark());
  require(!device->errorCount(), "GPU errors after teardown");
  return bad;
} catch (const std::exception& e) {
  std::cerr << "fade: " << e.what() << '\n';
  return 1;
}
