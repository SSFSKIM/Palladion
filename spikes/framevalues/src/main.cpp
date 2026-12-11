// pld-fv: the frame-values spike's driver (archrev spike C).
//
//   pld-fv verify <pkg> [--steps n] [--gen output|input] [--random] [--frames a:b] [--jsonl out]
//       every frame: the prototype's frame description rebuilt into a FrameSnapshot and
//       compared byte for byte with production's; production's frame keys against the
//       prototype's (equal-key classes in both directions); the per-frame accounting.
//   pld-fv cost <pkg> [--steps n] [--gen ...] [--threads 1,2,4,...] [--reps r] [--frames a:b]
//       stage costs per frame, production beside the prototype, and frames per second as
//       evaluating threads rise (contiguous chunks per thread, both paths).
//   pld-fv edit <pkgA> <pkgB> [--steps n] [--gen ...]
//       which frames of B need rendering given A's frames' keys (keys as sets: a shifted
//       beat keeps its keys), under production and under the prototype; the resident records
//       B shares with A by hash.
#include <algorithm>
#include <cinttypes>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>

#include "palladion/ir/container.h"
#include "palladion/ir/keys.h"
#include "palladion/ir/snapshot.h"
#include "program.h"

#include <blake3.h>
#include <tuple>

namespace ir = palladion::ir;
using namespace fv;

namespace {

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
      const bool flag = s == "--random" || s == "--no-prod" || s == "--shuffle" || s == "--no-memo" || s == "--paged-key" || s == "--no-shortcut" || s == "--all-dynamic" || s == "--warm-workers";
      a.opt[s] = flag || i + 1 >= argc ? "1" : argv[++i];
    } else {
      a.pos.push_back(s);
    }
  }
  return a;
}

struct Loaded {
  std::vector<std::uint8_t> bytes;
  std::optional<ir::Container> c;
};

std::unique_ptr<Loaded> load(const std::string& path, std::uint64_t* ns = nullptr) {
  auto l = std::make_unique<Loaded>();
  std::string error;
  auto b = ir::read_file(path.c_str(), error);
  if (!b) {
    std::fprintf(stderr, "%s: %s\n", path.c_str(), error.c_str());
    return nullptr;
  }
  l->bytes = std::move(*b);
  const std::uint64_t t = now_ns();
  ir::Diagnostics d;
  l->c = ir::parse_container(l->bytes, ir::Verify::Full, d);
  if (ns) *ns = now_ns() - t;
  if (!l->c) {
    for (const auto& x : d.items()) std::fprintf(stderr, "%s\n", x.message.c_str());
    return nullptr;
  }
  return l;
}

Options options_of(const Args& a) {
  Options o;
  o.steps = std::uint32_t(std::stoul(a.get("--steps", "1")));
  o.memo = !a.has("--no-memo");
  o.incremental = !a.has("--random");
  o.flat_key = !a.has("--paged-key");
  o.shortcut = !a.has("--no-shortcut");
  if (a.has("--memo-cap")) o.memo_cap = std::stoul(a.get("--memo-cap", ""));
  o.all_dynamic = a.has("--all-dynamic");
  return o;
}

std::pair<std::int64_t, std::int64_t> frames_of(const Args& a, const SceneEvaluator& ev) {
  std::int64_t lo = 0, hi = ev.duration();
  if (a.has("--frames")) {
    const std::string s = a.get("--frames", "");
    const auto c = s.find(':');
    lo = std::stoll(s.substr(0, c));
    hi = std::stoll(s.substr(c + 1));
  }
  return {lo, hi};
}

std::string hex8(const Hash& h) { return h.hex().substr(0, 16); }

/// Production's frame: the snapshot's bytes and its frame key (nothing for a refused frame).
struct Prod {
  std::optional<std::vector<std::uint8_t>> bytes;
  Hash key;
  ir::SectionHashes sections;
};
Prod production(const SceneEvaluator& ev, std::int64_t f, std::uint32_t steps) {
  Prod p;
  ir::Diagnostics d;
  p.bytes = ev.snapshot(f, steps, d);
  if (p.bytes) {
    const auto* s = flatbuffers::GetRoot<S::FrameSnapshot>(p.bytes->data());
    p.sections = ir::section_hashes(*s);
    p.key = ir::frame_key(p.sections);
  }
  return p;
}

/// Which sections of two snapshots differ (for a mismatch's report).
std::string differ(const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b) {
  const auto sa = ir::section_hashes(*flatbuffers::GetRoot<S::FrameSnapshot>(a.data()));
  const auto sb = ir::section_hashes(*flatbuffers::GetRoot<S::FrameSnapshot>(b.data()));
  std::string out;
  if (sa.view != sb.view) out += "view ";
  if (sa.tier1 != sb.tier1) out += "tier1 ";
  if (sa.overlay != sb.overlay) out += "overlay ";
  if (out.empty()) out = "bytes only (layout)";
  return out;
}

/// Equal-key classes compared: for each class of one keying, how many classes of the other it
/// spans. `split`: production classes the prototype splits; `merged`: prototype classes that
/// hold frames production keys apart (would reuse a frame wrongly: a soundness failure).
struct Partition {
  std::size_t prod_classes = 0, proto_classes = 0, split = 0, merged = 0;
  std::vector<std::pair<std::int64_t, std::int64_t>> merged_examples, split_examples;
};
Partition compare(const std::vector<std::pair<Hash, Hash>>& keys, std::int64_t first) {
  Partition p;
  std::map<Hash, std::set<Hash>> pp, qq;
  std::map<Hash, std::int64_t> pfirst, qfirst;
  for (std::size_t k = 0; k < keys.size(); ++k) {
    pp[keys[k].first].insert(keys[k].second);
    qq[keys[k].second].insert(keys[k].first);
    pfirst.try_emplace(keys[k].first, first + std::int64_t(k));
    qfirst.try_emplace(keys[k].second, first + std::int64_t(k));
  }
  p.prod_classes = pp.size();
  p.proto_classes = qq.size();
  for (std::size_t k = 0; k < keys.size(); ++k) {
    const auto& [a, b] = keys[k];
    if (pp[a].size() > 1 && pfirst[a] != first + std::int64_t(k) && p.split_examples.size() < 5 &&
        qfirst[b] == first + std::int64_t(k))
      p.split_examples.emplace_back(pfirst[a], first + std::int64_t(k));
    if (qq[b].size() > 1 && qfirst[b] != first + std::int64_t(k) && p.merged_examples.size() < 5 &&
        pfirst[a] == first + std::int64_t(k))
      p.merged_examples.emplace_back(qfirst[b], first + std::int64_t(k));
  }
  for (auto& [k, v] : pp)
    if (v.size() > 1) p.split += v.size() - 1;
  for (auto& [k, v] : qq)
    if (v.size() > 1) p.merged += v.size() - 1;
  return p;
}

void print_stats(const fv::Program& P) {
  const Impl& e = P.e();
  std::size_t dyn_nodes = 0, gen_nodes = 0, slots_dyn = 0, slots_static = 0;
  for (char c : P.node_dynamic) dyn_nodes += c != 0;
  for (char c : P.gen_node) gen_nodes += c != 0;
  for (const Slot& s : P.slots) (s.dyn ? slots_dyn : slots_static)++;
  std::size_t kinds[5] = {0, 0, 0, 0, 0};
  for (const auto& n : P.resident.nodes) kinds[std::size_t(n.geometry.kind)]++;
  std::printf(
      "  \"nodes\": %zu, \"steps\": %zu, \"maybe_steps\": %zu, \"dynamic_nodes\": %zu, \"generated_nodes\": %zu,\n"
      "  \"slots_static\": %zu, \"slots_dynamic\": %zu, \"order_dynamic\": %d, \"s3d_dynamic\": %d,\n"
      "  \"geometry_kinds\": {\"none\": %zu, \"path_resource\": %zu, \"path\": %zu, \"mesh\": %zu, \"kernel\": %zu},\n"
      "  \"production_plan_off\": %d,\n",
      e.nodes.size(), e.order.size(), P.variance().maybe.size(), dyn_nodes, gen_nodes, slots_static, slots_dyn,
      int(P.order_dynamic), int(P.s3d_dynamic), kinds[0], kinds[1], kinds[2], kinds[3], kinds[4],
      int(e.static_plan.off));
}

// ------------------------------------------------------------------------- verify

/// The geometry part of a frame's overlay (what coverage depends on: each draw's path, transform,
/// scene map, fill rule, stroke shape, and whether it shows, in paint order) and its paint part.
std::pair<Hash, Hash> parts(const FrameBody& b) {
  blake3_hasher g, p;
  blake3_hasher_init(&g);
  blake3_hasher_init(&p);
  for (std::size_t k = 0; k < b.overlay_steps; ++k) {
    const std::uint64_t n = b.steps[k].size();
    blake3_hasher_update(&g, &n, 8);
    for (const DrawRec* r : b.steps[k]) {
      const float a = r->color[3] * r->opacity;
      const std::uint8_t shows = a != 0.0f;
      blake3_hasher_update(&g, r->geo.bytes.data(), 32);
      blake3_hasher_update(&g, &r->inline_path, 1);
      blake3_hasher_update(&g, r->transform.data(), 24);
      blake3_hasher_update(&g, &r->has_scene_map, 1);
      if (r->has_scene_map) blake3_hasher_update(&g, r->scene_map.data(), 24);
      blake3_hasher_update(&g, &r->fill_rule, 1);
      blake3_hasher_update(&g, &r->stroked, 1);
      if (r->stroked) {
        blake3_hasher_update(&g, &r->width, 4);
        blake3_hasher_update(&g, &r->join, 1);
        blake3_hasher_update(&g, &r->cap, 1);
        blake3_hasher_update(&g, &r->miter, 4);
      }
      blake3_hasher_update(&g, &shows, 1);
      blake3_hasher_update(&p, r->color.data(), 16);
      blake3_hasher_update(&p, &r->opacity, 4);
    }
  }
  Hash x, y;
  blake3_hasher_finalize(&g, x.bytes.data(), 32);
  blake3_hasher_finalize(&p, y.bytes.data(), 32);
  return {x, y};
}

struct Checked {
  bool done = false, equal = false, refused = false, refused_mismatch = false;
  std::string diff;
  Hash prod, proto, prod_view, prod_tier1, view, tier1, geometry, paint;
  std::size_t block = 0, record = 0, gen = 0, gen_draws = 0, dyn = 0, draws = 0, steps_run = 0, snapshot = 0, delta = 0, remade = 0;
  bool reused = false;
  std::size_t m1_hits = 0;
};

int verify(const Args& a) {
  auto L = load(a.pos.at(0));
  if (!L) return 1;
  const Options o = options_of(a);
  auto P = fv::Program::open(*L->c, o);
  if (!P) return 1;
  const auto [lo, hi] = frames_of(a, P->evaluator());
  // Production on its own evaluator, so the prototype's evaluator shares no cache with it.
  ir::Diagnostics d;
  auto prod_ev = SceneEvaluator::create(*L->c, d);
  std::vector<std::int64_t> frames;
  for (std::int64_t f = lo; f < hi; ++f) frames.push_back(f);
  if (a.has("--shuffle")) {
    std::uint64_t x = 88172645463325252ull;
    for (std::size_t k = frames.size(); k > 1; --k) {
      x ^= x << 13, x ^= x >> 7, x ^= x << 17;
      std::swap(frames[k - 1], frames[x % k]);
    }
  }
  const int T = std::stoi(a.get("--threads", "1"));
  std::vector<Checked> res(std::size_t(hi - lo));
  auto work = [&](std::size_t a0, std::size_t a1) {
    Worker w(*P);
    for (std::size_t q = a0; q < a1; ++q) {
      const std::int64_t f = frames[q];
      Checked& c = res[std::size_t(f - lo)];
      FrameOut fo = w.frame(f);
      const FrameBody& out = *fo.body;
      Prod prod = production(*prod_ev, f, o.steps);
      c.done = true;
      c.refused = !out.unresolved.empty();
      if (c.refused || !prod.bytes) {
        c.refused_mismatch = c.refused != !prod.bytes;
        continue;
      }
      const std::vector<std::uint8_t> rec = reconstruct(*P, out);
      c.equal = rec == *prod.bytes;
      if (!c.equal) c.diff = differ(rec, *prod.bytes) + " (" + std::to_string(rec.size()) + " vs " +
                             std::to_string(prod.bytes->size()) + " bytes)";
      c.prod = prod.key;
      c.proto = out.key;
      c.prod_view = prod.sections.view;
      c.prod_tier1 = prod.sections.tier1;
      c.view = out.s3d->view_hash;
      c.tier1 = out.s3d->tier1_hash;
      std::tie(c.geometry, c.paint) = parts(out);
      c.block = out.block_bytes;
      c.delta = fo.reused ? 0 : out.delta_bytes;
      c.remade = fo.reused ? 0 : out.remade_nodes;
      c.record = out.record_bytes;
      c.gen = out.gen_bytes;
      c.gen_draws = out.gen_draws;
      c.dyn = out.dyn_draws;
      c.draws = out.draws;
      c.steps_run = fo.steps_run;
      c.reused = fo.reused;
      c.m1_hits = fo.m1_hits;
      c.snapshot = prod.bytes->size();
    }
  };
  {
    std::vector<std::thread> th;
    for (int k = 0; k < T; ++k)
      th.emplace_back(work, frames.size() * std::size_t(k) / std::size_t(T),
                      frames.size() * std::size_t(k + 1) / std::size_t(T));
    for (auto& x : th) x.join();
  }
  std::unique_ptr<std::ofstream> jl;
  if (a.has("--jsonl")) jl = std::make_unique<std::ofstream>(a.get("--jsonl", ""));
  std::size_t equal = 0, differ_n = 0, both_refused = 0, refused_mismatch = 0, reused = 0, m1_hits = 0;
  double block = 0, record = 0, gen = 0, gen_draws = 0, dyn = 0, draws = 0, steps_run = 0, delta = 0, remade = 0;
  std::size_t max_block = 0, max_gen = 0;
  // Of consecutive frames whose keys differ: how many keep the overlay's geometry part (paint
  // only), and how many keep the 3D view and Tier 1 sections.
  std::size_t changed = 0, paint_only = 0, still3d = 0;
  std::vector<std::pair<Hash, Hash>> keys;
  const Checked* before = nullptr;
  for (std::size_t q = 0; q < res.size(); ++q) {
    const Checked& c = res[q];
    const std::int64_t f = lo + std::int64_t(q);
    if (c.refused || !c.done || c.refused_mismatch) {
      if (c.refused_mismatch)
        refused_mismatch++;
      else
        both_refused++;
      before = nullptr;
      continue;
    }
    if (c.equal) {
      equal++;
    } else {
      if (differ_n < 5) std::fprintf(stderr, "frame %" PRId64 ": differs: %s\n", f, c.diff.c_str());
      differ_n++;
    }
    keys.emplace_back(c.prod, c.proto);
    if (before && before->prod != c.prod) {
      changed++;
      paint_only += before->geometry == c.geometry && before->view == c.view && before->tier1 == c.tier1;
      still3d += before->view == c.view && before->tier1 == c.tier1;
    }
    before = &c;
    block += double(c.block);
    delta += double(c.delta);
    remade += double(c.remade);
    record += double(c.record);
    gen += double(c.gen);
    gen_draws += double(c.gen_draws);
    dyn += double(c.dyn);
    draws += double(c.draws);
    steps_run += double(c.steps_run);
    reused += c.reused;
    m1_hits += c.m1_hits;
    max_block = std::max(max_block, c.block);
    max_gen = std::max(max_gen, c.gen);
    if (jl)
      *jl << "{\"frame\":" << f << ",\"prod\":\"" << c.prod.hex() << "\",\"proto\":\"" << c.proto.hex()
          << "\",\"geometry\":\"" << hex8(c.geometry) << "\",\"paint\":\"" << hex8(c.paint) << "\",\"view\":\""
          << hex8(c.view) << "\",\"tier1\":\"" << hex8(c.tier1) << "\",\"draws\":" << c.draws
          << ",\"dyn_draws\":" << c.dyn << ",\"gen_draws\":" << c.gen_draws << ",\"block_bytes\":" << c.block
          << ",\"gen_bytes\":" << c.gen << ",\"steps_run\":" << c.steps_run << ",\"reused\":" << c.reused
          << ",\"snapshot_bytes\":" << c.snapshot << "}\n";
  }
  const Partition part = compare(keys, lo);
  const double n = double(std::max<std::size_t>(1, equal + differ_n));
  std::printf("{\n  \"package\": \"%s\", \"steps\": %u, \"memo\": %d, \"memo_cap\": %zu, \"all_dynamic\": %d, \"threads\": %d, \"order\": \"%s\", \"frames\": %zu,\n",
              a.pos[0].c_str(), o.steps, int(o.memo), o.memo_cap, int(o.all_dynamic), T,
              a.has("--shuffle") ? "shuffled" : (o.incremental ? "incremental" : "random-access"), frames.size());
  print_stats(*P);
  std::printf("  \"equal\": %zu, \"differ\": %zu, \"both_refused\": %zu, \"refused_mismatch\": %zu,\n", equal, differ_n,
              both_refused, refused_mismatch);
  std::printf("  \"prod_classes\": %zu, \"proto_classes\": %zu, \"split\": %zu, \"merged\": %zu,\n", part.prod_classes,
              part.proto_classes, part.split, part.merged);
  for (auto [x, y] : part.merged_examples) std::printf("  \"merged_example\": [%" PRId64 ", %" PRId64 "],\n", x, y);
  for (auto [x, y] : part.split_examples) std::printf("  \"split_example\": [%" PRId64 ", %" PRId64 "],\n", x, y);
  std::printf("  \"consecutive_changed\": %zu, \"paint_only\": %zu, \"still_3d_and_view\": %zu,\n", changed, paint_only,
              still3d);
  std::printf(
      "  \"per_frame\": {\"draws\": %.1f, \"dynamic_draws\": %.1f, \"generated_draws\": %.2f, \"block_bytes\": %.1f, "
      "\"record_bytes\": %.1f, \"generated_bytes\": %.1f, \"steps_run\": %.1f, \"max_block\": %zu, \"max_generated\": %zu, "
      "\"delta_bytes\": %.1f, \"remade_nodes\": %.1f},\n",
      draws / n, dyn / n, gen_draws / n, block / n, record / n, gen / n, steps_run / n, max_block, max_gen, delta / n, remade / n);
  std::printf("  \"reused_frames\": %zu, \"m1\": {\"hits\": %" PRIu64 ", \"misses\": %" PRIu64 ", \"entries\": %zu, \"evicted\": %" PRIu64 "}, \"m2\": {\"hits\": %" PRIu64
              ", \"misses\": %" PRIu64 ", \"entries\": %zu, \"evicted\": %" PRIu64 "},\n",
              reused, P->m1.hits.load(), P->m1.misses.load(), P->m1.map.size(), P->m1.evicted.load(), P->m2.hits.load(),
              P->m2.misses.load(), P->m2.map.size(), P->m2.evicted.load());
  std::printf("  \"generated_classes\": {");
  {
    bool first = true;
    for (auto& [k, v] : P->gen_classes) {
      std::printf("%s\"%s\": %zu", first ? "" : ", ", k.c_str(), v);
      first = false;
    }
  }
  std::printf("},\n  \"resident_records\": %zu\n}\n", P->resident_records);
  return differ_n == 0 && refused_mismatch == 0 && part.merged == 0 ? 0 : 2;
}

// ------------------------------------------------------------------------- cost

std::vector<int> int_list(const std::string& s) {
  std::vector<int> v;
  std::size_t at = 0;
  while (at < s.size()) {
    const auto c = s.find(',', at);
    v.push_back(std::stoi(s.substr(at, c == std::string::npos ? std::string::npos : c - at)));
    if (c == std::string::npos) break;
    at = c + 1;
  }
  return v;
}

int cost(const Args& a) {
  const Options o = options_of(a);
  const int reps = std::stoi(a.get("--reps", "3"));
  std::uint64_t parse_ns = 0;
  auto L = load(a.pos.at(0), &parse_ns);
  if (!L) return 1;
  // Opening, `reps` times: the evaluator's creation and the program's own stages.
  std::map<std::string, std::uint64_t> open_ns, best;
  std::unique_ptr<fv::Program> P;
  for (int r = 0; r < reps; ++r) {
    std::map<std::string, std::uint64_t> one;
    P = fv::Program::open(*L->c, o, &one);
    if (!P) return 1;
    for (auto& [k, v] : one) best[k] = best.count(k) ? std::min(best[k], v) : v;
  }
  const auto [lo, hi] = frames_of(a, P->evaluator());
  const std::int64_t nf = hi - lo;
  // Production, one thread, by stage: evaluation (evaluate_steps), the rest of snapshot()
  // (realize, serialize, check), and the frame key (verify, section hashes, key).
  // --no-prod: the prototype only (production's figures are the same in every variant row).
  const bool prod = !a.has("--no-prod");
  ir::Diagnostics d;
  auto ev = SceneEvaluator::create(*L->c, d);
  const Impl& pe = impl_of(*ev);
  std::uint64_t p_eval = ~0ull, p_snap = ~0ull, p_key = ~0ull;
  std::size_t snap_bytes = 0;
  if (!prod) p_eval = p_snap = p_key = 0;
  for (int r = 0; r < (prod ? reps : 0); ++r) {
    std::uint64_t te = 0, ts = 0, tk = 0;
    std::vector<EvaluatedScene> scenes;
    for (std::int64_t f = lo; f < hi; ++f) {
      const auto times = ev->step_times(f, o.steps);
      std::uint64_t t0 = now_ns();
      pe.evaluate_steps(times, scenes);
      std::uint64_t t1 = now_ns();
      auto bytes = ev->snapshot(f, o.steps, d);
      std::uint64_t t2 = now_ns();
      if (bytes) {
        auto key = ir::frame_key(*bytes);
        (void)key;
        snap_bytes += r == 0 ? bytes->size() : 0;
      }
      std::uint64_t t3 = now_ns();
      te += t1 - t0;
      ts += t2 - t1;
      tk += t3 - t2;
    }
    p_eval = std::min(p_eval, te);
    p_snap = std::min(p_snap, ts);
    p_key = std::min(p_key, tk);
  }
  // Prototype, one thread, by stage (a fresh worker per rep: its first frame evaluates every
  // varying step; then it is incremental unless --random).
  Timing best_t;
  best_t.eval = best_t.gen = best_t.values = best_t.key = best_t.s3d = ~0ull;
  for (int r = 0; r < reps; ++r) {
    Timing t;
    Worker w(*P);
    for (std::int64_t f = lo; f < hi; ++f) (void)w.frame(f, &t);
    best_t.eval = std::min(best_t.eval, t.eval);
    best_t.gen = std::min(best_t.gen, t.gen);
    best_t.values = std::min(best_t.values, t.values);
    best_t.s3d = std::min(best_t.s3d, t.s3d);
    best_t.key = std::min(best_t.key, t.key);
    best_t.reused = t.reused;
  }
  auto us = [&](std::uint64_t ns) { return double(ns) / 1000.0 / double(nf); };
  std::printf("{\n  \"package\": \"%s\", \"steps\": %u, \"memo\": %d, \"mode\": \"%s\", \"frames\": %" PRId64
              ", \"reps\": %d, \"threads_hw\": %u,\n",
              a.pos[0].c_str(), o.steps, int(o.memo),
              o.incremental ? "incremental" : "random-access", nf, reps, std::thread::hardware_concurrency());
  print_stats(*P);
  std::printf("  \"open_ms\": {\"parse_verify\": %.3f", double(parse_ns) / 1e6);
  for (auto& [k, v] : best) std::printf(", \"%s\": %.3f", k.c_str(), double(v) / 1e6);
  std::printf("},\n  \"production_us_per_frame\": {\"evaluate\": %.2f, \"realize_serialize_check\": %.2f, \"key\": %.2f, "
              "\"total\": %.2f, \"snapshot_bytes\": %.0f},\n",
              us(p_eval), us(p_snap) - us(p_eval), us(p_key), us(p_snap + p_key), double(snap_bytes) / double(nf));
  std::printf("  \"prototype_us_per_frame\": {\"evaluate\": %.2f, \"generate\": %.2f, \"values\": %.2f, \"sections3d\": "
              "%.2f, \"key\": %.2f, \"total\": %.2f, \"reused_frames\": %" PRIu64 "},\n",
              us(best_t.eval), us(best_t.gen), us(best_t.values), us(best_t.s3d), us(best_t.key),
              us(best_t.eval + best_t.gen + best_t.values + best_t.s3d + best_t.key), best_t.reused);
  // Threads: frames per second over the range, `reps` passes, contiguous chunks per thread.
  std::printf("  \"threads\": [\n");
  const auto list = int_list(a.get("--threads", "1"));
  const bool warm = a.has("--warm-workers");
  for (std::size_t li = 0; li < list.size(); ++li) {
    const int T = list[li];
    auto run = [&](bool proto) {
      std::uint64_t bestw = ~0ull;
      for (int r = 0; r < reps; ++r) {
        std::vector<std::thread> th;
        // --warm-workers: the workers exist before the clock starts, as a pool's would (each
        // still evaluates every varying step at its chunk's first frame).
        std::vector<std::unique_ptr<Worker>> pool;
        if (proto && warm)
          for (int k = 0; k < T; ++k) pool.push_back(std::make_unique<Worker>(*P));
        const std::uint64_t t0 = now_ns();
        for (int k = 0; k < T; ++k)
          th.emplace_back([&, k] {
            const std::int64_t a0 = lo + nf * k / T, a1 = lo + nf * (k + 1) / T;
            if (proto && warm) {
              for (std::int64_t f = a0; f < a1; ++f) (void)pool[std::size_t(k)]->frame(f);
            } else if (proto) {
              Worker w(*P);
              for (std::int64_t f = a0; f < a1; ++f) (void)w.frame(f);
            } else {
              ir::Diagnostics dd;
              for (std::int64_t f = a0; f < a1; ++f) {
                auto b = ev->snapshot(f, o.steps, dd);
                if (b) (void)ir::frame_key(*b);
              }
            }
          });
        for (auto& x : th) x.join();
        bestw = std::min(bestw, now_ns() - t0);
      }
      return double(nf) / (double(bestw) / 1e9);
    };
    const double fp = prod ? run(false) : 0.0, fq = run(true);
    std::printf("    {\"threads\": %d, \"production_fps\": %.1f, \"prototype_fps\": %.1f}%s\n", T, fp, fq,
                li + 1 < list.size() ? "," : "");
  }
  std::printf("  ]\n}\n");
  return 0;
}

// ------------------------------------------------------------------------- edit

struct KeySets {
  std::vector<Hash> prod, proto;
  std::unordered_set<Hash, HashHasher> leaves;  // resident record leaves
  std::unordered_set<Hash, HashHasher> resources;
  std::uint64_t resource_bytes = 0;
};

std::optional<KeySets> keysets(const std::string& path, const Options& o) {
  auto L = load(path);
  if (!L) return std::nullopt;
  auto P = fv::Program::open(*L->c, o);
  if (!P) return std::nullopt;
  KeySets k;
  Worker w(*P);
  for (std::int64_t f = 0; f < P->evaluator().duration(); ++f) {
    FrameOut out = w.frame(f);
    Prod prod = production(P->evaluator(), f, o.steps);
    k.prod.push_back(prod.key);
    k.proto.push_back(out.body->key);
  }
  for (const Slot& s : P->slots)
    if (s.rec) k.leaves.insert(s.rec->leaf);
  for (std::size_t i = 0; i < L->c->resources.size(); ++i) {
    k.resources.insert(ir::blake3(L->c->resource(i)));
    k.resource_bytes += L->c->resource(i).size();
  }
  return k;
}

int edit(const Args& a) {
  const Options o = options_of(a);
  auto A = keysets(a.pos.at(0), o);
  auto B = keysets(a.pos.at(1), o);
  if (!A || !B) return 1;
  auto count = [](const std::vector<Hash>& a, const std::vector<Hash>& b, std::vector<std::size_t>& which) {
    std::unordered_set<Hash, HashHasher> have(a.begin(), a.end());
    for (std::size_t k = 0; k < b.size(); ++k)
      if (!have.count(b[k])) which.push_back(k);
    return which.size();
  };
  std::vector<std::size_t> wp, wq;
  const std::size_t np = count(A->prod, B->prod, wp), nq = count(A->proto, B->proto, wq);
  auto ranges = [](const std::vector<std::size_t>& v) {
    std::string s;
    for (std::size_t k = 0; k < v.size();) {
      std::size_t j = k;
      while (j + 1 < v.size() && v[j + 1] == v[j] + 1) ++j;
      s += (s.empty() ? "" : ",") + std::to_string(v[k]) + (j > k ? "-" + std::to_string(v[j]) : "");
      k = j + 1;
    }
    return s;
  };
  // Frame by frame where the frame counts agree: the prototype re-keys a frame production keeps
  // (bookkeeping leaking into the key), or keeps a key production changes (a missed change).
  std::size_t rekeyed = 0, missed = 0, aligned = std::min(A->prod.size(), B->prod.size());
  std::vector<std::size_t> rekeyed_at;
  for (std::size_t f = 0; f < aligned; ++f) {
    const bool p_same = A->prod[f] == B->prod[f], q_same = A->proto[f] == B->proto[f];
    if (p_same && !q_same) {
      rekeyed++;
      if (rekeyed_at.size() < 8) rekeyed_at.push_back(f);
    }
    if (!p_same && q_same) missed++;
  }
  std::size_t shared_leaves = 0, shared_res = 0;
  for (const Hash& h : B->leaves) shared_leaves += A->leaves.count(h);
  for (const Hash& h : B->resources) shared_res += A->resources.count(h);
  bool same_sets = wp == wq;
  std::printf("{\"a\": \"%s\", \"b\": \"%s\", \"frames_a\": %zu, \"frames_b\": %zu,\n", a.pos[0].c_str(),
              a.pos[1].c_str(), A->prod.size(), B->prod.size());
  std::printf(" \"production_new_keys\": %zu, \"prototype_new_keys\": %zu, \"same_frames\": %s,\n", np, nq,
              same_sets ? "true" : "false");
  std::printf(" \"production_frames\": \"%s\",\n \"prototype_frames\": \"%s\",\n", ranges(wp).c_str(),
              ranges(wq).c_str());
  std::printf(" \"aligned_frames\": %zu, \"rekeyed_by_bookkeeping\": %zu, \"missed_changes\": %zu, \"rekeyed_at\": \"%s\",\n",
              aligned, rekeyed, missed, ranges(rekeyed_at).c_str());
  std::printf(" \"resident_records_b\": %zu, \"shared_with_a\": %zu, \"resources_b\": %zu, \"resources_shared\": %zu}\n",
              B->leaves.size(), shared_leaves, B->resources.size(), shared_res);
  return 0;
}


// ------------------------------------------------------------------------- sheet

/// A contact sheet's cost from cold: read and verify the package, open, and `n` frames spread
/// evenly over the scene, the prototype against production (each its own cold open), best of reps.
int sheet(const Args& a) {
  const Options o = options_of(a);
  const int reps = std::stoi(a.get("--reps", "5"));
  const int n = std::stoi(a.get("--count", "12"));
  std::map<std::string, std::uint64_t> best_p, best_q;
  auto keep = [](std::map<std::string, std::uint64_t>& best, const std::map<std::string, std::uint64_t>& one) {
    for (auto& [k, v] : one) best[k] = best.count(k) ? std::min(best[k], v) : v;
  };
  std::int64_t duration = 0;
  for (int r = 0; r < reps; ++r) {
    {  // production: parse and verify, create, n snapshots and keys
      std::map<std::string, std::uint64_t> one;
      std::uint64_t t = now_ns();
      auto L = load(a.pos.at(0));
      one["read_verify"] = now_ns() - t;
      t = now_ns();
      ir::Diagnostics d;
      auto ev = SceneEvaluator::create(*L->c, d);
      one["create"] = now_ns() - t;
      duration = ev->duration();
      t = now_ns();
      for (int k = 0; k < n; ++k) {
        const std::int64_t f = duration * k / n;
        auto b = ev->snapshot(f, o.steps, d);
        if (b) (void)ir::frame_key(*b);
      }
      one["frames"] = now_ns() - t;
      one["total"] = one["read_verify"] + one["create"] + one["frames"];
      keep(best_p, one);
    }
    {  // prototype: parse and verify, open (create, variance, resident, slots), n frames
      std::map<std::string, std::uint64_t> one;
      std::uint64_t t = now_ns();
      auto L = load(a.pos.at(0));
      one["read_verify"] = now_ns() - t;
      t = now_ns();
      std::map<std::string, std::uint64_t> open;
      auto P = fv::Program::open(*L->c, o, &open);
      one["open"] = now_ns() - t;
      for (auto& [k, v] : open) one["open." + k] = v;
      t = now_ns();
      Worker w(*P);
      for (int k = 0; k < n; ++k) (void)w.frame(duration * k / n);
      one["frames"] = now_ns() - t;
      one["total"] = one["read_verify"] + one["open"] + one["frames"];
      keep(best_q, one);
    }
  }
  std::printf("{\"package\": \"%s\", \"steps\": %u, \"count\": %d, \"reps\": %d,\n \"production_ms\": {", a.pos[0].c_str(),
              o.steps, n, reps);
  bool first = true;
  for (auto& [k, v] : best_p) std::printf("%s\"%s\": %.3f", (first ? (first = false, "") : ", "), k.c_str(), double(v) / 1e6);
  std::printf("},\n \"prototype_ms\": {");
  first = true;
  for (auto& [k, v] : best_q) std::printf("%s\"%s\": %.3f", (first ? (first = false, "") : ", "), k.c_str(), double(v) / 1e6);
  std::printf("}}\n");
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) {
    std::fprintf(stderr, "usage: pld-fv verify|cost|edit <pkg> [<pkg>] [options]\n");
    return 64;
  }
  const std::string cmd = argv[1];
  const Args a = parse(argc, argv);
  if (cmd == "verify") return verify(a);
  if (cmd == "cost") return cost(a);
  if (cmd == "edit") return edit(a);
  if (cmd == "sheet") return sheet(a);
  std::fprintf(stderr, "unknown command %s\n", cmd.c_str());
  return 64;
}
