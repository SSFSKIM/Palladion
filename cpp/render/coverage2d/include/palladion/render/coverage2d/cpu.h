// N5 P. One executor per worker (one call at a time); one CpuFrame
// per node in the frame context, shared by all attempts and recordings.
#pragma once
#include <functional>
#include <memory>
#include <mutex>

#include "palladion/render/coverage2d/groups.h"
#include "palladion/render/coverage2d/outline.h"
#include "palladion/render/coverage2d/record.h"
#include "palladion/scene/description.h"

namespace palladion::render::coverage2d {

// Tile keys serve only a later lookup, and cost a few percent. Skip them
// for a frame nobody will pin or look up. Such a frame takes no part in
// reuse either.
enum class Keys { Write, Skip };

struct CpuBytes {
  size_t index, words, paint;
};

// What a reader of a tile's record will loop over, noted while it is drawn
// and copied with it, so that nobody walks the records to find out.
struct TileCounts {
  static constexpr uint32_t kLevels = 2047;  // or more
  uint32_t entries : 31;
  uint32_t edged : 1;     // any of them
  uint32_t simple : 10;   // pixels touched by one entry
  uint32_t complex : 10;  // complex pixels
  uint32_t levels : 11;   // the most held at once: 1 without a group, more by each and its mask
  uint32_t grouped : 1;   // a group left something: a level, a clip with an edge here, or a draw that took it over
  uint32_t masks;         // over the complex pixels, the entries touching each
  uint32_t deepest;       // the most of them at one pixel
  bool operator==(const TileCounts&) const = default;
};
static_assert(sizeof(TileCounts) == 16);

struct StepLayers;  // layer_view.h

class CpuStep {
 public:
  Coverage view() const & { return {width_, height_, index_, {words_.get(), word_count_}}; }
  Coverage view() const && = delete;
  Paints paints() const & { return {paints_, placed_.gradients, base_, groups_.groups.empty() ? nullptr : &groups_, placed_.pictures, placed_.nets.placed, placed_.forms, placed_.edges, above_}; }
  Paints paints() const && = delete;
  // By tile. Those of an empty tile are not set.
  std::span<const TileCounts> counts() const & { return {counts_.get(), index_.size()}; }
  std::span<const TileCounts> counts() const && = delete;
  // False: every key is zero, so they equal any other keyless frame's.
  // Never look up in, or from, such a step.
  bool keyed() const { return keyed_; }
  // Taken from an earlier step: tiles copied, and draws whose geometry was
  // neither read nor binned again.
  size_t reused() const { return reused_; }
  size_t reused_draws() const { return reused_draws_; }
  CpuBytes bytes() const;
  size_t kept_bytes() const;  // all that it holds
  // One copy in cpu, from the result retained in sizes. A zero-byte
  // stream may have a nonempty sentinel, which remains untouched.
  void copy_to(std::span<std::byte> index, std::span<std::byte> words, std::span<std::byte> paint) const;
  Overlay finish() const;

 private:
  friend class CpuExecutor;
  friend class CpuFrame;
  int width_ = 0, height_ = 0;
  bool keyed_ = true;
  size_t reused_ = 0, reused_draws_ = 0;
  std::vector<Index> index_;
  uint32_t word_count_ = 0;
  std::unique_ptr<uint32_t[]> words_;
  std::vector<Paint> paints_;
  Placed placed_;
  std::optional<C4> base_;
  bool above_ = false;
  GroupTable groups_;
  std::unique_ptr<TileCounts[]> counts_;
};

// One stream's reuse, shared by its workers. Holds one finished step, the
// last to have started of those that finished, and its draws' segments by
// tile, kept for draws seen in two steps. A new step takes over the segments
// of each such draw whose geometry and place are the same, copies the tiles
// that the same draws make or whose keys match, and draws the rest. The
// bytes are those of a fresh step.
//
// A step owns its copies. Draws' segments are shared between steps, each
// draw's on its own, so nothing refers back to an older step. What is held
// pins neither a description nor its resources. A step never waits for
// another: a later shutter step finds an earlier one only if that has
// finished.
class CpuReuse {
 public:
  // Check: also bin every draw and draw every tile that would be taken, and
  // throw std::logic_error if a word differs.
  enum class Mode { Copy, Check };
  explicit CpuReuse(Mode mode = Mode::Copy) : mode_(mode) {}
  // Forget the finished step; the next one is drawn in full.
  void clear();
  size_t bytes() const;  // of the finished step held here, and its draws

 private:
  friend class CpuFrame;
  friend class CpuExecutor;
  struct Held;
  struct Turn {
    uint64_t number;
    std::shared_ptr<const Held> from;
  };
  Turn begin();
  void finished(uint64_t number, std::shared_ptr<const Held> step);

  const Mode mode_;
  mutable std::mutex mutex_;
  std::shared_ptr<const Held> newest_;
  uint64_t begun_ = 0, newest_number_ = 0;
};

class CpuExecutor {
 public:
  // `outlines`: one store for all the workers of a render, used for frames
  // that bring none. Without one every stroke is expanded afresh, to the
  // same bytes.
  explicit CpuExecutor(int threads = 1, std::shared_ptr<OutlineStore> outlines = nullptr);
  ~CpuExecutor();

 private:
  friend class CpuFrame;
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

// Synchronous lookup in immutable, pinned package data. No loop calls.
// The lookup and its captures must remain valid across overlapping steps.
using CpuResources = std::function<std::span<const uint8_t>(const ir::Hash&)>;

// Optional diagnostic, written only by the invocation which actually
// builds. A tile task is not an interruption point of the calling sizes.
struct CpuProfile {
  uint64_t geometry_ns, lists_ns, tiles_ns, pack_ns;
  uint64_t key_replay_ns;  // wall time to recompute the busy tiles' keys from finished lists; in no phase above, 0 without keys
  size_t strokes, outlines_built;  // strokes drawn, and those whose outline no store held
  std::vector<uint64_t> tile_ns;  // row-major, zero for empty tiles
};

class SoftStore;    // soft.h

// Workers can outlive a render, so the render's stores come with its frames. Without a store of blurred pictures a frame
// that has them makes its own. `layers`: by step, where kept ones are read (FrameLayers::read). `above`: no sum of colours
// stops at white, up to kAboveWhite, and a brightness may be above 1 (paint_layout.h, ABOVE_BITS);
// so it is of every step that says so itself (scene::OverlayStep::above). Such a one reuses none.
class CpuFrame {
 public:
  CpuFrame(std::shared_ptr<const scene::FrameDescription>, int width, int height, CpuResources resources = {},
           float tolerance = kCurveTolerance, Keys keys = Keys::Write, std::shared_ptr<CpuReuse> reuse = nullptr,
           std::shared_ptr<OutlineStore> outlines = nullptr, SoftStore* soft = nullptr,
           std::shared_ptr<const std::vector<StepLayers>> layers = nullptr, bool above = false);
  ~CpuFrame();
  // Index into the description's overlay steps, not the expanded shutter.
  const CpuStep& sizes(size_t step, CpuExecutor& worker, CpuProfile* profile = nullptr) const &;
  const CpuStep& sizes(size_t, CpuExecutor&, CpuProfile* = nullptr) const && = delete;
  // cpu needs no worker lease. Throws before successful sizing.
  const CpuStep& prepared(size_t step) const &;
  const CpuStep& prepared(size_t) const && = delete;
  size_t retained_bytes() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};
}  // namespace palladion::render::coverage2d
