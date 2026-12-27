// A package's expression surfaces, lowered once when it opens (C12 N4's 2D nodes, D18): an Owner's work, off every
// frame's path. Everything a surface needs is keyed by its kernel resource AND its ordered outputs, never by the resource
// alone: one graph can serve surfaces that select its outputs in different orders, and the lowering's constants follow
// that order (lowering.cpp appends them in use order, output order included), as today's Tier 1 keys its surfaces.
//
// Per (resource, ordered outputs): the lowering, its tape (the Tape evaluator's auxiliary data), its hoisted constants
// (the Kernel evaluator's) and its structure key. A kernel is emitted and compiled per (structure, emit options), and
// production's options are fixed (derivative stream off, Metal's fast math on), so two surfaces of one structure share
// one kernel (kernels.h).
//
// The nodes reach it through the opened scene (FrameData::package, made with the frame's context), never through the
// frame's description: a frame's data holds only what changes per frame (its leaves).
#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "palladion/ir/hash.h"
#include "palladion/ir/resource_fn.h"
#include "palladion/render/expr/lowering.h"
#include "palladion/render/exprnodes/layout.h"
#include "palladion/scene/description.h"

namespace palladion::render::exprnodes {

/// A surface's key: the kernel resource and the ordered output indices.
struct SurfaceKey {
  ir::Hash kernel;
  std::vector<std::uint32_t> outputs;
  std::uint32_t params = 2;  // or 3 of a bend, whose kernel is told a place
  auto operator<=>(const SurfaceKey&) const = default;
};

/// One surface, lowered.
struct Surface {
  SurfaceKey key;
  std::uint32_t leaf_count = 0;
  std::shared_ptr<const expr::Lowered> lowered;
  std::vector<std::uint32_t> tape;       // Tape: the tape's words (tape.h); empty with `tape_error`
  std::vector<std::uint32_t> constants;  // Kernel: the hoisted constants' f32 bits, in Lowered::constants order
  // What it reads of tables (expr/columns.h): the samples of each of Lowered::columns, one copy for all the package's
  // surfaces, and the words of `tape` and of `constants` from which their headers are.
  std::vector<std::shared_ptr<const std::vector<std::uint32_t>>> columns;
  std::uint32_t tape_headers = 0, headers = 0;
  ir::Hash structure;                    // Lowered::structure
  std::uint32_t kernel = 0;              // its index in Package::structures()
  /// Where it is folded (eval/expr_graph.h Fold), each place once: the way that its table is read along, the tape of the place
  /// in the table (x of its three outputs), its own tables in it, and the table's first place, places to a unit, and last entry.
  struct Fold {
    std::uint32_t axis = 0;
    std::vector<std::uint32_t> tape;
    float from = 0, scale = 0, last = 0;
  };
  std::vector<Fold> folds;
  std::uint64_t operations = 0;          // Kernel: operations a sample (operations_of), the evaluate pass's cost count
  std::uint64_t tape_operations = 0;     // Tape: tape instructions a sample runs (tape_operations)
  bool slopes = false;                   // expr::slopes_are_meant
  std::string error;                     // the lowering refused it (then nothing above but the key is set)
  std::string tape_error;                // the tape compiler refused it (the Tape evaluator then refuses the node)
};

class Package {
 public:
  /// The surfaces of `keys`, each lowered once (two parameters: a surface's u and v); `resources` gives the bytes of the
  /// ExprGraph resources, and of the tables that those name, by hash. A key whose resource is missing or is no ExprGraph, or that the lowering refuses, is kept
  /// with its error, so a node of it fails by name.
  static std::shared_ptr<const Package> open(const ir::ResourceFn& resources, std::vector<SurfaceKey> keys);
  /// The surfaces of all of them, each once: what one registry takes for a job over several packages.
  static std::shared_ptr<const Package> join(std::span<const std::shared_ptr<const Package>> packages);
  /// The surface of a draw's kernel and ordered outputs, or null.
  const Surface* find(const ir::Hash& kernel, std::span<const std::uint32_t> outputs, std::uint32_t params = 2) const;
  const std::vector<Surface>& surfaces() const { return surfaces_; }
  /// Distinct structures, in first-use order (the Kernel evaluator's kernels).
  const std::vector<ir::Hash>& structures() const { return structures_; }

 private:
  std::vector<Surface> surfaces_;
  // Asked for every surface of every frame: by the key's own parts, so that asking copies nothing.
  struct Before {
    using is_transparent = void;
    struct Parts {
      const ir::Hash& first;
      std::span<const std::uint32_t> second;
      std::uint32_t params;
    };
    static Parts parts(const SurfaceKey& k) { return {k.kernel, k.outputs, k.params}; }
    static const Parts& parts(const Parts& p) { return p; }
    bool operator()(const auto& a, const auto& b) const {
      const auto &x = parts(a), &y = parts(b);
      if (const auto c = x.first <=> y.first; c != 0) return c < 0;
      if (x.params != y.params) return x.params < y.params;
      return std::ranges::lexicographical_compare(x.second, y.second);
    }
  };
  std::map<SurfaceKey, std::size_t, Before> index_;
  std::vector<ir::Hash> structures_;
  // What `about` has said, by all that it goes by: a surface at rest is asked for in every frame.
  friend std::optional<std::array<float, 6>> about(const Package&, const scene::Kernel&, std::uint32_t);
  mutable std::mutex asked_;
  mutable std::map<ir::Hash, std::optional<std::array<float, 6>>> about_;
};

/// What an evaluator reads of some surfaces beside their leaves, in words of one buffer: every distinct one's tape or constants
/// once, then the samples of every table that they read, once (expr/columns.h).
struct Auxiliary {
  Auxiliary(std::span<const Surface* const> surfaces, bool tape, std::uint64_t from);
  std::vector<std::uint32_t> at;  // each surface's, from the buffer's beginning
  std::uint64_t words = 0;        // where it ends
  void write(std::byte* buffer) const;

 private:
  const std::vector<std::uint32_t>& own(const Surface& s) const { return tape_ ? s.tape : s.constants; }
  bool tape_;
  std::vector<std::pair<const Surface*, std::uint64_t>> distinct_;
  std::map<const std::vector<std::uint32_t>*, std::uint64_t> samples_;
};

/// The Kernel evaluator's operations a sample of a lowering: each scope's nodes, plus a loop body's state moves and
/// control, times the trips of the loops around it, plus one per loop entry; saturating (the evaluate pass's count).
std::uint64_t operations_of(const expr::Lowered& l);
/// The Tape evaluator's instructions a sample runs: every instruction of the tape (tape.h), a loop's body and LoopEnd
/// once per trip; saturating, and UINT64_MAX for a malformed tape.
std::uint64_t tape_operations(const std::vector<std::uint32_t>& words);
/// Saturating arithmetic for work counts.
std::uint64_t sat_add(std::uint64_t a, std::uint64_t b);
std::uint64_t sat_mul(std::uint64_t a, std::uint64_t b);

/// About where a surface lies at one of its shutter steps, in its own space, its least and then its greatest: the box of
/// some of its points, a quarter larger on every side. None where that would take long, or the package can't say.
std::optional<std::array<float, 6>> about(const Package& package, const scene::Kernel& surface, std::uint32_t step);

/// Appends where a folded surface's grid meets its folds, for expr_folds.slang: the ways that it is folded across, the
/// corners from side to side (layout.h), and for each step a bit for each sample along u and then along v, in whole words:
/// whether the line of the grid there lies on an entry of a table.
void put_folds(std::vector<std::uint32_t>& to, const Surface* surface, const scene::Kernel& k, const StreamsLayout& layout);

/// Every distinct (kernel, ordered outputs) of the kernel draws of `frames` with a non-empty grid, in first-use order:
/// the package's surfaces, as its frames name them.
std::vector<SurfaceKey> surfaces_of(std::span<const std::shared_ptr<const scene::FrameDescription>> frames);

}  // namespace palladion::render::exprnodes
