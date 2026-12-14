// pld-overlay2d-strips: the adapter's standing proof over built packages (C12 N4's 2D nodes, D4).
//
//   pld-overlay2d-strips [--steps 1,8] [--widths 8,16,32,64] [--size 640x360] [--mode hybrid64|analytic|mask64]
//                        [--frames a:b] <package>...
//
// For every frame of every package (N1's frame program: OpenedScene and a Worker describe each frame), under each
// shutter-step count, per logical step and at each wide-tile width: the adapter's strips for the described step against
// overlay_lists(to_snapshot(d))'s (strips_compare.h). One JSON line per package and step count: the frames and logical
// steps compared against the count the descriptions say (frames x steps x widths), the differing, the frames N1 refused,
// the PathData parses per frame (the node's cache, kept across frames, against today's, which parses per frame), and the
// first difference. Exits 0 when every line reads 0 differing, 0 refused and full coverage.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <string>
#include <vector>

#include "palladion/render/tier0/thread_pool.h"
#include "palladion/scene/frame_program.h"
#include "strips_compare.h"

using namespace palladion;
using namespace palladion::render;

namespace {

std::vector<std::uint32_t> list(const std::string& s) {
  std::vector<std::uint32_t> out;
  std::size_t at = 0;
  while (at <= s.size()) {
    const std::size_t comma = s.find(',', at);
    out.push_back(std::uint32_t(std::stoul(s.substr(at, comma - at))));
    if (comma == std::string::npos) break;
    at = comma + 1;
  }
  return out;
}

[[noreturn]] void usage(const char* why) {
  std::fprintf(stderr, "pld-overlay2d-strips: %s\nusage: pld-overlay2d-strips [--steps 1,8] [--widths 8,16,32,64] "
                       "[--size WxH] [--mode hybrid64|analytic|mask64] [--frames a:b] <package>...\n", why);
  std::exit(2);
}

std::string escape(const std::string& s) {
  std::string o;
  for (char c : s) {
    if (c == '"' || c == '\\') o += '\\';
    o += (c == '\n' ? ' ' : c);
  }
  return o;
}

}  // namespace

int main(int argc, char** argv) {
  std::vector<std::uint32_t> steps{1, 8}, widths{8, 16, 32, 64};
  int width = 640, height = 360;
  tier0::Mode mode = tier0::Mode::Hybrid64;
  std::int64_t first = 0, last = -1;
  std::vector<std::string> packages;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    const auto value = [&]() -> std::string {
      if (i + 1 >= argc) usage(("no value for " + a).c_str());
      return argv[++i];
    };
    if (a == "--steps") steps = list(value());
    else if (a == "--widths") widths = list(value());
    else if (a == "--size") {
      const std::string v = value();
      const std::size_t x = v.find('x');
      if (x == std::string::npos) usage("--size WxH");
      width = std::stoi(v.substr(0, x));
      height = std::stoi(v.substr(x + 1));
    } else if (a == "--mode") {
      const std::string v = value();
      mode = v == "analytic" ? tier0::Mode::Analytic : v == "mask64" ? tier0::Mode::Mask64 : tier0::Mode::Hybrid64;
    } else if (a == "--frames") {
      const std::string v = value();
      const std::size_t c = v.find(':');
      if (c == std::string::npos) usage("--frames a:b");
      first = std::stoll(v.substr(0, c));
      last = std::stoll(v.substr(c + 1));
    } else if (!a.empty() && a[0] == '-') usage(("unknown flag " + a).c_str());
    else packages.push_back(a);
  }
  if (packages.empty()) usage("no package");
  tier0::ThreadPool pool(0);
  tier0::StripBuilder builder(pool);
  bool ok = true;
  for (const std::string& path : packages) {
    ir::Diagnostics diags;
    const auto scene = scene::OpenedScene::open_file(path, diags);
    if (!scene) {
      std::printf("{\"package\": \"%s\", \"error\": \"does not open\"}\n", escape(path).c_str());
      ok = false;
      continue;
    }
    const overlay2d::Resources resources = [&](const ir::Hash& h) -> std::span<const std::uint8_t> {
      const auto r = scene->evaluator().resource(h);
      return r ? *r : std::span<const std::uint8_t>{};
    };
    const std::int64_t end = last < 0 ? scene->duration() : std::min<std::int64_t>(last, scene->duration());
    for (std::uint32_t n : steps) {
      scene::Worker worker(scene);
      overlay2d::PathCache cache;  // the node's: kept across frames on a worker
      overlay2d::test::StripsResult r;
      std::uint64_t frames = 0, refused_frames = 0, expected = 0, today_parses = 0, with_resources = 0;
      const auto t0 = std::chrono::steady_clock::now();
      for (std::int64_t f = first; f < end; ++f) {
        ir::Diagnostics fd;
        const auto d = worker.describe(f, n, fd);
        if (!d) {
          ++refused_frames;
          continue;
        }
        ++frames;
        if (d->overlay.empty()) continue;
        expected += std::uint64_t(n) * widths.size();
        std::set<std::array<std::uint8_t, 32>> distinct;  // today parses each resource once per frame
        for (const auto& st : d->overlay)
          for (const scene::Draw2* dr : st->draws)
            if (dr->geometry.kind == scene::GeometryRef::Kind::Resource) distinct.insert(dr->geometry.hash.bytes);
        today_parses += distinct.size();
        with_resources += !distinct.empty();
        for (std::uint32_t w : widths)
          overlay2d::test::compare_strips(*d, n, width, height, resources, int(w), mode, builder, cache, r,
                                          "frame " + std::to_string(f));
      }
      const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
      const bool line_ok = r.differing == 0 && refused_frames == 0 && r.steps == expected && r.both_refused == 0 &&
                           frames == std::uint64_t(end - first);
      ok &= line_ok;
      std::printf(
          "{\"package\": \"%s\", \"shutter_steps\": %u, \"size\": [%d, %d], \"widths\": %zu, \"frames\": %llu, "
          "\"frames_expected\": %lld, \"frames_refused\": %llu, \"logical_steps_compared\": %llu, "
          "\"logical_steps_expected\": %llu, \"differing\": %llu, \"refused_one_side\": %llu, \"refused_both\": %llu, "
          "\"parses_per_frame\": %.4f, \"parses_per_frame_today\": %.4f, \"seconds\": %.1f, \"ok\": %s, \"first\": \"%s\"}\n",
          escape(path).c_str(), n, width, height, widths.size(), (unsigned long long)frames, (long long)(end - first),
          (unsigned long long)refused_frames, (unsigned long long)r.steps, (unsigned long long)expected,
          (unsigned long long)r.differing, (unsigned long long)r.refused, (unsigned long long)r.both_refused,
          frames ? double(cache.parses()) / double(frames) : 0.0, frames ? double(today_parses) / double(frames) : 0.0,
          secs, line_ok ? "true" : "false", escape(r.first).c_str());
      std::fflush(stdout);
      (void)with_resources;
    }
  }
  return ok ? 0 : 1;
}
