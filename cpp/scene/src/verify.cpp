#include "palladion/scene/verify.h"

#include <algorithm>
#include <map>
#include <set>

#include "palladion/eval/scene.h"
#include "palladion/ir/container.h"
#include "palladion/ir/keys.h"
#include "palladion/scene/bridge.h"
#include "palladion/scene/frame_program.h"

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
      m.steps = steps;
      m.order = order;
      m.name = std::string(order == O::InOrder ? "in-order" : order == O::Shuffled ? "shuffled" : "random") + "-s" +
               std::to_string(steps);
      out.push_back(m);
    }
  VerifyMode capped{"random-s8-threads4-memo1", 8, O::Random};
  capped.threads = 4;
  capped.memo_cap = 1;
  out.push_back(capped);
  VerifyMode every{"every-step-s1-threads3", 1, O::InOrder};
  every.every_step_varies = true;
  every.threads = 3;
  out.push_back(every);
  VerifyMode plain{"no-shortcut-s1", 1, O::InOrder};
  plain.shortcut = false;
  out.push_back(plain);
  VerifyMode nomemo{"in-order-s8-no-memo", 8, O::InOrder};
  nomemo.memos = false;
  out.push_back(nomemo);
  return out;
}

std::optional<VerifyResult> verify(std::span<const std::uint8_t> package, const VerifyMode& mode, std::int64_t first,
                                   std::int64_t last, ir::Diagnostics& diagnostics, std::span<const double> inputs) {
  OpenOptions options;
  options.every_step_varies = mode.every_step_varies;
  options.inputs.assign(inputs.begin(), inputs.end());
  const auto opened = OpenedScene::open(std::vector<std::uint8_t>(package.begin(), package.end()), diagnostics, options);
  if (!opened) return std::nullopt;
  // The oracle: the bytes parsed a second time, a second evaluator.
  const std::vector<std::uint8_t> copy(package.begin(), package.end());
  auto container = ir::parse_container(copy, ir::Verify::Full, diagnostics);
  if (!container) return std::nullopt;
  auto oracle = eval::SceneEvaluator::create(*container, diagnostics, inputs);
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

  VerifyResult r;
  r.mode = mode.name;
  std::map<ir::Hash, std::set<ir::Hash>> by_digest, by_key;  // digest -> production keys, and back
  auto example = [&](std::string s) {
    if (r.examples.size() < 5) r.examples.push_back(std::move(s));
  };
  Worker worker(opened);
  std::shared_ptr<const FrameDescription> previous;
  std::int64_t previous_frame = -1;
  for (std::int64_t f : frames) {
    ++r.frames;
    ir::Diagnostics got_d, want_d;
    std::shared_ptr<const FrameDescription> got;
    if (mode.shortcut && previous && opened->holds_between(previous_frame, f, mode.steps)) {
      got = previous;
      ++r.shortcut;
    } else {
      got = worker.describe(f, mode.steps, got_d);
    }
    previous = got;
    previous_frame = f;
    const auto want = oracle->snapshot(f, mode.steps, want_d);
    const std::string at = "frame " + std::to_string(f) + " at " + std::to_string(mode.steps) + " steps";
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
      continue;
    }
    if (to_snapshot(*got) != *want) {
      ++r.differing;
      example(at + ": the description's bytes differ from the snapshot's");
    }
    const ir::Hash key = ir::frame_key(*flatbuffers::GetRoot<schema::FrameSnapshot>(want->data()));
    by_digest[got->digest].insert(key);
    by_key[key].insert(got->digest);
  }
  for (const auto& [digest, keys] : by_digest)
    if (keys.size() > 1) {
      ++r.merged;
      example("digest " + hex(digest) + " holds frames of " + std::to_string(keys.size()) + " production keys");
    }
  for (const auto& [key, digests] : by_key)
    if (digests.size() > 1) {
      ++r.split;
      example("production key " + hex(key) + " is split over " + std::to_string(digests.size()) + " digests");
    }
  r.scene_copies = worker.counts().scene_copies;
  r.steps_run = worker.counts().steps_run;
  r.max_state_bytes = worker.state_bytes();
  return r;
}

std::string summary(const VerifyResult& r) {
  return r.mode + ": frames " + std::to_string(r.frames) + ", differing " + std::to_string(r.differing) +
         ", refused_one_side " + std::to_string(r.refused_one_side) + ", split " + std::to_string(r.split) +
         ", merged " + std::to_string(r.merged) + " (refused by both " + std::to_string(r.refused_both) +
         ", by the shortcut " + std::to_string(r.shortcut) + ", scene copies " + std::to_string(r.scene_copies) +
         ", steps run " + std::to_string(r.steps_run) + ", worker state " + std::to_string(r.max_state_bytes) +
         " bytes)";
}

}  // namespace palladion::scene
