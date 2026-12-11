// The frame program (archrev spike C): a package opened once into a resident scene, and
// each frame evaluated into a block of values over it.
//
// - Open: production's evaluator, the steps that may vary at some time (variance.h), one
//   full evaluation (the resident scene), and every potential 2D draw ("slot": a node's fill
//   or stroke) in paint order with, where nothing it reads varies, its record and that
//   record's leaf, made once.
// - A frame: a scene per shutter step that persists in the worker between frames; only the
//   steps that vary are run again (all of `maybe`, or only those that vary since the worker's
//   previous frame). A geometry step whose input values were seen before takes its result
//   from a bounded memo instead of running (M1); the narrowing (and cut to the view) of a
//   path already narrowed is taken from a second memo (M2). Then each slot whose node varies
//   is re-read into a record; a static slot contributes its resident record.
// - The key (design v2, 4.4): one leaf per active draw, the hash of its canonical record
//   (geometry by content hash: a resource's hash, or the hash of the generated output; then
//   its values); per overlay step a hash over the leaves in paint order, taken in pages of 64
//   (a two-level hash, canonical: it depends only on the leaf list); the frame key over the
//   sections. Memo keys (generator inputs) never enter it.
//
// Reconstruction (reconstruct.cpp) rebuilds production's FrameSnapshot from the resident
// tables, the frame's records and the generated store alone, to prove the block complete.
#pragma once
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <vector>

#include "palladion/ir/hash.h"
#include "variance.h"

namespace fv {

using palladion::ir::Hash;

struct HashHasher {
  std::size_t operator()(const Hash& h) const {
    std::size_t v;
    std::memcpy(&v, h.bytes.data(), sizeof v);
    return v;
  }
};

/// A bounded memo shared by every worker (first in, first out past `cap` entries).
template <class V>
struct Memo {
  std::mutex mutex;
  std::unordered_map<Hash, V, HashHasher> map;
  std::deque<Hash> fifo;
  std::size_t cap = 1u << 14;
  std::atomic<std::uint64_t> hits{0}, misses{0}, evicted{0};
  std::optional<V> find(const Hash& k) {
    std::lock_guard lock(mutex);
    auto it = map.find(k);
    if (it == map.end()) {
      misses.fetch_add(1, std::memory_order_relaxed);
      return std::nullopt;
    }
    hits.fetch_add(1, std::memory_order_relaxed);
    return it->second;
  }
  void put(const Hash& k, V v) {
    std::lock_guard lock(mutex);
    if (!map.try_emplace(k, std::move(v)).second) return;
    fifo.push_back(k);
    while (map.size() > cap) {
      map.erase(fifo.front());
      fifo.pop_front();
      evicted.fetch_add(1, std::memory_order_relaxed);
    }
  }
};

/// One 2D draw as the renderer reads it (snapshot.fbs Draw2D). `entity` is non_semantic:
/// kept for reconstruction, never hashed.
struct DrawRec {
  bool inline_path = false;
  Hash geo;  // PathGeometry: the resource's hash; inline: the generated output's hash
  std::shared_ptr<const S::InlinePathT> path;  // inline: the narrowed output
  std::array<float, 6> transform{};
  bool has_scene_map = false;
  std::array<float, 6> scene_map{};
  S::FillRule fill_rule = S::FillRule::NonZero;
  bool stroked = false;
  float width = 0;
  S::LineJoin join = S::LineJoin::Miter;
  S::LineCap cap = S::LineCap::Butt;
  float miter = 4.0f;
  std::array<float, 4> color{};
  float opacity = 0;
  std::uint32_t entity = 0;
  Hash leaf;  // the record's hash (finish())
  void finish();
};

/// What part of a slot's record can change (the value block's fields for it).
enum Dyn : std::uint8_t {
  kDynTransform = 1, kDynSceneMap = 2, kDynPaint = 4, kDynPresence = 8, kDynGeometry = 16,
};

struct Slot {
  std::uint32_t node = 0;
  std::uint8_t part = 0;  // 0 fill, 1 stroke
  std::uint8_t dyn = 0;   // Dyn bits; 0: static
  bool present = false;   // static: whether it draws
  std::shared_ptr<DrawRec> rec;  // static and present: its record (shared by every frame)
};

/// The Tier-1 and view sections (production's realization; held from open when nothing in
/// them varies).
struct Sections3D {
  std::unique_ptr<S::Tier1SectionT> tier1;
  std::unique_ptr<S::ViewSectionT> view;
  Hash tier1_hash, view_hash;
  std::size_t value_bytes = 0;  // what of them is per-frame values (model, plane, material, params, camera)
};

/// A generated path narrowed for the snapshot, with its content hash (M2's value).
struct Narrowed {
  std::shared_ptr<const S::InlinePathT> path;
  Hash hash;
};

/// A geometry step's result (M1's value).
struct GeomResult {
  NodeGeometry geometry;
  Bounds local_bounds;
};

struct Options {
  std::uint32_t steps = 1;
  bool memo = true;         // M1 and M2
  bool incremental = true;  // rerun only the steps that vary since this worker's previous frame
  bool flat_key = true;     // the step hash over the leaves in one pass (else in pages of 64, kept per worker)
  bool shortcut = true;     // a frame in which no step ran is the previous frame's description
  std::size_t memo_cap = 1u << 14;
  bool all_dynamic = false; // treat every step as varying (no resident records): the key must not change
};

/// A dynamic node's records at one shutter step, shared by every frame (and worker body) whose
/// description draws them unchanged.
struct NodeRecs {
  DrawRec r[2];
  unsigned drawn = 0;
};

/// A frame's description: the records the renderer reads and their hashes.
struct FrameBody {
  std::vector<std::shared_ptr<const NodeRecs>> held; // the dynamic nodes' records this frame draws (kept alive)
  std::vector<std::vector<const DrawRec*>> steps;     // per evaluated overlay step: draws in paint order
  std::size_t overlay_steps = 1;                      // after collapse (the first `overlay_steps` of `steps`)
  std::vector<std::vector<Hash>> pages;               // per step: its page hashes
  std::vector<Hash> step_hashes;
  std::shared_ptr<const Sections3D> s3d;
  Hash overlay_hash, key;
  std::vector<std::pair<std::uint32_t, std::int64_t>> unresolved;
  // accounting (step 0)
  std::size_t block_bytes = 0;   // the value block: dynamic fields of dynamic present slots, the order if dynamic
  std::size_t record_bytes = 0;  // the same records written whole
  std::size_t gen_bytes = 0;     // generated geometry the frame draws (verbs and points)
  std::size_t gen_draws = 0, dyn_draws = 0, draws = 0;
  std::size_t delta_bytes = 0;   // of the block, what changed since the worker's previous frame
  std::size_t remade_nodes = 0;  // dynamic nodes whose records were made again this frame
};

struct FrameOut {
  std::int64_t frame = 0;
  std::shared_ptr<const FrameBody> body;
  bool reused = false;          // the previous frame's description (no step ran)
  std::size_t steps_run = 0;    // evaluation steps run, all shutter steps (M1 hits included)
  std::size_t m1_hits = 0;
};

/// Stage timings, nanoseconds, summed over the frames a worker produced.
struct Timing {
  std::uint64_t eval = 0, gen = 0, values = 0, key = 0, s3d = 0;
  std::uint64_t frames = 0, reused = 0;
};

class Program;

/// A worker's persistent state: one scene per shutter step, kept between its frames.
class Worker {
 public:
  explicit Worker(const Program& p);
  /// Frame `f`: evaluate, read records, generate, key. `timing` accumulates stage times.
  FrameOut frame(std::int64_t f, Timing* timing = nullptr);

 private:
  const Program& p_;
  std::vector<EvaluatedScene> scenes_;
  std::vector<std::int64_t> last_;  // the time each scene was last evaluated at (INT64_MIN: never)
  std::shared_ptr<const FrameBody> prev_;
  std::size_t prev_m_ = 0;
  std::vector<std::vector<Hash>> geo_id_;  // per step scene, per node: the value identity of its current path
  std::vector<std::vector<std::uint64_t>> touched_;  // per step scene, per node: the serial of the frame its steps last ran
  std::vector<std::vector<std::shared_ptr<const NodeRecs>>> recs_;  // per step scene, per node: its last records
  std::uint64_t serial_ = 0;
};

class Program {
 public:
  /// Opens a parsed package: evaluator, variance, resident scene and slots. Timings of each
  /// stage go to `open_ns`.
  static std::unique_ptr<Program> open(const palladion::ir::Container& pkg, Options options,
                                       std::map<std::string, std::uint64_t>* open_ns = nullptr);

  const Impl& e() const { return *e_; }
  const SceneEvaluator& evaluator() const { return *ev_; }
  const Options& options() const { return options_; }
  const Variance& variance() const { return *var_; }

  // Classification, for the report.
  std::vector<Slot> slots;
  std::vector<std::uint32_t> order;        // slot indices in paint order at the resident z (all that can draw)
  std::vector<std::vector<std::uint32_t>> node_slots;  // per node: its slots
  bool order_dynamic = false;              // some ZIndex varies: the order is made per frame
  std::vector<std::uint32_t> node_steps;   // per node: its steps in `maybe` (count)
  std::vector<char> node_dynamic;          // per node: any of its steps in `maybe`
  std::vector<char> gen_node;              // per node: its geometry is evaluated per instant (generated class)
  std::vector<char> m1_node;               // per node: its geometry step goes through M1
  std::vector<char> m1_time;               // per node: its geometry reads absolute time directly
  std::vector<std::uint8_t> node_dyn;      // per node: Dyn bits
  std::size_t dyn_slot_count = 0;
  bool s3d_dynamic = false;                // tier1 or view vary
  std::shared_ptr<const Sections3D> s3d_static;  // when not dynamic
  EvaluatedScene resident;
  mutable Memo<GeomResult> m1;
  mutable Memo<Narrowed> m2;
  std::size_t resident_records = 0;
  std::map<std::string, std::size_t> gen_classes;  // generated-geometry nodes by source kind
  std::vector<Hash> static_geo_id;         // per node: the content hash of its resident path (Kind::Path), else zero

  /// Node i's fill and stroke records from an evaluated scene, as production's Realizer::draws
  /// writes them, into out[0] and out[1]; bit k of the result says out[k] draws. `transform`
  /// maps path-local to the draw's frame (the world for an overlay draw, the card plane's for
  /// a card's); `overlay` gives a node under the view group its scene map and cuts a clipped
  /// curve to the view; `inline_rule`: an ops-on-resource node is drawn inline at this step
  /// (another step of the frame cuts it).
  /// `id`: the value identity of the node's current path (M2's key with the cut's inputs), or
  /// null or zero for none (narrowed without the memo).
  unsigned records(EvaluatedScene& sc, std::uint32_t i, const Mat4& transform, bool overlay, bool inline_rule,
                   DrawRec out[2], std::vector<std::pair<std::uint32_t, std::int64_t>>& unresolved,
                   std::uint64_t* gen_ns, const Hash* id = nullptr) const;
  /// M1's key of node i's geometry step at `t` (its reads taken), or nothing where it is not memoized.
  std::optional<Hash> geometry_key(const EvaluatedScene& sc, std::uint32_t i, const EvalStep& step,
                                   std::int64_t t) const;

  /// Tier 1 and view for a frame's step scenes (production's realization of those sections).
  std::shared_ptr<const Sections3D> sections3d(std::vector<EvaluatedScene>& scenes, std::size_t nsteps) const;

 private:
  Program() = default;
  const palladion::ir::Container* pkg_ = nullptr;
  std::optional<SceneEvaluator> ev_;
  const Impl* e_ = nullptr;
  Options options_;
  std::unique_ptr<Variance> var_;
  friend class Worker;
};

/// A record as the snapshot's Draw2D.
std::unique_ptr<S::Draw2DT> to_draw2d(const DrawRec& r);

/// The production snapshot this frame would give, rebuilt from the program's tables and the
/// frame's records alone (reconstruct.cpp).
std::vector<std::uint8_t> reconstruct(const Program& p, const FrameBody& f);

inline std::uint64_t now_ns() {
  return std::uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
                           std::chrono::steady_clock::now().time_since_epoch())
                           .count());
}

}  // namespace fv
