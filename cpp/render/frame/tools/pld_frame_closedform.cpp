// pld-frame-closedform: every closed-form fixture of K4.b's registry (S3's, K6's, C9's and C4's) through the frame
// entry point on one backend, under its validation, judged in process within FD15; the frames are
// written as PNG for the gate's cross-host comparison (ci/jobs.d/k6.toml).
//
//   pld-frame-closedform --out DIR [--backend metal|vulkan] [--transparency VARIANT] [NAME...]
//
// The preset chooses tier1.transparency's variant (FD8: tile on Metal with tile memory, else
// abuf_px_cs); --transparency renders with the one it names instead.
// Writes DIR/frames/<name>.png and DIR/results.json. Exit 0 when every fixture passes and the device
// reported no error, 1 otherwise, 2 on a usage error or when there is no device.
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "closedform_render.h"
#include "palladion/reference/image.h"

namespace rhi = palladion::rhi;
namespace cf = palladion::reference::closedform;
namespace fs = std::filesystem;

int main(int argc, char** argv) {
  std::string out;
#ifdef __APPLE__
  rhi::Backend backend = rhi::Backend::Metal;
#else
  rhi::Backend backend = rhi::Backend::Vulkan;
#endif
  std::vector<std::string> names;
  std::string transparency;
  const char* usage = "usage: pld-frame-closedform --out DIR [--backend metal|vulkan] [--transparency VARIANT] [NAME...]\n";
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--out" && i + 1 < argc) {
      out = argv[++i];
    } else if (a == "--backend" && i + 1 < argc) {
      const std::string b = argv[++i];
      if (b == "metal") backend = rhi::Backend::Metal;
      else if (b == "vulkan") backend = rhi::Backend::Vulkan;
      else {
        std::fprintf(stderr, "unknown backend %s\n", b.c_str());
        return 2;
      }
    } else if (a == "--transparency" && i + 1 < argc) {
      transparency = argv[++i];
    } else if (a.rfind("--", 0) == 0) {
      std::fprintf(stderr, "%s", usage);
      return 2;
    } else {
      names.push_back(a);
    }
  }
  if (out.empty()) {
    std::fprintf(stderr, "%s", usage);
    return 2;
  }
  rhi::DeviceOptions o;
  o.validation = true;
  uint32_t errors = 0;
  o.onError = [&errors](const char* m) {
    if (errors++ < 20) std::fprintf(stderr, "backend error: %s\n", m);
  };
  std::unique_ptr<rhi::Device> dev = rhi::createDevice(backend, o);
  if (!dev) {
    std::fprintf(stderr, "no %s device\n", rhi::backendName(backend));
    return 2;
  }
  if (!dev->caps().validation) {
    std::fprintf(stderr, "validation is not active on the %s device\n", rhi::backendName(backend));
    return 2;
  }
  fs::create_directories(fs::path(out) / "frames");
  const std::vector<cf::Result> results = cf::run(
      [&](const cf::RenderInput& in) {
        cf::Rendered r = palladion::render::frame::testing::render(*dev, in, {}, transparency);
        palladion::reference::ImageU8 img;
        img.width = int(r.width);
        img.height = int(r.height);
        img.channels = 4;
        img.v = r.rgba8;
        palladion::reference::write_png((fs::path(out) / "frames" / (in.name + ".png")).string(), img);
        return r;
      },
      names);
  std::ofstream(fs::path(out) / "results.json") << cf::to_json(results);
  int failed = 0;
  for (const cf::Result& r : results) {
    std::printf("%-28s %s  max %.0f code(s), %llu beyond, entity %llu/%llu mismatched%s%s\n", r.name.c_str(), r.pass ? "pass" : "FAIL",
                r.max_code_diff, (unsigned long long)r.pixels_beyond_tolerance, (unsigned long long)r.entity_mismatches,
                (unsigned long long)r.entity_checked, r.error.empty() ? "" : ": ", r.error.c_str());
    failed += !r.pass;
  }
  errors = std::max(errors, dev->errorCount());
  std::printf("%s (%s): %zu fixtures, %d failed, %u backend errors\n", rhi::backendName(backend), dev->caps().adapter.c_str(),
              results.size(), failed, errors);
  return failed || errors ? 1 : 0;
}
