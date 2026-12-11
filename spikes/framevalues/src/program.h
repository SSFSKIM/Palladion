// The frame program (archrev spike C): a package opened once into a resident scene, and
// each frame evaluated into a block of values over it.
//
// - Open: production's evaluator, the steps that may vary at some time (variance.h), one
//   full evaluation (the resident scene), and every potential 2D draw ("slot": a node's fill
//   or stroke) in paint order with, where nothing it reads varies, its record and that
//   record's hash, made once.
// - A frame: a scene per shutter step that persists in the worker between frames; only the
//   steps that vary are run again (all of them, or only those that vary since the worker's
//   previous frame). Then each slot whose node varies is re-read into a record; a static
//   slot contributes its resident record. Generated geometry (a path evaluated for the
//   instant) is remembered by a key: its output's hash (production's), or its generator's
//   input values (the design's rule 2).
// - The key: a hash per record (a leaf), sections over the leaves in order, the frame key
//   over the sections. A static record's leaf is computed once.
//
// Reconstruction (reconstruct.cpp) rebuilds production's FrameSnapshot from the resident
// tables, the frame's records and the generated store alone, to prove the block complete.
#pragma once
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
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

/// Keys for generated geometry: the hash of the narrowed output, or of the generator's inputs.
enum class GenKey : std::uint8_t { Output, Input };

/// One 2D draw as the renderer reads it (snapshot.fbs Draw2D). `entity` is non_semantic:
/// kept for reconstruction, never hashed.
struct DrawRec {
  bool inline_path = false;
  Hash geo;  // PathGeometry: the resource's hash; inline: the generated geometry's key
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

/// A 3D or card section's content (tier1, view), realized per frame as production does when
/// anything of it varies; held from open otherwise.
struct Sections3D {
  std::unique_ptr<S::Tier1SectionT> tier1;
  std::unique_ptr<S::ViewSectionT> view;
  Hash tier1_hash, view_hash;
  std::size_t value_bytes = 0;  // what of it is per-frame values (model, plane, material, params, camera)
};

/// Generated geometry remembered by key, shared by every worker.
struct GenStore {
  struct Entry {
    std::shared_ptr<const S::InlinePathT> path;  // narrowed (and cut to the view where the node is clipped)
    std::size_t bytes = 0;
  };
  std::mutex mutex;
  std::unordered_map<Hash, Entry, HashHasher> map;
  std::atomic<std::uint64_t> hits{0}, misses{0}, bytes_generated{0};
};

struct Options {
  std::uint32_t steps = 1;
  GenKey gen_key = GenKey::Output;
  bool incremental = true;  // rerun only the steps that vary since this worker's previous frame
};

/// Per-frame result: the records the renderer reads and their hashes.
struct FrameOut {
  std::int64_t frame = 0;
  std::vector<std::shared_ptr<DrawRec>> dyn;              // this frame's own records (storage)
  std::vector<std::vector<const DrawRec*>> overlay;       // per overlay step after collapse: draws in paint order
  std::vector<const S::InlinePathT*> refs;                // unused
  std::shared_ptr<const Sections3D> s3d;                  // tier1 + view
  Hash overlay_hash, key;
  std::vector<Hash> step_hashes;                          // per overlay step before collapse
  std::vector<std::pair<std::uint32_t, std::int64_t>> unresolved;
  // accounting
  std::size_t block_bytes = 0;     // the value block: dynamic fields of dynamic present slots, order if dynamic
  std::size_t record_bytes = 0;    // the same records written whole
  std::size_t gen_bytes = 0;       // generated geometry the frame draws (bytes of points and verbs)
  std::size_t gen_draws = 0;
  std::size_t dyn_draws = 0, draws = 0;
  std::size_t steps_run = 0;       // evaluation steps run (all shutter steps)
};

/// Stage timings, nanoseconds, summed over the frames a worker produced.
struct Timing {
  std::uint64_t eval = 0, gen = 0, values = 0, key = 0, s3d = 0;
  std::uint64_t frames = 0;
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
  std::vector<char> node_moved_;    // scratch
};

class Program {
 public:
  /// Opens a parsed package: evaluator, variance, resident scene and slots. Timings of each
  /// stage go to `open_ns` (create, variance, resident evaluation, slots and records).
  static std::unique_ptr<Program> open(const palladion::ir::Container& pkg, Options options,
                                       std::map<std::string, std::uint64_t>* open_ns = nullptr);

  const Impl& e() const { return *e_; }
  const SceneEvaluator& evaluator() const { return *ev_; }
  const Options& options() const { return options_; }
  const Variance& variance() const { return *var_; }

  // Classification, for the report.
  std::vector<Slot> slots;
  std::vector<std::uint32_t> order;        // slot indices in paint order at the resident z (all, shown or not)
  bool order_dynamic = false;              // some ZIndex varies: the order is made per frame
  std::vector<std::uint32_t> node_steps;   // per node: its steps in `maybe` (count)
  std::vector<char> node_dynamic;          // per node: any of its steps in `maybe`
  std::vector<char> gen_node;              // per node: its geometry is evaluated per instant (generated class)
  bool s3d_dynamic = false;                // tier1 or view vary
  std::shared_ptr<const Sections3D> s3d_static;  // when not dynamic
  EvaluatedScene resident;
  mutable GenStore gen;
  std::vector<Hash> gen_identity;          // per node: content hash of its generator (input keys)
  std::size_t resident_records = 0, resident_record_bytes = 0;

  /// Node i's fill and stroke records from an evaluated scene, as production's Realizer::draws
  /// writes them: `transform` maps path-local to the draw's frame (the world for an overlay
  /// draw, the card plane's for a card's); `overlay` gives a node under the view group its
  /// scene map; `inline_rule`: an ops-on-resource node is drawn inline at this step (another
  /// step of the frame cuts it). `gen_bytes` adds the bytes of generated geometry drawn.
  void records(EvaluatedScene& sc, std::uint32_t i, const Mat4& transform, bool overlay, bool inline_rule,
               std::shared_ptr<DrawRec> out[2], std::vector<std::pair<std::uint32_t, std::int64_t>>& unresolved,
               std::size_t* gen_bytes, std::uint64_t* gen_ns) const;
  /// The generator key of node i's geometry at an evaluated instant (GenKey::Input).
  Hash input_key(const EvaluatedScene& sc, std::uint32_t i) const;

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
std::vector<std::uint8_t> reconstruct(const Program& p, const FrameOut& f);

/// BLAKE3-256 over a domain and bytes.
Hash blake(std::string_view domain, const void* data, std::size_t n);

inline std::uint64_t now_ns() {
  return std::uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
                           std::chrono::steady_clock::now().time_since_epoch())
                           .count());
}

}  // namespace fv
