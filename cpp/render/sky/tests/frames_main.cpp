// pld-sky-frames: a package's frames with the light from all round, through the frame loop, as raw RGBA.
//
//   pld-sky-frames PACKAGE OUT WIDTH HEIGHT STEPS FRAMES [GROUP [WORKERS [WINDOW]]]
//       FRAMES: first-last or a,b,c. GROUP: one of sky.h's qualities for both kinds, or "exact.<rays>" (tests/exact.h).
//       Writes the frames one after another to OUT, and a line of JSON for each on standard output: its number, the hash
//       of its bytes and its key views; then what the loop said of the whole.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <map>
#include <sstream>
#include <stdexcept>

#include "exact.h"
#include "palladion/ir/container.h"
#include "palladion/media/loop_sinks.h"
#include "palladion/render/loop/fused_outputs.h"
#include "palladion/render/loop/outputs.h"
#include "palladion/render/source/package.h"
#include "palladion/render/source/setup.h"
#include "palladion/render/view3d/raster_outputs.h"

namespace {
using namespace palladion;
using namespace palladion::render;
using namespace std::chrono_literals;
using U = std::uint32_t;
void require(bool ok, const std::string& why) {
  if (!ok) throw std::runtime_error(why);
}
std::vector<std::int64_t> frames_of(const std::string& text) {
  std::vector<std::int64_t> out;
  std::stringstream parts(text);
  for (std::string part; std::getline(parts, part, ',');) {
    const auto dash = part.find('-');
    const std::int64_t first = std::stoll(part), last = dash == std::string::npos ? first : std::stoll(part.substr(dash + 1));
    for (std::int64_t f = first; f <= last; ++f) out.push_back(f);
  }
  return out;
}
}  // namespace

int main(int argc, char** argv) try {
  require(argc >= 7, "usage: pld-sky-frames PACKAGE OUT WIDTH HEIGHT STEPS FRAMES [GROUP [WORKERS [WINDOW]]]");
  ir::Diagnostics diagnostics;
  const auto scene = scene::OpenedScene::open_file(argv[1], diagnostics);
  for (const auto& item : diagnostics.items()) std::cerr << item.to_json() << '\n';
  require(scene != nullptr, "the package does not open");
  const U width = U(std::stoul(argv[3])), height = U(std::stoul(argv[4])), steps = U(std::stoul(argv[5]));
  const std::vector<std::int64_t> asked = frames_of(argv[6]);
  const std::string group = argc > 7 ? argv[7] : sky::group_of(sky::kQualities[0]);
  const U many = group.starts_with("exact.") ? U(std::stoul(group.substr(6))) : 0;

  std::string why;
  gpu::DeviceOptions options;
  options.validation = false, options.rays = true;
  auto device = gpu::Device::create(options, &why);
  require(device != nullptr, why);
  require(device->facts().rays.enabled, gpu::rayRefusal(device->facts()));
  source::Parts parts;
  parts.lit = true;
  if (many)
    parts.outputs = [&](graph::Registry& r) {
      loop::register_output_kinds(r), loop::register_fused_outputs(r), view3d::register_raster_outputs(r);
      sky::test::register_exact(r, many);
    };
  const auto build = ir::blake3(ir::read_file(argv[0], why).value());
  loop::EngineJob job = source::make_job(*device, build, "preview", [&](schema::PresetT& preset) {
    auto& s = *preset.settings;
    s.output_width = width, s.output_height = height, s.shutter_steps = steps;
    for (auto& line : preset.class_preferences)
      if (line->node == sky::kSkyLight || (!many && line->node == sky::kKeyLight)) line->implementations = {group};
  }, parts);
  loop::EngineOptions engine_options;
  if (argc > 8 && std::stoul(argv[8])) engine_options.poolThreads = U(std::stoul(argv[8]));
  loop::Engine engine(*device, engine_options);
  auto workers = std::make_shared<source::SceneWorkers>(scene);
  auto source = std::make_shared<source::PackageSource>(workers, asked, job.registry, job.preset, engine.residents(),
                                                        graph::TodayRoots{{graph::OutputKind::Rgba8}, false, false}, source::ViewBounds::Whole, source::Positions::Frames);
  const std::string to = argv[2];
  std::FILE* out = to == "-" ? nullptr : std::fopen(to.c_str(), "wb");
  require(to == "-" || out, "cannot write " + to);
  std::vector<ir::Hash> bytes(asked.size());
  media::LoopRawSinkOptions raw;
  raw.format = {width, height, {60, 1}};
  raw.deliver = [&](U at, std::span<const std::uint8_t> b) {
    if (at < bytes.size()) bytes[at] = ir::blake3(b);
    return !out || std::fwrite(b.data(), 1, b.size(), out) == b.size();
  };
  auto sink = media::createLoopRawSink(raw, &why);
  require(sink != nullptr, why);
  job.spec.id = 1;
  job.spec.streams.push_back({source->positions(), 0});
  if (argc > 9) job.spec.window = U(std::stoul(argv[9]));
  job.source = source;
  job.sinks.push_back(std::move(sink));
  const auto start = std::chrono::steady_clock::now();
  engine.add(std::move(job));
  if (!engine.wait(1, 3600s) || !engine.settle(60s)) {
    std::cerr << "the job did not end\n";
    std::_Exit(2);
  }
  const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
  require(engine.failure(1) == loop::Failure::None, engine.failureText(1));
  require(!device->errorCount(), "GPU errors");
  if (out) std::fclose(out);
  std::map<std::string, U> keys;
  for (std::size_t k = 0; k < asked.size(); ++k) {
    ir::Diagnostics d;
    const auto desc = workers->describe(asked[k], eval::Shutter{}, d);
    std::string seen;
    if (desc && desc->around)
      for (const auto& key : desc->around->keys) seen += (seen.empty() ? "\"" : ",\"") + key.seen->digest.hex().substr(0, 8) + "\"", ++keys[key.seen->digest.hex()];
    std::printf("{\"frame\":%lld,\"bytes\":\"%s\",\"weight\":%.4f,\"keys\":[%s]}\n", static_cast<long long>(asked[k]), bytes[k].hex().substr(0, 16).c_str(),
                desc && desc->around ? desc->around->weight : 0.f, seen.c_str());
  }
  std::printf("{\"frames\":%zu,\"seconds\":%.3f,\"key_views\":%zu}\n", asked.size(), s, keys.size());
  device->wait(device->mark());
  return 0;
} catch (const std::exception& e) {
  std::cerr << "pld-sky-frames: " << e.what() << '\n';
  return 1;
}
