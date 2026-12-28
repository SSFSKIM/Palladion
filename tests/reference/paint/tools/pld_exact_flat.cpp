// pld-exact-flat: one frame of a package without 3D, by exact area.
//
//   pld-exact-flat PACKAGE --frame N --size WxH [--steps N --angle A] [--tolerance CODES] [--only FILE]
//                  [--threads N] [--scene NAME] --out DIR
//
// Writes DIR/picture.f32 and error.f32 (RGB float32; sRGB-encoded, and codes), picture.png and record.json. Where light of
// layers in the world is above white, picture.f32 keeps it; bent.f32 and the PNG are as a screen shows it.
// Exit status: 0 drawn; 3 refused, naming what isn't drawn; 2 an error.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <thread>

#include "../../scene/clips.h"
#include "../../scene/package.h"
#include "../../scene/paints.h"
#include "../../tools/cli.h"
#include "palladion/eval/opened_package.h"
#include "palladion/reference/scene_picture.h"
#include "palladion/reference/flat_frame.h"
#include "palladion/reference/image.h"
#include "palladion/reference/picture.h"

using namespace palladion;
using namespace palladion::reference;

int main(int argc, char** argv) {
  try {
    cli::Args a{{argv + 1, argv + argc}};
    std::string package, scene, out, only_path;
    long long frame = -1;
    int width = 0, height = 0, threads = std::max(1, int(std::thread::hardware_concurrency()) / 4);
    double tolerance = 0.25;
    eval::Shutter shutter;
    while (a.more()) {
      const std::string k = a.next("argument");
      if (k == "--frame") frame = std::stoll(a.next(k));
      else if (k == "--size") std::tie(width, height) = cli::parse_size(a.next(k));
      else if (k == "--steps") shutter.steps = std::uint32_t(std::stoul(a.next(k)));
      else if (k == "--angle") shutter.angle = std::uint32_t(std::stoul(a.next(k)));
      else if (k == "--tolerance") tolerance = std::stod(a.next(k));
      else if (k == "--scene") scene = a.next(k);
      else if (k == "--only") only_path = a.next(k);
      else if (k == "--threads") threads = std::stoi(a.next(k));
      else if (k == "--out") out = a.next(k);
      else if (package.empty() && k.rfind("--", 0) != 0) package = k;
      else throw std::runtime_error("unknown argument " + k);
    }
    if (package.empty() || frame < 0 || width == 0 || out.empty())
      throw std::runtime_error("usage: pld-exact-flat PACKAGE --frame N --size WxH --out DIR");
    ir::Diagnostics said;
    const auto opened = eval::OpenedPackage::open(read_file(package), said);
    const eval::SceneEvaluator* evaluator = opened ? opened->evaluator(said) : nullptr;
    if (evaluator == nullptr) {
      for (const auto& d : said.items()) std::cerr << d.to_json() << "\n";
      return 2;
    }
    scene::refuse_read_otherwise(opened->container());
    const scene::ShaderPaints paints(threads);
    const Views views(opened);
    const scene::Clips clips(scene::Clips::usual_blobs());
    if (frame >= evaluator->duration()) throw std::runtime_error("the scene has " + std::to_string(evaluator->duration()) + " frames");
    std::vector<std::uint8_t> only;
    if (!only_path.empty()) {
      only = read_file(only_path);
      if (only.size() != std::size_t(width) * std::size_t(height)) throw std::runtime_error("--only has another size");
    }
    const auto start = std::chrono::steady_clock::now();
    refuse_effects(opened->container(), evaluator->evaluate(evaluator->grid().frame_start(frame)));
    const FlatFrame f = draw_flat(opened->container(), *evaluator, frame, shutter, width, height, tolerance,
                                  only.empty() ? nullptr : only.data(), threads);
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    std::filesystem::create_directories(out);
    write_raw(out + "/picture.f32", f.rgb.data(), f.rgb.size() * sizeof(float));
    write_raw(out + "/error.f32", f.error.data(), f.error.size() * sizeof(float));
    const std::vector<float>& shown = f.bent.empty() ? f.rgb : f.bent;
    if (!f.bent.empty()) write_raw(out + "/bent.f32", f.bent.data(), f.bent.size() * sizeof(float));
    ImageU8 png{width, height, 3, {}};
    png.v.reserve(shown.size());
    for (float v : shown) png.v.push_back(to_code(std::isfinite(v) ? v : 0));
    write_png(out + "/picture.png", png);
    std::vector<float> sorted = f.error;
    std::sort(sorted.begin(), sorted.end());
    const auto over = sorted.end() - std::upper_bound(sorted.begin(), sorted.end(), float(tolerance));
    double sum = 0;
    for (float e : sorted) sum += double(e);
    cli::Json j;
    j.obj().kv("package", opened->container().package_hash.hex()).kv("frame", frame).kv("width", width).kv("height", height);
    j.kv("scene", scene.empty() ? std::filesystem::path(package).stem().string() : scene);
    j.key("shutter").obj().kv("steps", int(shutter.steps));
    if (shutter.steps > 1) j.kv("angle", int(shutter.angle)).kv("instants", f.instants);
    j.end().kv("renderer", "exact-2d/8").kv("tolerance", tolerance);
    j.kv("error_mean", sum / double(sorted.size())).kv("error_p999", double(sorted[std::size_t(double(sorted.size() - 1) * 0.999)]));
    j.kv("error_max", double(sorted.back())).kv("values_over_tolerance", (long long)over);
    if (f.layers > 0) {
      double most = 0;
      for (float v : f.rgb) most = std::max(most, std::isfinite(v) ? double(v) : 0.0);
      j.kv("layers", f.layers).kv("brightest", most);  // encoded
    }
    j.kv("traced_curves", f.traced).kv("traced_departure_pixels", f.traced_departure);
    j.kv("seconds", seconds).kv("threads", threads).end();
    cli::write_text(out + "/record.json", j.text());
    std::cout << j.text() << "\n";
    return 0;
  } catch (const Refused& e) {
    std::cerr << "refused: " << e.what() << "\n";
    return 3;
  } catch (const std::exception& e) {
    std::cerr << "error: " << e.what() << "\n";
    return 2;
  }
}
