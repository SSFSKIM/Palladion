// The paths of the front passes' input: how one is packed, and how they are
// kept. A picture's new paths lie one after another in a few chunks of
// memory, which the store takes as they are and drops as they are, so that a
// film whose paths all change in every picture pays next to nothing for them.
#pragma once
#include <atomic>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <span>
#include <vector>

#include "palladion/curve/stroke.h"
#include "palladion/render/coverage2d/bin.h"

namespace palladion::render::coverage2d::bin {
struct Refused { const char* why; };

// A frame's draws and kept paths lie all over the heap, and a host that draws
// many frames at once has few of them in its caches: most of its time
// would be waiting for one after the other.
inline void soon(const void* at, size_t bytes) {
  if (!at) return;  // an empty slot of the store's table
  for (size_t i=0; i<bytes; i+=64) __builtin_prefetch(static_cast<const char*>(at)+i);
}

// What a path's words depend on, by its bits: a fill's geometry (its kind and
// hash), and for a stroke everything else in its OutlineKey.
struct PathName {
  uint64_t hash = 0;  // for a table
  std::span<const uint32_t> words;
};
void append_name(scene::GeometryRef::Kind, const ir::Hash&, std::vector<uint32_t>&);
void append_name(const OutlineKey&, std::vector<uint32_t>&);
bool is_stroke(const PathName&);
void outline_key(const PathName&, OutlineKey&);  // of a stroke's: what it was made from
uint64_t name_hash(std::span<const uint32_t>);

struct PathEntry {
  PathName name;
  PathWords path;
};

struct alignas(64) Line { std::byte bytes[64]; };
// Memory of paths that are drawn once, which goes from picture to picture and
// so stays in the caches, where fresh memory for each would not be.
struct ChunkPool {
  static constexpr size_t kSize = size_t(1) << 18, kMost = 256;
  std::mutex m;
  std::vector<std::unique_ptr<Line[]>> free;
};
struct Chunk {
  explicit Chunk(size_t size);
  explicit Chunk(std::shared_ptr<ChunkPool>);
  ~Chunk();
  Chunk(const Chunk&) = delete;
  std::shared_ptr<ChunkPool> pool;  // where the memory goes
  std::unique_ptr<Line[]> memory;
  std::byte *at, *end;
  size_t size;
  std::vector<const PathEntry*> entries;  // that lie in it
};
class Chunks {
 public:
  explicit Chunks(std::shared_ptr<ChunkPool> pool = nullptr) : pool_(std::move(pool)) {}
  const PathEntry* pack(const PathName&, const scene::Path32&);  // throws Refused, std::invalid_argument
  const PathEntry* pack(const PathName&, const curve::Contours&);
  const PathEntry* copy(const PathEntry&);
  const std::vector<std::shared_ptr<Chunk>>& all() const { return chunks_; }

 private:
  struct Layout;
  // Room for a path of up to `verbs` and `points`; `finish` gives back what it left.
  Layout begin(const PathName&, size_t verbs, size_t points);
  const PathEntry* finish(Layout&, size_t verbs, uint32_t lines);  // `lines`: without a break
  std::shared_ptr<ChunkPool> pool_;
  std::vector<std::shared_ptr<Chunk>> chunks_;
  size_t next_ = size_t(1) << 12;
};

// Open addressing, insert only, read and written by all workers at once: an
// entry is whole before its slot shows it. The top 16 bits of a slot, which no
// address of a program uses, are its hash's, so that a probe reads few entries
// but the one it is after.
struct PathStore::Table {
  explicit Table(size_t slots);
  const PathEntry* find(const PathName&) const;
  void insert(const PathEntry*);  // unless its name is there; the caller has seen to the room
  static const PathEntry* entry(uint64_t slot) { return reinterpret_cast<const PathEntry*>(slot<<16>>16); }
  const std::atomic<uint64_t>& slot(uint64_t hash) const { return slots[hash&mask]; }

  struct Free { void operator()(void* p) const { std::free(p); } };
  std::unique_ptr<std::atomic<uint64_t>[],Free> slots;  // 0: free
  size_t mask;
  size_t count = 0, bytes = 0;                 // under the store's lock
  std::vector<std::shared_ptr<Chunk>> chunks;  // likewise
};
}  // namespace palladion::render::coverage2d::bin
