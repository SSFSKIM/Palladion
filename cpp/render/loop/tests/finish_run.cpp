// The finish over a composed light from a file, by hand: its picture, and what each of its passes takes on the GPU.
//
//   pld-finish-run LIGHT WIDTH HEIGHT [out=FILE] [light=FILE] [laps=N] [scale=K] [output=NAME] [exposure=1] [bloom=.28] [from=1.35] [halation=.16] [glare=1] [vignette=.724] [contrast=1.22] [pivot=.92]
//                  [saturation=1.05] [contrast_color=1] [shadows=r,g,b] [lights=r,g,b] [grain=.007] [frame=N] [half_height=.2] [bits=8] [look=1, of 3D light]
//
// LIGHT: WIDTH x HEIGHT pixels of four halves (display-linear, white 1, exposure in it), row by row; `scale` makes a picture K
// times as large of it. `out`: 8-bit RGBA. `light`: the finished picture before its codes, display-linear, four floats a pixel
// (tests/reference/finish.py reads it); `bits`: of the samples it is dithered for, 24 for next to no dither. With `laps`, a line for each pass: least, median and p90 in microseconds, of a
// video's two planes, with the finish and without; then run it alone, with the clocks held (tools/measure --hold-clocks) and
// without validation (PALLADION_GPU_NO_VALIDATION=1).
#include <cstdio>
#include <fstream>
#include <iterator>

#include "finish_world.h"

using namespace palladion;
using namespace palladion::render::loop;

int main(int argc, char** argv) try {
  if (argc < 4) throw std::invalid_argument("usage: LIGHT WIDTH HEIGHT [name=value...]");
  using U = std::uint32_t;
  U width = U(std::stoul(argv[2])), height = U(std::stoul(argv[3])), scale = 1;
  Finish f;
  FinishFrame frame{finish_seed(0)};
  std::string out, linear;
  int laps = 0, bits = 0;
  for (int i = 4; i < argc; ++i) {
    const std::string arg = argv[i], name = arg.substr(0, arg.find('=')), value = arg.substr(arg.find('=') + 1);
    const std::map<std::string, float*> numbers{{"exposure", &f.exposure}, {"bloom", &f.bloom}, {"from", &f.bloom_from}, {"halation", &f.halation}, {"glare", &f.glare}, {"vignette", &f.vignette}, {"contrast", &f.contrast}, {"pivot", &f.pivot}, {"saturation", &f.saturation}, {"contrast_color", &f.contrast_color}, {"grain", &f.grain}};
    const auto three = [&](std::array<float, 3>& to) {
      if (std::sscanf(value.c_str(), "%f,%f,%f", &to[0], &to[1], &to[2]) != 3) throw std::invalid_argument(arg);
    };
    if (const auto n = numbers.find(name); n != numbers.end()) *n->second = std::stof(value);
    else if (name == "shadows") three(f.shadows);
    else if (name == "lights") three(f.lights);
    else if (name == "half_height") frame.half_height = std::stof(value);
    else if (name == "out") out = value;
    else if (name == "light") linear = value;
    else if (name == "bits") bits = std::stoi(value);
    else if (name == "laps") laps = std::stoi(value);
    else if (name == "scale") scale = U(std::stoul(value));
    else if (name == "look") frame.look = U(std::stoul(value));
    else if (name == "frame") frame.grain_seed = finish_seed(std::stoll(value));
    else if (name == "output") frame.output = ir::output_transform_of(value).value();
    else throw std::invalid_argument(arg);
  }
  std::ifstream file(argv[1], std::ios::binary);
  const std::vector<char> bytes{std::istreambuf_iterator<char>(file), {}};
  if (bytes.size() != std::size_t(width) * height * 8) throw std::runtime_error("the light is not of that size");
  std::vector<std::uint16_t> halves(bytes.size() / 2);
  std::memcpy(halves.data(), bytes.data(), bytes.size());
  reference::Light light(width * scale, height * scale);
  for (U y = 0; y < light.height; ++y)
    for (U x = 0; x < light.width; ++x) {
      const double ax = (x + 0.5) / scale - 0.5, ay = (y + 0.5) / scale - 0.5;
      const int ix = int(std::floor(ax)), iy = int(std::floor(ay));
      for (int j = 0; j < 2; ++j)
        for (int i = 0; i < 2; ++i) {
          const double w = (i ? ax - ix : 1 - ax + ix) * (j ? ay - iy : 1 - ay + iy);
          if (w == 0) continue;
          const std::size_t at = 4 * (std::size_t(std::clamp(iy + j, 0, int(height) - 1)) * width + std::size_t(std::clamp(ix + i, 0, int(width) - 1)));
          for (std::size_t c = 0; c < 3; ++c) light.at(x, y)[c] += w * reference::half_value(halves[at + c]);
        }
    }
  std::string why;
  const auto device = gpu::testkit::open(gpu::testkit::options(), &why);
  if (!device) throw std::runtime_error("no device: " + why);
  test::FinishShot shot;
  shot.light = &light;
  shot.finish = f;
  shot.frame = frame;
  shot.prepare();
  const bool wide = frame.output != ir::OutputTransform::Srgb;
  if (wide) shot.frame.bits = 10;
  if (bits) shot.frame.bits = U(bits);
  if (!linear.empty()) {
    const auto picture = test::FinishRun(*device, {.light = true})(shot, graph::OutputKind::Rgba8);
    std::ofstream(linear, std::ios::binary).write(reinterpret_cast<const char*>(picture.data()), std::streamsize(picture.size()));
  }
  test::FinishRun run(*device, {.wide = wide});
  if (!out.empty()) {
    const auto picture = run(shot, graph::OutputKind::Rgba8);
    std::ofstream(out, std::ios::binary).write(reinterpret_cast<const char*>(picture.data()), std::streamsize(picture.size()));
  }
  if (laps) {
    const auto validation = device->validationState();
    std::printf("{\"device\": \"%s\", \"validation\": %s, \"width\": %u, \"height\": %u}\n", device->facts().adapter.c_str(), validation.api || validation.shader ? "true" : "false", light.width, light.height);
    std::map<std::string, std::vector<std::uint64_t>> times;
    std::vector<std::string> order;
    struct Arm {
      const char* name;
      Finish finish;
      bool finished;
    };
    std::vector<Arm> arms{{"none", f, false}, {"all", f, true}};
    Finish part = f;
    part.grain = 0, part.contrast = part.saturation = 1, part.shadows = part.lights = {};
    arms.push_back({"spread alone", part, true});
    part = f, part.bloom = part.halation = 0;
    arms.push_back({"grade and grain", part, true});
    arms.push_back({"the bend alone", {}, true});
    for (int lap = -2; lap < laps; ++lap)
      for (const Arm& a : arms) {
        shot.finish = a.finish, shot.finished = a.finished, shot.frame.above_white = true;
        test::FinishTimes t;
        run(shot, wide ? graph::OutputKind::Surface10 : graph::OutputKind::Surface, {.timed = true, .each = true}, &t);
        if (lap < 0) continue;
        double sum = 0;
        for (const auto& [pass, ns] : t.passes) {
          const std::string name = std::string(a.name) + ": " + pass;
          if (!times.contains(name)) order.push_back(name);
          times[name].push_back(ns);
          if (pass.find("capture") == std::string::npos && pass.find("check.light") == std::string::npos) sum += double(ns);
        }
        const std::string name = std::string(a.name) + ": SUM";
        if (!times.contains(name)) order.push_back(name);
        times[name].push_back(std::uint64_t(sum));
      }
    for (const std::string& name : order) {
      auto v = times[name];
      std::ranges::sort(v);
      const auto at = [&](double q) { return double(v[std::size_t(q * double(v.size() - 1) + 0.5)]) / 1000; };
      std::printf("%-60s %8.1f %8.1f %8.1f\n", name.c_str(), at(0), at(0.5), at(0.9));
    }
  }
  return 0;
} catch (const std::exception& e) {
  std::fprintf(stderr, "pld-finish-run: %s\n", e.what());
  return 1;
}
