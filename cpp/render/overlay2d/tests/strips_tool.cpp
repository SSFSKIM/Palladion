// pld-overlay2d-strips: the adapter's standing proof over built packages (C12 N4's 2D nodes, D4).
//
//   pld-overlay2d-strips [--steps 1,8] [--widths 8,16,32,64] [--size 640x360] [--mode hybrid64|analytic|mask64]
//                        [--frames a:b] <package>...
//   pld-overlay2d-strips --pdl <capture.pdl> [--scales 1,2] [--widths ...] [--mode ...] [--frames a:b]
//
// For every frame of every package (N1's frame program: OpenedScene and a Worker describe each frame), under each
// shutter-step count, per logical step and at each wide-tile width: the adapter's strips for the described step against
// overlay_lists(to_snapshot(d))'s (strips_compare.h). One JSON line per package and step count: the frames and logical
// steps compared against the count the descriptions say (frames x steps x widths), the differing, the frames N1 refused,
// the PathData parses per frame (the node's cache, kept across frames, against today's, which parses per frame), and the
// first difference. Exits 0 when every line reads 0 differing, 0 refused and full coverage.
//
// With --estimate, nothing is compared: per package and step count (or capture scale) and wide-tile width, one JSON
// line of the resolve's estimate under apple_tile's production row (cost.cpp) against the class default, from each
// built section's Work as N3's lowering computes it (finest.h): the frames with a section whose finest chunk (one
// group, at its heaviest counts) is over the bound (refused there, DispatchBound), the largest finest-chunk estimate
// with its frame, and the heaviest single group (its list, index, commands and data words, estimated alone), the most
// chunks a frame's sections take, and the frames' total commands and data words (least and most).
//
// With --pdl, the frames are D20's descriptions of a PDL capture (W-math: wmath.h), one shutter step, at each render
// scale (1: 1080p, 2: 4K for W-math); its line names the capture only as "pdl", never its path, and prints nothing
// derived from it beyond the counts.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "palladion/render/tier0/thread_pool.h"
#include "palladion/scene/frame_program.h"
#include "finest.h"
#include "palladion/graph/registry.h"
#include "strips_compare.h"
#include "wmath.h"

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

/// One summary line's state for --estimate.
struct Estimate {
  graph::Cost row;
  std::uint64_t bound_ps = graph::kAppleTileDispatchNs * 1000;
  std::uint64_t frames = 0, sections = 0, refused_frames = 0, chunks_most = 0;
  std::uint64_t finest_max = 0;
  std::string finest_at;
  std::uint64_t group_max = 0, group_commands = 0, group_words = 0;
  std::string group_at;
  std::uint64_t cmd_min = UINT64_MAX, cmd_max = 0, words_min = UINT64_MAX, words_max = 0;
  std::string error;

  void frame(const scene::FrameDescription& d, std::uint32_t n, int width, int height, const overlay2d::Resources& res,
             int wide_w, tier0::Mode mode, tier0::StripBuilder& builder, overlay2d::PathCache& cache,
             const std::string& label) {
    ++frames;
    bool refused = false;
    std::uint64_t chunks = 0, cmds = 0, words = 0;
    std::set<std::array<std::uint8_t, 32>> seen;
    tier0::Config cfg;
    cfg.mode = mode;
    cfg.wide_w = wide_w;
    for (std::uint32_t k = 0; k < d.overlay.size(); ++k) {
      if (!d.overlay[k] || !seen.insert(d.overlay[k]->hash.bytes).second) continue;
      overlay2d::StepList list;
      tier0::StripBuffer strips;
      try {
        overlay2d::display_list(*d.overlay[k], k, d.view->frame_size, width, height, res, cache,
                                tier0::kFlattenTolerance, list);
        builder.build(list.list, cfg, strips);
      } catch (const std::exception& e) {
        if (error.empty()) error = label + " step " + std::to_string(k) + ": " + e.what();
        continue;
      }
      ++sections;
      const overlay2d::Work w = overlay2d::work_of(strips);
      const overlay2d::test::Cut c = overlay2d::test::cut_of(row, w, bound_ps);
      if (!c.error.empty() && error.empty()) error = c.error;
      refused |= c.over;
      chunks += c.chunks;
      cmds += w.simple.commands + w.complex.commands;
      words += w.simple.data_words + w.complex.data_words;
      if (c.finest_ps > finest_max) {
        finest_max = c.finest_ps;
        finest_at = label + " step " + std::to_string(k);
      }
      // The heaviest single group, estimated alone as a chunk of one group of its own list.
      for (bool complex : {false, true}) {
        const overlay2d::ListWork& l = complex ? w.complex : w.simple;
        for (std::uint32_t g = 0; g < l.groups; ++g) {
          const std::uint32_t first = g * w.tiles_per_group;
          const overlay2d::ListRange r{complex, first, std::min(w.tiles_per_group, l.tiles - first)};
          const overlay2d::ListWork one = overlay2d::range_work(strips, r, w.tiles_per_group);
          std::uint64_t ps = row.dispatches * row.fixed_ps + row.unit_ps;
          for (const auto& [name, coef] : row.counts) {
            if (name == overlay2d::kCommands || name == (complex ? overlay2d::kComplexCommands : overlay2d::kSimpleCommands))
              ps += coef * one.commands;
            if (name == overlay2d::kDataWords || name == (complex ? overlay2d::kComplexDataWords : overlay2d::kSimpleDataWords))
              ps += coef * one.data_words;
          }
          if (ps > group_max) {
            group_max = ps;
            group_commands = one.commands;
            group_words = one.data_words;
            group_at = label + " step " + std::to_string(k) + (complex ? " complex group " : " simple group ") +
                       std::to_string(g);
          }
        }
      }
    }
    refused_frames += refused;
    chunks_most = std::max(chunks_most, chunks);
    cmd_min = std::min(cmd_min, cmds);
    cmd_max = std::max(cmd_max, cmds);
    words_min = std::min(words_min, words);
    words_max = std::max(words_max, words);
  }

  void print(const std::string& what, int width, int height, int wide_w) const {
    std::printf("{\"estimate\": \"%s\", \"size\": [%d, %d], \"width\": %d, \"frames\": %llu, \"sections\": %llu, "
                "\"refused_frames\": %llu, \"bound_ns\": %llu, \"finest_max_ns\": %.1f, \"finest_at\": \"%s\", "
                "\"group_max_ns\": %.1f, \"group_at\": \"%s\", \"group_commands\": %llu, \"group_data_words\": %llu, "
                "\"chunks_most\": %llu, \"frame_commands\": [%llu, %llu], \"frame_data_words\": [%llu, %llu], "
                "\"error\": \"%s\"}\n",
                escape(what).c_str(), width, height, wide_w, (unsigned long long)frames,
                (unsigned long long)sections, (unsigned long long)refused_frames,
                (unsigned long long)(bound_ps / 1000), double(finest_max) / 1000.0, escape(finest_at).c_str(),
                double(group_max) / 1000.0, escape(group_at).c_str(), (unsigned long long)group_commands,
                (unsigned long long)group_words, (unsigned long long)chunks_most,
                (unsigned long long)(frames ? cmd_min : 0), (unsigned long long)cmd_max,
                (unsigned long long)(frames ? words_min : 0), (unsigned long long)words_max, escape(error).c_str());
    std::fflush(stdout);
  }
};

}  // namespace

int main(int argc, char** argv) {
  std::vector<std::uint32_t> steps{1, 8}, widths{8, 16, 32, 64};
  int width = 640, height = 360;
  tier0::Mode mode = tier0::Mode::Hybrid64;
  std::int64_t first = 0, last = -1;
  std::vector<std::string> packages;
  std::string pdl;
  std::vector<std::uint32_t> scales{1, 2};
  bool estimate = false;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    const auto value = [&]() -> std::string {
      if (i + 1 >= argc) usage(("no value for " + a).c_str());
      return argv[++i];
    };
    if (a == "--estimate") estimate = true;
    else if (a == "--steps") steps = list(value());
    else if (a == "--widths") widths = list(value());
    else if (a == "--pdl") pdl = value();
    else if (a == "--scales") scales = list(value());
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
  if (packages.empty() && pdl.empty()) usage("no package");
  tier0::ThreadPool pool(0);
  tier0::StripBuilder builder(pool);
  bool ok = true;
  if (estimate) {
    const auto row = overlay2d::declared_cost(overlay2d::cost_rows(), gpu::DeviceClass::AppleTile);
    if (!row) {
      std::printf("{\"estimate\": \"none\", \"error\": \"apple_tile declares no Cost\"}\n");
      return 1;
    }
    if (!pdl.empty()) {
      const auto run = std::make_unique<overlay2d::test::PdlDescriptions>(perf::pdl::read(pdl));
      const overlay2d::Resources none = [](const ir::Hash&) { return std::span<const std::uint8_t>{}; };
      const std::int64_t end = last < 0 ? run->frames() : std::min<std::int64_t>(last, run->frames());
      for (std::uint32_t scale : scales)
        for (std::uint32_t wi : widths) {
          overlay2d::PathCache cache;
          Estimate e{*row};
          const int w = run->width(float(scale)), h = run->height(float(scale));
          for (std::int64_t f = first; f < end; ++f)
            e.frame(*run->frame(std::uint32_t(f)), 1, w, h, none, int(wi), mode, builder, cache,
                    "frame " + std::to_string(f));
          e.print("pdl scale " + std::to_string(scale), w, h, int(wi));
          ok &= e.error.empty();
        }
    }
    for (const std::string& path : packages) {
      ir::Diagnostics diags;
      const auto scene = scene::OpenedScene::open_file(path, diags);
      if (!scene) {
        std::printf("{\"estimate\": \"%s\", \"error\": \"does not open\"}\n", escape(path).c_str());
        ok = false;
        continue;
      }
      const overlay2d::Resources resources = [&](const ir::Hash& h) -> std::span<const std::uint8_t> {
        const auto r = scene->evaluator().resource(h);
        return r ? *r : std::span<const std::uint8_t>{};
      };
      const std::int64_t end = last < 0 ? scene->duration() : std::min<std::int64_t>(last, scene->duration());
      for (std::uint32_t n : steps)
        for (std::uint32_t wi : widths) {
          scene::Worker worker(scene);
          overlay2d::PathCache cache;
          Estimate e{*row};
          for (std::int64_t f = first; f < end; ++f) {
            ir::Diagnostics fd;
            const auto d = worker.describe(f, n, fd);
            if (!d) continue;
            e.frame(*d, n, width, height, resources, int(wi), mode, builder, cache, "frame " + std::to_string(f));
          }
          e.print(path + " steps " + std::to_string(n), width, height, int(wi));
          ok &= e.error.empty();
        }
    }
    return ok ? 0 : 1;
  }
  if (!pdl.empty()) {
    std::unique_ptr<overlay2d::test::PdlDescriptions> run;
    try {
      run = std::make_unique<overlay2d::test::PdlDescriptions>(perf::pdl::read(pdl));
    } catch (const std::exception&) {
      std::printf("{\"package\": \"pdl\", \"error\": \"does not open\"}\n");
      return 1;
    }
    const overlay2d::Resources none = [](const ir::Hash&) { return std::span<const std::uint8_t>{}; };
    const std::int64_t end = last < 0 ? run->frames() : std::min<std::int64_t>(last, run->frames());
    for (std::uint32_t scale : scales) {
      overlay2d::PathCache cache;
      overlay2d::test::StripsResult r;
      std::uint64_t frames = 0, expected = 0;
      const int w = run->width(float(scale)), h = run->height(float(scale));
      const auto t0 = std::chrono::steady_clock::now();
      for (std::int64_t f = first; f < end; ++f) {
        const auto d = run->frame(std::uint32_t(f));
        ++frames;
        expected += widths.size();
        for (std::uint32_t wi : widths)
          overlay2d::test::compare_strips(*d, 1, w, h, none, int(wi), mode, builder, cache, r,
                                          "frame " + std::to_string(f));
      }
      const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
      const bool line_ok = r.differing == 0 && r.steps == expected && r.refused == 0 && r.both_refused == 0;
      ok &= line_ok;
      std::printf(
          "{\"package\": \"pdl\", \"scale\": %u, \"shutter_steps\": 1, \"size\": [%d, %d], \"widths\": %zu, "
          "\"frames\": %llu, \"frames_expected\": %lld, \"logical_steps_compared\": %llu, "
          "\"logical_steps_expected\": %llu, \"differing\": %llu, \"refused_one_side\": %llu, \"refused_both\": %llu, "
          "\"seconds\": %.1f, \"ok\": %s, \"first\": \"%s\"}\n",
          scale, w, h, widths.size(), (unsigned long long)frames, (long long)(end - first), (unsigned long long)r.steps,
          (unsigned long long)expected, (unsigned long long)r.differing, (unsigned long long)r.refused,
          (unsigned long long)r.both_refused, secs, line_ok ? "true" : "false", escape(r.first).c_str());
      std::fflush(stdout);
    }
  }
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
