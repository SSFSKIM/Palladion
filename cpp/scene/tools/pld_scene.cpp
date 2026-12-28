// pld-scene: the frame program's tool for the gate and for measurement (C12 N1).
//
//   pld-scene verify <package> [--all-modes | --steps n [--order in|shuffled|random] [--every-step]
//                    [--no-shortcut] [--threads n [--deal blocks|interleaved|claimed]]
//                    [--memo-cap n | --no-memo] [--empty-memos] [--all-light]] [--frames a:b]
//       Every frame's description against the snapshot of a second evaluator, byte for byte, and
//       the two key partitions, on one worker or one per thread. Exits 0 when every run has
//       differing 0, refused_one_side 0, merged 0, runs_differing 0; a split (a lost reuse, never a
//       wrong picture) is printed with its count and does not fail it.
//   pld-scene keys <package> [--steps n] [--frames a:b]
//       Per frame: its sections_digest and ir::frame_key, or the refusal.
//   pld-scene edit <base> <edited> [--steps n] [--frames a:b]
//       The frames whose key is new (absent from the base's key set) under sections_digest and
//       under ir::frame_key; exits 0 when the two sets are the same frames.
//   pld-scene open <package> [--frames a:b] [--steps 1,8] [--no-stretch]
//       The opening, stage by stage, beside production's (read and verify, SceneEvaluator::create;
//       N1's analysis, resident evaluation, records), and one worker's state after describing the
//       frames in order at each step count. Untimed figures from a steady clock.
//   pld-scene sheet <package> [--count n] [--steps n]
//       A contact sheet of n frames (12) spread over the scene, opened through a cache: D8's first
//       two counts. What it realized of the resident slots against what its descriptions reference,
//       and a second open of the same package (the same scene, no evaluator created, nothing
//       realized). Exits non-zero when either count is off. Times the whole sheet from cold (N1's,
//       first) and production's sheet of the same frames (parse, create, snapshot and frame_key).
//   pld-scene record-form <package> [--frames a:b]
//       A measurement for a proposal, no form of the description: the list hash in the leaf form
//       against a group hashed over its records' encodings (record_form, below). Frames N1 refuses
//       are counted and not measured; with one, the run prints "complete": false and exits 1.
//   pld-scene leaf-table <package> [--fill <package>] [--stroke <package>] [--frames a:b] [--rounds n]
//                        [--check-only]
//       A measurement, no form of the description: D18's table in draw2.v2 (leaf_table, below). The
//       forms (a hash per draw; records 512 to a group; records g = 1, 2, 4, 8 to a leaf through the
//       many-input routine, with and without each block count's remainder kept across windows; the
//       built Leaf4Hasher) over the package's last list and its frames' change pattern, and with
//       --fill and --stroke over lists mixing record sizes and the three-block-count order. Each
//       form is checked against the public hash before anything is timed.
//   pld-scene cost <package> [--steps n] [--frames a:b] [--order in|shuffled|random [--seed n]]
//                  [--every-step] [--no-memo] [--no-stretch | --production-only]
//       Production (snapshot, and snapshot with ir::frame_key) beside N1's describe over the same
//       frames in one run, with N1's steps run and records made per frame; the overlay step's cost
//       split (hash, list, walk) and its L2 groups hashed again; and the list hash's forms over the
//       last frame's lists, interleaved: the flat form against L2 at group sizes 128, 512 and
//       2,048, from scratch and with one group hashed again; and, for proposals and no form of
//       the description, a leaf against BLAKE3 alone over its preimage, and a group hashed over its
//       records' encodings with no leaf (every record remade, and one changed). Untimed. A frame
//       refused on either side is counted there and is not a timing sample; with one, the run
//       prints "complete": false and exits 1. Both commands print D19's state at open (whether a
//       camera frame leaves the nodes under the view group resident, and if not why); cost adds which
//       test decided K5.d's switch per frame, and --no-stretch tests every kept record on its own
//       bound (WorkerOptions::stretch_bound off). cost also times a second worker's first frame,
//       taken after the first worker's run. --production-only times production alone in a process that
//       opens nothing of N1 (property 5's floor), and prints only that. --order random is random access
//       (the same frames asked of both sides); with --every-step and --no-memo it is the floor.
//   pld-scene threads <package> [--steps n] [--threads 1,2,4,...] [--frames a:b] [--counters local|shared]
//                     [--laps n] [--open shared|per-worker]
//       Frames a second as threads rise, production beside N1, everything made before the clock;
//       each worker's memo counts (threads_cmd, below).
//   pld-scene describe <package> [--steps n] [--threads n] [--block k] [--frames a:b] [--laps n] [--hold n]
//                      [--no-memo] [--no-formulas] [--no-gate] [--counts] [--digests <file>]
//       Describing alone, for a profiler: the frames dealt to the threads in blocks of k (1) as each comes
//       free, as the frame loop deals them; what a frame cost by part, and with --digests a line per frame,
//       its digest and the hash of its snapshot's bytes, where one can have it (untimed). --hold n keeps the last n descriptions, as the
//       loop's window does: a thread that has described a frame reads one described half a window before, record by
//       record and point by point, and lets go of the one a window before, each made on any thread; what each cost
//       is printed apart. (describe_cmd, below)
//   pld-scene reruns <package> [--steps n] [--frames a:b]
//       Per frame, the generator runs N1 makes (reruns_cmd, below).
//   pld-scene runs <package> [--steps n] [--frames a:b]
//       The runs of frames the opened scene proves equal (OpenedScene::runs) and what listing them costs, beside a
//       proof per pair of neighbours (holds_between); exits 1 where the two differ. Untimed figures.
//   pld-scene light-keys <package> [--spans] [--strays]
//       The key frames that the light of the scene's 3D is read from (light_keys.h): how many at the coarsest level beside
//       a plain grid, its rests and how long they are, the frames too near two jumps for any, and the spans. With --strays
//       what is on its way between each two of them (light_scene.h Strays), by the pair: how many, of how many the way is
//       not known, the farthest of the others and why the first unknown is.
//   pld-scene layers <package> [--steps n] [--frames a:b]
//       What the frames keep as pictures while it moves (Worker::describe's `layers`): a line for each stretch of
//       frames that keep the same, with the draws each picture stands for; and what the choice costs. Untimed figures.
// Every --steps takes a --shutter-angle beside it: the degrees of the frame the steps cover, 360 (all of it) without.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <ctime>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <numeric>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include <blake3.h>
#include <sys/resource.h>
#if defined(__APPLE__)
#include <pthread/qos.h>
#endif

#include "palladion/eval/scene.h"
#include "palladion/ir/container.h"
#include "palladion/ir/keys.h"
#include "palladion/scene/bridge.h"
#include "palladion/scene/encoder.h"
#include "palladion/scene/frame_program.h"
#include "palladion/scene/light_keys.h"
#include "palladion/scene/light_scene.h"
#include "palladion/scene/hashes.h"
#include "palladion/scene/verify.h"
#include "../src/blake3_many.h"
#include "palladion/scene/leaf4.h"

namespace {

using namespace palladion;

struct Args {
  std::vector<std::string> pos;
  std::map<std::string, std::string> opt;
  bool has(const std::string& k) const { return opt.count(k) != 0; }
  std::string get(const std::string& k, const std::string& d) const {
    auto it = opt.find(k);
    return it == opt.end() ? d : it->second;
  }
};

Args parse(int argc, char** argv) {
  Args a;
  for (int i = 2; i < argc; ++i) {
    std::string s = argv[i];
    if (s.rfind("--", 0) == 0) {
      const bool flag = s == "--all-modes" || s == "--every-step" || s == "--no-shortcut" || s == "--no-memo" ||
                        s == "--empty-memos" || s == "--no-stretch" || s == "--production-only" || s == "--no-formulas" || s == "--counts" ||
                         s == "--no-gate" || s == "--all-light" || s == "--spans" || s == "--strays";
      a.opt[s] = flag || i + 1 >= argc ? "" : argv[++i];
    } else {
      a.pos.push_back(s);
    }
  }
  return a;
}

std::string messages(const ir::Diagnostics& d) {
  std::string out;
  for (const ir::Diagnostic& x : d.items()) out += std::string(x.code->code) + ": " + x.message + "\n";
  return out;
}

std::string hex(const ir::Hash& h) {
  static const char* digits = "0123456789abcdef";
  std::string out;
  for (std::uint8_t b : h.bytes) {
    out += digits[b >> 4];
    out += digits[b & 15];
  }
  return out;
}

/// D19's state at open, as JSON: whether a camera frame leaves the nodes under the view group
/// resident, and if not why; what is under the group, of it what is read, not exact, and owned; and
/// whether the group's Opacity or Visible, or an ancestor's, varies (the owned nodes then include
/// every node under it).
std::string d19_json(const scene::OpenCounts& c) {
  std::string why;
  for (char ch : c.carry_why) {
    if (ch == '"' || ch == '\\') why += '\\';
    why += ch;
  }
  char buf[1024];
  std::snprintf(buf, sizeof buf,
                "\"d19\": {\"carry\": \"%s\", \"why\": \"%s\", \"camera_moves\": %s, \"under_group\": %u, "
                "\"read_nodes\": %u, \"inexact_nodes\": %u, \"owned_under_group\": %u, \"group_opacity_varies\": %s}",
                scene::carry_name(c.carry), why.c_str(), c.camera_moves ? "true" : "false", c.under_group,
                c.read_nodes, c.inexact_nodes, c.owned_under_group, c.group_opacity_varies ? "true" : "false");
  std::string off;
  for (char ch : c.presence_off) {
    if (ch == '"' || ch == '\\') off += '\\';
    off += ch;
  }
  char more[768];
  std::snprintf(more, sizeof more,
                ", \"presence\": {\"on\": %s, \"off\": \"%s\", \"epochs\": %u, \"ranges\": %u, \"walk_epochs\": %u, "
                "\"walk_ranges\": %u}",
                c.presence ? "true" : "false", off.c_str(), c.presence_epochs, c.presence_ranges, c.walk_epochs,
                c.walk_ranges);
  return std::string(buf) + more;
}

/// D19's switch on the worker's frames: kept stretches certified by their bound and not, nodes tested
/// on their own bound and certified, exact worlds made with production's test, and draws written from
/// them; `c` holds their sums over `frames` frames.
std::string d19_worker_json(const scene::WorkerCounts& c, double frames) {
  const auto per = [&](std::uint64_t a) { return frames > 0 ? double(a) / frames : 0.0; };
  char buf[512];
  std::snprintf(buf, sizeof buf,
                "\"n1_switch_per_frame\": {\"stretches_certified\": %.1f, \"stretches_not_certified\": %.1f, "
                "\"node_bound_tests\": %.1f, \"node_bound_certified\": %.1f, \"exact_tests\": %.1f, \"exact_written\": %.1f, "
                "\"plain_forms_made\": %.1f, \"run_nodes_appended\": %.1f}",
                per(c.stretches_certified), per(c.stretches_tested), per(c.node_bound_tests),
                per(c.node_bound_certified), per(c.exact_tests), per(c.exact_written), per(c.plain_forms_made),
                per(c.run_nodes_appended));
  return buf;
}

std::pair<std::int64_t, std::int64_t> frames_of(const Args& a) {
  const std::string f = a.get("--frames", "");
  if (f.empty()) return {0, -1};
  const auto colon = f.find(':');
  return {std::stoll(f.substr(0, colon)), colon == std::string::npos ? -1 : std::stoll(f.substr(colon + 1))};
}

eval::Shutter shutter_of(const Args& a) {
  return {std::uint32_t(std::stoul(a.get("--steps", "1"))), std::uint32_t(std::stoul(a.get("--shutter-angle", "360")))};
}

std::optional<std::vector<std::uint8_t>> read(const std::string& path) {
  std::string error;
  auto bytes = ir::read_file(path, error);
  if (!bytes) std::fprintf(stderr, "pld-scene: %s: %s\n", path.c_str(), error.c_str());
  return bytes;
}

/// The frames a measurement asks, by --order: each of [first, last) once in order ("in", the
/// default), each once shuffled ("shuffled"), or as many drawn at random ("random": random access,
/// so a worker meets no previous instant to keep from; never the same frame twice in a row). Seeded by --seed (1), so a row and its
/// repetitions ask the same frames. Nothing for an order it does not know.
std::optional<std::vector<std::int64_t>> frame_order(const Args& a, std::int64_t first, std::int64_t last) {
  std::vector<std::int64_t> frames;
  for (std::int64_t f = first; f < last; ++f) frames.push_back(f);
  std::uint64_t state = std::stoull(a.get("--seed", "1"));
  const auto next = [&] {  // splitmix64
    std::uint64_t z = (state += 0x9e3779b97f4a7c15ull);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return z ^ (z >> 31);
  };
  const std::string order = a.get("--order", "in");
  if (order == "shuffled") {
    for (std::size_t k = frames.size(); k > 1; --k) std::swap(frames[k - 1], frames[next() % k]);
  } else if (order == "random") {
    // No frame asked twice in a row (a range of one frame aside): a repeat at the same instant is free to a worker,
    // and production evaluates it again, so neither random access nor the floor may hold one.
    for (std::size_t k = 0; k < frames.size(); ++k) {
      do frames[k] = first + std::int64_t(next() % std::uint64_t(last - first));
      while (k > 0 && last - first > 1 && frames[k] == frames[k - 1]);
    }
  } else if (order != "in") {
    std::fprintf(stderr, "pld-scene: --order is in, shuffled or random, not %s\n", order.c_str());
    return std::nullopt;
  }
  return frames;
}

int runs_cmd(const Args& a) {
  if (a.pos.empty()) return 2;
  const eval::Shutter shutter = shutter_of(a);
  const std::uint32_t steps = shutter.steps;
  ir::Diagnostics d;
  const auto opened = scene::OpenedScene::open_file(a.pos[0], d);
  if (!opened) return std::fputs(messages(d).c_str(), stderr), 1;
  auto [first, last] = frames_of(a);
  if (last < 0) last = opened->duration();
  using Clock = std::chrono::steady_clock;
  const auto ms = [](Clock::time_point t) { return std::chrono::duration<double, std::milli>(Clock::now() - t).count(); };
  double listed = 1e300;
  std::vector<scene::OpenedScene::Run> runs;
  for (int k = 0; k < 5; ++k) {
    const auto t = Clock::now();
    runs = opened->runs(first, last, shutter);
    listed = std::min(listed, ms(t));
  }
  std::vector<scene::OpenedScene::Run> pairs;
  const auto t = Clock::now();
  for (std::int64_t f = first; f < last; ++f)
    if (f > first && opened->holds_between(f - 1, f, shutter))
      ++pairs.back().length;
    else
      pairs.push_back({f, 1});
  const double proved = ms(t);
  std::int64_t longest = 0;
  for (const auto& r : runs) longest = std::max(longest, r.length);
  std::printf("{\"frames\": %lld, \"steps\": %u, \"runs\": %zu, \"longest\": %lld, \"list_ms\": %.4f, \"pairs_ms\": %.3f, "
              "\"same\": %s}\n",
              (long long)(last - first), steps, runs.size(), (long long)longest, listed, proved, runs == pairs ? "true" : "false");
  return runs == pairs ? 0 : 1;
}

int light_keys_cmd(const Args& a) {
  if (a.pos.empty()) return 2;
  ir::Diagnostics d;
  const auto opened = scene::OpenedScene::open_file(a.pos[0], d);
  if (!opened) return std::fputs(messages(d).c_str(), stderr), 1;
  const auto t = std::chrono::steady_clock::now();
  const scene::LightKeys keys = scene::LightKeys::of_scene(*opened);
  const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count();
  std::int64_t rests = 0, still = 0, asks = 0;
  for (const auto& s : keys.spans()) {
    if (s.rests) ++rests, still += s.last - s.first + 1;
    if (s.asks) asks += s.last - s.first + 1;
  }
  const std::int64_t frames = opened->duration();
  std::printf("{\"frames\": %lld, \"apart\": %lld, \"spans\": %zu, \"rests\": %lld, \"still_frames\": %lld, \"asking_frames\": %lld, \"keys\": %zu, "
              "\"plain_grid\": %lld, \"ms\": %.2f}\n",
              (long long)frames, (long long)keys.apart(), keys.spans().size(), (long long)rests, (long long)still, (long long)asks, keys.coarsest().size(),
              (long long)((frames - 1 + keys.apart() - 1) / keys.apart() + 1), ms);
  if (a.opt.contains("--spans"))
    for (const auto& s : keys.spans()) std::printf("%lld %lld%s%s\n", (long long)s.first, (long long)s.last, s.rests ? " rests" : "", s.asks ? " asks" : "");
  if (a.opt.contains("--strays")) {
    const scene::LightScenes scenes(opened, {1});
    const std::vector<std::int64_t> at = keys.coarsest();
    for (std::size_t k = 0; k + 1 < at.size(); ++k) {
      if (keys.of(at[k] + 1).levels == 0 || keys.of(at[k] + 1).at[0].before == keys.of(at[k] + 1).at[0].after) continue;
      const auto from = std::chrono::steady_clock::now();
      const auto s = scenes.between(at[k], at[k + 1]);
      const double took = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count();
      const std::size_t unknown = std::size_t(std::ranges::count_if(s->all, [](const auto& x) { return !std::isfinite(x.astray); }));
      std::printf("%lld %lld: %zu, unknown %zu, farthest %.4g, %.2f ms%s%s\n", (long long)at[k], (long long)at[k + 1], s->all.size(), unknown,
                  unknown < s->all.size() ? s->all[unknown].astray : 0., took, unknown ? ": " : "", unknown ? s->all[0].why.c_str() : "");
    }
  }
  return 0;
}

int verify(const Args& a) {
  if (a.pos.empty()) return 2;
  const auto bytes = read(a.pos[0]);
  if (!bytes) return 1;
  std::vector<scene::VerifyMode> modes;
  if (a.has("--all-modes")) {
    modes = scene::all_modes();
  } else {
    scene::VerifyMode m;
    m.shutter = shutter_of(a);
    const std::string order = a.get("--order", "in");
    m.order = order == "shuffled" ? scene::VerifyMode::Order::Shuffled
              : order == "random" ? scene::VerifyMode::Order::Random
                                  : scene::VerifyMode::Order::InOrder;
    m.every_step_varies = a.has("--every-step");
    m.shortcut = !a.has("--no-shortcut");
    m.threads = std::uint32_t(std::stoul(a.get("--threads", "1")));
    const std::string deal = a.get("--deal", "interleaved");
    m.deal = deal == "blocks"    ? scene::VerifyMode::Deal::Blocks
             : deal == "claimed" ? scene::VerifyMode::Deal::Claimed
                                 : scene::VerifyMode::Deal::Interleaved;
    m.memo_cap = std::uint32_t(std::stoul(a.get("--memo-cap", "0")));
    m.memos = !a.has("--no-memo");
    m.empty_memos = a.has("--empty-memos");
    m.all_light = a.has("--all-light");
    m.name = order + "-s" + std::to_string(m.shutter.steps) +
             (m.shutter.angle != 360 ? "-a" + std::to_string(m.shutter.angle) : "") + (m.every_step_varies ? "-every-step" : "") +
             (m.shortcut ? "" : "-no-shortcut") +
             (m.threads > 1 ? "-threads" + std::to_string(m.threads) + "-" + deal : "") +
             (!m.memos ? "-no-memo" : m.memo_cap ? "-memo" + std::to_string(m.memo_cap) : "") +
             (m.empty_memos ? "-emptied" : "") + (m.all_light ? "-all-light" : "");
    modes.push_back(m);
  }
  const auto [first, last] = frames_of(a);
  bool ok = true;
  for (const scene::VerifyMode& m : modes) {
    ir::Diagnostics d;
    const auto r = scene::verify(*bytes, m, first, last, d);
    if (!r) {
      std::fprintf(stderr, "pld-scene: %s: %s", a.pos[0].c_str(), messages(d).c_str());
      return 1;
    }
    std::printf("%s\n", scene::summary(*r).c_str());
    for (const std::string& x : r->examples) std::printf("  %s\n", x.c_str());
    std::fflush(stdout);
    ok = ok && r->ok();
  }
  std::fflush(stdout);
  return ok ? 0 : 1;
}

/// Per frame of [first, last): the digest, the production key and the refusal of each side.
struct Keys {
  std::vector<std::int64_t> frames;
  std::vector<std::optional<ir::Hash>> digest, key;
};

std::optional<Keys> keys_of(const std::vector<std::uint8_t>& bytes, const eval::Shutter& shutter, std::int64_t first,
                            std::int64_t last) {
  ir::Diagnostics d;
  const auto opened = scene::OpenedScene::open(bytes, d);
  if (!opened) {
    std::fprintf(stderr, "pld-scene: %s", messages(d).c_str());
    return std::nullopt;
  }
  if (last < 0) last = std::max(opened->duration(), first + 1);
  scene::Worker w(opened);
  Keys out;
  for (std::int64_t f = first; f < last; ++f) {
    ir::Diagnostics x, y;
    const auto desc = w.describe(f, shutter, x);
    const auto snap = opened->evaluator().snapshot(f, shutter, y);
    out.frames.push_back(f);
    out.digest.push_back(desc ? std::optional(desc->digest) : std::nullopt);
    out.key.push_back(snap ? ir::frame_key(std::span<const std::uint8_t>(*snap)) : std::nullopt);
  }
  return out;
}

int keys(const Args& a) {
  if (a.pos.empty()) return 2;
  const auto bytes = read(a.pos[0]);
  if (!bytes) return 1;
  const auto [first, last] = frames_of(a);
  const auto k = keys_of(*bytes, shutter_of(a), first, last);
  if (!k) return 1;
  for (std::size_t i = 0; i < k->frames.size(); ++i)
    std::printf("%lld %s %s\n", static_cast<long long>(k->frames[i]),
                k->digest[i] ? hex(*k->digest[i]).c_str() : "refused", k->key[i] ? hex(*k->key[i]).c_str() : "refused");
  return 0;
}

int edit(const Args& a) {
  if (a.pos.size() < 2) return 2;
  const auto base = read(a.pos[0]), edited = read(a.pos[1]);
  if (!base || !edited) return 1;
  const eval::Shutter shutter = shutter_of(a);
  const auto [first, last] = frames_of(a);
  const auto kb = keys_of(*base, shutter, first, last), ke = keys_of(*edited, shutter, first, last);
  if (!kb || !ke) return 1;
  std::set<ir::Hash> base_digests, base_keys;
  for (const auto& d : kb->digest)
    if (d) base_digests.insert(*d);
  for (const auto& k : kb->key)
    if (k) base_keys.insert(*k);
  std::vector<std::int64_t> by_digest, by_key;
  for (std::size_t i = 0; i < ke->frames.size(); ++i) {
    if (ke->digest[i] && !base_digests.count(*ke->digest[i])) by_digest.push_back(ke->frames[i]);
    if (ke->key[i] && !base_keys.count(*ke->key[i])) by_key.push_back(ke->frames[i]);
  }
  auto text = [](const std::vector<std::int64_t>& v) {
    std::string out;
    for (std::int64_t f : v) out += (out.empty() ? "" : ",") + std::to_string(f);
    return out.empty() ? std::string("none") : out;
  };
  std::printf("frames with a new key: by digest %zu (%s); by frame_key %zu (%s)\n", by_digest.size(),
              text(by_digest).c_str(), by_key.size(), text(by_key).c_str());
  return by_digest == by_key ? 0 : 1;
}

int open_table(const Args& a) {
  using Clock = std::chrono::steady_clock;
  auto ms = [](Clock::time_point t0) { return std::chrono::duration<double, std::milli>(Clock::now() - t0).count(); };
  if (a.pos.empty()) return 2;
  const std::string path = a.pos[0];
  // Production's opening: the file read, parse_container(Verify::Full), SceneEvaluator::create.
  double p_read = 0, p_verify = 0, p_create = 0;
  {
    auto t = Clock::now();
    const auto bytes = read(path);
    if (!bytes) return 1;
    p_read = ms(t);
    ir::Diagnostics d;
    t = Clock::now();
    auto c = ir::parse_container(*bytes, ir::Verify::Full, d);
    p_verify = ms(t);
    if (!c) return 1;
    t = Clock::now();
    auto e = eval::SceneEvaluator::create(*c, d);
    p_create = ms(t);
    if (!e) return 1;
  }
  ir::Diagnostics d;
  const auto opened = scene::OpenedScene::open_file(path, d);
  if (!opened) {
    std::fprintf(stderr, "pld-scene: %s", messages(d).c_str());
    return 1;
  }
  const scene::OpenStages& s = opened->stages();
  const scene::OpenCounts& c = opened->counts();
  std::printf(
      "{\"package\": \"%s\", \"nodes\": %u, \"steps\": %u, \"varying_steps\": %u, \"varying_nodes\": %u, "
      "\"resident_nodes\": %u, \"memo_nodes\": %u, \"paint_order_static\": %s, \"overlay_resident\": %s, "
      "\"objects3\": %u, \"parts3\": %u, \"resident_scene_bytes\": %zu, \"held_bytes\": %zu, \"duration\": %lld,\n"
      " \"production_ms\": {\"read\": %.3f, \"verify\": %.3f, \"create\": %.3f},\n"
      " \"n1_ms\": {\"read\": %.3f, \"verify\": %.3f, \"create\": %.3f, \"analysis\": %.3f, \"resident\": %.3f, "
      "\"records\": %.3f, \"presence\": %.3f}",
      path.c_str(), c.nodes, c.steps, c.varying_steps, c.varying_nodes, c.resident_nodes, c.memo_nodes,
      c.paint_order_static ? "true" : "false", c.overlay_resident ? "true" : "false", c.objects3, c.parts3,
      c.resident_scene_bytes, opened->held_bytes(), static_cast<long long>(opened->duration()), p_read, p_verify, p_create, s.read_ms,
      s.verify_ms, s.create_ms, s.analysis_ms, s.resident_ms, s.records_ms, s.presence_ms);
  std::printf(",\n %s", d19_json(c).c_str());
  scene::WorkerOptions worker_options;
  worker_options.stretch_bound = !a.has("--no-stretch");
  const auto [first, last0] = frames_of(a);
  const std::int64_t last = last0 < 0 ? std::max(opened->duration(), first + 1) : last0;
  std::string list = a.get("--steps", "1,8");
  for (std::size_t at = 0; at < list.size();) {
    const std::size_t comma = std::min(list.find(',', at), list.size());
    const std::uint32_t steps = std::uint32_t(std::stoul(list.substr(at, comma - at)));
    const eval::Shutter shutter{steps, shutter_of(a).angle};
    at = comma + 1;
    scene::Worker w(opened, worker_options);
    std::size_t max_bytes = 0;
    std::uint64_t refused = 0;
    const auto t = Clock::now();
    for (std::int64_t f = first; f < last; ++f) {
      ir::Diagnostics x;
      if (!w.describe(f, shutter, x)) ++refused;
      max_bytes = std::max(max_bytes, w.state_bytes());
    }
    const double total = ms(t);
    std::printf(
        ",\n \"worker_s%u\": {\"frames\": %lld, \"refused\": %llu, \"state_bytes\": %zu, \"scene_copies\": %llu, "
        "\"steps_run\": %llu, \"records_made\": %llu, \"ms_per_frame\": %.6f}",
        steps, static_cast<long long>(last - first), static_cast<unsigned long long>(refused), max_bytes,
        static_cast<unsigned long long>(w.counts().scene_copies), static_cast<unsigned long long>(w.counts().steps_run),
        static_cast<unsigned long long>(w.counts().records_made), last > first ? total / double(last - first) : 0.0);
  }
  std::printf("}\n");
  return 0;
}

/// Production beside N1 over the same frames, in order, one thread, in one run: snapshot alone,
/// snapshot with ir::frame_key, and N1's describe on a fresh worker (its steps run and records made
/// from the worker's counters). Untimed figures from a steady clock. A refused frame is counted on
/// its side and is no timing sample (a frame described with an empty overlay is one); a run with a
/// refused frame on either side prints "complete": false and exits 1.
int cost(const Args& a) {
  using Clock = std::chrono::steady_clock;
  auto ms = [](Clock::time_point t0) { return std::chrono::duration<double, std::milli>(Clock::now() - t0).count(); };
  if (a.pos.empty()) return 2;
  ir::Diagnostics d;
  // --production-only: production alone, in a process that opens nothing of N1 (property 5's floor:
  // the same binary, nothing of N1's run beside it to disturb its caches); the same frames and loops.
  const bool production_only = a.has("--production-only");
  // --every-step: every step treated as varying (D5's oracle mode); with --no-memo and --order random,
  // the floor (every record and generated output made every frame).
  scene::OpenOptions open_options;
  open_options.every_step_varies = a.has("--every-step");
  const auto opened = production_only ? nullptr : scene::OpenedScene::open_file(a.pos[0], d, open_options);
  if (!production_only && !opened) {
    std::fprintf(stderr, "pld-scene: %s", messages(d).c_str());
    return 1;
  }
  // Production on a second evaluator of its own, so neither side warms the other's caches.
  const auto bytes = read(a.pos[0]);
  if (!bytes) return 1;
  auto c = ir::parse_container(*bytes, ir::Verify::Full, d);
  if (!c) return 1;
  auto prod = eval::SceneEvaluator::create(*c, d);
  if (!prod) return 1;
  const auto [first, last0] = frames_of(a);
  const std::int64_t duration = production_only ? prod->duration() : opened->duration();
  const std::int64_t last = last0 < 0 ? std::max(duration, first + 1) : last0;
  const auto asked = frame_order(a, first, last);
  if (!asked) return 2;
  const std::vector<std::int64_t>& order = *asked;
  if (order.empty()) return 2;
  const double frames = double(order.size());
  const eval::Shutter shutter = shutter_of(a);
  const std::uint32_t steps = shutter.steps;
  std::uint64_t sink = 0, key_refused = 0, snapshot_refused = 0, written = 0, keyed = 0;
  double snapshot_ms = 0, keyed_ms = 0;  // over the frames production writes (and keys)
  for (const std::int64_t f : order) {
    ir::Diagnostics x;
    const auto t0 = Clock::now();
    const auto s = prod->snapshot(f, shutter, x);
    const double dt = ms(t0);
    if (!s) {
      ++snapshot_refused;  // a frame production refuses, counted rather than timed or keyed
      continue;
    }
    snapshot_ms += dt;
    ++written;
    sink += s->size();
  }
  for (const std::int64_t f : order) {
    ir::Diagnostics x;
    const auto t0 = Clock::now();
    const auto s = prod->snapshot(f, shutter, x);
    if (!s) continue;
    const auto k = ir::frame_key(std::span<const std::uint8_t>(*s));
    const double dt = ms(t0);
    if (!k) {
      ++key_refused;
      continue;
    }
    keyed_ms += dt;
    ++keyed;
    sink += k->bytes[0];
  }
  if (production_only) {
    std::printf("{\"package\": \"%s\", \"steps\": %u, \"frames\": %.0f, \"production_alone\": true, "
                "\"ms_per_frame\": {\"snapshot\": %.6f, \"snapshot_and_frame_key\": %.6f}, "
                "\"production_refused\": {\"snapshot\": %llu, \"frame_key\": %llu}, \"sink\": %llu}\n",
                a.pos[0].c_str(), steps, frames, written ? snapshot_ms / double(written) : 0.0,
                keyed ? keyed_ms / double(keyed) : 0.0, static_cast<unsigned long long>(snapshot_refused),
                static_cast<unsigned long long>(key_refused), static_cast<unsigned long long>(sink % 7));
    return snapshot_refused || key_refused ? 1 : 0;
  }
  scene::WorkerOptions describing_options;
  describing_options.stretch_bound = !a.has("--no-stretch");
  if (a.has("--no-memo")) describing_options.memo_entries = 0;
  scene::Worker w(opened, describing_options);
  scene::WorkerCounts switch_after;  // D19's switch counters, summed over the frames described after the first
  std::uint64_t described = 0, n1_refused = 0, steps_run = 0, records_made = 0, maps_kept = 0;
  double n1_ms = 0;     // over the frames N1 describes
  double first_ms = 0;  // the worker's first frame described: its scene copies and every varying record
  // M3d: the first frame's counters (what its steps ran, wrote and took from the step before), and the same over
  // the frames after it, each a delta over a described frame of the measured range.
  std::uint64_t first_steps = 0, first_made = 0, first_adopted = 0, first_again = 0, first_copies = 0;
  std::uint64_t adopted_after = 0, again_after = 0;
  std::size_t first_state = 0;
  std::int64_t first_described = -1;  // that frame's index
  std::uint64_t overlay_ns = 0, hash_ns = 0, overlay_steps = 0, draws = 0;  // after the first frame
  std::uint64_t groups_hashed = 0, groups_all = 0;
  std::uint64_t advance_ns = 0, by_class[3] = {};  // after the first frame: the steps, as a whole and by class
  double made_after = 0;  // records made after the first frame
  std::uint64_t frames_ns = 0, steps_after = 0, varies_ns = 0, sections_ns = 0;  // after the first frame (describe as timed)
  double list_ns = 0;  // a list of every draw made again from the last description, per overlay step
  double flat_ms = 0, l2_ms[3] = {}, one_ms[3] = {};  // the list hash's forms, per overlay step
  double leaf_ms = 0, bare_ms = 0, all_leaf_ms = 0, all_group_ms = 0, all_encode_ms = 0, one_leaf_ms = 0,
         one_group_ms = 0, one_encode_ms = 0, preimage_bytes = 0;  // proposals measured (below)
  std::size_t records = 0;
  // Single frames after the first, apart from the average: the one that hashed the most leaves (a
  // root mover's crossing: every group after its old place made again) and the slowest one.
  struct OneFrame {
    std::int64_t frame = -1;
    double ms = 0, overlay_ms = 0, hash_ms = 0;
    std::uint64_t leaves_hashed = 0, groups_hashed = 0, groups = 0, records_made = 0;
  };
  OneFrame most_leaves, slowest;
  // The steps by class, timed one by one on a second worker (WorkerOptions::time_steps), with
  // still_holds and its keeps_plain: a transform and a paint step of a node under the view group,
  // and the rest, per frame after the first. The two workers take each frame in turn, in an order
  // that alternates frame by frame, so a drift of the machine (a core's or a clock's) falls on both;
  // each one's whole frame and advance are printed beside the other's, so a gap between them shows.
  std::uint64_t timed_ns[3] = {}, timed_n[3] = {}, timed_frames = 0;
  std::uint64_t range_header = 0, range_record = 0, range_ns = 0;  // compare.h's range tests, timed
  std::uint64_t sh_n = 0, sh_ns = 0, kp_n = 0, kp_ns = 0;  // still_holds and its keeps_plain, timed
  std::uint64_t tw_frames_ns = 0, tw_advance_ns = 0;      // the timed worker's frames after its first, whole
  scene::WorkerOptions timed_options;
  timed_options.time_steps = true;
  timed_options.stretch_bound = describing_options.stretch_bound;
  timed_options.memo_entries = describing_options.memo_entries;
  scene::Worker tw(opened, timed_options);
  bool tw_first = true;
  const auto timed_frame = [&](std::int64_t f) {
    ir::Diagnostics x;
    const scene::WorkerCounts before = tw.counts();
    const auto t0 = Clock::now();
    const auto desc = tw.describe(f, shutter, x);
    const double dt = ms(t0);
    if (!desc) return;
    if (tw_first) {
      tw_first = false;
      return;
    }
    const scene::WorkerCounts after = tw.counts();
    ++timed_frames;
    tw_frames_ns += std::uint64_t(dt * 1e6);
    tw_advance_ns += after.advance_ns - before.advance_ns;
    for (int k = 0; k < 3; ++k) {
      timed_ns[k] += after.steps_ns_by_class[k] - before.steps_ns_by_class[k];
      timed_n[k] += after.steps_by_class[k] - before.steps_by_class[k];
    }
    range_header += after.range_header_tests - before.range_header_tests;
    range_record += after.range_record_tests - before.range_record_tests;
    range_ns += after.range_ns - before.range_ns;
    sh_n += after.still_holds_calls - before.still_holds_calls;
    sh_ns += after.still_holds_ns - before.still_holds_ns;
    kp_n += after.keeps_plain_calls - before.keeps_plain_calls;
    kp_ns += after.keeps_plain_ns - before.keeps_plain_ns;
  };
  const auto describing_frame = [&](std::int64_t f) {
    ir::Diagnostics x;
    const scene::WorkerCounts before = w.counts();
    const auto t0 = Clock::now();
    const auto desc = w.describe(f, shutter, x);
    const double dt = ms(t0);
    if (!desc) {
      ++n1_refused;
      return;
    }
    const scene::WorkerCounts after = w.counts();
    n1_ms += dt;
    sink += desc->digest.bytes[0];
    steps_run += after.steps_run - before.steps_run;
    records_made += after.records_made - before.records_made;
    maps_kept += after.scene_maps_kept - before.scene_maps_kept;
    if (described++ == 0) {
      first_ms = dt;
      first_described = f;
      first_steps = after.steps_run - before.steps_run;
      first_made = after.records_made - before.records_made;
      first_adopted = after.records_adopted - before.records_adopted;
      first_again = after.frames_written_again - before.frames_written_again;
      first_copies = after.scene_copies - before.scene_copies;
      first_state = w.state_bytes();
      return;
    }
    adopted_after += after.records_adopted - before.records_adopted;
    again_after += after.frames_written_again - before.frames_written_again;
    switch_after.stretches_certified += after.stretches_certified - before.stretches_certified;
    switch_after.stretches_tested += after.stretches_tested - before.stretches_tested;
    switch_after.node_bound_tests += after.node_bound_tests - before.node_bound_tests;
    switch_after.node_bound_certified += after.node_bound_certified - before.node_bound_certified;
    switch_after.exact_tests += after.exact_tests - before.exact_tests;
    switch_after.exact_written += after.exact_written - before.exact_written;
    switch_after.plain_forms_made += after.plain_forms_made - before.plain_forms_made;
    switch_after.run_nodes_appended += after.run_nodes_appended - before.run_nodes_appended;
    made_after += double(after.records_made - before.records_made);
    steps_after += after.steps_run - before.steps_run;
    varies_ns += after.varies_ns - before.varies_ns;
    sections_ns += after.sections_ns - before.sections_ns;
    const OneFrame one{f,
                       dt,
                       double(after.overlay_ns - before.overlay_ns) * 1e-6,
                       double(after.overlay_hash_ns - before.overlay_hash_ns) * 1e-6,
                       after.overlay_leaves_hashed - before.overlay_leaves_hashed,
                       after.overlay_groups_hashed - before.overlay_groups_hashed,
                       after.overlay_groups - before.overlay_groups,
                       after.records_made - before.records_made};
    if (most_leaves.frame < 0 || one.leaves_hashed > most_leaves.leaves_hashed) most_leaves = one;
    if (slowest.frame < 0 || one.ms > slowest.ms) slowest = one;
    overlay_ns += after.overlay_ns - before.overlay_ns;
    hash_ns += after.overlay_hash_ns - before.overlay_hash_ns;
    advance_ns += after.advance_ns - before.advance_ns;
    frames_ns += std::uint64_t(dt * 1e6);
    for (int k = 0; k < 3; ++k) by_class[k] += after.steps_by_class[k] - before.steps_by_class[k];
    groups_hashed += after.overlay_groups_hashed - before.overlay_groups_hashed;
    groups_all += after.overlay_groups - before.overlay_groups;
    overlay_steps += desc->overlay.size();
    for (const auto& step : desc->overlay) draws += step->draws.size();
  };
  for (std::size_t i = 0; i < order.size(); ++i) {
    if (i % 2 == 0) {
      describing_frame(order[i]);
      timed_frame(order[i]);
    } else {
      timed_frame(order[i]);
      describing_frame(order[i]);
    }
  }
  {
    // The list's own cost: every draw pointer of the last frame's overlay steps pushed into a new
    // list, as the walk pushes them.
    ir::Diagnostics x;
    const auto desc = w.describe(order.back(), shutter, x);
    if (desc && !desc->overlay.empty()) {
      const int reps = 20;
      const auto t0 = Clock::now();
      for (int r = 0; r < reps; ++r)
        for (const auto& step : desc->overlay) {
          std::vector<const scene::Draw2*> list;
          for (const scene::Draw2* d : step->draws) list.push_back(d);
          sink += list.size();
        }
      list_ns = ms(t0) * 1e6 / (reps * double(desc->overlay.size()));
      // The list hash over the same lists, variants interleaved within each repetition: the flat
      // form of M1 and M2 (L, as 368e4c462 hashed it) against L2 from scratch at group sizes 128,
      // 512 (the contract's) and 2,048, and L2 with one group hashed again (one record written in
      // place) at each. For the group size, on a host other than this one.
      constexpr std::size_t sizes[] = {128, scene::kLeafGroup, 2048};
      // Each record's hash (draw2_hash, what M3 stored as its leaf), made beforehand as M3's were.
      std::vector<std::vector<scene::Hash>> stored;
      for (const auto& step : desc->overlay) {
        stored.emplace_back();
        for (const scene::Draw2* d : step->draws) stored.back().push_back(scene::draw2_hash(*d));
      }
      std::vector<scene::Hash> groups;
      const auto t_flat = [&](const std::vector<scene::Hash>& lv) {
        scene::Encoder e("palladion.scene.overlay-step.v1");
        e.u64(lv.size());
        for (const scene::Hash& h : lv) e.hash(h);
        sink += e.done().bytes[0];
      };
      const auto t_l2 = [&](const std::vector<scene::Hash>& lv, std::size_t g) {
        const auto leaf = [&](std::size_t i) -> const scene::Hash& { return lv[i]; };
        sink += scene::list2_hash(scene::kOverlayStepDomain, lv.size(), leaf, nullptr, g).bytes[0];
      };
      const auto t_one = [&](const std::vector<scene::Hash>& lv, std::size_t g) {
        const auto leaf = [&](std::size_t i) -> const scene::Hash& { return lv[i]; };
        groups.assign(scene::leaf_groups(lv.size(), g), scene::Hash{});
        const auto t = Clock::now();
        if (!groups.empty()) groups[0] = scene::leaf_group_hash(0, std::min(g, lv.size()), leaf);
        sink += scene::list_root(scene::kOverlayStepDomain, lv.size(), groups).bytes[0];
        return ms(t);
      };
      const int hreps = 10;
      for (int r = 0; r < hreps; ++r)
        for (const auto& lv : stored) {
          auto t1 = Clock::now();
          t_flat(lv);
          flat_ms += ms(t1);
          for (std::size_t v = 0; v < 3; ++v) {
            t1 = Clock::now();
            t_l2(lv, sizes[v]);
            l2_ms[v] += ms(t1);
            one_ms[v] += t_one(lv, sizes[v]);
          }
        }
      const double per = hreps * double(desc->overlay.size());
      flat_ms /= per;
      for (std::size_t v = 0; v < 3; ++v) l2_ms[v] /= per, one_ms[v] /= per;

      // Measurements for proposals, none of them a form of the description (warm, the same lists,
      // the same run). The leaf: draw2_leaf against BLAKE3 alone over the same preimage bytes,
      // made beforehand (what the encoder adds to the bare hash). And a group hashed over its
      // records' encodings with no leaf (the encoding is draw2.v1's parts without the domain):
      // every record remade, and one record changed, against leaf-then-L2 as built.
      const auto& draws = desc->overlay[0]->draws;
      const std::size_t n = draws.size();
      std::vector<std::uint8_t> pre_all;
      std::vector<std::size_t> pre_at;
      for (const scene::Draw2* d : draws) {
        scene::Bytes pre;
        scene::draw2_hash(*d, &pre);
        pre_at.push_back(pre_all.size());
        pre_all.insert(pre_all.end(), pre.begin(), pre.end());
      }
      pre_at.push_back(pre_all.size());
      const auto encode = [](const scene::Draw2& d, std::vector<std::uint8_t>& out) {
        const auto put = [&](const void* p, std::size_t k) {
          out.insert(out.end(), static_cast<const std::uint8_t*>(p), static_cast<const std::uint8_t*>(p) + k);
        };
        const auto u8 = [&](std::uint8_t v) { out.push_back(v); };
        u8(std::uint8_t(d.geometry.kind));
        put(d.geometry.hash.bytes.data(), 32);
        put(d.transform.data(), 24);
        u8(d.scene_map ? 1 : 0);
        if (d.scene_map) put(d.scene_map->data(), 24);
        u8(std::uint8_t(d.fill_rule));
        u8(d.stroke ? 1 : 0);
        if (d.stroke) {
          put(&d.stroke->width, 4);
          u8(std::uint8_t(d.stroke->join));
          u8(std::uint8_t(d.stroke->cap));
          put(&d.stroke->miter_limit, 4);
        }
        u8(std::uint8_t(d.paint));
        put(d.color.data(), 16);
        put(&d.opacity, 4);
      };
      std::vector<scene::Hash> leaves(n);
      std::vector<std::uint8_t> buf;
      buf.reserve(scene::kLeafGroup * 160);
      const std::size_t ng = scene::leaf_groups(n);
      std::vector<scene::Hash> gh(ng);
      const auto group_of_records = [&](std::size_t g, double& encode_ms) {
        const auto t = Clock::now();
        buf.clear();
        for (std::size_t i = g * scene::kLeafGroup; i < std::min(n, (g + 1) * scene::kLeafGroup); ++i)
          encode(*draws[i], buf);
        encode_ms += ms(t);
        return scene::Encoder("palladion.scene.draw2-group.measure").u64(buf.size()).raw(buf.data(), buf.size()).done();
      };
      const auto leaf_of = [&](std::size_t i) -> const scene::Hash& { return leaves[i]; };
      for (int r = 0; r < hreps; ++r) {
        auto t = Clock::now();
        for (const scene::Draw2* d : draws) sink += scene::draw2_hash(*d).bytes[0];
        leaf_ms += ms(t);
        t = Clock::now();
        for (std::size_t i = 0; i < n; ++i) {
          blake3_hasher h;
          blake3_hasher_init(&h);
          blake3_hasher_update(&h, pre_all.data() + pre_at[i], pre_at[i + 1] - pre_at[i]);
          std::uint8_t out[32];
          blake3_hasher_finalize(&h, out, 32);
          sink += out[0];
        }
        bare_ms += ms(t);
        // (a) every record remade.
        t = Clock::now();
        for (std::size_t i = 0; i < n; ++i) leaves[i] = scene::draw2_hash(*draws[i]);
        sink += scene::list2_hash(scene::kOverlayStepDomain, n, leaf_of).bytes[0];
        all_leaf_ms += ms(t);
        t = Clock::now();
        for (std::size_t g = 0; g < ng; ++g) gh[g] = group_of_records(g, all_encode_ms);
        sink += scene::list_root(scene::kOverlayStepDomain, n, gh).bytes[0];
        all_group_ms += ms(t);
        // (b) one record changed: record 0 (an empty list has none).
        if (n == 0) continue;
        t = Clock::now();
        leaves[0] = scene::draw2_hash(*draws[0]);
        gh[0] = scene::leaf_group_hash(0, std::min(n, scene::kLeafGroup), leaf_of);
        sink += scene::list_root(scene::kOverlayStepDomain, n, gh).bytes[0];
        one_leaf_ms += ms(t);
        t = Clock::now();
        gh[0] = group_of_records(0, one_encode_ms);
        sink += scene::list_root(scene::kOverlayStepDomain, n, gh).bytes[0];
        one_group_ms += ms(t);
      }
      for (double* v : {&leaf_ms, &bare_ms, &all_leaf_ms, &all_group_ms, &all_encode_ms, &one_leaf_ms, &one_group_ms,
                        &one_encode_ms})
        *v /= hreps;
      records = n;
      preimage_bytes = n ? double(pre_all.size()) / double(n) : 0.0;
    }
  }
  // The clock's own cost per read, taken out of each timed step.
  double clock_ns = 0;
  {
    constexpr int kReads = 1 << 16;
    const auto c0 = Clock::now();
    for (int r = 0; r < kReads; ++r) sink += std::uint64_t(Clock::now().time_since_epoch().count() & 1);
    clock_ns = std::chrono::duration<double, std::nano>(Clock::now() - c0).count() / kReads;
  }
  const auto per_frame = [&](double v) { return timed_frames ? v / double(timed_frames) : 0.0; };
  const auto step_ms = [&](int k) {  // one clock read taken out per step
    return per_frame((double(timed_ns[k]) - clock_ns * double(timed_n[k])) * 1e-6);
  };
  const double after_first = described > 1 ? double(described - 1) : 1.0;
  std::printf("{\"n1_steps_per_frame\": {\"frames\": %llu, \"advance_ms_untimed\": %.6f, "
              "\"under_group_transform\": {\"count\": %.1f, \"ms\": %.6f}, "
              "\"under_group_paint\": {\"count\": %.1f, \"ms\": %.6f}, \"rest\": {\"count\": %.1f, \"ms\": %.6f}, "
              "\"range_tests\": {\"header\": %.1f, \"record\": %.1f, \"ms\": %.5f}, "
              "\"still_holds\": {\"count\": %.1f, \"ms\": %.6f}, \"of_which_keeps_plain\": {\"count\": %.1f, \"ms\": %.6f}, "
              "\"workers\": {\"describing\": {\"frame_ms\": %.6f, \"advance_ms\": %.6f}, "
              "\"timed\": {\"frame_ms\": %.6f, \"advance_ms\": %.6f, \"advance_less_clocks_ms\": %.6f}}, "
              "\"clock_read_ns\": %.1f}}\n",
              static_cast<unsigned long long>(timed_frames), double(advance_ns) * 1e-6 / after_first,
              double(by_class[0]) / after_first, step_ms(0), double(by_class[1]) / after_first, step_ms(1),
              double(by_class[2]) / after_first, step_ms(2), per_frame(double(range_header)),
              per_frame(double(range_record)),
              per_frame(std::max(0.0, double(range_ns) - clock_ns * double(range_header + range_record)) * 1e-6),
              per_frame(double(sh_n)), per_frame(std::max(0.0, double(sh_ns) - clock_ns * double(sh_n + kp_n)) * 1e-6),
              per_frame(double(kp_n)), per_frame(std::max(0.0, double(kp_ns) - clock_ns * double(kp_n)) * 1e-6),
              double(frames_ns) * 1e-6 / after_first, double(advance_ns) * 1e-6 / after_first,
              per_frame(double(tw_frames_ns) * 1e-6), per_frame(double(tw_advance_ns) * 1e-6),
              per_frame((double(tw_advance_ns) - 2.0 * clock_ns * double(timed_n[0] + timed_n[1] + timed_n[2])) * 1e-6),
              clock_ns);
  {
    // A frame after the first, whole: describe as timed, split into the evaluation steps run
    // (advance), finding which steps run again and clearing the scenes' reads (varies), the view
    // and 3D sections, the overlay steps (the walk, with still_holds inside it, then the list's
    // hash), and what none of those clocks covers (the writer's set-up, the digest, describe's
    // checks); with the steps and the walk per unit.
    const double f = described > 1 ? double(described - 1) : 1.0;
    const double total = double(frames_ns) * 1e-6 / f, adv = double(advance_ns) * 1e-6 / f,
                 var = double(varies_ns) * 1e-6 / f, sec = double(sections_ns) * 1e-6 / f,
                 ov = double(overlay_ns) * 1e-6 / f, hs = double(hash_ns) * 1e-6 / f;
    const double run_after = double(steps_after) / f, draws_after = double(draws) / f;
    std::printf("{\"n1_frame_split_ms\": {\"total\": %.6f, \"advance\": %.6f, \"varies\": %.6f, \"sections\": %.6f, "
                "\"walk\": %.6f, \"list_hash\": %.6f, \"rest\": %.6f, \"records_made\": %.1f, \"steps_run\": %.1f, "
                "\"draws\": %.1f, \"ns_per_step_run\": {\"advance\": %.1f, \"varies\": %.1f}, "
                "\"ns_per_draw\": {\"walk\": %.1f, \"list_hash\": %.1f}}}\n",
                total, adv, var, sec, ov - hs, hs, total - adv - var - sec - ov, made_after / f, run_after, draws_after,
                run_after ? adv * 1e6 / run_after : 0.0, run_after ? var * 1e6 / run_after : 0.0,
                draws_after ? (ov - hs) * 1e6 / draws_after : 0.0, draws_after ? hs * 1e6 / draws_after : 0.0);
  }
  {
    // The worker's state by what holds it, after the last frame (Worker::state_parts), with each
    // part per owned node (of the one scene), per draw slot per kept step, per kept record, or per
    // draw a step's list holds.
    const scene::Worker::StateParts p = w.state_parts();
    const double per_node = p.owned_nodes && p.step_scenes ? 1.0 / double(p.owned_nodes * p.step_scenes) : 0.0;
    const double per_slot = p.draw_slots && p.kept_steps ? 1.0 / double(p.draw_slots * p.kept_steps) : 0.0;
    const double per_record = p.kept_records ? 1.0 / double(p.kept_records) : 0.0;
    const double listed = overlay_steps ? double(draws) / double(overlay_steps) * double(p.kept_steps) : 0.0;
    std::printf("{\"n1_worker_state_parts\": {\"bytes\": {\"fixed\": %zu, \"nodes\": %zu, \"node_paths\": %zu, "
                "\"slots\": %zu, \"records\": %zu, \"record_paths\": %zu, \"lists\": %zu, \"blocks\": %zu}, \"step_scenes\": %zu, "
                "\"kept_steps\": %zu, \"owned_nodes\": %zu, \"draw_slots\": %zu, \"kept_records\": %zu, "
                "\"per_owned_node\": {\"nodes\": %.1f, \"node_paths\": %.1f}, \"slots_per_draw_slot_per_step\": %.1f, "
                "\"per_kept_record\": {\"records\": %.1f, \"record_paths\": %.1f}, \"lists_per_listed_draw\": %.1f}}\n",
                p.fixed, p.nodes, p.node_paths, p.slots, p.records, p.record_paths, p.lists, p.blocks, p.step_scenes, p.kept_steps,
                p.owned_nodes, p.draw_slots, p.kept_records, double(p.nodes) * per_node, double(p.node_paths) * per_node,
                double(p.slots) * per_slot, double(p.records) * per_record, double(p.record_paths) * per_record,
                listed ? double(p.lists) / listed : 0.0);
  }
  {
    const auto one = [](const char* name, const OneFrame& o) {
      std::printf("\"%s\": {\"frame\": %lld, \"ms\": %.6f, \"overlay_ms\": %.6f, \"hash_ms\": %.6f, "
                  "\"leaves_hashed\": %llu, \"groups_hashed\": %llu, \"groups\": %llu, \"records_made\": %llu}",
                  name, static_cast<long long>(o.frame), o.ms, o.overlay_ms, o.hash_ms,
                  static_cast<unsigned long long>(o.leaves_hashed), static_cast<unsigned long long>(o.groups_hashed),
                  static_cast<unsigned long long>(o.groups), static_cast<unsigned long long>(o.records_made));
    };
    std::printf("{\"n1_single_frames_after_first\": {");
    one("most_leaves_hashed", most_leaves);
    std::printf(", ");
    one("slowest", slowest);
    std::printf("}}\n");
  }
  // A second worker's first frame, after the first worker made the resident records (D19: what a
  // worker holds and makes at its start once the shared records exist): the frame the describing
  // worker first described, so the two first frames are the same frame. No timing where there is
  // no such frame, or where the second worker refuses it.
  {
    std::printf("{\"n1_first_frame_counts\": {\"steps_run\": %llu, \"records_made\": %llu, \"records_adopted\": %llu, "
                "\"frames_written_again\": %llu, \"scene_copies\": %llu, \"state_bytes\": %zu}, "
                "\"n1_after_first_counts\": {\"records_adopted\": %llu, \"frames_written_again\": %llu}}\n",
                static_cast<unsigned long long>(first_steps), static_cast<unsigned long long>(first_made),
                static_cast<unsigned long long>(first_adopted), static_cast<unsigned long long>(first_again),
                static_cast<unsigned long long>(first_copies), first_state,
                static_cast<unsigned long long>(adopted_after), static_cast<unsigned long long>(again_after));
  }
  if (described == 0) {
    std::printf("{\"n1_second_worker_first_frame\": null}\n");
  } else {
    scene::Worker w2(opened, describing_options);
    ir::Diagnostics x;
    const auto t0 = Clock::now();
    const auto desc = w2.describe(first_described, shutter, x);
    const double dt = ms(t0);
    if (desc) {
      sink += desc->digest.bytes[0];
      std::printf("{\"n1_second_worker_first_frame\": {\"frame\": %lld, \"ms\": %.6f, \"state_bytes\": %zu, "
                  "\"first_worker_first_ms\": %.6f}}\n",
                  static_cast<long long>(first_described), dt, w2.state_bytes(), first_ms);
    } else {
      std::printf("{\"n1_second_worker_first_frame\": {\"frame\": %lld, \"refused\": true}}\n",
                  static_cast<long long>(first_described));
    }
  }
  // D19 (property 1 reads these after the first frame: steps run under the group, owned nodes under
  // it, records made), and which test decided K5.d's switch for the nodes not exact.
  std::printf("{%s, \"stretch_bound\": %s, %s}\n", d19_json(opened->counts()).c_str(),
              describing_options.stretch_bound ? "true" : "false",
              d19_worker_json(switch_after, described > 1 ? double(described - 1) : 0.0).c_str());
  const bool complete = n1_refused == 0 && snapshot_refused == 0 && key_refused == 0;
  std::printf(
      "{\"package\": \"%s\", \"steps\": %u, \"frames\": %.0f, \"mode\": {\"order\": \"%s\", \"every_step\": %s, "
      "\"memos\": %s}, \"ms_per_frame\": {\"snapshot\": %.6f, "
      "\"snapshot_and_frame_key\": %.6f, \"n1_describe\": %.6f, \"n1_first_frame\": %.6f, \"n1_after_first\": %.6f}, "
      "\"production_refused\": {\"snapshot\": %llu, \"frame_key\": %llu}, \"n1_refused\": %llu, "
      "\"frames_timed\": {\"snapshot\": %llu, \"snapshot_and_frame_key\": %llu, \"n1_describe\": %llu}, "
      "\"complete\": %s, "
      "\"n1_per_frame\": {\"steps_run\": %.1f, \"records_made\": %.1f, "
      "\"scene_maps_kept\": %.1f}, \"n1_scene_copies\": %llu, "
      "\"n1_worker_state_bytes\": %zu, \"n1_overlay_step_ms\": {\"total\": %.6f, \"hash\": %.6f, \"list\": %.6f, "
      "\"walk\": %.6f, \"draws\": %.0f, \"groups_hashed\": %.1f, \"groups\": %.1f}, "
      "\"list_hash_ms\": {\"flat\": %.6f, \"l2_128\": %.6f, \"l2_512\": %.6f, \"l2_2048\": %.6f, "
      "\"one_group_128\": %.6f, \"one_group_512\": %.6f, \"one_group_2048\": %.6f}, "
      "\"leaf_ns\": {\"draw2_leaf\": %.1f, \"blake3_alone\": %.1f, \"preimage_bytes\": %.1f}, "
      "\"group_over_records_ms\": {\"records\": %zu, \"all_leaf_then_l2\": %.6f, \"all_groups_of_records\": %.6f, "
      "\"all_of_which_encode\": %.6f, \"one_leaf_then_l2\": %.6f, \"one_group_of_records\": %.6f, "
      "\"one_of_which_encode\": %.6f}, \"sink\": %llu}\n",
      a.pos[0].c_str(), steps, frames, a.get("--order", "in").c_str(), open_options.every_step_varies ? "true" : "false",
      describing_options.memo_entries ? "true" : "false", written ? snapshot_ms / double(written) : 0.0,
      keyed ? keyed_ms / double(keyed) : 0.0, described ? n1_ms / double(described) : 0.0, first_ms,
      described > 1 ? (n1_ms - first_ms) / double(described - 1) : 0.0,
      static_cast<unsigned long long>(snapshot_refused), static_cast<unsigned long long>(key_refused),
      static_cast<unsigned long long>(n1_refused), static_cast<unsigned long long>(written),
      static_cast<unsigned long long>(keyed), static_cast<unsigned long long>(described), complete ? "true" : "false",
      described ? double(steps_run) / double(described) : 0.0,
      described ? double(records_made) / double(described) : 0.0, described ? double(maps_kept) / double(described) : 0.0,
      static_cast<unsigned long long>(w.counts().scene_copies), w.state_bytes(),
      overlay_steps ? overlay_ns * 1e-6 / double(overlay_steps) : 0.0,
      overlay_steps ? hash_ns * 1e-6 / double(overlay_steps) : 0.0, list_ns * 1e-6,
      overlay_steps ? (double(overlay_ns - hash_ns) - list_ns * double(overlay_steps)) * 1e-6 / double(overlay_steps) : 0.0,
      overlay_steps ? double(draws) / double(overlay_steps) : 0.0,
      overlay_steps ? double(groups_hashed) / double(overlay_steps) : 0.0,
      overlay_steps ? double(groups_all) / double(overlay_steps) : 0.0, flat_ms, l2_ms[0], l2_ms[1], l2_ms[2],
      one_ms[0], one_ms[1], one_ms[2], records ? leaf_ms * 1e6 / double(records) : 0.0,
      records ? bare_ms * 1e6 / double(records) : 0.0, preimage_bytes, records, all_leaf_ms, all_group_ms,
      all_encode_ms, one_leaf_ms, one_group_ms, one_encode_ms, static_cast<unsigned long long>(sink % 7));
  return complete ? 0 : 1;
}

// -- threads, reruns: M4's thread scaling and a read-driven plot's runs -------------------------------

std::string memo_json(const scene::MemoCounts& m) {
  char buf[256];
  std::snprintf(buf, sizeof buf, "{\"made\": %llu, \"hits\": %llu, \"misses\": %llu, \"evicted\": %llu}",
                static_cast<unsigned long long>(m.made), static_cast<unsigned long long>(m.hits),
                static_cast<unsigned long long>(m.misses), static_cast<unsigned long long>(m.evicted));
  return buf;
}

/// Runs `body(lane)` on `lanes` threads released together once every one has started, and returns
/// the wall time from the release to the last one's end (ms). Lane 0 runs on the calling thread.
template <class Body>
double released_together(std::uint32_t lanes, Body&& body, std::chrono::steady_clock::time_point* release = nullptr) {
  using Clock = std::chrono::steady_clock;
  std::atomic<std::uint32_t> ready{0};
  std::atomic<bool> go{false};
  std::vector<Clock::time_point> ends(lanes);
  const auto lane = [&](std::uint32_t k) {  // lanes 1 and up, each on a thread of its own
    ready.fetch_add(1);
    while (!go.load(std::memory_order_acquire)) std::this_thread::yield();
    body(k);
    ends[k] = Clock::now();
  };
  std::vector<std::thread> threads;
  for (std::uint32_t k = 1; k < lanes; ++k) threads.emplace_back(lane, k);
  while (ready.load() + 1 < lanes) std::this_thread::yield();
  const auto t0 = Clock::now();
  if (release) *release = t0;
  go.store(true, std::memory_order_release);
  body(0);
  ends[0] = Clock::now();
  for (std::thread& t : threads) t.join();
  return std::chrono::duration<double, std::milli>(*std::max_element(ends.begin(), ends.end()) - t0).count();
}

/// pld-scene threads <package> [--steps n] [--threads 1,2,4,...] [--frames a:b]: frames a second as
/// threads rise (M4's thread rows; the composite's delegated unknown), production beside N1 in one
/// run, the frames in order and dealt to the threads in contiguous blocks, as a render's chunks are.
/// Everything a thread uses is made before the clock starts: production, an evaluator per thread
/// (each over its own parse of the bytes); N1, the scene opened afresh for each thread count (so no
/// count inherits resident records an earlier one realized) and a worker per thread on it, as a
/// pool's are. The two sides alternate which goes first by thread count. Production's figure is
/// snapshot with ir::frame_key, N1's describe. Per worker: its frames, scene copies, steps run and
/// each memo's made, hits, misses and evictions. A frame refused on either side is counted and the
/// run prints "complete": false and exits 1. Untimed figures from a steady clock.
/// Diagnostics of N1's side: --counters shared keeps each lane's frame counts in adjacent slots of one
/// vector as M4's slices ran (default local: lane-local, published at the lane's end); --laps n runs
/// each lane's block n times (frames a second count every lap; a lane's "us" splits its start after
/// the release, its first frame, its first lap and its end); --open per-worker gives each worker a
/// scene opened on its own in place of one shared scene.
int threads_cmd(const Args& a) {
  if (a.pos.empty()) return 2;
  const auto bytes = read(a.pos[0]);
  if (!bytes) return 1;
  ir::Diagnostics d;
  std::int64_t duration = 0;
  {
    auto c = ir::parse_container(*bytes, ir::Verify::Full, d);
    if (!c) {
      std::fprintf(stderr, "pld-scene: %s", messages(d).c_str());
      return 1;
    }
    auto e = eval::SceneEvaluator::create(*c, d);
    if (!e) {
      std::fprintf(stderr, "pld-scene: %s", messages(d).c_str());
      return 1;
    }
    duration = e->duration();
  }
  const auto [first, last0] = frames_of(a);
  const std::int64_t last = last0 < 0 ? std::max(duration, first + 1) : last0;
  if (last <= first) return 2;
  const eval::Shutter shutter = shutter_of(a);
  const std::uint32_t steps = shutter.steps;
  const std::uint32_t cores = std::max(1u, std::thread::hardware_concurrency());
  // Diagnostics of N1's scaling (C12's writer, 2026-12-16; untimed): where each lane's counters live,
  // laps of each lane's block after the first, and one opened scene per worker against one shared.
  const bool shared_counters = a.get("--counters", "local") == "shared";
  const std::uint32_t laps = std::uint32_t(std::stoul(a.get("--laps", "1")));
  const bool scene_per_worker = a.get("--open", "shared") == "per-worker";
  if (laps == 0) return 2;
  std::vector<std::uint32_t> counts;
  {
    const std::string list = a.get("--threads", "");
    if (list.empty()) {
      for (std::uint32_t t = 1; t < cores; t *= 2) counts.push_back(t);
      counts.push_back(cores);
    } else {
      for (std::size_t at = 0; at < list.size();) {
        const std::size_t comma = std::min(list.find(',', at), list.size());
        counts.push_back(std::uint32_t(std::stoul(list.substr(at, comma - at))));
        at = comma + 1;
      }
    }
  }
  const std::int64_t n = last - first;
  const auto block = [&](std::uint32_t lanes, std::uint32_t k) {
    return std::pair<std::int64_t, std::int64_t>{first + n * k / lanes, first + n * (k + 1) / lanes};
  };
  std::printf("{\"package\": \"%s\", \"steps\": %u, \"frames\": %lld, \"cores\": %u, \"deal\": \"blocks\", "
              "\"counters\": \"%s\", \"laps\": %u, \"open\": \"%s\"}\n",
              a.pos[0].c_str(), steps, static_cast<long long>(n), cores, shared_counters ? "shared" : "local", laps,
              scene_per_worker ? "per-worker" : "shared");
  bool complete = true;
  std::uint64_t sink = 0;
  for (std::size_t ci = 0; ci < counts.size(); ++ci) {
    const std::uint32_t lanes = counts[ci];
    if (lanes == 0 || std::int64_t(lanes) > n) {
      std::printf("{\"threads\": %u, \"skipped\": \"more threads than frames\"}\n", lanes);
      continue;
    }
    // Production: an evaluator per thread over its own bytes, made before the clock.
    struct Prod {
      std::vector<std::uint8_t> bytes;
      std::optional<ir::Container> c;
      std::optional<eval::SceneEvaluator> e;
      std::uint64_t refused = 0, frames = 0, sink = 0;
    };
    std::vector<std::unique_ptr<Prod>> prods;
    for (std::uint32_t k = 0; k < lanes; ++k) {
      auto p = std::make_unique<Prod>();
      p->bytes = *bytes;
      p->c = ir::parse_container(p->bytes, ir::Verify::Full, d);
      if (!p->c) return 1;
      p->e = eval::SceneEvaluator::create(*p->c, d);
      if (!p->e) return 1;
      prods.push_back(std::move(p));
    }
    // N1: the scene opened afresh, a worker per thread, made before the clock.
    ir::Diagnostics od;
    std::vector<std::shared_ptr<const scene::OpenedScene>> scenes;
    for (std::uint32_t k = 0; k < (scene_per_worker ? lanes : 1u); ++k) {
      scenes.push_back(scene::OpenedScene::open(*bytes, od));
      if (!scenes.back()) {
        std::fprintf(stderr, "pld-scene: %s", messages(od).c_str());
        return 1;
      }
    }
    std::vector<scene::Worker> workers;
    for (std::uint32_t k = 0; k < lanes; ++k) workers.emplace_back(scenes[scene_per_worker ? k : 0]);
    std::vector<std::uint64_t> n1_refused(lanes, 0), n1_frames(lanes, 0), n1_sink(lanes, 0);
    // Per lane, from the release (lane-local, published once at the lane's end): its start, its first
    // frame's end, its first lap's end, its last lap's end (us).
    struct LaneTimes {
      double start = 0, first = 0, lap1 = 0, end = 0;
    };
    std::vector<LaneTimes> lane_times(lanes);
    std::chrono::steady_clock::time_point release{};
    const auto run_prod = [&] {
      return released_together(lanes, [&](std::uint32_t k) {
        Prod& p = *prods[k];
        const auto [b, e] = block(lanes, k);
        for (std::int64_t f = b; f < e; ++f) {
          ir::Diagnostics x;
          const auto snap = p.e->snapshot(f, shutter, x);
          const auto key = snap ? ir::frame_key(std::span<const std::uint8_t>(*snap)) : std::nullopt;
          if (!key) {
            ++p.refused;
            continue;
          }
          ++p.frames;
          p.sink += key->bytes[0];
        }
      });
    };
    const auto run_n1 = [&] {
      return released_together(lanes, [&](std::uint32_t k) {
        using Clock = std::chrono::steady_clock;
        const auto us = [&](Clock::time_point t) { return std::chrono::duration<double, std::micro>(t - release).count(); };
        LaneTimes lt;
        lt.start = us(Clock::now());
        const auto [b, e] = block(lanes, k);
        std::uint64_t refused_k = 0, frames_k = 0, sink_k = 0;
        for (std::uint32_t lap = 0; lap < laps; ++lap) {
          for (std::int64_t f = b; f < e; ++f) {
            ir::Diagnostics x;
            const auto desc = workers[k].describe(f, shutter, x);
            if (!desc) {
              if (shared_counters) ++n1_refused[k]; else ++refused_k;
            } else if (shared_counters) {
              ++n1_frames[k];
              n1_sink[k] += desc->digest.bytes[0];
            } else {
              ++frames_k;
              sink_k += desc->digest.bytes[0];
            }
            if (lap == 0 && f == b) lt.first = us(Clock::now());
          }
          if (lap == 0) lt.lap1 = us(Clock::now());
        }
        lt.end = us(Clock::now());
        if (!shared_counters) n1_refused[k] = refused_k, n1_frames[k] = frames_k, n1_sink[k] = sink_k;
        lane_times[k] = lt;
      }, &release);
    };
    double prod_ms = 0, n1_ms = 0;
    const bool n1_first = ci % 2 == 1;
    if (n1_first) {
      n1_ms = run_n1();
      prod_ms = run_prod();
    } else {
      prod_ms = run_prod();
      n1_ms = run_n1();
    }
    std::uint64_t prod_refused = 0, refused = 0, prod_frames = 0, frames = 0;
    for (const auto& p : prods) prod_refused += p->refused, prod_frames += p->frames, sink += p->sink;
    for (std::uint32_t k = 0; k < lanes; ++k) refused += n1_refused[k], frames += n1_frames[k], sink += n1_sink[k];
    const bool row_complete = prod_refused == 0 && refused == 0;
    complete = complete && row_complete;
    std::string per;
    for (std::uint32_t k = 0; k < lanes; ++k) {
      const scene::WorkerCounts c = workers[k].counts();
      char buf[256];
      std::snprintf(buf, sizeof buf, "%s{\"frames\": %llu, \"scene_copies\": %llu, \"steps_run\": %llu, ",
                    k ? ", " : "", static_cast<unsigned long long>(n1_frames[k]),
                    static_cast<unsigned long long>(c.scene_copies), static_cast<unsigned long long>(c.steps_run));
      per += buf;
      const LaneTimes& lt = lane_times[k];
      std::snprintf(buf, sizeof buf, "\"us\": {\"start\": %.3f, \"first\": %.3f, \"lap1\": %.3f, \"end\": %.3f}, ",
                    lt.start, lt.first, lt.lap1, lt.end);
      per += buf;
      per += "\"geometry\": " + memo_json(c.geometry) + ", \"narrow\": " + memo_json(c.narrow) +
             ", \"cut\": " + memo_json(c.cut) + ", \"lattice\": " + memo_json(c.lattice) + "}";
    }
    std::printf(
        "{\"threads\": %u, \"first\": \"%s\", \"wall_ms\": {\"production\": %.3f, \"n1\": %.3f}, "
        "\"frames_per_s\": {\"production\": %.1f, \"n1\": %.1f}, \"n1_over_production\": %.6f, "
        "\"refused\": {\"production\": %llu, \"n1\": %llu}, \"frames_done\": {\"production\": %llu, \"n1\": %llu}, "
        "\"complete\": %s,\n \"workers\": [%s]}\n",
        lanes, n1_first ? "n1" : "production", prod_ms, n1_ms, prod_ms > 0 ? double(n) * 1e3 / prod_ms : 0.0,
        n1_ms > 0 ? double(n) * laps * 1e3 / n1_ms : 0.0, n1_ms > 0 ? prod_ms * laps / n1_ms : 0.0,
        static_cast<unsigned long long>(prod_refused), static_cast<unsigned long long>(refused),
        static_cast<unsigned long long>(prod_frames), static_cast<unsigned long long>(frames),
        row_complete ? "true" : "false", per.c_str());
    std::fflush(stdout);
  }
  std::printf("{\"complete\": %s, \"sink\": %llu}\n", complete ? "true" : "false",
              static_cast<unsigned long long>(sink % 7));
  return complete ? 0 : 1;
}

/// pld-scene reruns <package> [--steps n] [--frames a:b]: per frame in order on one worker, what its
/// generators ran (M4's row from C3: the frames a read-driven plot runs again): the geometry memo's
/// outputs made and the steps its gate ran past it (each a generator run), hits and misses, and the evaluation steps run, for every frame
/// where any is non-zero; then the frames with a generator run, as ranges. Production runs every
/// generated node's step on every frame it evaluates the node; this counts N1's. Untimed; a refused
/// frame is counted, and with one the run prints "complete": false and exits 1.
int reruns_cmd(const Args& a) {
  if (a.pos.empty()) return 2;
  ir::Diagnostics d;
  const auto opened = scene::OpenedScene::open_file(a.pos[0], d);
  if (!opened) {
    std::fprintf(stderr, "pld-scene: %s", messages(d).c_str());
    return 1;
  }
  const auto [first, last0] = frames_of(a);
  const std::int64_t last = last0 < 0 ? std::max(opened->duration(), first + 1) : last0;
  const eval::Shutter shutter = shutter_of(a);
  const std::uint32_t steps = shutter.steps;
  scene::Worker w(opened);
  std::uint64_t refused = 0, ran_frames = 0, made = 0, hits = 0, misses = 0;
  std::vector<std::pair<std::int64_t, std::int64_t>> ranges;  // frames with a generator run, [a, b]
  std::printf("{\"package\": \"%s\", \"steps\": %u, \"memo_nodes\": %u, \"per_frame\": [", a.pos[0].c_str(), steps,
              opened->counts().memo_nodes);
  bool comma = false;
  for (std::int64_t f = first; f < last; ++f) {
    const scene::WorkerCounts b = w.counts();
    ir::Diagnostics x;
    if (!w.describe(f, shutter, x)) ++refused;
    const scene::WorkerCounts e = w.counts();
    const std::uint64_t dm = e.geometry.made - b.geometry.made, dh = e.geometry.hits - b.geometry.hits,
                        dx = e.geometry.misses - b.geometry.misses, ds = e.steps_run - b.steps_run,
                        dg = e.memo_gated - b.memo_gated;
    made += dm + dg, hits += dh, misses += dx;
    if (dm || dg) {
      ++ran_frames;
      if (!ranges.empty() && ranges.back().second == f - 1) ranges.back().second = f;
      else ranges.push_back({f, f});
    }
    if (dm || dh || dx || dg) {
      std::printf("%s\n {\"frame\": %lld, \"made\": %llu, \"gated\": %llu, \"hits\": %llu, \"misses\": %llu, "
                  "\"steps_run\": %llu}",
                  comma ? "," : "", static_cast<long long>(f), static_cast<unsigned long long>(dm),
                  static_cast<unsigned long long>(dg), static_cast<unsigned long long>(dh),
                  static_cast<unsigned long long>(dx), static_cast<unsigned long long>(ds));
      comma = true;
    }
  }
  std::string r;
  for (const auto& [x, y] : ranges)
    r += (r.empty() ? "" : ", ") + ("[" + std::to_string(x) + ", " + std::to_string(y) + "]");
  std::printf("],\n \"frames\": %lld, \"frames_with_a_generator_run\": %llu, \"generator_runs\": %llu, "
              "\"memo_hits\": %llu, \"memo_misses\": %llu, \"ranges\": [%s], \"refused\": %llu, \"complete\": %s}\n",
              static_cast<long long>(last - first), static_cast<unsigned long long>(ran_frames),
              static_cast<unsigned long long>(made), static_cast<unsigned long long>(hits),
              static_cast<unsigned long long>(misses), r.c_str(), static_cast<unsigned long long>(refused),
              refused ? "false" : "true");
  return refused ? 1 : 0;
}

// -- record-form: a measurement for a proposal, no form of the description ---------------------------

/// A Draw2's encoding with no domain: draw2.v1's parts (v2 false), or the size of D18's in-view
/// draw2.v2 (v2 true: an f64x6 placement and an f64 width in place of the two f32x6 and the f32
/// width; the values converted, only the bytes' count and layout matter here).
void encode_draw2(const scene::Draw2& d, std::vector<std::uint8_t>& out, bool v2) {
  const auto put = [&](const void* p, std::size_t k) {
    out.insert(out.end(), static_cast<const std::uint8_t*>(p), static_cast<const std::uint8_t*>(p) + k);
  };
  const auto u8 = [&](std::uint8_t v) { out.push_back(v); };
  u8(std::uint8_t(d.geometry.kind));
  put(d.geometry.hash.bytes.data(), 32);
  if (v2) {
    double place[6];
    for (int k = 0; k < 6; ++k) place[k] = double(d.transform[std::size_t(k)]);
    put(place, sizeof place);
  } else {
    put(d.transform.data(), 24);
    u8(d.scene_map ? 1 : 0);
    if (d.scene_map) put(d.scene_map->data(), 24);
  }
  u8(std::uint8_t(d.fill_rule));
  u8(d.stroke ? 1 : 0);
  if (d.stroke) {
    if (v2) {
      const double w = d.stroke->width;
      put(&w, 8);
    } else {
      put(&d.stroke->width, 4);
    }
    u8(std::uint8_t(d.stroke->join));
    u8(std::uint8_t(d.stroke->cap));
    put(&d.stroke->miter_limit, 4);
  }
  u8(std::uint8_t(d.paint));
  put(d.color.data(), 16);
  put(&d.opacity, 4);
}

/// pld-scene record-form <package> [--frames a:b]: the list hash per overlay step (1 shutter step)
/// in the leaf form as built (each changed record's leaf, the touched 512-leaf groups, the root)
/// against a group hashed over its records' encodings (the touched groups of 128, 256 or 512
/// records encoded and hashed, the root), over the frames in order (which records each frame
/// rewrote: a record whose address differs from the previous frame's at its position, the list's
/// length unchanged; else every group); and over the last frame's list, every record remade and
/// one changed, with the root's cost, in draw2.v1's encoding and at draw2.v2's in-view size.
int record_form(const Args& a) {
  using Clock = std::chrono::steady_clock;
  auto ms = [](Clock::time_point t0) { return std::chrono::duration<double, std::milli>(Clock::now() - t0).count(); };
  if (a.pos.empty()) return 2;
  ir::Diagnostics d;
  const auto opened = scene::OpenedScene::open_file(a.pos[0], d);
  if (!opened) {
    std::fprintf(stderr, "pld-scene: %s", messages(d).c_str());
    return 1;
  }
  const auto [first, last0] = frames_of(a);
  const std::int64_t last = last0 < 0 ? std::max(opened->duration(), first + 1) : last0;
  constexpr std::size_t G[] = {128, 256, 512};
  std::uint64_t sink = 0;
  std::vector<std::uint8_t> buf;
  const auto group_hash = [&](std::span<const scene::Draw2* const> draws, std::size_t g, std::size_t size,
                              bool v2) {
    buf.clear();
    for (std::size_t i = g * size; i < std::min(draws.size(), (g + 1) * size); ++i) encode_draw2(*draws[i], buf, v2);
    return scene::Encoder("palladion.scene.draw2-group.measure").u64(buf.size()).raw(buf.data(), buf.size()).done();
  };
  // (c) the frames in order.
  scene::Worker w(opened);
  std::shared_ptr<const scene::FrameDescription> prev;
  std::vector<scene::Hash> leaves, leaf_groups;
  std::vector<scene::Hash> rec_groups[3];
  double leaf_ms = 0, rec_ms[3] = {};
  std::uint64_t steps_seen = 0, changed = 0, touched_leaf = 0, touched_rec[3] = {}, shifted = 0;
  std::uint64_t described = 0, refused = 0;  // a refused frame breaks the run of frames and is no sample
  for (std::int64_t f = first; f < last; ++f) {
    ir::Diagnostics x;
    const auto desc = w.describe(f, {}, x);
    if (!desc) {
      ++refused;
      prev = nullptr;
      continue;
    }
    ++described;  // its overlay step may hold no draw: that is a list, measured as any other
    const auto& now = desc->overlay[0]->draws;
    const std::size_t n = now.size();
    const bool same = prev && !prev->overlay.empty() && prev->overlay[0]->draws.size() == n;
    std::vector<std::size_t> at;  // changed positions
    if (same) {
      const auto& before = prev->overlay[0]->draws;
      for (std::size_t i = 0; i < n; ++i)
        if (now[i] != before[i]) at.push_back(i);
    }
    const auto leaf_of = [&](std::size_t i) -> const scene::Hash& { return leaves[i]; };
    if (!same) {  // every group, both forms (as built: the pieces differ); not counted
      shifted += prev != nullptr;
      leaves.resize(n);
      for (std::size_t i = 0; i < n; ++i) leaves[i] = scene::draw2_hash(*now[i]);
      leaf_groups.resize(scene::leaf_groups(n));
      for (std::size_t g = 0; g < leaf_groups.size(); ++g)
        leaf_groups[g] = scene::leaf_group_hash(g * 512, std::min<std::size_t>(512, n - g * 512), leaf_of);
      for (std::size_t v = 0; v < 3; ++v) {
        rec_groups[v].resize(scene::leaf_groups(n, G[v]));
        for (std::size_t g = 0; g < rec_groups[v].size(); ++g) rec_groups[v][g] = group_hash(now, g, G[v], false);
      }
      prev = desc;
      continue;  // the first frame of a run is not counted
    }
    ++steps_seen;
    changed += at.size();
    auto t = Clock::now();
    for (std::size_t i : at) leaves[i] = scene::draw2_hash(*now[i]);
    std::size_t last_g = ~std::size_t(0);
    for (std::size_t i : at)
      if (i / 512 != last_g) {
        last_g = i / 512;
        leaf_groups[last_g] = scene::leaf_group_hash(last_g * 512, std::min<std::size_t>(512, n - last_g * 512), leaf_of);
        ++touched_leaf;
      }
    sink += scene::list_root(scene::kOverlayStepDomain, n, leaf_groups).bytes[0];
    leaf_ms += ms(t);
    for (std::size_t v = 0; v < 3; ++v) {
      t = Clock::now();
      last_g = ~std::size_t(0);
      for (std::size_t i : at)
        if (i / G[v] != last_g) {
          last_g = i / G[v];
          rec_groups[v][last_g] = group_hash(now, last_g, G[v], false);
          ++touched_rec[v];
        }
      sink += scene::list_root(scene::kOverlayStepDomain, n, rec_groups[v]).bytes[0];
      rec_ms[v] += ms(t);
    }
    prev = desc;
  }
  const double k = steps_seen ? double(steps_seen) : 1.0;
  std::printf(
      "{\"package\": \"%s\", \"described\": %llu, \"refused\": %llu, \"complete\": %s, "
      "\"frames_in_order\": {\"steps\": %llu, \"length_changed\": %llu, "
      "\"changed_per_step\": %.1f, \"leaf_form_512\": "
      "{\"ms\": %.5f, \"groups\": %.2f}, \"record_form\": {\"128\": {\"ms\": %.5f, \"groups\": %.2f}, \"256\": {\"ms\": "
      "%.5f, \"groups\": %.2f}, \"512\": {\"ms\": %.5f, \"groups\": %.2f}}}, ",
      a.pos[0].c_str(), static_cast<unsigned long long>(described), static_cast<unsigned long long>(refused),
      refused ? "false" : "true", static_cast<unsigned long long>(steps_seen), static_cast<unsigned long long>(shifted),
      double(changed) / k, leaf_ms / k,
      double(touched_leaf) / k, rec_ms[0] / k, double(touched_rec[0]) / k, rec_ms[1] / k, double(touched_rec[1]) / k,
      rec_ms[2] / k, double(touched_rec[2]) / k);
  // (a), (b) and the root over the last frame's list, warm (none for an empty list).
  if (!prev || prev->overlay[0]->draws.empty()) {
    std::printf("\"last_list\": null, \"sink\": %llu}\n", static_cast<unsigned long long>(sink % 7));
    return refused ? 1 : 0;
  }
  const auto& draws = prev->overlay[0]->draws;
  const std::size_t n = draws.size();
  const int reps = 10;
  double leaf_all = 0, leaf_one = 0, all[2][3] = {}, one[2][3] = {}, root[3] = {}, bytes[2] = {};
  for (bool v2 : {false, true}) {
    buf.clear();
    for (const scene::Draw2* x : draws) encode_draw2(*x, buf, v2);
    bytes[v2] = double(buf.size()) / double(n);
  }
  std::vector<scene::Hash> lv(n), lg(scene::leaf_groups(n)), rg;
  const auto lv_of = [&](std::size_t i) -> const scene::Hash& { return lv[i]; };
  for (int r = 0; r < reps; ++r) {
    auto t = Clock::now();
    for (std::size_t i = 0; i < n; ++i) lv[i] = scene::draw2_hash(*draws[i]);
    for (std::size_t g = 0; g < lg.size(); ++g)
      lg[g] = scene::leaf_group_hash(g * 512, std::min<std::size_t>(512, n - g * 512), lv_of);
    sink += scene::list_root(scene::kOverlayStepDomain, n, lg).bytes[0];
    leaf_all += ms(t);
    t = Clock::now();
    lv[0] = scene::draw2_hash(*draws[0]);
    lg[0] = scene::leaf_group_hash(0, std::min<std::size_t>(512, n), lv_of);
    sink += scene::list_root(scene::kOverlayStepDomain, n, lg).bytes[0];
    leaf_one += ms(t);
    for (int v2 = 0; v2 < 2; ++v2)
      for (std::size_t v = 0; v < 3; ++v) {
        rg.resize(scene::leaf_groups(n, G[v]));
        t = Clock::now();
        for (std::size_t g = 0; g < rg.size(); ++g) rg[g] = group_hash(draws, g, G[v], v2 != 0);
        sink += scene::list_root(scene::kOverlayStepDomain, n, rg).bytes[0];
        all[v2][v] += ms(t);
        t = Clock::now();
        rg[0] = group_hash(draws, 0, G[v], v2 != 0);
        sink += scene::list_root(scene::kOverlayStepDomain, n, rg).bytes[0];
        one[v2][v] += ms(t);
        if (v2 == 0) {
          t = Clock::now();
          sink += scene::list_root(scene::kOverlayStepDomain, n, rg).bytes[0];
          root[v] += ms(t);
        }
      }
  }
  const auto per = [&](double x) { return x / reps; };
  std::printf(
      "\"last_list\": {\"records\": %zu, \"bytes_per_record\": {\"v1\": %.1f, \"v2_in_view\": %.1f}, \"every_record\": "
      "{\"leaf_form_512\": %.6f, \"v1\": [%.6f, %.6f, %.6f], \"v2\": [%.6f, %.6f, %.6f]}, \"one_record\": "
      "{\"leaf_form_512\": %.5f, \"v1\": [%.5f, %.5f, %.5f], \"v2\": [%.5f, %.5f, %.5f]}, \"root\": [%.5f, %.5f, "
      "%.5f], \"sizes\": [128, 256, 512]}, \"sink\": %llu}\n",
      n, bytes[0], bytes[1], per(leaf_all), per(all[0][0]), per(all[0][1]), per(all[0][2]), per(all[1][0]),
      per(all[1][1]), per(all[1][2]), per(leaf_one), per(one[0][0]), per(one[0][1]), per(one[0][2]), per(one[1][0]),
      per(one[1][1]), per(one[1][2]), per(root[0]), per(root[1]), per(root[2]), static_cast<unsigned long long>(sink % 7));
  return refused ? 1 : 0;
}

int sheet(const Args& a) {
  if (a.pos.empty()) return 2;
  const auto bytes = read(a.pos[0]);
  if (!bytes) return 1;
  ir::Diagnostics d;
  using Clock = std::chrono::steady_clock;
  const auto msf = [](Clock::time_point t0) { return std::chrono::duration<double, std::milli>(Clock::now() - t0).count(); };
  const eval::Shutter shutter = shutter_of(a);
  // N1's sheet first, from cold in this process: the open and the frames' descriptions (SheetResult::sheet_ms; the
  // two counts' audit and the second open are outside it).
  const auto r = scene::contact_sheet(*bytes, std::uint32_t(std::stoul(a.get("--count", "12"))), shutter, d);
  if (!r) {
    std::fprintf(stderr, "pld-scene: %s: %s", a.pos[0].c_str(), messages(d).c_str());
    return 1;
  }
  // Production's sheet of the same frames, after N1's (so any warmth of the process is production's):
  // parse_container(Verify::Full), SceneEvaluator::create, then snapshot and ir::frame_key per frame.
  double prod_sheet_ms = 0;
  std::uint64_t prod_refused = 0, sink = 0;
  {
    const auto t0 = Clock::now();
    const std::vector<std::uint8_t> copy(*bytes);
    ir::Diagnostics pd;
    auto c = ir::parse_container(copy, ir::Verify::Full, pd);
    auto e = c ? eval::SceneEvaluator::create(*c, pd) : std::nullopt;
    if (!e) return 1;
    for (const std::int64_t f : r->frames) {
      ir::Diagnostics x;
      const auto snap = e->snapshot(f, shutter, x);
      const auto key = snap ? ir::frame_key(std::span<const std::uint8_t>(*snap)) : std::nullopt;
      if (!key) ++prod_refused;
      else sink += key->bytes[0];
    }
    prod_sheet_ms = msf(t0);
  }
  const scene::OpenStages& s = r->stages;
  for (const auto& [f, why] : r->refused) std::fprintf(stderr, "pld-scene: frame %lld refused:\n%s", (long long)f, why.c_str());
  std::printf(
      "{\"package\": \"%s\", \"frames\": %zu, \"described\": %llu,\n"
      " \"realized\": {\"draws\": %llu, \"referenced\": %llu, \"paths\": %llu, \"referenced_paths\": %llu},\n"
      " \"second_open\": {\"same_scene\": %s, \"evaluators_created\": %llu, \"realized\": %llu, "
      "\"verify_ms\": %.3f},\n"
      " \"first_open_ms\": {\"verify\": %.3f, \"create\": %.3f, \"analysis\": %.3f, \"resident\": %.3f, "
      "\"records\": %.3f},\n \"sheet_ms\": {\"n1\": %.3f, \"production\": %.3f}, \"production_refused\": %llu, "
      "\"sink\": %llu, \"ok\": %s}\n",
      a.pos[0].c_str(), r->frames.size(), static_cast<unsigned long long>(r->described),
      static_cast<unsigned long long>(r->realized_draws), static_cast<unsigned long long>(r->referenced_draws),
      static_cast<unsigned long long>(r->realized_paths), static_cast<unsigned long long>(r->referenced_paths),
      r->same_scene ? "true" : "false", static_cast<unsigned long long>(r->opened_again),
      static_cast<unsigned long long>(r->realized_again), r->second_verify_ms, s.verify_ms, s.create_ms, s.analysis_ms,
      s.resident_ms, s.records_ms, r->sheet_ms, prod_sheet_ms, static_cast<unsigned long long>(prod_refused),
      static_cast<unsigned long long>(sink % 7), r->ok() ? "true" : "false");
  return r->ok() && prod_refused == 0 ? 0 : 1;
}

// -- leaf-table: D18's table in the record's second version (a measurement, no form) ---------------

namespace leaf_table {

using scene::Draw2;
using scene::Hash;
using Clock = std::chrono::steady_clock;

struct List {
  std::string name;
  std::vector<const Draw2*> recs;
  std::size_t size() const { return recs.size(); }
};

void put_u32(std::uint8_t* p, std::uint32_t v) {
  const std::uint8_t le[4] = {std::uint8_t(v), std::uint8_t(v >> 8), std::uint8_t(v >> 16), std::uint8_t(v >> 24)};
  std::memcpy(p, le, 4);
}

struct Key {
  std::uint8_t bytes[32];
  std::uint32_t words[8];
  explicit Key(std::string_view domain) {
    blake3_hasher h;
    blake3_hasher_init(&h);
    blake3_hasher_update(&h, domain.data(), domain.size());
    blake3_hasher_finalize(&h, bytes, 32);
    for (int k = 0; k < 8; ++k)
      words[k] = std::uint32_t(bytes[4 * k]) | std::uint32_t(bytes[4 * k + 1]) << 8 |
                 std::uint32_t(bytes[4 * k + 2]) << 16 | std::uint32_t(bytes[4 * k + 3]) << 24;
  }
  Hash keyed(const std::uint8_t* p, std::size_t n) const {
    blake3_hasher h;
    blake3_hasher_init_keyed(&h, bytes);
    blake3_hasher_update(&h, p, n);
    Hash r;
    blake3_hasher_finalize(&h, r.bytes.data(), 32);
    return r;
  }
};

/// Records g to a leaf, the built framing, batched by block count over 512-record windows.
struct Groups {
  struct Counts {
    std::uint64_t leaves = 0, many = 0, calls = 0, alone = 0, large = 0;
  };
  Groups(std::size_t g_, bool acc_, std::string_view domain) : g(g_), acc(acc_), key(domain) {
    scratch.resize((4 + g * (4 + scene::kRecordMax) + 63) / 64 * 64);
  }
  std::size_t leaves(std::size_t n) const { return (n + g - 1) / g; }
  std::size_t stage(const List& l, std::size_t leaf) {
    const std::size_t first = leaf * g, count = std::min(g, l.size() - first);
    std::size_t o = 4;
    put_u32(scratch.data(), std::uint32_t(count));
    for (std::size_t r = first; r < first + count; ++r) {
      const std::size_t len = scene::encode_draw2(*l.recs[r], scratch.data() + o + 4);
      put_u32(scratch.data() + o, std::uint32_t(len));
      o += 4 + len;
    }
    const std::size_t padded = (o + 63) / 64 * 64;
    std::memset(scratch.data() + o, 0, padded - o);
    return padded;
  }
  void flush(std::size_t blocks, bool all, Hash* out) {
    auto& b = bufs[blocks];
    auto& at = slots[blocks];
    const std::size_t have = at.size(), take = all ? have : have / degree * degree;
    if (take == 0) return;
    const std::size_t size = 64 * blocks;
    if (take == 1) {
      ++c.alone;
      out[at[0]] = key.keyed(b.data(), size);
    } else {
      ptrs.resize(take);
      for (std::size_t k = 0; k < take; ++k) ptrs[k] = b.data() + size * k;
      many_out.resize(32 * take);
      namespace F = scene::blake3_flags;
      blake3_hash_many(ptrs.data(), take, blocks, key.words, 0, false, F::kKeyedHash, F::kChunkStart,
                       F::kChunkEnd | F::kRoot, many_out.data());
      for (std::size_t k = 0; k < take; ++k) std::memcpy(out[at[k]].bytes.data(), many_out.data() + 32 * k, 32);
      c.many += take;
      ++c.calls;
    }
    b.erase(b.begin(), b.begin() + std::ptrdiff_t(size * take));
    at.erase(at.begin(), at.begin() + std::ptrdiff_t(take));
  }
  /// Leaves `which` of l into out[leaf] (out sized leaves(l.size())).
  void hash(const List& l, std::span<const std::size_t> which, Hash* out) {
    const std::size_t window = std::max<std::size_t>(1, scene::kWindowRecords / g);
    for (std::size_t w = 0; w < which.size(); w += window) {
      for (std::size_t x = w; x < std::min(which.size(), w + window); ++x) {
        ++c.leaves;
        const std::size_t n = stage(l, which[x]);
        if (n > scene::kChunkBytes) {
          ++c.large;
          out[which[x]] = key.keyed(scratch.data(), n);
          continue;
        }
        bufs[n / 64].insert(bufs[n / 64].end(), scratch.begin(), scratch.begin() + std::ptrdiff_t(n));
        slots[n / 64].push_back(which[x]);
      }
      for (std::size_t blocks = 1; blocks <= 16; ++blocks) flush(blocks, !acc, out);
    }
    for (std::size_t blocks = 1; blocks <= 16; ++blocks) flush(blocks, true, out);
  }
  std::size_t g;
  bool acc;
  Key key;
  std::size_t degree = std::max<std::size_t>(1, blake3_simd_degree());
  std::vector<std::uint8_t> scratch;
  std::vector<std::uint8_t> bufs[17];
  std::vector<std::size_t> slots[17];
  std::vector<const std::uint8_t*> ptrs;
  std::vector<std::uint8_t> many_out;
  Counts c;
};

constexpr std::string_view kListDomain = "palladion.scene.draw2-list.v1";
constexpr std::string_view kRecGroupDomain = "palladion.scene.draw2-group.measure";

/// L2 at 512 over `leaves`, the groups in `gh` (sized), only `groups` remade; the root.
Hash l2(std::span<const Hash> leaves, std::vector<Hash>& gh, std::span<const std::size_t> groups) {
  const std::size_t n = leaves.size();
  gh.resize(scene::leaf_groups(n));
  for (std::size_t g : groups)
    gh[g] = scene::leaf_group_hash(g * scene::kLeafGroup, std::min(scene::kLeafGroup, n - g * scene::kLeafGroup),
                                   [&](std::size_t y) -> const Hash& { return leaves[y]; });  // y: the leaf's index in the list
  return scene::list_root(kListDomain, n, gh);
}

/// The block counts of a list's whole leaves of four (the built framing; the short last leaf left
/// out), counted.
std::map<std::size_t, std::size_t> blocks_g4(const List& l);
std::vector<std::map<std::size_t, std::size_t>> window_blocks_g4(const List& l);
std::string histogram(const std::map<std::size_t, std::size_t>& h);
std::string histogram(const std::map<std::size_t, std::size_t>& h);

std::vector<std::size_t> iota(std::size_t n) {
  std::vector<std::size_t> v(n);
  std::iota(v.begin(), v.end(), 0);
  return v;
}

/// One form's state over a list: its leaves and groups, so a change pattern remakes only what it
/// touches.
struct Form {
  std::string name;
  std::size_t g = 0;  // records a leaf; 0: rec512 (no leaves)
  bool draw = false, built = false, acc = true;
  std::vector<Hash> leaves, groups;
  std::unique_ptr<Groups> batch;
  scene::Leaf4Hasher hasher;
  std::vector<std::uint8_t> buf;
  Form(std::string n, std::size_t g_, bool draw_, bool built_, bool acc_)
      : name(std::move(n)), g(g_), draw(draw_), built(built_), acc(acc_) {
    if (g && !draw && !built) batch = std::make_unique<Groups>(g, acc, g == 4 ? scene::kDraw2Leaf4Domain : "palladion.scene.draw2-leafg.measure");
  }
  Hash rec_group(const List& l, std::size_t k) {
    buf.resize(512 * scene::kRecordMax);
    std::size_t o = 0;
    for (std::size_t i = k * 512; i < std::min(l.size(), (k + 1) * 512); ++i) o += scene::encode_draw2(*l.recs[i], buf.data() + o);
    return scene::Encoder(kRecGroupDomain).u64(o).raw(buf.data(), o).done();
  }
  /// Every record remade; the root.
  Hash full(const List& l) {
    const std::size_t n = l.size();
    if (!g) {
      groups.resize((n + 511) / 512);
      for (std::size_t k = 0; k < groups.size(); ++k) groups[k] = rec_group(l, k);
      return scene::list_root(kListDomain, n, groups);
    }
    const std::size_t nl = draw ? n : built ? scene::leaf4_count(n) : batch->leaves(n);
    leaves.resize(nl);
    if (draw) {
      for (std::size_t i = 0; i < n; ++i) leaves[i] = scene::draw2_hash(*l.recs[i]);
    } else if (built) {
      hasher.hash_all(n, [&](std::size_t r, std::uint8_t* out) { return scene::encode_draw2(*l.recs[r], out); },
                      leaves.data());
    } else {
      const auto all = iota(nl);
      batch->hash(l, all, leaves.data());
    }
    return l2(leaves, groups, iota(scene::leaf_groups(nl)));
  }
  /// The records at `at` (sorted) remade, with what holds them; the root (after full(l) on a list
  /// of the same length).
  Hash change(const List& l, std::span<const std::size_t> at) {
    const std::size_t n = l.size();
    if (!g) {
      std::vector<std::size_t> ks;
      for (std::size_t i : at)
        if (ks.empty() || ks.back() != i / 512) ks.push_back(i / 512);
      for (std::size_t k : ks) groups[k] = rec_group(l, k);
      return scene::list_root(kListDomain, n, groups);
    }
    const std::size_t per = draw ? 1 : built ? scene::kLeafRecords : g;
    std::vector<std::size_t> which;
    for (std::size_t i : at)
      if (which.empty() || which.back() != i / per) which.push_back(i / per);
    if (draw) {
      for (std::size_t i : which) leaves[i] = scene::draw2_hash(*l.recs[i]);
    } else if (built) {
      std::vector<Hash> made(which.size());
      hasher.hash(n, which, [&](std::size_t r, std::uint8_t* out) { return scene::encode_draw2(*l.recs[r], out); },
                  made.data());
      for (std::size_t x = 0; x < which.size(); ++x) leaves[which[x]] = made[x];
    } else {
      batch->hash(l, which, leaves.data());
    }
    std::vector<std::size_t> gs;
    for (std::size_t lf : which)
      if (gs.empty() || gs.back() != lf / scene::kLeafGroup) gs.push_back(lf / scene::kLeafGroup);
    return l2(leaves, groups, gs);
  }
};

std::vector<std::unique_ptr<Form>> forms() {
  std::vector<std::unique_ptr<Form>> f;
  f.push_back(std::make_unique<Form>("draw", 1, true, false, true));
  f.push_back(std::make_unique<Form>("rec512", 0, false, false, true));
  for (std::size_t g : {1, 2, 4, 8}) {
    f.push_back(std::make_unique<Form>("g" + std::to_string(g) + "-acc", g, false, false, true));
    f.push_back(std::make_unique<Form>("g" + std::to_string(g) + "-flush", g, false, false, false));
  }
  f.push_back(std::make_unique<Form>("built", 4, false, true, true));
  return f;
}

/// The checks: every routine leaf against the public keyed hash; g4 against leaf4(); built against
/// draw2_list_hash. A difference names the list and the form.
bool check(const List& l) {
  const scene::RecordEncoder enc = [&](std::size_t r, std::uint8_t* out) { return scene::encode_draw2(*l.recs[r], out); };
  const std::size_t n = l.size();
  bool ok = true;
  for (std::size_t g : {1, 2, 4, 8})
    for (bool acc : {true, false}) {
      Groups b(g, acc, g == 4 ? scene::kDraw2Leaf4Domain : "palladion.scene.draw2-leafg.measure");
      std::vector<Hash> got(b.leaves(n));
      const auto all = iota(got.size());
      b.hash(l, all, got.data());
      for (std::size_t lf = 0; lf < got.size() && ok; ++lf) {
        const std::size_t bytes = b.stage(l, lf);
        if (got[lf] != b.key.keyed(b.scratch.data(), bytes) || (g == 4 && got[lf] != scene::leaf4(n, lf, enc))) {
          std::fprintf(stderr, "pld-scene leaf-table: %s: g%zu%s leaf %zu differs\n", l.name.c_str(), g, acc ? "-acc" : "-flush", lf);
          ok = false;
        }
      }
    }
  // adv3's worst order: three block counts in every full staging window (Leaf4Hasher stages one
  // window of kWindowRecords records at a time), not only over the whole list.
  if (l.name.rfind("adv3-", 0) == 0 && l.name.find("sorted") == std::string::npos) {
    const auto windows = window_blocks_g4(l);
    for (std::size_t w = 0; w < windows.size(); ++w)
      if (windows[w].size() < 3) {
        std::fprintf(stderr, "pld-scene leaf-table: %s: window %zu's leaves fall in %zu block counts, not three: %s\n",
                     l.name.c_str(), w, windows[w].size(), histogram(windows[w]).c_str());
        ok = false;
        break;
      }
    if (windows.empty()) {
      std::fprintf(stderr, "pld-scene leaf-table: %s: no full staging window\n", l.name.c_str());
      ok = false;
    }
  }
  Form built("built", 4, false, true, true);
  if (ok && built.full(l) != scene::draw2_list_hash(kListDomain, n, enc)) {
    std::fprintf(stderr, "pld-scene leaf-table: %s: the built list hash differs from draw2_list_hash\n", l.name.c_str());
    ok = false;
  }
  return ok;
}

std::map<std::size_t, std::size_t> blocks_g4(const List& l) {
  Groups g(4, true, scene::kDraw2Leaf4Domain);
  std::map<std::size_t, std::size_t> h;
  for (std::size_t lf = 0; lf < l.size() / 4; ++lf) ++h[g.stage(l, lf) / 64];  // whole leaves only
  return h;
}

std::vector<std::map<std::size_t, std::size_t>> window_blocks_g4(const List& l) {
  Groups g(4, true, scene::kDraw2Leaf4Domain);
  constexpr std::size_t kLeaves = scene::kWindowRecords / 4;
  std::vector<std::map<std::size_t, std::size_t>> out(l.size() / scene::kWindowRecords);
  for (std::size_t w = 0; w < out.size(); ++w)
    for (std::size_t lf = w * kLeaves; lf < (w + 1) * kLeaves; ++lf) ++out[w][g.stage(l, lf) / 64];
  return out;
}

std::string histogram(const std::map<std::size_t, std::size_t>& h) {
  std::string out = "{";
  for (const auto& [b, n] : h) out += (out.size() > 1 ? ", " : "") + ("\"" + std::to_string(b) + "\": " + std::to_string(n));
  return out + "}";
}

double median(std::vector<double> v) {
  if (v.empty()) return 0;
  std::sort(v.begin(), v.end());
  return v[v.size() / 2];
}

/// The frames in order: per step, the list and its rewritten positions.
struct Pattern {
  std::vector<std::shared_ptr<const scene::FrameDescription>> held;
  std::vector<List> lists;
  std::vector<std::vector<std::size_t>> at;  // at[0] empty: the first list is made whole
};

}  // namespace leaf_table

int leaf_table_cmd(const Args& a) {
  using namespace leaf_table;
  if (a.pos.empty()) return 2;
  const std::size_t rounds = std::stoul(a.get("--rounds", "6"));
  const auto last_list = [&](const std::string& path, Pattern* pattern,
                             std::shared_ptr<const scene::FrameDescription>& keep) -> std::optional<List> {
    ir::Diagnostics d;
    const auto opened = scene::OpenedScene::open_file(path, d);
    if (!opened) {
      std::fprintf(stderr, "pld-scene: %s", messages(d).c_str());
      return std::nullopt;
    }
    const auto [first, last0] = frames_of(a);
    const std::int64_t last = last0 < 0 ? std::max(opened->duration(), first + 1) : last0;
    scene::Worker w(opened);
    for (std::int64_t f = first; f < last; ++f) {
      ir::Diagnostics x;
      auto desc = w.describe(f, {}, x);
      if (!desc) continue;
      if (pattern) {
        List l{path + "#" + std::to_string(f), {desc->overlay[0]->draws.begin(), desc->overlay[0]->draws.end()}};
        std::vector<std::size_t> at;
        if (!pattern->lists.empty() && pattern->lists.back().size() == l.size()) {
          for (std::size_t i = 0; i < l.size(); ++i)
            if (l.recs[i] != pattern->lists.back().recs[i]) at.push_back(i);
        } else if (!pattern->lists.empty()) {
          at = iota(l.size());
        }
        pattern->held.push_back(desc);
        pattern->lists.push_back(std::move(l));
        pattern->at.push_back(std::move(at));
      }
      keep = desc;
    }
    if (!keep) {
      std::fprintf(stderr, "pld-scene leaf-table: %s: no frame described\n", path.c_str());
      return std::nullopt;
    }
    return List{path, {keep->overlay[0]->draws.begin(), keep->overlay[0]->draws.end()}};
  };
  std::vector<List> lists;
  Pattern pattern;
  std::shared_ptr<const scene::FrameDescription> pkg_desc, fill_desc, stroke_desc;
  auto pkg = last_list(a.pos[0], &pattern, pkg_desc);
  if (!pkg) return 1;
  pkg->name = "pkg";
  lists.push_back(*pkg);
  if (a.has("--fill") && a.has("--stroke")) {
    auto fills = last_list(a.get("--fill", ""), nullptr, fill_desc);
    auto strokes = last_list(a.get("--stroke", ""), nullptr, stroke_desc);
    if (!fills || !strokes) return 1;
    std::vector<const Draw2*> F, S;
    for (const Draw2* r : fills->recs)
      if (!r->stroke) F.push_back(r);
    for (const Draw2* r : strokes->recs)
      if (r->stroke) S.push_back(r);
    if (F.empty() || S.empty()) {
      std::fprintf(stderr, "pld-scene leaf-table: --fill needs fills and --stroke strokes\n");
      return 1;
    }
    // adv3's records: the shortest-encoded fills and the longest-encoded strokes (a stroke in view,
    // 119 bytes in draw2.v2), so that its leaves' block counts are three in every staging window
    // whatever else the packages hold.
    std::vector<const Draw2*> F_short, S_long;
    {
      std::uint8_t buf[scene::kRecordMax];
      std::size_t shortest = scene::kRecordMax, longest = 0;
      for (const Draw2* r : F) shortest = std::min(shortest, scene::encode_draw2(*r, buf));
      for (const Draw2* r : S) longest = std::max(longest, scene::encode_draw2(*r, buf));
      for (const Draw2* r : F)
        if (scene::encode_draw2(*r, buf) == shortest) F_short.push_back(r);
      for (const Draw2* r : S)
        if (scene::encode_draw2(*r, buf) == longest) S_long.push_back(r);
    }
    for (std::size_t n : {std::size_t(2337), std::size_t(100002)}) {
      for (std::size_t k : {2, 4, 10}) {
        List l{"1in" + std::to_string(k) + "-" + std::to_string(n), {}};
        for (std::size_t i = 0, fi = 0, si = 0; i < n; ++i)
          l.recs.push_back(i % k == k - 1 ? S[si++ % S.size()] : F[fi++ % F.size()]);
        lists.push_back(std::move(l));
      }
      // adv3: six fills then six strokes repeated (leaf4_test's order), so that one window's leaves
      // of four fall in three block counts (F F F F, F F S S, S S S S: with 81-byte fills and
      // 119-byte strokes, 6, 7 and 8 blocks); and the same records sorted.
      List adv{"adv3-" + std::to_string(n), {}};
      static constexpr bool kStroke[12] = {0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1};
      for (std::size_t i = 0, fi = 0, si = 0; i < n; ++i)
        adv.recs.push_back(kStroke[i % 12] ? S_long[si++ % S_long.size()] : F_short[fi++ % F_short.size()]);
      List sorted{"adv3-sorted-" + std::to_string(n), adv.recs};
      std::stable_sort(sorted.recs.begin(), sorted.recs.end(),
                       [](const Draw2* x, const Draw2* y) { return !x->stroke && y->stroke; });
      lists.push_back(std::move(adv));
      lists.push_back(std::move(sorted));
    }
  }
  // The checks, before anything is timed.
  bool ok = true;
  for (const List& l : lists) ok = check(l) && ok;
  for (std::size_t s = 1; s < pattern.lists.size() && ok; ++s) {
    if (pattern.lists[s].size() != pattern.lists[s - 1].size()) continue;  // remade whole when timed
    auto fs = forms();
    for (auto& f : fs) {
      f->full(pattern.lists[s - 1]);
      const Hash inc = f->change(pattern.lists[s], pattern.at[s]);
      if (inc != f->full(pattern.lists[s])) {
        std::fprintf(stderr, "pld-scene leaf-table: step %zu: %s's change differs from its full rewrite\n", s,
                     f->name.c_str());
        ok = false;
      }
    }
    if (s > 3) break;  // a few steps check the change path; the full rewrite above checks the rest
  }
  std::printf("{\"checked\": %s, \"lists\": %zu, \"pattern_steps\": %zu, \"degree\": %zu", ok ? "true" : "false",
              lists.size(), pattern.lists.size(), std::max<std::size_t>(1, blake3_simd_degree()));
  std::printf(", \"g4_blocks\": {");
  for (std::size_t li = 0; li < lists.size(); ++li)
    std::printf("%s\"%s\": %s", li ? ", " : "", lists[li].name.c_str(), histogram(blocks_g4(lists[li])).c_str());
  std::printf("}");
  // Every full staging window's histogram, by list: each distinct one with the windows that have it.
  std::printf(", \"g4_window_blocks\": {");
  for (std::size_t li = 0; li < lists.size(); ++li) {
    std::map<std::string, std::size_t> distinct;
    for (const auto& h : window_blocks_g4(lists[li])) ++distinct[histogram(h)];
    std::printf("%s\"%s\": {", li ? ", " : "", lists[li].name.c_str());
    std::size_t k = 0;
    for (const auto& [h, count] : distinct) {
      std::string quoted;
      for (char ch : h) quoted += ch == '"' ? std::string("\\\"") : std::string(1, ch);
      std::printf("%s\"%s\": %zu", k++ ? ", " : "", quoted.c_str(), count);
    }
    std::printf("}");
  }
  std::printf("}");
  if (!ok || a.has("--check-only")) {
    std::printf("}\n");
    return ok ? 0 : 1;
  }
  std::uint64_t sink = 0;
  // Full rewrite, ns a record, interleaved by form within each round.
  std::printf(", \"full_ns_per_record\": {");
  for (std::size_t li = 0; li < lists.size(); ++li) {
    const List& l = lists[li];
    auto fs = forms();
    std::vector<std::vector<double>> t(fs.size());
    for (std::size_t r = 0; r < rounds; ++r)
      for (std::size_t k = 0; k < fs.size(); ++k) {
        const auto t0 = Clock::now();
        sink += fs[k]->full(l).bytes[0];
        t[k].push_back(std::chrono::duration<double, std::nano>(Clock::now() - t0).count() / double(std::max<std::size_t>(1, l.size())));
      }
    std::printf("%s\"%s\": {\"records\": %zu, \"g4_blocks\": %s", li ? ", " : "", l.name.c_str(), l.size(),
                histogram(blocks_g4(l)).c_str());
    for (std::size_t k = 0; k < fs.size(); ++k) std::printf(", \"%s\": %.1f", fs[k]->name.c_str(), median(t[k]));
    std::printf("}");
  }
  std::printf("}");
  // The change pattern, ms a step (the first list made whole and not counted; a step whose length
  // changed remakes every record and is counted as one).
  std::printf(", \"pattern_ms_per_step\": {");
  {
    auto fs = forms();
    std::vector<std::vector<double>> t(fs.size());
    std::uint64_t changed = 0;
    for (std::size_t r = 0; r < rounds; ++r)
      for (std::size_t k = 0; k < fs.size(); ++k) {
        if (pattern.lists.empty()) break;
        fs[k]->full(pattern.lists[0]);
        double total = 0;
        for (std::size_t s = 1; s < pattern.lists.size(); ++s) {
          const auto t0 = Clock::now();
          sink += (pattern.lists[s].size() == pattern.lists[s - 1].size() ? fs[k]->change(pattern.lists[s], pattern.at[s])
                                                                           : fs[k]->full(pattern.lists[s]))
                      .bytes[0];
          total += std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
          if (r == 0 && k == 0) changed += pattern.at[s].size();
        }
        t[k].push_back(total / double(std::max<std::size_t>(1, pattern.lists.size() - 1)));
      }
    std::printf("\"steps\": %zu, \"records_changed\": %llu", pattern.lists.empty() ? 0 : pattern.lists.size() - 1,
                static_cast<unsigned long long>(changed));
    for (std::size_t k = 0; k < fs.size(); ++k) std::printf(", \"%s\": %.6f", fs[k]->name.c_str(), median(t[k]));
  }
  std::printf("}, \"rounds\": %zu, \"sink\": %llu}\n", rounds, static_cast<unsigned long long>(sink % 7));
  return 0;
}

/// D18's second figure, untimed (verify.h view_form_counts): each draw in view written both ways.
int view_forms(const Args& a) {
  if (a.pos.empty()) return 2;
  const auto bytes = read(a.pos[0]);
  if (!bytes) return 1;
  const auto [first, last] = frames_of(a);
  ir::Diagnostics d;
  const auto c = palladion::scene::view_form_counts(*bytes, shutter_of(a), first, last, d);
  if (!c) {
    for (const auto& item : d.items()) std::fprintf(stderr, "%s\n", item.message.c_str());
    return 1;
  }
  auto u = [](std::uint64_t v) { return static_cast<unsigned long long>(v); };
  std::printf("{\"view_forms\": {\"frames\": %llu, \"instants\": %llu, \"draws\": %llu, \"past_switch_world\": %llu, "
              "\"past_switch_composed\": %llu, \"other_form\": %llu, \"values\": %llu, \"values_differ\": %llu, "
              "\"values_at_zero\": %llu, \"values_one_ulp\": %llu, \"largest_ulps\": %llu, \"not_finite\": %llu}}\n",
              u(c->frames), u(c->instants), u(c->draws), u(c->past_switch_world), u(c->past_switch_composed),
              u(c->other_form), u(c->values), u(c->values_differ), u(c->values_at_zero), u(c->values_one_ulp), u(c->largest_ulps),
              u(c->not_finite));
  return 0;
}

}  // namespace

/// Every record of a description's overlay and every point it names, read as a renderer's front reads them.
static std::uint64_t read_whole(const scene::FrameDescription& d) {
  std::uint64_t sum = 0;
  for (const auto& step : d.overlay)
    for (const scene::Draw2* x : step->draws) {
      sum += x->geometry.hash.bytes[0] + std::uint64_t(x->opacity > 0) + std::uint64_t(x->place) + x->entity;
      if (!x->geometry.path) continue;
      for (const std::uint8_t v : x->geometry.path->verbs) sum += v;
      for (const scene::Vec2& p : x->geometry.path->points) sum += std::uint64_t(p[0] > p[1]);
    }
  d.scene3->each_draw([&](std::uint32_t number, const scene::Draw3& x) {
    sum += x.mesh.bytes[0] + x.entity + number + std::uint64_t(x.material.metalness > 0);
    for (const scene::Pose& p : x.model) sum += std::uint64_t(p.at[0] > p.at[1]);
  });
  return sum;
}

/// The most memory the process has held, in MB.
static double peak_rss_mb() {
  rusage u{};
  getrusage(RUSAGE_SELF, &u);
#if defined(__APPLE__)
  return double(u.ru_maxrss) / 1e6;
#else
  return double(u.ru_maxrss) / 1e3;
#endif
}

/// pld-scene describe: N1's describe alone, over frames claimed in blocks. Prints wall milliseconds a
/// frame, and thread milliseconds a frame (lanes x wall / frames), with the workers' own split.
int describe_cmd(const Args& a) {
  if (a.pos.empty()) return 2;
  const std::uint32_t steps = std::uint32_t(std::stoul(a.get("--steps", "1")));
  const std::uint32_t lanes = std::uint32_t(std::stoul(a.get("--threads", "1")));
  const std::int64_t block = std::stoll(a.get("--block", "1"));
  const int laps = std::stoi(a.get("--laps", "1"));
  const std::int64_t hold = std::stoll(a.get("--hold", "0"));
  if (!lanes || block <= 0 || laps <= 0 || hold < 0) return 2;
  ir::Diagnostics d;
  const auto opened = scene::OpenedScene::open_file(a.pos[0], d);
  if (!opened) return std::fputs(messages(d).c_str(), stderr), 1;
  auto [first, last] = frames_of(a);
  if (last < 0) last = opened->duration();
  const std::int64_t n = last - first;
  if (n <= 0) return 2;
  const std::string digests = a.get("--digests", "");
  if (a.has("--counts")) {
    const auto c = opened->formula_counts();
    std::printf("{\"programs\": %zu, \"formulas\": %zu, \"refused\": %zu, \"nodes\": %zu, \"ops\": %zu, \"runs\": %zu, "
                "\"bytes\": %zu, \"index_ms\": %.2f, \"make_ms\": %.2f}\n",
                c.programs, c.formulas, c.refused, c.nodes, c.ops, c.runs, c.bytes, c.index_ms, c.make_ms);
  }
  std::vector<std::string> lines(digests.empty() ? 0 : std::size_t(n));
  for (int lap = 0; lap < laps; ++lap) {
    std::vector<scene::Worker> workers;
    scene::WorkerOptions options;
    if (a.has("--no-memo")) options.memo_entries = 0;
    options.formulas = !a.has("--no-formulas");
    options.memo_gate = !a.has("--no-gate");
    for (std::uint32_t k = 0; k < lanes; ++k) workers.emplace_back(opened, options);
    std::atomic<std::int64_t> next{first};
    std::atomic<std::uint64_t> refused{0};
    std::vector<double> busy(lanes, 0), cpu(lanes, 0), describing(lanes, 0), reading(lanes, 0), letting_go(lanes, 0);
    // The window: frame f's description in slot f mod `hold`, each slot behind a lock of its own.
    struct Slot {
      std::mutex lock;
      std::shared_ptr<const scene::FrameDescription> held;
    };
    std::vector<Slot> window(static_cast<std::size_t>(hold));
    std::atomic<std::uint64_t> sink{0};
    const auto cpu_ms = [] {
      timespec t{};
      clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
      return double(t.tv_sec) * 1e3 + double(t.tv_nsec) / 1e6;
    };
    const double wall = released_together(lanes, [&](std::uint32_t k) {
      using Clock = std::chrono::steady_clock;
      const auto t0 = Clock::now();
      const double c0 = cpu_ms();
      std::vector<std::int64_t> asked;
      for (std::int64_t at; (at = next.fetch_add(block)) < last;) {
        asked.clear();
        for (std::int64_t f = at; f < std::min(at + block, last); ++f) asked.push_back(f);
        workers[k].expect(asked, {steps});
        for (std::int64_t f : asked) {
          ir::Diagnostics x;
          const auto a0 = Clock::now();
          auto desc = workers[k].describe(f, {steps}, x);
          const auto a1 = Clock::now();
          describing[k] += std::chrono::duration<double, std::milli>(a1 - a0).count();
          if (!desc) ++refused;
          if (hold) {
            const auto slot = [&](std::int64_t at) -> Slot& { return window[std::size_t(at % hold)]; };
            std::shared_ptr<const scene::FrameDescription> other;
            if (f - first >= hold / 2) {
              Slot& s = slot(f - hold / 2);
              std::lock_guard g(s.lock);
              other = s.held;
            }
            if (other) sink += read_whole(*other);
            const auto a2 = Clock::now();
            other.reset();
            auto going = desc;
            {
              Slot& s = slot(f);
              std::lock_guard g(s.lock);
              std::swap(s.held, going);
            }
            const auto a3 = Clock::now();
            going.reset();
            reading[k] += std::chrono::duration<double, std::milli>(a2 - a1).count();
            letting_go[k] += std::chrono::duration<double, std::milli>(Clock::now() - a3).count();
          }
          if (!digests.empty()) {
            std::string bytes = " none";  // of what no snapshot has
            try {
              if (desc) bytes = " " + hex(ir::blake3(scene::to_snapshot(*desc)));
            } catch (const std::invalid_argument&) {
            }
            lines[std::size_t(f - first)] = std::to_string(f) + (desc ? " " + hex(desc->digest) + bytes : " refused " + messages(x));
          }
        }
      }
      busy[k] = std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
      cpu[k] = cpu_ms() - c0;
    });
    scene::WorkerCounts c;
    for (const scene::Worker& w : workers) {
      const scene::WorkerCounts x = w.counts();
      c.advance_ns += x.advance_ns, c.varies_ns += x.varies_ns, c.overlay_ns += x.overlay_ns;
      c.overlay_hash_ns += x.overlay_hash_ns, c.steps_run += x.steps_run, c.records_made += x.records_made;
      c.records_kept += x.records_kept, c.records_moved += x.records_moved;
      c.blocks.held += x.blocks.held, c.blocks.held_bytes += x.blocks.held_bytes, c.blocks.made += x.blocks.made;
      c.blocks.spare += x.blocks.spare, c.blocks.spare_bytes += x.blocks.spare_bytes;
      for (const auto shared : {&scene::WorkerCounts::runs3, &scene::WorkerCounts::cards})
        (c.*shared).kept += (x.*shared).kept, (c.*shared).found += (x.*shared).found, (c.*shared).made += (x.*shared).made,
            (c.*shared).written += (x.*shared).written;
      c.draws3_written += x.draws3_written;
      c.memo_gated += x.memo_gated;
      c.geometry.hits += x.geometry.hits, c.geometry.misses += x.geometry.misses;
      c.narrow.hits += x.narrow.hits, c.narrow.misses += x.narrow.misses;
    }
    const double total = std::accumulate(busy.begin(), busy.end(), 0.0);
    const auto ms = [&](std::uint64_t ns) { return double(ns) / 1e6 / double(n); };
    std::printf("{\"threads\": %u, \"block\": %lld, \"steps\": %u, \"frames\": %lld, \"wall_ms\": %.1f, "
                "\"frames_per_s\": %.1f, \"thread_ms_per_frame\": %.4f, \"cpu_ms_per_frame\": %.4f, "
                "\"describe_ms\": %.4f, \"read_ms\": %.4f, \"let_go_ms\": %.4f, \"state_mb\": %.2f, \"peak_rss_mb\": %.0f, "
                "\"advance_ms\": %.4f, \"varies_ms\": %.4f, "
                "\"overlay_ms\": %.4f, \"overlay_hash_ms\": %.4f, \"steps_run\": %.1f, \"records_made\": %.1f, "
                "\"records_kept\": %.1f, \"records_moved\": %.1f, \"blocks\": {\"made\": %llu, \"held\": [%zu, %zu], "
                "\"spare\": [%zu, %zu]}, \"runs3\": {\"objects\": %u, \"parts\": %u, \"kept\": %llu, \"found\": %llu, "
                "\"made\": %llu, \"written\": %llu, \"draws_written\": %llu}, "
                "\"cards\": {\"kept\": %llu, \"found\": %llu, \"made\": %llu, \"written\": %llu}, \"memo\": {\"geometry\": [%llu, %llu], \"gated\": %llu, \"narrow\": [%llu, %llu]}, "
                "\"refused\": %llu}\n",
                lanes, (long long)block, steps, (long long)n, wall, double(n) * 1e3 / wall, total / double(n),
                std::accumulate(cpu.begin(), cpu.end(), 0.0) / double(n),
                std::accumulate(describing.begin(), describing.end(), 0.0) / double(n),
                std::accumulate(reading.begin(), reading.end(), 0.0) / double(n),
                std::accumulate(letting_go.begin(), letting_go.end(), 0.0) / double(n),
                double(workers[0].state_bytes()) / 1e6, peak_rss_mb(),
                ms(c.advance_ns), ms(c.varies_ns), ms(c.overlay_ns), ms(c.overlay_hash_ns),
                double(c.steps_run) / double(n), double(c.records_made) / double(n), double(c.records_kept) / double(n),
                double(c.records_moved) / double(n), static_cast<unsigned long long>(c.blocks.made), c.blocks.held,
                c.blocks.held_bytes, c.blocks.spare, c.blocks.spare_bytes, opened->counts().objects3, opened->counts().parts3,
                static_cast<unsigned long long>(c.runs3.kept), static_cast<unsigned long long>(c.runs3.found),
                static_cast<unsigned long long>(c.runs3.made), static_cast<unsigned long long>(c.runs3.written),
                static_cast<unsigned long long>(c.draws3_written), static_cast<unsigned long long>(c.cards.kept),
                static_cast<unsigned long long>(c.cards.found), static_cast<unsigned long long>(c.cards.made),
                static_cast<unsigned long long>(c.cards.written), static_cast<unsigned long long>(c.geometry.hits), static_cast<unsigned long long>(c.geometry.misses),
                static_cast<unsigned long long>(c.memo_gated), static_cast<unsigned long long>(c.narrow.hits),
                static_cast<unsigned long long>(c.narrow.misses), static_cast<unsigned long long>(refused.load()));
    std::fflush(stdout);
  }
  if (!digests.empty()) {
    std::FILE* f = std::fopen(digests.c_str(), "w");
    if (!f) return 1;
    for (const std::string& l : lines) std::fprintf(f, "%s\n", l.c_str());
    std::fclose(f);
  }
  return 0;
}

int layers_cmd(const Args& a) {
  using Clock = std::chrono::steady_clock;
  const auto ms = [](Clock::time_point t) { return std::chrono::duration<double, std::milli>(Clock::now() - t).count(); };
  if (a.pos.empty()) return 2;
  ir::Diagnostics d;
  const auto opened = scene::OpenedScene::open_file(a.pos[0], d);
  if (!opened) return 1;
  const auto [first, last0] = frames_of(a);
  const std::int64_t last = last0 < 0 ? opened->duration() : last0;
  const eval::Shutter shutter = shutter_of(a);
  scene::Worker with(opened), without(opened);
  double cost[2] = {}, once[2] = {}, most = 0;
  std::string held;
  std::int64_t from = first;
  const auto told = [&](std::int64_t to) {
    if (to > from) std::printf("%6lld-%-6lld %s\n", static_cast<long long>(from), static_cast<long long>(to - 1), held.c_str());
  };
  for (std::int64_t f = first; f < last; ++f) {
    ir::Diagnostics x;
    const auto t0 = Clock::now();
    const auto plain = without.describe(f, shutter, x);
    const double t_plain = ms(t0);
    const auto t1 = Clock::now();
    const auto got = with.describe(f, shutter, x, true);
    const double t_got = ms(t1);
    if (!plain || !got) return 1;
    if (f == first) once[0] = t_plain, once[1] = t_got;
    else cost[0] += t_plain, cost[1] += t_got, most = std::max(most, t_got);
    std::string now;  // from the back: the draws between pictures counted, and the pictures by name
    std::size_t kept = 0, drawn = 0, between = 0;
    const auto listed = [&] {
      if (between) now += " " + std::to_string(between);
      between = 0;
    };
    for (const scene::Draw2* q : got->overlay[0]->draws)
      if (q->picture && q->picture->soft && q->picture->kept > 0)
        listed(), now += " [" + q->picture->soft->hash.hex().substr(0, 6) + " " + std::to_string(q->picture->soft->content->draws.size()) + "]", ++kept;
      else
        ++drawn, ++between;
    listed();
    now = std::to_string(kept) + " kept, " + std::to_string(drawn) + " drawn of " + std::to_string(plain->overlay[0]->draws.size()) + ":" + now;
    if (f > first && now != held) told(f), from = f;
    held = now;
  }
  told(last);
  const double n = std::max<double>(1, double(last - first - 1));
  std::printf("ms a frame: %.4f without, %.4f with (the most %.3f); the first frame %.3f and %.3f\n", cost[0] / n, cost[1] / n, most, once[0], once[1]);
  return 0;
}

int main(int argc, char** argv) {
  if (argc < 2) {
    std::fprintf(stderr, "usage: pld-scene verify|keys|edit|open|sheet|cost|threads|describe|reruns|runs|light-keys|layers|record-form|leaf-table|view-forms ...\n");
    return 2;
  }
  const std::string cmd = argv[1];
  const Args a = parse(argc, argv);
#if defined(__APPLE__)
  // The measurements run on a performance core: macOS places a thread by its QoS class (it has no
  // affinity), and a thread left at the default may run on an efficiency core or move between the two.
  pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
#endif
  int rc = 2;
  if (cmd == "verify") rc = verify(a);
  else if (cmd == "keys") rc = keys(a);
  else if (cmd == "edit") rc = edit(a);
  else if (cmd == "open") rc = open_table(a);
  else if (cmd == "sheet") rc = sheet(a);
  else if (cmd == "cost") rc = cost(a);
  else if (cmd == "threads") rc = threads_cmd(a);
  else if (cmd == "describe") rc = describe_cmd(a);
  else if (cmd == "reruns") rc = reruns_cmd(a);
  else if (cmd == "runs") rc = runs_cmd(a);
  else if (cmd == "light-keys") rc = light_keys_cmd(a);
  else if (cmd == "layers") rc = layers_cmd(a);
  else if (cmd == "record-form") rc = record_form(a);
  else if (cmd == "leaf-table") rc = leaf_table_cmd(a);
  else if (cmd == "view-forms") rc = view_forms(a);
  if (rc == 2) std::fprintf(stderr, "usage: pld-scene verify|keys|edit|open|sheet|cost|threads|describe|reruns|runs|light-keys|layers|record-form|leaf-table|view-forms <package> ...\n");
  return rc;
}
