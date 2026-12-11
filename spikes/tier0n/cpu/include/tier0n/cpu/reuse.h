// Coverage reuse across frames (C0+): production's strips depend only on the geometry part of a frame
// (frame size, mode, width, tolerance, sample positions, and per visible draw in paint order its path,
// device transform and fill rule); colour, opacity (above zero) and entity live only in the paints table.
// So a frame whose geometry key equals the last frame's keeps the last strip buffer and recomputes only
// its paints (48 bytes a visible draw); a frame whose paints are equal too changes nothing.
// Edges: an opacity reaching 0 leaves the visible set, which is in the key (a geometry frame); an alpha
// reaching or leaving 1 changes only the paint's opaque flag (a paint frame).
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

// 128-bit hash of bytes (two independent 64-bit lanes); not cryptographic.
Key128 hash_bytes(const void* p, size_t n, uint64_t seed = 0);

// A path's content hash, computed once per path object and remembered (a resident path's hash is known
// once: the package's PathData hash plays this part in production).
class PathHashes {
 public:
  Key128 get(const palladion::curve::Path* p);
  size_t size() const { return cache_.size(); }

 private:
  std::unordered_map<const palladion::curve::Path*, Key128> cache_;
};

// The geometry key of a display list. With `content` true every visible draw's path bytes are hashed now
// (the per-frame display-list regime); otherwise through `paths` (the resident regime).
Key128 geometry_key(const t0::DisplayList& list, const t0::Config& config, PathHashes& paths, bool content);

class ReusingBuilder {
 public:
  enum Class { kNothing = 0, kPaint = 1, kGeometry = 2 };
  // production: rebuild with production's StripBuilder (the control "present Tier 0 plus the cache"); otherwise
  // with C0+'s FastBuilder.
  explicit ReusingBuilder(int threads = 0, bool production = false)
      : fast_(production ? 1 : threads), pool_(production ? threads : 1), prod_(pool_), production_(production) {}
  int threads() const { return production_ ? pool_.size() : fast_.threads(); }
  // The frame's strips in `out` (kept from the last call when the key is equal). Throws as build does.
  Class build(const t0::DisplayList& list, const t0::Config& config, t0::StripBuffer& out, bool content_hash = false);
  double key_ms = 0, paints_ms = 0, build_ms = 0;  // the last call's
  FastBuilder& fast() { return fast_; }

 private:
  FastBuilder fast_;
  t0::ThreadPool pool_;
  t0::StripBuilder prod_;
  bool production_;
  PathHashes paths_;
  bool have_ = false;
  Key128 key_;
  std::vector<t0::Paint> paints_tmp_;
};

}  // namespace tier0n::cpu
