// pld-sky-frames: a package's frames with the light from all round, through the frame loop, as raw RGBA.
//
//   pld-sky-frames PACKAGE OUT WIDTH HEIGHT STEPS FRAMES [GROUP [WORKERS [WINDOW [EDGES [OVERFLOW [poison|guard]]]]]]
//       FRAMES: first-last or a,b,c. GROUP: one of sky.h's qualities for all the kinds, "-" for the engine's own, or "exact.<rays>" (tests/exact.h).
//       PLD_PRESET=<name>: another than "preview"; a master evaluates formulas by kernels of their own.
//       PLD_SIZES=<MB> says what of a frame's memory is that large.
//       EDGES: from how much on a sharp frame's edges are cleaned, one of view.h's kEdgeContrasts; 0 none, "-" the engine's own.
//       OVERFLOW: the frame, by the order they are begun in, that is made too small and drawn again; "-": none.
//       poison, guard: the device's options of those names.
//       BESIDE=0: what is mirrored is not shared with the frames beside each. PLD_NOT_AHEAD=1: no record is made ahead of the frames.
//       Writes the frames one after another to OUT, and a line of JSON for each on standard output: its number, the hash
//       of its bytes and its key views; then of the whole, how many key views it has and how often one was lit, and
//       the time of a frame in the middle half of them. PLD_BUSY=1: and how much of the middle half of the time the GPU was busy.
//       PLD_ROOM=<MB>: of the device's memory, for all the frames at once.
//       PLD_DESCRIBE=1: and the time that one thread takes to describe a frame.
//       $PALLADION_GPU_ADAPTER names the device, else the default one; $PLD_VALIDATION asks for the driver's checks.
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <map>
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
// Of the time between a quarter and three quarters of all that these ran in, the share in which any ran.
double busy(gpu::Device& device, const std::vector<gpu::Serial>& serials) {
  std::vector<std::pair<std::uint64_t, std::uint64_t>> spans;
  for (const gpu::Serial s : serials) {
    gpu::Completion c;
    try {
      c = device.wait(s);
    } catch (const gpu::SubmissionFailed&) {  // drawn again
    }
    if (c.gpuEndNs > c.gpuStartNs) spans.emplace_back(c.gpuStartNs, c.gpuEndNs);
  }
  if (spans.empty()) return 0;
  std::ranges::sort(spans);
  std::uint64_t end = 0, all = 0;
  for (const auto& [a, b] : spans) end = std::max(end, b);
  const std::uint64_t first = spans.front().first, from = first + (end - first) / 4, to = first + (end - first) / 4 * 3;
  end = from;
  for (const auto& [a, b] : spans)
    if (const std::uint64_t x = std::max(a, end), y = std::min(b, to); y > x) all += y - x, end = y;
  return double(all) / double(to - from);
}
}  // namespace

int main(int argc, char** argv) try {
  require(argc >= 7, "usage: pld-sky-frames PACKAGE OUT WIDTH HEIGHT STEPS FRAMES [GROUP [WORKERS [WINDOW [EDGES [OVERFLOW [poison|guard]]]]]]");
  ir::Diagnostics diagnostics;
  const auto scene = scene::OpenedScene::open_file(argv[1], diagnostics);
  for (const auto& item : diagnostics.items()) std::cerr << item.to_json() << '\n';
  require(scene != nullptr, "the package does not open");
  const U width = U(std::stoul(argv[3])), height = U(std::stoul(argv[4])), steps = U(std::stoul(argv[5]));
  const std::vector<std::int64_t> asked = frames_of(argv[6]);
  const std::string group = argc > 7 && std::string(argv[7]) != "-" ? argv[7] : "";

  std::string why;
  gpu::DeviceOptions options;
  const std::string mode = argc > 12 ? argv[12] : "";
  require(mode.empty() || mode == "poison" || mode == "guard", "poison or guard, not " + mode);
  options.guard = mode == "guard", options.validation = options.guard || std::getenv("PLD_VALIDATION"), options.poison = mode == "poison", options.rays = true;
  options.submissionTiming = std::getenv("PLD_BUSY");
  if (const char* room = std::getenv("PLD_ROOM")) options.budgets.frame = std::stoull(room) << 20;
  if (const char* asked = std::getenv("PALLADION_GPU_ADAPTER")) options.adapter = asked;
  if (const char* name = std::getenv("ADAPTER")) options.adapter = name;  // llvmpipe: a processor's, for a picture where no GPU is free
  auto device = gpu::Device::create(options, &why);
  require(device != nullptr, why);
  if (!device->facts().rays.enabled) std::cerr << "a frame with light from all round will be refused: " << gpu::rayRefusal(device->facts()) << '\n';
  auto workers = std::make_shared<source::SceneWorkers>(scene);
  const std::string to = argv[2];
  std::FILE* out = to == "-" ? nullptr : std::fopen(to.c_str(), "wb");
  require(to == "-" || out, "cannot write " + to);
  bool written = true;
  sky::test::FramesAsk ask{width, height, steps, group, argc > 8 ? U(std::stoul(argv[8])) : 0, argc > 9 ? U(std::stoul(argv[9])) : 0, steps > 1, {}};
  ask.beside = !std::getenv("BESIDE") || std::string_view(std::getenv("BESIDE")) != "0";
  ask.describe = std::getenv("PLD_DESCRIBE");
  if (argc > 10 && std::string(argv[10]) != "-") ask.edges = std::stof(argv[10]);
  if (argc > 11 && std::string(argv[11]) != "-") ask.overflow = U(std::stoul(argv[11]));
  std::mutex m;
  std::vector<gpu::Serial> serials;
  ask.engine = [&](loop::EngineOptions& o) {
    o.makeAhead = !std::getenv("PLD_NOT_AHEAD");
    if (options.submissionTiming)
      o.onSubmitted = [&](gpu::Serial s, const auto&) {
        const std::lock_guard lock(m);
        serials.push_back(s);
      };
  };
  std::vector<std::chrono::steady_clock::time_point> came;
  ask.deliver = [&](U, std::span<const std::uint8_t> b) { came.push_back(std::chrono::steady_clock::now()), written = written && (!out || std::fwrite(b.data(), 1, b.size(), out) == b.size()); };
  const auto made = sky::test::make_frames(*device, workers, asked, ask);
  require(made.failure.empty(), made.failure);
  require(written, "cannot write " + to);
  require(!device->errorCount(), "GPU errors");
  if (out) std::fclose(out);
  std::map<std::string, U> keys;
  for (std::size_t k = 0; k < asked.size(); ++k) {
    ir::Diagnostics d;
    const auto desc = workers->describe(asked[k], {}, d);
    std::string seen;
    if (desc && desc->around)
      for (const auto& key : desc->around->keys) seen += (seen.empty() ? "\"" : ",\"") + key.seen->digest.hex().substr(0, 8) + "\"", ++keys[key.seen->digest.hex()];
    std::printf("{\"frame\":%lld,\"bytes\":\"%s\",\"weight\":%.4f,\"keys\":[%s]}\n", static_cast<long long>(asked[k]), made.bytes[k].hex().substr(0, 16).c_str(),
                desc && desc->around ? desc->around->weight : 0.f, seen.c_str());
  }
  double steady = 0;
  if (const std::size_t n = came.size(), k = n / 4; k) steady = std::chrono::duration<double, std::milli>(came[n - 1 - k] - came[k]).count() / double(n - 1 - 2 * k);
  const double share = busy(*device, serials);
  std::string again;
  for (const U at : made.again_at) again += (again.empty() ? "" : ",") + std::to_string(asked[at]);
  std::printf("{\"frames\":%zu,\"seconds\":%.3f,\"steady_ms\":%.3f,\"busy\":%.3f,\"described_ms\":%.3f,\"key_views\":%zu,\"lit\":%u,\"room_mb\":%.0f,\"shared_mb\":%.0f,\"least_mb\":%.0f,\"taken_mb\":%.0f,\"again\":%u,\"again_at\":[%s]}\n", asked.size(), made.seconds, steady, share, made.described_ms,
              keys.size(), made.key_lights, double(made.room) / (1 << 20), double(made.shared) / (1 << 20), double(made.least) / (1 << 20),
              double(made.taken) / (1 << 20), made.again, again.c_str());
  device->wait(device->mark());
  return 0;
} catch (const std::exception& e) {
  std::cerr << "pld-sky-frames: " << e.what() << '\n';
  return 1;
}
