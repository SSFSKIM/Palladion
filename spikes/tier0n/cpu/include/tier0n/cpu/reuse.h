// Coverage reuse across frames (C0+): production's strips depend only on the geometry part of a frame, so a
// frame whose geometry key equals the last frame's keeps the last strip buffer and recomputes only its paints
// (48 bytes a visible draw); a frame whose paints are equal too changes nothing.
//
// What the key holds (everything the strip bytes depend on; strips.cpp, overlay.cpp):
//   frame size; mode; wide-tile width (the strip bytes depend on it); flattening tolerance; the sample pattern;
//   per draw in paint order: whether it shows (production drops a draw whose folded colour alpha, the float32
//   product of colour alpha and opacity, is exactly 0, or whose path is empty: paint indices are sequential
//   over the draws that show, so one draw fading to 0 shifts every later command's paint index), and for a draw
//   that shows its path content, device transform and fill rule.
// Not in the key, because the strips do not read them: colour, opacity above zero, the opaque flag (alpha
// exactly 1, which only the resolve reads from the paint), entity. In the PDL replay strokes arrive expanded
// to their outline paths, so the path content covers stroke width, join, cap and miter; on the snapshot path
// (overlay.cpp) the key would hold the local path, stroke style and scene map instead, or the expanded path's
// content. One step per frame here; a frame of n shutter steps keys each step.
#pragma once
#include <cstdint>
#include <unordered_map>
#include <vector>

#include "palladion/render/tier0/strips.h"
#include "tier0n/cpu/fast.h"

namespace tier0n::cpu {

struct Key128 {
  uint64_t a = 0, b = 0;
  friend bool operator==(const Key128&, const Key128&) = default;
};

// 128-bit hash of bytes (two 64-bit lanes); not cryptographic.
Key128 hash_bytes(const void* p, size_t n, uint64_t seed = 0);
Key128 path_content_hash(const palladion::curve::Path& p);

// Resident paths: each path's content hash, computed once (production's PathData resources carry theirs).
class PathHashes {
 public:
  void bind(const std::vector<palladion::curve::Path>& paths);  // the scene's resident paths
  Key128 get(const palladion::curve::Path* p);                  // bound paths by index, others hashed and remembered

 private:
  const palladion::curve::Path* base_ = nullptr;
  size_t n_ = 0;
  std::vector<Key128> h_;
  std::unordered_map<const palladion::curve::Path*, Key128> other_;
};

class ReusingBuilder {
 public:
  enum Class { kNothing = 0, kPaint = 1, kGeometry = 2 };
  // production: rebuild with production's StripBuilder (the control "present Tier 0 plus the cache");
  // otherwise with C0+'s FastBuilder. The key and paints run in parallel on the same threads.
  explicit ReusingBuilder(int threads = 0, bool production = false);
  int threads() const { return production_ ? pool_.size() : fast_.threads(); }
  PathHashes& paths() { return paths_; }
  // Per-row reuse inside a rebuild (C0+'s builder only): rows and items whose keys are unchanged are kept.
  void set_rows(bool on) { rows_ = on && !production_; }
  const RowReuseStats& row_stats() const { return fast_.row_stats(); }
  // The frame's strips: the cached buffer when the key equals the last frame's (its paints replaced when
  // they differ), else a fresh build. The buffer is the builder's, valid until the next call. `content`:
  // hash every path's bytes this frame (the per-frame display-list regime) instead of the resident hashes.
  const t0::StripBuffer& build(const t0::DisplayList& list, const t0::Config& config, Class* cls, bool content = false);
  double key_ms = 0, paints_ms = 0, build_ms = 0;  // the last call's

 private:
  void parallel(int n, const std::function<void(int, int)>& f);
  Key128 key(const t0::DisplayList& list, const t0::Config& config, bool content);
  FastBuilder fast_;
  t0::ThreadPool pool_;
  t0::StripBuilder prod_;
  bool production_;
  PathHashes paths_;
  bool have_ = false;
  Key128 key_;
  t0::StripBuffer cache_;
  std::vector<Key128> chunk_keys_, draw_keys_;
  bool rows_ = false;
  std::vector<uint32_t> chunk_visible_;
  std::vector<t0::Paint> paints_tmp_;
};

}  // namespace tier0n::cpu
