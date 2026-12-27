// pld-arrived: the light that comes to the places of a package's frame (engine.light_arrived), as arrived.v1's bytes.
//
//   pld-arrived PACKAGE OUT WIDTH HEIGHT CELL WAYS FRAMES [REPEAT]
//       CELL: 1, 2, 4 or 8 pixels a side; WAYS of each place, by the cosine and by its lobe; FRAMES: a,b,c. Writes them one after another to OUT,
//       and a line of JSON on standard output for each: how many of the places are lit, and each pass's milliseconds, the least of REPEAT.
#include <cstdio>
#include <cstring>
#include <iostream>
#include <map>
#include <sstream>
#include <stdexcept>

#include "arrived_here.h"
#include "palladion/render/source/package.h"

namespace {
using namespace palladion;
using namespace palladion::render;
using U = std::uint32_t;
void require(bool ok, const std::string& why) {
  if (!ok) throw std::runtime_error(why);
}
}  // namespace

int main(int argc, char** argv) try {
  testing::InitGoogleTest();  // the harness tells its faults as a test's
  require(argc >= 8, "usage: pld-arrived PACKAGE OUT WIDTH HEIGHT CELL WAYS FRAMES [REPEAT]");
  ir::Diagnostics diagnostics;
  const std::shared_ptr<const scene::OpenedScene> scene = scene::OpenedScene::open_file(argv[1], diagnostics);
  for (const auto& item : diagnostics.items()) std::cerr << item.to_json() << '\n';
  require(scene != nullptr, "the package does not open");
  std::string why;
  gpu::DeviceOptions options;
  if (const char* adapter = std::getenv("PALLADION_GPU_ADAPTER")) options.adapter = adapter;
  options.rays = true;
  auto device = gpu::Device::create(options, &why);
  require(device != nullptr, why);
  require(device->facts().rays.enabled, gpu::rayRefusal(device->facts()));
  traced::test::ArrivedWorld world(*device);
  world.width = U(std::stoul(argv[3])), world.height = U(std::stoul(argv[4]));
  const traced::Arrived how{U(std::stoul(argv[5])), U(std::stoul(argv[6]))};
  const int repeat = argc > 8 ? std::stoi(argv[8]) : 1;
  std::FILE* out = std::fopen(argv[2], "wb");
  require(out, std::string("cannot write ") + argv[2]);
  source::Describer describer(scene);
  std::stringstream asked(argv[7]);
  for (std::string part; std::getline(asked, part, ',');) {
    ir::Diagnostics d;
    const auto shown = describer.describe(std::stoll(part), {}, d);
    for (const auto& item : d.items()) std::cerr << item.to_json() << '\n';
    require(shown && source::has_3d(*shown), "frame " + part + " has no 3D");
    std::vector<std::uint8_t> bytes;
    std::map<std::string, double> least;
    for (int k = 0; k < repeat; ++k) {
      std::vector<std::pair<std::string, std::uint64_t>> times;
      std::map<std::string, double> now;
      world(shown, [&](const ir::Hash& id) { return scene->evaluator().resource(id).value_or(std::span<const std::uint8_t>{}); }, how, bytes, &times);
      require(!testing::Test::HasFailure(), "frame " + part + " failed");
      for (const auto& [name, ns] : times) now[name] += double(ns) * 1e-6;
      for (const auto& [name, ms] : now) least[name] = k ? std::min(least[name], ms) : ms;
    }
    require(std::fwrite(bytes.data(), 1, bytes.size(), out) == bytes.size(), "cannot write");
    U lit = 0;
    for (std::size_t k = 0; k < bytes.size(); k += render::view3d::kArrivedBytes) {
      U word;
      std::memcpy(&word, bytes.data() + k + 12, 4);
      lit += word >> 25 != 0;
    }
    std::printf("{\"frame\":%s,\"places\":%zu,\"lit\":%u", part.c_str(), bytes.size() / render::view3d::kArrivedBytes, lit);
    for (const auto& [name, ms] : least) std::printf(",\"%s\":%.2f", name.c_str(), ms);
    std::printf("}\n");
    std::fflush(stdout);
  }
  std::fclose(out);
  require(!device->errorCount(), "GPU errors");
  device->wait(device->mark());
  return 0;
} catch (const std::exception& e) {
  std::cerr << "pld-arrived: " << e.what() << '\n';
  return 1;
}
