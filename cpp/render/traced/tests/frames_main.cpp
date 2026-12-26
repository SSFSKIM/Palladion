// pld-traced-frames: a package's frames with all of their light, through the frame loop, as raw RGBA.
//
//   pld-traced-frames PACKAGE OUT WIDTH HEIGHT GOOD FRAMES [STEPS [ANGLE]]
//       GOOD: so many samples a pixel in the mean, or with a c after it: off by so many codes (traced.h, Enough); FRAMES: first-last or a,b,c;
//       STEPS of the shutter, over ANGLE degrees.
//       Writes the frames one after another to OUT, and a line of JSON on standard output for each, with the hash of its bytes, and for all.
//       PLD_TRACED_WHOLE: so many sums of each frame as one work; PLD_TRACED_ATTEMPTS: tells each position's works; PLD_TRACED_HEARD: what each sum says of itself
#include <cstdio>
#include <iostream>
#include <sstream>
#include <stdexcept>

#include "frames.h"
#include "palladion/ir/container.h"

namespace {
using namespace palladion;
using namespace palladion::render;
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
  require(argc >= 7, "usage: pld-traced-frames PACKAGE OUT WIDTH HEIGHT GOOD FRAMES [STEPS [ANGLE]]");
  ir::Diagnostics diagnostics;
  const auto scene = scene::OpenedScene::open_file(argv[1], diagnostics);
  for (const auto& item : diagnostics.items()) std::cerr << item.to_json() << '\n';
  require(scene != nullptr, "the package does not open");
  traced::test::FramesAsk ask;
  ask.width = U(std::stoul(argv[3])), ask.height = U(std::stoul(argv[4]));
  const std::string good = argv[5];
  ask.enough = good.ends_with('c') ? traced::Enough{std::stof(good), 0} : traced::Enough{0, U(std::stoul(good))};
  const std::vector<std::int64_t> asked = frames_of(argv[6]);
  if (argc > 7) ask.steps = U(std::stoul(argv[7]));
  if (argc > 8) ask.angle = std::stof(argv[8]);
  if (const char* whole = std::getenv("PLD_TRACED_WHOLE")) ask.at_once = U(std::stoul(whole));

  std::string why;
  gpu::DeviceOptions options;
  if (const char* adapter = std::getenv("PALLADION_GPU_ADAPTER")) options.adapter = adapter;  // the CPU's driver by its name
  options.validation = std::getenv("PALLADION_GPU_VALIDATION") != nullptr, options.rays = true;
  if (std::getenv("PLD_TRACED_ORACLE")) options.sync = gpu::SyncMode::Oracle;
  auto device = gpu::Device::create(options, &why);
  require(device != nullptr, why);
  require(device->facts().rays.enabled, gpu::rayRefusal(device->facts()));
  auto workers = std::make_shared<source::SceneWorkers>(scene);
  const std::string to = argv[2];
  std::FILE* out = to == "-" ? nullptr : std::fopen(to.c_str(), "wb");
  require(to == "-" || out, "cannot write " + to);
  bool written = true;
  ask.deliver = [&](U, std::span<const std::uint8_t> b) { written = written && (!out || std::fwrite(b.data(), 1, b.size(), out) == b.size()); };
  if (std::getenv("PLD_TRACED_HEARD"))
    ask.heard = [begun = std::chrono::steady_clock::now()](U at, const traced::State& s) {
      const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - begun).count();
      std::fprintf(stderr, "%7.3f s: frame %u, sum %u: %.1f samples a pixel, off by %.3f at worst and %.3f in all at %u places, level %.3f\n", seconds, at, s.parts, s.samples, s.worst, s.whole, s.places, s.level);
    };
  const auto made = traced::test::make_frames(*device, workers, asked, ask);
  require(made.failure.empty(), made.failure);
  require(written, "cannot write " + to);
  require(!device->errorCount(), "GPU errors");
  if (out) std::fclose(out);
  for (std::size_t k = 0; k < asked.size(); ++k) {
    const traced::State s = k < made.states.size() ? made.states[k] : traced::State{};
    std::printf("{\"frame\":%lld,\"bytes\":\"%s\",\"sums\":%u,\"samples\":%.1f,\"worst\":%.3f,\"whole\":%.3f,\"places\":%u}\n", static_cast<long long>(asked[k]), made.bytes[k].hex().substr(0, 16).c_str(), s.parts,
                s.samples, s.worst, s.whole, s.places);
  }
  std::printf("{\"frames\":%zu,\"seconds\":%.3f}\n", asked.size(), made.seconds);
  device->wait(device->mark());
  return 0;
} catch (const std::exception& e) {
  std::cerr << "pld-traced-frames: " << e.what() << '\n';
  return 1;
}
