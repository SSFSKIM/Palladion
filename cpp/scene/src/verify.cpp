#include "palladion/scene/verify.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <map>
#include <mutex>
#include <set>
#include <thread>

#include "palladion/eval/scene.h"
#include "palladion/ir/container.h"
#include "palladion/ir/keys.h"
#include "palladion/scene/bridge.h"
#include "palladion/scene/frame_program.h"
#include "palladion/scene/hashes.h"
#include "palladion/scene/scene_cache.h"
#include "compare.h"
#include "program.h"

namespace palladion::scene {

namespace {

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

/// xorshift64, as spike C's verifier shuffled: a fixed sequence, so every run asks the same frames.
struct Rng {
  std::uint64_t x = 88172645463325252ull;
  std::uint64_t next() {
    x ^= x << 13;
    x ^= x >> 7;
    x ^= x << 17;
    return x;
  }
};

}  // namespace

std::vector<VerifyMode> all_modes() {
  using O = VerifyMode::Order;
  std::vector<VerifyMode> out;
  for (std::uint32_t steps : {1u, 8u})
    for (O order : {O::InOrder, O::Shuffled, O::Random}) {
      VerifyMode m;
      m.shutter = {steps};
      m.order = order;
      if (steps == 1) m.expect = order == O::InOrder ? 5 : order == O::Shuffled ? 9 : 0;
      else if (order == O::Random) m.expect = 2;
      m.name = std::string(order == O::InOrder ? "in-order" : order == O::Shuffled ? "shuffled" : "random") + "-s" +
               std::to_string(steps);
      out.push_back(m);
    }
  VerifyMode capped{"random-s8-threads4-memo1", {8}, O::Random};
  capped.threads = 4;
  capped.memo_cap = 1;
  out.push_back(capped);
  VerifyMode every{"every-step-s1-threads3", {1}, O::InOrder};
  every.every_step_varies = true;
  every.threads = 3;
  out.push_back(every);
  VerifyMode plain{"no-shortcut-s1", {1}, O::InOrder};
  plain.shortcut = false;
  out.push_back(plain);
  VerifyMode nomemo{"in-order-s8-no-memo", {8}, O::InOrder};
  nomemo.memos = false;
  out.push_back(nomemo);
  return out;
}

std::optional<VerifyResult> verify(std::span<const std::uint8_t> package, const VerifyMode& mode, std::int64_t first,
                                   std::int64_t last, ir::Diagnostics& diagnostics) {
  OpenOptions options;
  options.every_step_varies = mode.every_step_varies;
  const auto opened = OpenedScene::open(std::vector<std::uint8_t>(package.begin(), package.end()), diagnostics, options);
  if (!opened) return std::nullopt;
  // The oracle: the bytes parsed a second time, a second evaluator.
  const std::vector<std::uint8_t> copy(package.begin(), package.end());
  auto container = ir::parse_container(copy, ir::Verify::Full, diagnostics);
  if (!container) return std::nullopt;
  auto oracle = eval::SceneEvaluator::create(*container, diagnostics);
  if (!oracle) return std::nullopt;

  if (last < 0) last = std::max(opened->duration(), first + 1);  // a scene of no length still has frame 0
  std::vector<std::int64_t> frames;
  for (std::int64_t f = first; f < last; ++f) frames.push_back(f);
  Rng rng;
  if (mode.order == VerifyMode::Order::Shuffled) {
    for (std::size_t k = frames.size(); k > 1; --k) std::swap(frames[k - 1], frames[rng.next() % k]);
  } else if (mode.order == VerifyMode::Order::Random) {
    for (std::int64_t& f : frames) f = first + std::int64_t(rng.next() % std::uint64_t(last - first));
  }

  // Every asked frame's digest and production key, by its place in the asking: the partitions
  // are made from them once every worker is done.
  const std::size_t count = frames.size();
  std::vector<ir::Hash> digests(count), keys(count);
  // Per asked frame, the digest with every overlay header left out (its view, its 3D section and
  // its steps' list hashes): two frames that differ only by their headers agree on it (D18).
  std::vector<ir::Hash> contents(count);
  // Per asked frame, whether a step of it carries a header (holds a draw in view).
  std::vector<char> in_view(count, 0);
  std::vector<char> described(count, 0);
  // The view group or one of its ancestors is marked above_view: the package has a view group.
  const std::vector<char>& above = opened->impl().above_view;
  const bool has_view_group = std::any_of(above.begin(), above.end(), [](char c) { return c != 0; });
  WorkerOptions worker_options;
  if (!mode.memos) worker_options.memo_entries = 0;
  else if (mode.memo_cap) worker_options.memo_entries = mode.memo_cap;
  worker_options.formulas = mode.formulas, worker_options.all_light = mode.all_light;
  const std::uint32_t lanes = std::max<std::uint32_t>(1, mode.threads);
  struct Lane {
    VerifyResult r;
    WorkerCounts counts;
    std::size_t state = 0;
  };
  std::vector<Lane> out(lanes);
  std::atomic<std::size_t> next{0};
  auto lane = [&](std::uint32_t w) {
    VerifyResult& r = out[w].r;
    auto example = [&](std::string s) {
      if (r.examples.size() < 5) r.examples.push_back(std::move(s));
    };
    Worker worker(opened, worker_options);
    std::shared_ptr<const FrameDescription> previous;
    std::int64_t previous_frame = -1;
    std::uint64_t taken = 0;
    auto take = [&](std::size_t pos) {
      const std::int64_t f = frames[pos];
      if (mode.expect && taken++ % mode.expect == 0) {  // a hint: dealt otherwise, it names frames never asked
        std::vector<std::int64_t> ahead;
        for (std::size_t k = pos; k < frames.size() && ahead.size() < mode.expect; k += lanes) ahead.push_back(frames[k]);
        worker.expect(ahead, mode.shutter);
      }
      ++r.frames;
      ir::Diagnostics got_d, want_d;
      std::shared_ptr<const FrameDescription> got;
      if (mode.shortcut && previous && opened->holds_between(previous_frame, f, mode.shutter)) {
        got = previous;
        ++r.shortcut;
      } else {
        got = worker.describe(f, mode.shutter, got_d);
        if (mode.empty_memos) worker.empty_memos();
      }
      previous = got;
      previous_frame = f;
      const std::string at = "frame " + std::to_string(f) + " at " + std::to_string(mode.shutter.steps) + " steps";
      ++r.oracle_frames;
      if (!opened->impl().e->has_snapshots()) {  // no snapshot holds them: the same writer over full evaluations, nothing kept
        const auto whole = got ? worker.describe_oracle(f, mode.shutter) : nullptr;
        const std::string d = !got ? "refused\n" + messages(got_d) : !whole ? "refused by the oracle only" : detail::compare_with_oracle(*got, *whole);
        if (!d.empty()) ++r.differing, example(at + ": " + d);
        return;
      }
      auto want = oracle->snapshot(f, mode.shutter, want_d);
      if (mode.all_light && want) want = detail::with_all_light(*want, got.get());
      if (!got || !want) {
        if (!got != !want) {
          ++r.refused_one_side;
          example(at + ": refused by " + (got ? "the snapshot" : "N1") + " only\n" + messages(got ? want_d : got_d));
        } else {
          ++r.refused_both;
          if (messages(got_d) != messages(want_d)) {
            ++r.differing;
            example(at + ": refused differently\nN1:\n" + messages(got_d) + "snapshot:\n" + messages(want_d));
          }
        }
        return;
      }
      // Against production: byte for byte, or after composing where a draw is in view (D18).
      const detail::Comparison c = detail::compare_with_production(*got, *want, mode.shutter.steps, opened->impl().view_depth);
      if (!c.difference.empty()) {
        ++r.differing;
        example(at + ": " + c.difference);
      }
      r.composed_values += c.composed;
      if (c.largest_ratio > r.largest_composed_ratio) {
        r.largest_composed_ratio = c.largest_ratio;
        r.largest_composed_at = "frame " + std::to_string(f) + ", entity " + std::to_string(c.largest_entity);
      }
      in_view[pos] = std::any_of(got->overlay.begin(), got->overlay.end(), [](const auto& st) { return st->header; });
      r.view_group = r.view_group || in_view[pos];
      if (has_view_group) {
        // With a view group, the description's own definition is its oracle's (D18): the same
        // writer over the full evaluations with nothing kept, digest and entities equal; on every
        // frame, those whose steps hold no draw in view (and so carry no header) included.
        const auto oracle = worker.describe_oracle(f, mode.shutter);
        const std::string d = oracle ? detail::compare_with_oracle(*got, *oracle) : "its oracle refused the frame";
        if (!d.empty()) {
          ++r.differing;
          example(at + ": " + d);
        }
      }
      digests[pos] = got->digest;
      {
        std::vector<ir::Hash> lists;
        for (const auto& st : got->overlay) lists.push_back(st->list);
        if (std::all_of(lists.begin(), lists.end(), [&](const ir::Hash& h) { return h == lists[0]; })) lists.resize(1);
        contents[pos] = sections_digest(got->view->hash, got->scene3->hash, lists, nullptr, got->view->look, got->effects, got->world, got->finish.get(), got->above_white);
      }
      keys[pos] = ir::frame_key(*flatbuffers::GetRoot<schema::FrameSnapshot>(want->data()));
      described[pos] = 1;
    };
    switch (mode.deal) {
      case VerifyMode::Deal::Blocks:
        for (std::size_t pos = count * w / lanes; pos < count * (w + 1) / lanes; ++pos) take(pos);
        break;
      case VerifyMode::Deal::Interleaved:
        for (std::size_t pos = w; pos < count; pos += lanes) take(pos);
        break;
      case VerifyMode::Deal::Claimed:
        for (std::size_t pos = next++; pos < count; pos = next++) take(pos);
        break;
    }
    out[w].counts = worker.counts();
    out[w].state = worker.state_bytes();
  };
  if (lanes == 1) {
    lane(0);
  } else {
    std::vector<std::thread> threads;
    for (std::uint32_t w = 0; w < lanes; ++w) threads.emplace_back(lane, w);
    for (std::thread& t : threads) t.join();
  }

  VerifyResult r;
  r.mode = mode.name;
  std::int64_t at = first;
  for (const OpenedScene::Run& run : opened->runs(first, last, mode.shutter)) {
    const std::int64_t end = at + run.length;
    bool same = run.first == at && run.length > 0 && end <= last;
    if (run.length > 1) same = same && opened->holds_between(at, end - 1, mode.shutter);
    for (std::int64_t f = std::max(at, first + 1); same && f < end; ++f)
      same = opened->holds_between(f - 1, f, mode.shutter) == (f > at);
    r.runs_differing += !same;
    at += run.length;
  }
  r.runs_differing += at != std::max(first, last);
  auto add = [](MemoCounts& a, const MemoCounts& b) {
    a.made += b.made;
    a.hits += b.hits;
    a.misses += b.misses;
    a.evicted += b.evicted;
    a.entries += b.entries;
    a.bytes += b.bytes;
  };
  for (const Lane& l : out) {
    r.frames += l.r.frames;
    r.differing += l.r.differing;
    r.refused_one_side += l.r.refused_one_side;
    r.refused_both += l.r.refused_both;
    r.oracle_frames += l.r.oracle_frames;
    r.shortcut += l.r.shortcut;
    r.composed_values += l.r.composed_values;
    if (l.r.largest_composed_ratio > r.largest_composed_ratio) {
      r.largest_composed_ratio = l.r.largest_composed_ratio;
      r.largest_composed_at = l.r.largest_composed_at;
    }
    r.view_group = r.view_group || l.r.view_group;
    for (const std::string& x : l.r.examples)
      if (r.examples.size() < 5) r.examples.push_back(x);
    r.scene_copies += l.counts.scene_copies;
    r.steps_run += l.counts.steps_run;
    r.records_made += l.counts.records_made;
    r.records_kept += l.counts.records_kept;
    r.own_by_range += l.counts.own_by_range;
    add(r.geometry, l.counts.geometry);
    add(r.narrow, l.counts.narrow);
    add(r.cut, l.counts.cut);
    add(r.lattice, l.counts.lattice);
    r.max_state_bytes = std::max(r.max_state_bytes, l.state);
  }
  std::map<ir::Hash, std::set<ir::Hash>> by_digest, by_key;  // digest -> production keys, and back
  std::map<ir::Hash, std::set<ir::Hash>> key_contents;           // production key -> contents
  std::map<ir::Hash, bool> key_in_view;                             // production key -> every frame in view
  for (std::size_t pos = 0; pos < count; ++pos) {
    if (!described[pos]) continue;
    by_digest[digests[pos]].insert(keys[pos]);
    by_key[keys[pos]].insert(digests[pos]);
    key_contents[keys[pos]].insert(contents[pos]);
    bool& all = key_in_view.try_emplace(keys[pos], true).first->second;
    all = all && in_view[pos];
  }
  auto example = [&](std::string s) {
    if (r.examples.size() < 5) r.examples.push_back(std::move(s));
  };
  for (const auto& [digest, ks] : by_digest)
    if (ks.size() > 1) {
      ++r.merged;
      example("digest " + hex(digest) + " holds frames of " + std::to_string(ks.size()) + " production keys");
    }
  // The description's key is finer than production's in one case (D18): a camera that moves by less
  // than a float32 step of every transform, so that the frames differ by their overlay headers
  // alone, every frame holding a draw in view (a header is carried only over one). Such a split is
  // counted apart; any other is `split`, a lost reuse the tool prints without failing (VerifyResult::ok). A merge
  // fails.
  for (const auto& [key, ds] : by_key)
    if (ds.size() > 1) {
      const bool headers_only = key_contents[key].size() == 1 && key_in_view[key];
      ++(headers_only ? r.split_view : r.split);
      if (!headers_only)
        example("production key " + hex(key) + " is split over " + std::to_string(ds.size()) + " digests");
    }
  return r;
}

std::string summary(const VerifyResult& r) {
  return r.mode + ": frames " + std::to_string(r.frames) + ", differing " + std::to_string(r.differing) +
         ", refused_one_side " + std::to_string(r.refused_one_side) + ", split " + std::to_string(r.split) +
         (r.split_view ? " (and " + std::to_string(r.split_view) + " by overlay headers alone, allowed)" : std::string()) +
         ", merged " + std::to_string(r.merged) + ", runs_differing " + std::to_string(r.runs_differing) +
         " (refused by both " + std::to_string(r.refused_both) +
         ", by the shortcut " + std::to_string(r.shortcut) + ", scene copies " + std::to_string(r.scene_copies) +
         ", steps run " + std::to_string(r.steps_run) + ", records made " + std::to_string(r.records_made) +
         ", kept " + std::to_string(r.records_kept) + ", own by range " + std::to_string(r.own_by_range) + ", memo hits/misses geometry " + std::to_string(r.geometry.hits) +
         "/" + std::to_string(r.geometry.misses) + " narrowing " + std::to_string(r.narrow.hits) + "/" +
         std::to_string(r.narrow.misses) + " cut " + std::to_string(r.cut.hits) + "/" + std::to_string(r.cut.misses) + " lattice " + std::to_string(r.lattice.hits) + "/" +
         std::to_string(r.lattice.misses) + ", composed values " + std::to_string(r.composed_values) +
         " (largest " + std::to_string(r.largest_composed_ratio) + " of the bound" +
         (r.largest_composed_at.empty() ? std::string() : ", at " + r.largest_composed_at) + "), largest worker state " +
         std::to_string(r.max_state_bytes) + " bytes)";
}

std::optional<SheetResult> contact_sheet(std::span<const std::uint8_t> package, std::uint32_t frames,
                                         const eval::Shutter& shutter, ir::Diagnostics& diagnostics) {
  if (const std::string fault = shutter.fault(); frames == 0 || !fault.empty()) {
    diagnostics.add(ir::code("SNAPSHOT_INVALID"), std::string("contact sheet: ") +
                                                      (frames == 0 ? "0 frames; a sheet has at least one" : fault));
    return std::nullopt;
  }
  const auto t0 = std::chrono::steady_clock::now();
  SceneCache cache;
  const auto opened = cache.open(package, diagnostics);
  if (!opened) return std::nullopt;
  SheetResult r;
  r.requested = frames;
  r.stages = opened->stages();
  const std::int64_t duration = std::max<std::int64_t>(opened->duration(), 1);
  for (std::uint32_t k = 0; k < frames; ++k) {
    const std::int64_t f = std::int64_t(k) * duration / std::int64_t(frames);
    if (r.frames.empty() || r.frames.back() != f) r.frames.push_back(f);
  }
  // (1) The sheet's descriptions, held while the realized slots are compared with them.
  std::vector<std::shared_ptr<const FrameDescription>> held;
  {
    Worker w(opened);
    for (std::int64_t f : r.frames) {
      ir::Diagnostics x;
      if (auto d = w.describe(f, shutter, x))
        held.push_back(std::move(d));
      else
        r.refused.emplace_back(f, messages(x));
    }
  }
  r.sheet_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  r.described = held.size();
  std::set<const Draw2*> drawn;
  std::set<const Path32*> named;
  for (const auto& d : held)
    for (const auto& step : d->overlay)
      for (const Draw2* x : step->draws) {
        drawn.insert(x);
        if (x->geometry.path) named.insert(x->geometry.path.get());
      }
  const RealizedSlots realized = opened->realized();
  r.realized_draws = realized.draws.size();
  r.realized_paths = realized.paths.size();
  for (const Draw2* x : realized.draws) r.referenced_draws += drawn.count(x);
  for (const Path32* x : realized.paths) r.referenced_paths += named.count(x);
  // (2) The same package again.
  const std::uint64_t opened_before = cache.counts().opened, made_before = opened->slot_counts().made;
  const auto again = cache.open(package, diagnostics);
  if (!again) return std::nullopt;
  r.second_verify_ms = cache.counts().last_verify_ms;
  r.same_scene = again == opened;
  {
    Worker w(again);
    for (std::int64_t f : r.frames) {
      ir::Diagnostics x;
      w.describe(f, shutter, x);
    }
  }
  r.opened_again = cache.counts().opened - opened_before;
  r.realized_again = again->slot_counts().made - made_before;
  return r;
}

}  // namespace palladion::scene
