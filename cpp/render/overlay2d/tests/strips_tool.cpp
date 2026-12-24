// pld-overlay2d-strips: the adapter's standing proof over built packages (C12 N4's 2D nodes, D4).
//
//   pld-overlay2d-strips [--steps 1,8] [--widths 8,16,32,64] [--size 640x360] [--mode hybrid64|analytic|mask64]
//                        [--frames a:b] [--every N] [--strips-every N] <package>...
//   pld-overlay2d-strips --pdl <capture.pdl> [--scales 1,2] [--widths ...] [--mode ...] [--frames a:b]
//
// For every frame of every package (N1's frame program: OpenedScene and a Worker describe each frame), under each
// shutter-step count, per logical step and at each wide-tile width: the adapter's strips for the described step against
// overlay_lists(to_snapshot(d))'s (strips_compare.h). One JSON line per package and step count: the frames and logical
// steps compared against the count the descriptions say (frames x steps x widths), the differing, the frames N1 refused,
// the PathData parses per frame (the node's cache, kept across frames, against today's, which parses per frame), and the
// first difference. Exits 0 when every line reads 0 differing, 0 refused and full coverage.
// --strips-every N: every logical step's display lists are compared instead, bit for bit (compare_lists), and the strips
// of the first of each N frames alone, at one of the widths, taken in turn; the line then counts both. --every N: only
// the first of each N frames is read at all.
//
// With --estimate, nothing is compared: per package and step count (or capture scale) and wide-tile width, one JSON
// line of the resolve's estimate under apple_tile's production row (cost.cpp) against the class default, from each
// built section's Work as N3's lowering computes it (finest.h): the frames with a section whose finest chunk (one
// group, at its heaviest counts) is over the class's hard ceiling (refused, DispatchBound), the largest finest-chunk
// estimate with its frame, and the heaviest single group (its list, index, commands and data words, estimated alone
// with the frame's depth: its one-dispatch figure against the bound, and its total), the most
// chunks a frame's sections take and the chunks over the run, the frames' total commands and data words (least and
// most), and the largest and mean chunk at the rates the mini measured (measured_ns), which the row's ceiling is over.
//
// With --sweep-depth <log>, pld-overlay2d-sweep's timed lines (Overlay2dSweep.Timed) are read back: each chunk's frame
// is rebuilt from its pattern, n, size and width (sweep_patterns.h, the sweep's own frames) and its strips built as the
// node builds them; a line whose range is not its chunk (index x k, of ceil(extent / k)) in the rebuilt section, or
// whose recount differs from any count it logs (groups, commands and data words per list, and the heaviest group's,
// tile's and thread's where the line carries them), is refused (exit 1). Each line is printed again with the recount
// appended: per list the heaviest group's, tile's and thread's counts, the chunk's deepest thread and the frame's
// (overlay2d.depth_thread_*), and "identity": "tiles" where the per-tile fields were matched, "aggregates" where the
// log has totals only (agreement there shows the same totals, not the same tiles).
//
// With --pdl, the frames are D20's descriptions of a PDL capture (W-math: wmath.h), one shutter step, at each render
// scale (1: 1080p, 2: 4K for W-math); its line names the capture only as "pdl", never its path, and prints nothing
// derived from it beyond the counts.
#include <chrono>
#include <cstdio>
#include <fstream>
#include <map>
#include <optional>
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
#include "sweep_patterns.h"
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
                       "[--size WxH] [--mode hybrid64|analytic|mask64] [--frames a:b] [--every N] [--strips-every N] "
                       "<package>...\n", why);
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

/// About what one fused chunk takes on the mini, from what it holds of each list: the complex list at its fitted prices
/// (sitting 20261222-012630, docs/doperpowers/ledgers/2026-12-22-c12-n4-2d-calibration.md: volume counts, so they hold
/// past its swept sizes), the simple list at the largest rate a large fused dispatch of simple tiles showed for each
/// (sitting 20261216-214946: 109 ns a group, 28 ns a command, 0.25 ns a data word) with the fitted depth. Report only:
/// it says how far a cut's chunks are from the bound, and prices nothing.
double measured_ns(const overlay2d::ListWork& simple, const overlay2d::ListWork& complex) {
  return 10'700 + 109.0 * double(simple.groups) + 28.0 * double(simple.commands) + 0.25 * double(simple.data_words) +
         4'380.0 * double(simple.worst_tile_commands) + 278.0 * double(complex.groups) +
         0.1286 * double(complex.data_words) + 0.0445 * double(complex.bound_blends) +
         0.766 * double(complex.bound_cuts) + 207.0 * double(complex.worst_tile_commands) +
         2'210.0 * double(complex.worst_thread_data_words);
}

/// One summary line's state for --estimate.
struct Estimate {
  graph::Cost row;
  std::uint64_t bound_ps = graph::kAppleTileDispatchNs * 1000;
  std::uint64_t frames = 0, sections = 0, refused_frames = 0, chunks_most = 0, chunks_total = 0;
  double measured_most = 0, measured_total = 0;
  std::string measured_at;
  std::uint64_t finest_max = 0;
  std::string finest_at;
  std::uint64_t group_max = 0, group_total = 0, group_commands = 0, group_words = 0;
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
      refused |= c.refused;
      chunks += c.chunks;
      for (std::uint64_t i = 0, groups = std::uint64_t(w.simple.groups) + w.complex.groups; i < c.chunks; ++i) {
        overlay2d::ListWork part[2];
        for (const overlay2d::ListRange& r : overlay2d::chunk_ranges(w, i * c.most, std::min((i + 1) * c.most, groups)))
          part[r.complex] = overlay2d::range_work(strips, r, w.tiles_per_group);
        const double ns = measured_ns(part[0], part[1]);
        measured_total += ns;
        if (ns > measured_most) {
          measured_most = ns;
          measured_at = label + " step " + std::to_string(k) + " chunk " + std::to_string(i) + " of " + std::to_string(c.chunks);
        }
      }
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
          // The group as a section of its own, charged the frame's depth as every chunk is (finest.h's arithmetic):
          // single(1) against the bound, at(1) its total.
          overlay2d::Work alone;
          alone.tiles_per_group = w.tiles_per_group;
          (complex ? alone.complex : alone.simple) = one;
          alone.thread_commands = w.thread_commands;
          alone.thread_data_words = w.thread_data_words;
          const overlay2d::test::Cut gc = overlay2d::test::cut_of(row, alone, bound_ps);
          const std::uint64_t ps = gc.finest_ps;
          if (ps > group_max) {
            group_max = ps;
            group_total = gc.cut.at(1);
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
    chunks_total += chunks;
    cmd_min = std::min(cmd_min, cmds);
    cmd_max = std::max(cmd_max, cmds);
    words_min = std::min(words_min, words);
    words_max = std::max(words_max, words);
  }

  void print(const std::string& what, int width, int height, int wide_w) const {
    std::printf("{\"estimate\": \"%s\", \"size\": [%d, %d], \"width\": %d, \"frames\": %llu, \"sections\": %llu, "
                "\"refused_frames\": %llu, \"bound_ns\": %llu, \"finest_max_ns\": %.1f, \"finest_at\": \"%s\", "
                "\"group_max_ns\": %.1f, \"group_total_ns\": %.1f, \"group_at\": \"%s\", \"group_commands\": %llu, "
                "\"group_data_words\": %llu, "
                "\"chunks_most\": %llu, \"chunks_total\": %llu, \"measured_chunk_most_ns\": %.0f, "
                "\"measured_at\": \"%s\", \"measured_chunk_mean_ns\": %.0f, "
                "\"frame_commands\": [%llu, %llu], \"frame_data_words\": [%llu, %llu], "
                "\"error\": \"%s\"}\n",
                escape(what).c_str(), width, height, wide_w, (unsigned long long)frames,
                (unsigned long long)sections, (unsigned long long)refused_frames,
                (unsigned long long)(bound_ps / 1000), double(finest_max) / 1000.0, escape(finest_at).c_str(),
                double(group_max) / 1000.0, double(group_total) / 1000.0, escape(group_at).c_str(),
                (unsigned long long)group_commands,
                (unsigned long long)group_words, (unsigned long long)chunks_most,
                (unsigned long long)chunks_total, measured_most, escape(measured_at).c_str(),
                chunks_total ? measured_total / double(chunks_total) : 0.0,
                (unsigned long long)(frames ? cmd_min : 0), (unsigned long long)cmd_max,
                (unsigned long long)(frames ? words_min : 0), (unsigned long long)words_max, escape(error).c_str());
    std::fflush(stdout);
  }
};

/// A field of one of the sweep's JSON lines (its own fixed form: `"key": value` with no nesting before it), raw: a
/// string's contents, or a number's digits.
std::optional<std::string> field(const std::string& line, const std::string& key) {
  const std::string at = "\"" + key + "\": ";
  const std::size_t p = line.find(at);
  if (p == std::string::npos) return std::nullopt;
  std::size_t b = p + at.size();
  if (b < line.size() && line[b] == '"') {
    const std::size_t e = line.find('"', b + 1);
    if (e == std::string::npos) return std::nullopt;
    return line.substr(b + 1, e - b - 1);
  }
  std::size_t e = b;
  while (e < line.size() && line[e] != ',' && line[e] != '}') ++e;
  return line.substr(b, e - b);
}
std::optional<std::uint64_t> number(const std::string& line, const std::string& key) {
  const auto v = field(line, key);
  if (!v || v->empty() || v->find_first_not_of("0123456789") != std::string::npos) return std::nullopt;
  return std::stoull(*v);
}

int sweep_depth(const std::string& log, tier0::StripBuilder& builder) {
  std::ifstream in(log);
  if (!in) {
    std::printf("{\"sweep_depth\": \"refused\", \"error\": \"the log does not open\"}\n");
    return 1;
  }
  const overlay2d::Resources none = [](const ir::Hash&) { return std::span<const std::uint8_t>{}; };
  struct Built {
    tier0::StripBuffer strips;
    overlay2d::Work work;
    std::string error;
  };
  std::map<std::string, Built> built;  // per frame: pattern, n, size and width
  std::uint64_t lines = 0, refused = 0, tile_checked = 0, aggregate_only = 0;
  std::string line;
  while (std::getline(in, line)) {
    if (line.rfind("{\"sweep\": \"timed\"", 0) != 0) continue;
    ++lines;
    const auto kind = field(line, "pattern"), size = field(line, "size");
    const auto n = number(line, "n"), wide = number(line, "width"), begin = number(line, "begin"),
               end = number(line, "end");
    const std::size_t x = size ? size->find('x') : std::string::npos;
    const auto refuse = [&](const std::string& why) {
      ++refused;
      std::printf("{\"sweep_depth\": \"refused\", \"line\": %llu, \"error\": \"%s\"}\n", (unsigned long long)lines,
                  why.c_str());
    };
    if (!kind || !n || !wide || !begin || !end || x == std::string::npos) {
      refuse("a line without pattern, n, size, width, begin and end");
      continue;
    }
    const int w = std::stoi(size->substr(0, x)), h = std::stoi(size->substr(x + 1));
    const std::string key = *kind + " " + std::to_string(*n) + " " + *size + " w" + std::to_string(*wide);
    auto it = built.find(key);
    if (it == built.end()) {
      Built b;
      try {
        const auto d = overlay2d::test::pattern(*kind, std::uint32_t(*n), std::uint32_t(w), std::uint32_t(h));
        overlay2d::StepList list;
        overlay2d::PathCache cache;
        overlay2d::display_list(*d->overlay[0], 0, d->view->frame_size, w, h, none, cache, tier0::kFlattenTolerance,
                                list);
        tier0::Config cfg;
        cfg.wide_w = int(*wide);
        builder.build(list.list, cfg, b.strips);
        b.work = overlay2d::work_of(b.strips);
      } catch (const std::exception& e) {
        b.error = e.what();
      }
      it = built.emplace(key, std::move(b)).first;
    }
    const Built& b = it->second;
    if (!b.error.empty()) {
      refuse(key + ": " + b.error);
      continue;
    }
    // The range must be the chunk the line says, in the rebuilt section: chunk index x k, k groups (the last one
    // short), of ceil(extent / k) chunks; never clipped to fit.
    const std::uint64_t extent = std::uint64_t(b.work.simple.groups) + b.work.complex.groups;
    const auto k = number(line, "k"), index = number(line, "chunk"), chunks = number(line, "chunks");
    if (!k || !*k || !index || !chunks) {
      refuse(key + ": a line without k, chunk and chunks");
      continue;
    }
    const std::uint64_t want_begin = *index * *k, want_end = std::min(extent, want_begin + *k);
    if (*chunks != (extent + *k - 1) / *k || *begin != want_begin || *end != want_end || *end <= *begin) {
      refuse(key + " k " + std::to_string(*k) + " chunk " + std::to_string(*index) + " of " + std::to_string(*chunks) +
             ": [" + std::to_string(*begin) + ", " + std::to_string(*end) + ") is not that chunk of the rebuilt " +
             std::to_string(extent) + " groups");
      continue;
    }
    overlay2d::ListWork list[2];
    for (const overlay2d::ListRange& lr : overlay2d::chunk_ranges(b.work, *begin, *end))
      list[lr.complex] = overlay2d::range_work(b.strips, lr, b.work.tiles_per_group);
    const char* names[2] = {"simple", "complex"};
    std::string mismatch;
    bool tiles = false;  // the line carries the per-tile fields (a sweep from f0e36aa4f on), so tile identity is checked
    for (int c = 0; c < 2; ++c) {
      const std::string l = names[c];
      const overlay2d::ListWork& w = list[c];
      const std::pair<std::string, std::uint64_t> want[] = {
          {l + "_groups", w.groups}, {l + "_commands", w.commands}, {l + "_data_words", w.data_words}};
      for (const auto& [f, v] : want)
        if (number(line, f) != std::optional<std::uint64_t>(v)) mismatch += (mismatch.empty() ? "" : ", ") + f;
      const std::pair<std::string, std::uint64_t> worst[] = {
          {l + "_worst_group_commands", w.worst_commands},     {l + "_worst_group_data_words", w.worst_data_words},
          {l + "_worst_tile_commands", w.worst_tile_commands}, {l + "_worst_tile_data_words", w.worst_tile_data_words},
          {l + "_worst_thread_data_words", w.worst_thread_data_words}};
      for (const auto& [f, v] : worst) {
        const auto got = number(line, f);
        if (!got) continue;
        tiles = true;
        if (*got != v) mismatch += (mismatch.empty() ? "" : ", ") + f;
      }
    }
    if (!mismatch.empty()) {
      refuse(key + " [" + std::to_string(*begin) + ", " + std::to_string(*end) + "): the recount differs (" + mismatch +
             ")");
      continue;
    }
    const std::uint64_t thread_commands = std::max(list[0].worst_tile_commands, list[1].worst_tile_commands);
    const std::uint64_t thread_words = std::max(list[0].worst_thread_data_words, list[1].worst_thread_data_words);
    char extra[1024];
    std::snprintf(extra, sizeof extra,
                  ", \"simple_worst_group_commands\": %llu, \"simple_worst_group_data_words\": %llu, "
                  "\"complex_worst_group_commands\": %llu, \"complex_worst_group_data_words\": %llu, "
                  "\"simple_worst_tile_commands\": %llu, \"simple_worst_tile_data_words\": %llu, "
                  "\"complex_worst_tile_commands\": %llu, \"complex_worst_tile_data_words\": %llu, "
                  "\"simple_worst_thread_data_words\": %llu, \"complex_worst_thread_data_words\": %llu, "
                  "\"thread_commands\": %llu, \"thread_data_words\": %llu, "
                  "\"frame_thread_commands\": %llu, \"frame_thread_data_words\": %llu, \"identity\": \"%s\"}",
                  (unsigned long long)list[0].worst_commands, (unsigned long long)list[0].worst_data_words,
                  (unsigned long long)list[1].worst_commands, (unsigned long long)list[1].worst_data_words,
                  (unsigned long long)list[0].worst_tile_commands, (unsigned long long)list[0].worst_tile_data_words,
                  (unsigned long long)list[1].worst_tile_commands, (unsigned long long)list[1].worst_tile_data_words,
                  (unsigned long long)list[0].worst_thread_data_words,
                  (unsigned long long)list[1].worst_thread_data_words, (unsigned long long)thread_commands,
                  (unsigned long long)thread_words, (unsigned long long)b.work.thread_commands,
                  (unsigned long long)b.work.thread_data_words, tiles ? "tiles" : "aggregates");
    // A line that carries the per-list worst fields keeps its own (just matched); the depths follow.
    const std::string e = extra;
    std::printf("%s%s\n", line.substr(0, line.rfind('}')).c_str(),
                (tiles ? e.substr(e.find(", \"thread_commands\"")) : e).c_str());
    ++(tiles ? tile_checked : aggregate_only);
  }
  // "aggregates": the log carries each chunk's totals only (a sweep before f0e36aa4f), so its agreement shows the
  // same totals, not the same tiles; "tiles": its per-tile fields matched too.
  std::printf("{\"sweep_depth\": \"summary\", \"lines\": %llu, \"frames\": %zu, \"refused\": %llu, "
              "\"identity_tiles\": %llu, \"identity_aggregates_only\": %llu}\n",
              (unsigned long long)lines, built.size(), (unsigned long long)refused, (unsigned long long)tile_checked,
              (unsigned long long)aggregate_only);
  return lines && !refused ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
  std::vector<std::uint32_t> steps{1, 8}, widths{8, 16, 32, 64};
  int width = 640, height = 360;
  tier0::Mode mode = tier0::Mode::Hybrid64;
  std::int64_t first = 0, last = -1, every = 1, strips_every = 0;
  std::vector<std::string> packages;
  std::string pdl;
  std::vector<std::uint32_t> scales{1, 2};
  bool estimate = false;
  std::string sweep_log;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    const auto value = [&]() -> std::string {
      if (i + 1 >= argc) usage(("no value for " + a).c_str());
      return argv[++i];
    };
    if (a == "--estimate") estimate = true;
    else if (a == "--sweep-depth") sweep_log = value();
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
    } else if (a == "--every" || a == "--strips-every") {
      const std::int64_t n = std::stoll(value());
      if (n < 1 || n > 1'000'000) usage((a + " N, N from 1 to 1000000").c_str());
      (a == "--every" ? every : strips_every) = n;
    } else if (a == "--frames") {
      const std::string v = value();
      const std::size_t c = v.find(':');
      if (c == std::string::npos) usage("--frames a:b");
      first = std::stoll(v.substr(0, c));
      last = std::stoll(v.substr(c + 1));
    } else if (!a.empty() && a[0] == '-') usage(("unknown flag " + a).c_str());
    else packages.push_back(a);
  }
  if (!sweep_log.empty()) {
    tier0::ThreadPool pool(0);
    tier0::StripBuilder builder(pool);
    return sweep_depth(sweep_log, builder);
  }
  if (packages.empty() && pdl.empty()) usage("no package");
  if ((every != 1 || strips_every) && (estimate || !pdl.empty()))
    usage("--every and --strips-every are for comparing packages");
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
            const auto d = worker.describe(f, {n}, fd);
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
      overlay2d::test::StripsResult r, lists;
      std::uint64_t frames = 0, refused_frames = 0, expected = 0, lists_expected = 0, today_parses = 0, with_resources = 0;
      const std::int64_t frames_expected = end > first ? (end - first + every - 1) / every : 0;
      const auto t0 = std::chrono::steady_clock::now();
      for (std::int64_t f = first; f < end; f += every) {
        ir::Diagnostics fd;
        const auto d = worker.describe(f, {n}, fd);
        if (!d) {
          ++refused_frames;
          continue;
        }
        ++frames;
        if (d->overlay.empty()) continue;
        std::span<const std::uint32_t> at = widths;  // the strips' widths at this frame
        if (strips_every) {
          const std::int64_t i = (f - first) / every;
          at = i % strips_every ? at.first(0) : at.subspan(std::size_t(i / strips_every) % widths.size(), 1);
          lists_expected += n;
          overlay2d::test::compare_lists(*d, n, width, height, resources, cache, lists, "frame " + std::to_string(f));
        }
        expected += std::uint64_t(n) * at.size();
        std::set<std::array<std::uint8_t, 32>> distinct;  // today parses each resource once per frame
        for (const auto& st : d->overlay)
          for (const scene::Draw2* dr : st->draws)
            if (dr->geometry.kind == scene::GeometryRef::Kind::Resource) distinct.insert(dr->geometry.hash.bytes);
        today_parses += distinct.size();
        with_resources += !distinct.empty();
        for (std::uint32_t w : at)
          overlay2d::test::compare_strips(*d, n, width, height, resources, int(w), mode, builder, cache, r,
                                          "frame " + std::to_string(f));
      }
      const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
      const bool line_ok = r.differing == 0 && refused_frames == 0 && r.steps == expected && r.both_refused == 0 &&
                           lists.differing == 0 && lists.steps == lists_expected && lists.both_refused == 0 &&
                           frames == std::uint64_t(frames_expected) && frames_expected > 0;
      ok &= line_ok;
      std::printf(
          "{\"package\": \"%s\", \"shutter_steps\": %u, \"size\": [%d, %d], \"widths\": %zu, \"frames\": %llu, "
          "\"frames_expected\": %lld, \"frames_refused\": %llu, \"logical_steps_compared\": %llu, "
          "\"logical_steps_expected\": %llu, \"differing\": %llu, \"refused_one_side\": %llu, \"refused_both\": %llu, "
          "\"lists_compared\": %llu, \"lists_expected\": %llu, \"lists_differing\": %llu, \"lists_refused_both\": %llu, "
          "\"parses_per_frame\": %.4f, \"parses_per_frame_today\": %.4f, \"seconds\": %.1f, \"ok\": %s, \"first\": \"%s\"}\n",
          escape(path).c_str(), n, width, height, widths.size(), (unsigned long long)frames, (long long)frames_expected,
          (unsigned long long)refused_frames, (unsigned long long)r.steps, (unsigned long long)expected,
          (unsigned long long)r.differing, (unsigned long long)r.refused, (unsigned long long)r.both_refused,
          (unsigned long long)lists.steps, (unsigned long long)lists_expected, (unsigned long long)lists.differing,
          (unsigned long long)lists.both_refused, frames ? double(cache.parses()) / double(frames) : 0.0, frames ? double(today_parses) / double(frames) : 0.0,
          secs, line_ok ? "true" : "false", escape(r.first.empty() ? lists.first : r.first).c_str());
      std::fflush(stdout);
      (void)with_resources;
    }
  }
  return ok ? 0 : 1;
}
