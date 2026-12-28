// The expression nodes' prepared state for one frame (C12 N4's 2D nodes, D18 and D23): the shared frame context's
// `expressions` producer slot (regions::Producers::expressions). The loop's factory makes it with the context
// (FrameData::make), from the frame's description, which must outlive it, and the opened scene's Package.
//
// It holds, per group of the frame's surfaces (groups.h), the table that the group's dispatches read: a record a
// surface, those of one kernel side by side, so that a kernel's surfaces are one range of every pass's axis.
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <type_traits>
#include <vector>

#include "palladion/graph/exec.h"
#include "palladion/graph/kind.h"
#include "palladion/ir/hash.h"
#include "palladion/render/expr/abi.h"
#include "palladion/render/exprnodes/cost.h"
#include "palladion/render/exprnodes/groups.h"
#include "palladion/render/exprnodes/package.h"
#include "palladion/render/shapes/layout.h"
#include "palladion/scene/description.h"

namespace palladion::render::exprnodes {

/// abi.h's job record for a surface: a grid, its regions at layout.h's offsets from `offset` on, the derivative stream
/// off, the seam's words where there are cells (always, for a surface's grid). `side`, from 1 on: of one of a folded surface's
/// sides (layout.h), which writes that side's A and F alone, over the domain moved a little way to it.
std::array<std::uint32_t, expr::abi::kJobWords> job_record(const scene::Kernel& k, const StreamsLayout& l, std::uint64_t offset, std::uint32_t side = 0);
/// Of a surface that is cut by the picture, for one of its steps: explicit points. `places`: kPlacesShares where the streams have
/// the shares of its samples, kPlacesValues where this is the step that says u and v for all.
std::array<std::uint32_t, expr::abi::kJobWords> patches_record(const scene::Kernel& k, const StreamsLayout& l, std::uint64_t offset, std::uint32_t step, std::uint32_t places);
inline constexpr std::uint32_t kJobPlaces = 15, kPlacesShares = 1, kPlacesValues = 2;  // the job's last word, which abi.h leaves free

/// What a workgroup reads of the surface it evaluates (bind.py's member): abi.h's job, then where its own inputs start,
/// in words from the pushed addresses, and its first unit on each axis (cost.h). The units of a step are `main` ones and,
/// on the second axis, `seam` more; `first_folds` is among the folds' units alone, which the flags pass has after those.
struct Record {
  std::array<std::uint32_t, expr::abi::kJobWords> job{};
  std::uint32_t leaves = 0, aux = 0, uv = 0;
  std::uint32_t first[2] = {0, 0};
  std::uint32_t main = 0, seam = 0;
  union {
    std::uint32_t textures = 0;  // the first of its own among the handles of its node's pass, step after step
    std::uint32_t patches;       // of a surface that is cut by the picture, which reads none: where the words of its patches are
  };
  std::uint32_t first_folds = 0;
  std::uint32_t folds = 0;     // of a folded surface itself: where, from `aux`, its folds are (package.h, put_folds)
};
static_assert(sizeof(Record) == 26 * 4);

/// Opens an evaluation pass: pins stored samples and writes the handles of all textures, including the made ones
/// (uses from 3 on, in `made` order), in the pass's table at `address`. Null when the recording is refused.
gpu::PassEncoder* open_fields(graph::RecordContext& c, std::span<const scene::FrameTexture> all, std::span<const ir::Hash> made, std::uint64_t& address);

struct FrameData {
  struct Entry {
    const Surface* surface = nullptr;  // null where the package has none for it
    const scene::Kernel* kernel = nullptr;
    StreamsLayout layout;
    std::uint64_t offset = 0;
    std::span<const float> leaves{};  // that its record reads
    std::uint32_t step = 0;    // the one that its record is for, of a surface that is cut by the picture and of forms
    // Of a surface that is cut by the picture:
    std::uint64_t words = 0;   // where the words of its patches start, among the group's
    std::uint64_t places = 0;  // and the u and v of its samples, in words
    bool beside = false;       // it is not the surface but a number or a place that goes with it (Member::Of), asked at the same places
    std::uint32_t side = 0;     // 0: the surface itself. A folded one's sides are entries of their own, right after it
    std::uint32_t folds_at = 0;  // of a folded one itself: where in Prepared::folds its folds are
    const scene::Shape* formed = nullptr;  // of engine.forms: whose forms these are, at `step`
  };
  struct Prepared {
    ir::Hash hash;               // the node's `surfaces`
    std::vector<Entry> entries;  // by kernel, and in the draws' order within one
    std::vector<Record> records;  // the entries', without the places of their inputs, which are the evaluator's
    std::uint64_t bytes = 0;      // the product's
    std::uint64_t units[2] = {0, 0};  // the axes' extents
    std::uint64_t fold_units = 0;     // the folds', after the second one's in the flags pass
    std::vector<std::uint32_t> folds;  // put_folds, of each folded surface
    std::uint64_t leaves = 0;         // the words of all of them
    // Of surfaces that are cut by the picture, each of which has a record and an entry for each step: whether they are, the
    // words of all their patches, and how many the u and v of their samples take.
    bool cut = false;
    std::vector<std::shared_ptr<const scene::Patches>> patches;
    std::uint64_t patch_words = 0, places = 0;
    std::vector<scene::FrameTexture> textures;  // the entries', step after step, as Record::textures counts them
    std::vector<ir::Hash> made;                 // of those that the frame makes, each once: the node's inputs (groups.h, made_of)
    /// Of meshes that bend (engine.bend, engine.forms): an entry for each one's each step, with its leaves of that step alone. A record's `uv`
    /// is where in what it goes on from the step's points lie, in words. Entries point at these, so it moves and is never copied.
    std::vector<std::unique_ptr<const scene::Kernel>> steps{};
  };
  static_assert(std::is_nothrow_move_constructible_v<Prepared>);  // so that `groups_` moves them as it grows

  static std::shared_ptr<const FrameData> make(const scene::FrameDescription& d, std::shared_ptr<const Package> package);

  const Package* package() const { return package_.get(); }
  const std::vector<Prepared>& groups() const { return groups_; }
  /// The group a node names, of either kind, or null.
  const Prepared* find(const ir::Hash& surfaces) const;

 private:
  std::shared_ptr<const Package> package_;
  std::vector<Prepared> groups_;
};

}  // namespace palladion::render::exprnodes
