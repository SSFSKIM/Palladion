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
#include <unordered_map>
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
  std::vector<uint32_t> curves_;  // of the outline at hand, by curve, where its points begin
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

// A stroke's outline takes up to a thousand times what a lookup does, and the
// frames that a video starts with are made at once and draw the same strokes.
// So the worker that is first to ask for one that is not kept outlines it. The
// others go on to the next that nobody has, and take what they left from
// whoever made it: together they outline each once, side by side.
struct PathStore::Strokes {
  enum State : uint32_t { Making, Made, Left };
  struct One {
    std::span<const uint32_t> name;  // the maker's own, for as long as it is in `now`
    const PathEntry* entry = nullptr;
    std::shared_ptr<const void> in;  // what the entry lies in
    std::atomic<uint32_t> state{Making};
    bool asked = false;              // by others too, so it is to be kept
  };
  std::mutex m;
  std::unordered_multimap<uint64_t, std::shared_ptr<One>> now;  // by the name's hash
  std::atomic<uint64_t> outlined{0};
};
// One build's part in that. It ends once the build has kept what it made, so
// that a stroke is found here or there; what it has not made by then, since it
// threw, the others make themselves.
class Outlining {
 public:
  explicit Outlining(PathStore* store) : at_(store ? &store->strokes() : nullptr) {}
  Outlining(const Outlining&) = delete;
  ~Outlining() { end(); }
  // Whether path i is this build's to outline; `made` is then to follow. If
  // not, another has it, and it is one of others().
  bool mine(const PathName&, uint32_t i);
  void made(const PathEntry*, std::shared_ptr<const void> in);
  struct Other {
    uint32_t path;
    std::shared_ptr<PathStore::Strokes::One> one;
    bool take() const;  // waits for it; false: its maker left it
  };
  const std::vector<Other>& others() const { return others_; }
  // Of those that lie in `in`, the ones that others have asked for.
  std::vector<const PathEntry*> asked(const std::vector<std::shared_ptr<Chunk>>& in) const;
  void end();

 private:
  PathStore::Strokes* at_;
  std::vector<std::pair<uint64_t, std::shared_ptr<PathStore::Strokes::One>>> own_;
  std::vector<Other> others_;
};
// Of a step the draws' paths and maps alone (sweep.h): nothing of its paints or bounds, and no draw whose place is its paint's.
Upload outlines_of(const scene::FrameDescription&, size_t step, int width, int height, const CpuResources&, float tolerance, PathStore* kept);
}  // namespace palladion::render::coverage2d::bin
