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
      const bool flag = s == "--random" || s == "--no-prod" || s == "--shuffle";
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
  o.gen_key = a.get("--gen", "output") == "input" ? GenKey::Input : GenKey::Output;
  o.incremental = !a.has("--random");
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
  std::unique_ptr<std::ofstream> jl;
  if (a.has("--jsonl")) jl = std::make_unique<std::ofstream>(a.get("--jsonl", ""));
  Worker w(*P);
  std::size_t equal = 0, differ_n = 0, both_refused = 0, refused_mismatch = 0;
  std::vector<std::pair<Hash, Hash>> keys;
  double block = 0, record = 0, gen = 0, gen_draws = 0, dyn = 0, draws = 0, steps_run = 0;
  std::size_t max_block = 0, max_gen = 0;
  std::vector<std::int64_t> frames;
  for (std::int64_t f = lo; f < hi; ++f) frames.push_back(f);
  if (a.has("--shuffle")) {
    std::uint64_t x = 88172645463325252ull;
    for (std::size_t k = frames.size(); k > 1; --k) {
      x ^= x << 13, x ^= x >> 7, x ^= x << 17;
      std::swap(frames[k - 1], frames[x % k]);
    }
  }
  std::map<std::int64_t, std::pair<Hash, Hash>> by_frame;
  for (std::int64_t f : frames) {
    FrameOut out = w.frame(f);
    Prod prod = production(*prod_ev, f, o.steps);
    const bool refused = !out.unresolved.empty();
    if (refused || !prod.bytes) {
      if (refused && !prod.bytes)
        both_refused++;
      else
        refused_mismatch++;
      continue;
    }
    const std::vector<std::uint8_t> rec = reconstruct(*P, out);
    if (rec == *prod.bytes) {
      equal++;
    } else {
      if (differ_n < 5)
        std::fprintf(stderr, "frame %" PRId64 ": differs (%zu vs %zu bytes): %s\n", f, rec.size(), prod.bytes->size(),
                     differ(rec, *prod.bytes).c_str());
      differ_n++;
    }
    by_frame[f] = {prod.key, out.key};
    block += double(out.block_bytes);
    record += double(out.record_bytes);
    gen += double(out.gen_bytes);
    gen_draws += double(out.gen_draws);
    dyn += double(out.dyn_draws);
    draws += double(out.draws);
    steps_run += double(out.steps_run);
    max_block = std::max(max_block, out.block_bytes);
    max_gen = std::max(max_gen, out.gen_bytes);
    if (jl)
      *jl << "{\"frame\":" << f << ",\"prod\":\"" << prod.key.hex() << "\",\"proto\":\"" << out.key.hex()
          << "\",\"prod_view\":\"" << hex8(prod.sections.view) << "\",\"prod_tier1\":\"" << hex8(prod.sections.tier1)
          << "\",\"prod_overlay\":\"" << hex8(prod.sections.overlay) << "\",\"view\":\"" << hex8(out.s3d->view_hash)
          << "\",\"tier1\":\"" << hex8(out.s3d->tier1_hash) << "\",\"overlay\":\"" << hex8(out.overlay_hash)
          << "\",\"overlay_steps\":" << out.overlay.size() << ",\"draws\":" << out.draws
          << ",\"dyn_draws\":" << out.dyn_draws << ",\"gen_draws\":" << out.gen_draws
          << ",\"block_bytes\":" << out.block_bytes << ",\"gen_bytes\":" << out.gen_bytes
          << ",\"steps_run\":" << out.steps_run << ",\"snapshot_bytes\":" << prod.bytes->size() << "}\n";
  }
  for (auto& [f, k] : by_frame) keys.push_back(k);
  const Partition part = compare(keys, by_frame.empty() ? 0 : by_frame.begin()->first);
  const double n = double(std::max<std::size_t>(1, equal + differ_n));
  std::printf("{\n  \"package\": \"%s\", \"steps\": %u, \"gen_key\": \"%s\", \"order\": \"%s\", \"frames\": %zu,\n",
              a.pos[0].c_str(), o.steps, o.gen_key == GenKey::Input ? "input" : "output",
              a.has("--shuffle") ? "shuffled" : (o.incremental ? "incremental" : "random-access"), frames.size());
  print_stats(*P);
  std::printf("  \"equal\": %zu, \"differ\": %zu, \"both_refused\": %zu, \"refused_mismatch\": %zu,\n", equal, differ_n,
              both_refused, refused_mismatch);
  std::printf("  \"prod_classes\": %zu, \"proto_classes\": %zu, \"split\": %zu, \"merged\": %zu,\n", part.prod_classes,
              part.proto_classes, part.split, part.merged);
  for (auto [x, y] : part.merged_examples) std::printf("  \"merged_example\": [%" PRId64 ", %" PRId64 "],\n", x, y);
  for (auto [x, y] : part.split_examples) std::printf("  \"split_example\": [%" PRId64 ", %" PRId64 "],\n", x, y);
  std::printf(
      "  \"per_frame\": {\"draws\": %.1f, \"dynamic_draws\": %.1f, \"generated_draws\": %.2f, \"block_bytes\": %.1f, "
      "\"record_bytes\": %.1f, \"generated_bytes\": %.1f, \"steps_run\": %.1f, \"max_block\": %zu, \"max_generated\": %zu},\n",
      draws / n, dyn / n, gen_draws / n, block / n, record / n, gen / n, steps_run / n, max_block, max_gen);
  std::printf("  \"gen_store\": {\"entries\": %zu, \"hits\": %" PRIu64 ", \"misses\": %" PRIu64
              ", \"bytes_generated\": %" PRIu64 "},\n",
              P->gen.map.size(), P->gen.hits.load(), P->gen.misses.load(), P->gen.bytes_generated.load());
  std::printf("  \"resident_records\": %zu\n}\n", P->resident_records);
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
  ir::Diagnostics d;
  auto ev = SceneEvaluator::create(*L->c, d);
  const Impl& pe = impl_of(*ev);
  std::uint64_t p_eval = ~0ull, p_snap = ~0ull, p_key = ~0ull;
  std::size_t snap_bytes = 0;
  for (int r = 0; r < reps; ++r) {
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
  }
  auto us = [&](std::uint64_t ns) { return double(ns) / 1000.0 / double(nf); };
  std::printf("{\n  \"package\": \"%s\", \"steps\": %u, \"gen_key\": \"%s\", \"mode\": \"%s\", \"frames\": %" PRId64
              ", \"reps\": %d, \"threads_hw\": %u,\n",
              a.pos[0].c_str(), o.steps, o.gen_key == GenKey::Input ? "input" : "output",
              o.incremental ? "incremental" : "random-access", nf, reps, std::thread::hardware_concurrency());
  print_stats(*P);
  std::printf("  \"open_ms\": {\"parse_verify\": %.3f", double(parse_ns) / 1e6);
  for (auto& [k, v] : best) std::printf(", \"%s\": %.3f", k.c_str(), double(v) / 1e6);
  std::printf("},\n  \"production_us_per_frame\": {\"evaluate\": %.2f, \"realize_serialize_check\": %.2f, \"key\": %.2f, "
              "\"total\": %.2f, \"snapshot_bytes\": %.0f},\n",
              us(p_eval), us(p_snap) - us(p_eval), us(p_key), us(p_snap + p_key), double(snap_bytes) / double(nf));
  std::printf("  \"prototype_us_per_frame\": {\"evaluate\": %.2f, \"generate\": %.2f, \"values\": %.2f, \"sections3d\": "
              "%.2f, \"key\": %.2f, \"total\": %.2f},\n",
              us(best_t.eval), us(best_t.gen), us(best_t.values), us(best_t.s3d), us(best_t.key),
              us(best_t.eval + best_t.gen + best_t.values + best_t.s3d + best_t.key));
  // Threads: frames per second over the range, `reps` passes, contiguous chunks per thread.
  std::printf("  \"threads\": [\n");
  const auto list = int_list(a.get("--threads", "1"));
  for (std::size_t li = 0; li < list.size(); ++li) {
    const int T = list[li];
    auto run = [&](bool proto) {
      std::uint64_t bestw = ~0ull;
      for (int r = 0; r < reps; ++r) {
        std::vector<std::thread> th;
        const std::uint64_t t0 = now_ns();
        for (int k = 0; k < T; ++k)
          th.emplace_back([&, k] {
            const std::int64_t a0 = lo + nf * k / T, a1 = lo + nf * (k + 1) / T;
            if (proto) {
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
    const double fp = run(false), fq = run(true);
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
    k.proto.push_back(out.key);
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
  std::printf(" \"resident_records_b\": %zu, \"shared_with_a\": %zu, \"resources_b\": %zu, \"resources_shared\": %zu}\n",
              B->leaves.size(), shared_leaves, B->resources.size(), shared_res);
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
  std::fprintf(stderr, "unknown command %s\n", cmd.c_str());
  return 64;
}
