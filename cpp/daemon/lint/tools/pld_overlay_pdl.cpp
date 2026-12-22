// pld-overlay-pdl: one frame's evaluated 2D overlay of a package, as PDL for `pld-exact`
// (C1 G5; overlay_pdl.h). It evaluates the package with K1's evaluator and links nothing of
// the renderer.
//
//   pld-overlay-pdl PACKAGE --frame N --size WxH --out FILE.pdl [--shutter-angle DEGREES]
//                   [--shutter-steps K] [--stroke-tolerance PX] [--json FILE]
//
// --size is the output the frame is compared at (a render's frames.json gives it);
// --shutter-angle and --shutter-steps are the render's own options and draw what they draw there (neither: no
// blur). --json writes what was
// converted: the package hash, frame, scale, background and counts.
//
// Exit status: 0 written; 1 the package, the frame or the conversion was refused (the message
// names why); 2 a usage error.
#include <cinttypes>
#include <cstdio>
#include <cstring>
#include <exception>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "palladion/daemon/lint/overlay_pdl.h"
#include "palladion/eval/scene.h"
#include "palladion/ir/container.h"

namespace ir = palladion::ir;
namespace S = palladion::schema;
namespace lint = palladion::daemon::lint;

namespace {

const char* kUsage =
    "usage: pld-overlay-pdl PACKAGE --frame N --size WxH --out FILE.pdl [--shutter-angle DEGREES]\n"
    "                       [--shutter-steps K] [--stroke-tolerance PX] [--json FILE]\n";

struct Usage : std::runtime_error {
  using std::runtime_error::runtime_error;
};

long long integer(const std::string& flag, const std::string& v, long long lo, long long hi) {
  std::size_t used = 0;
  long long n = 0;
  try {
    n = std::stoll(v, &used);
  } catch (const std::exception&) {
    used = 0;
  }
  if (used != v.size() || v.empty() || n < lo || n > hi) throw Usage(flag + " takes an integer from " +
                                                                    std::to_string(lo) + ", got '" + v + "'");
  return n;
}

bool write(const std::string& path, const void* data, std::size_t n) {
  FILE* f = std::fopen(path.c_str(), "wb");
  if (!f) return false;
  const bool ok = std::fwrite(data, 1, n, f) == n;
  return std::fclose(f) == 0 && ok;
}

}  // namespace

int main(int argc, char** argv) {
  std::string package, out, json;
  long long frame = -1, width = 0, height = 0, steps = 0, angle = 0;
  double tolerance = lint::OverlayPdlOptions{}.stroke_tolerance_px;
  try {
    std::vector<std::string> args(argv + 1, argv + argc);
    for (std::size_t i = 0; i < args.size(); ++i) {
      const std::string& a = args[i];
      auto value = [&]() -> std::string {
        if (i + 1 >= args.size()) throw Usage(a + " needs a value");
        return args[++i];
      };
      if (a == "--frame") frame = integer(a, value(), 0, 1LL << 40);
      else if (a == "--size") {
        const std::string v = value();
        const std::size_t x = v.find('x');
        if (x == std::string::npos) throw Usage("--size takes WxH, got '" + v + "'");
        width = integer("--size", v.substr(0, x), 1, 1 << 20);
        height = integer("--size", v.substr(x + 1), 1, 1 << 20);
      } else if (a == "--out") out = value();
      else if (a == "--json") json = value();
      else if (a == "--shutter-steps") steps = integer(a, value(), 1, 1 << 16);
      else if (a == "--shutter-angle") angle = integer(a, value(), 1, 360);
      else if (a == "--stroke-tolerance") {
        const std::string v = value();
        try {
          tolerance = std::stod(v);
        } catch (const std::exception&) {
          throw Usage("--stroke-tolerance takes pixels, got '" + v + "'");
        }
        if (!(tolerance > 0)) throw Usage("--stroke-tolerance must be positive");
      } else if (a == "-h" || a == "--help") {
        std::fputs(kUsage, stdout);
        return 0;
      } else if (!a.empty() && a[0] != '-' && package.empty()) package = a;
      else throw Usage("unexpected argument '" + a + "'");
    }
    if (package.empty() || out.empty() || frame < 0 || width == 0) throw Usage("PACKAGE, --frame, --size and --out are required");
  } catch (const Usage& e) {
    std::fprintf(stderr, "pld-overlay-pdl: %s\n%s", e.what(), kUsage);
    return 2;
  }

  std::string error;
  std::optional<std::vector<std::uint8_t>> bytes = ir::read_file(package, error);
  if (!bytes) {
    std::fprintf(stderr, "pld-overlay-pdl: %s\n", error.c_str());
    return 1;
  }
  ir::Diagnostics d;
  std::optional<ir::Container> c = ir::parse_container(*bytes, ir::Verify::Full, d);
  std::optional<palladion::eval::SceneEvaluator> ev;
  if (c) ev = palladion::eval::SceneEvaluator::create(*c, d);
  S::PresetSettingsT settings;
  settings.shutter_steps = 1;
  palladion::eval::choose_shutter(settings, std::uint32_t(steps), std::uint32_t(angle));
  const auto shutter = palladion::eval::Shutter::of(settings);
  std::optional<std::vector<std::uint8_t>> snap;
  if (ev) snap = ev->snapshot(frame, shutter, d);
  if (!snap) {
    std::fprintf(stderr, "pld-overlay-pdl: %s frame %lld refused:\n", package.c_str(), frame);
    for (const auto& item : d.items()) std::fprintf(stderr, "  %s\n", item.message.c_str());
    return 1;
  }
  lint::OverlayPdlOptions opt;
  opt.width = int(width);
  opt.height = int(height);
  opt.stroke_tolerance_px = tolerance;
  lint::OverlayPdlStats st;
  std::vector<std::uint8_t> pdl;
  const S::FrameSnapshot* fs = flatbuffers::GetRoot<S::FrameSnapshot>(snap->data());
  try {
    pdl = lint::overlay_pdl(*fs, [&](const ir::Hash& h) { return ev->resource(h); }, opt, &st);
  } catch (const std::exception& e) {
    std::fprintf(stderr, "pld-overlay-pdl: frame %lld: %s\n", frame, e.what());
    return 1;
  }
  if (!write(out, pdl.data(), pdl.size())) {
    std::fprintf(stderr, "pld-overlay-pdl: cannot write %s\n", out.c_str());
    return 1;
  }
  const S::Vec3f& bg = *fs->view()->background();
  char text[1024];
  std::snprintf(text, sizeof text,
                "{\n  \"tool\": \"pld-overlay-pdl\",\n  \"package_hash\": \"%s\",\n  \"frame\": %lld,\n"
                "  \"size\": [%lld, %lld],\n  \"frame_size\": [%.9g, %.9g],\n  \"pixels_per_unit\": %.17g,\n"
                "  \"shutter_steps\": %u,\n  \"shutter_angle\": %u,\n  \"stroke_tolerance_px\": %.9g,\n  \"background\": [%.9g, %.9g, %.9g],\n"
                "  \"fills\": %zu,\n  \"strokes\": %zu,\n  \"resource_paths\": %zu,\n  \"inline_paths\": %zu,\n"
                "  \"verbs\": %zu,\n  \"points\": %zu,\n  \"bytes\": %zu\n}\n",
                c->package_hash.hex().c_str(), frame, width, height, double(fs->view()->frame_size()->x()),
                double(fs->view()->frame_size()->y()), st.scale, shutter.steps, shutter.angle, tolerance, double(bg.x()), double(bg.y()),
                double(bg.z()), st.fills, st.strokes, st.resource_paths, st.inline_paths, st.verbs, st.points,
                pdl.size());
  if (!json.empty() && !write(json, text, std::strlen(text))) {
    std::fprintf(stderr, "pld-overlay-pdl: cannot write %s\n", json.c_str());
    return 1;
  }
  std::fprintf(stderr, "pld-overlay-pdl: frame %lld: %zu fills, %zu strokes, %zu bytes\n", frame, st.fills, st.strokes,
               pdl.size());
  return 0;
}
