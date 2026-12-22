// N5 P. One executor per worker (one call at a time); one CpuFrame
// per node in the frame context, shared by all attempts and recordings.
#pragma once
#include <functional>
#include <memory>

#include "palladion/render/coverage2d/outline.h"
#include "palladion/render/coverage2d/record.h"
#include "palladion/scene/description.h"

namespace palladion::render::coverage2d {

// Tile keys serve only a later lookup, and cost a few percent. Skip them
// for a frame nobody will pin or look up.
enum class Keys { Write, Skip };

struct CpuBytes {
  size_t index, words, paint;
};

class CpuStep {
 public:
  Coverage view() const & { return {width_, height_, index_, {words_.get(), word_count_}}; }
  Coverage view() const && = delete;
  std::span<const Paint> paints() const & { return paints_; }
  std::span<const Paint> paints() const && = delete;
  // False: every key is zero, so they equal any other keyless frame's.
  // Never look up in, or from, such a step.
  bool keyed() const { return keyed_; }
  CpuBytes bytes() const;
  // One copy in cpu, from the result retained in sizes. A zero-byte
  // stream may have a nonempty sentinel, which remains untouched.
  void copy_to(std::span<std::byte> index, std::span<std::byte> words, std::span<std::byte> paint) const;
  Overlay finish() const;

 private:
  friend class CpuExecutor;
  friend class CpuFrame;
  int width_ = 0, height_ = 0;
  bool keyed_ = true;
  std::vector<Index> index_;
  uint32_t word_count_ = 0;
  std::unique_ptr<uint32_t[]> words_;
  std::vector<Paint> paints_;
};

class CpuExecutor {
 public:
  // `outlines`: one store for all the workers of a render. Without one
  // every stroke is expanded afresh, to the same bytes.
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

class CpuFrame {
 public:
  CpuFrame(std::shared_ptr<const scene::FrameDescription>, int width, int height, CpuResources resources = {},
           float tolerance = .05f, Keys keys = Keys::Write);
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
