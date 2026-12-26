// The memory of one frame's description (C12 N1, the plan's D20): a worker writes the records that changed, their
// generated paths and the overlay's order into one block, which the description pins and which goes back whole, to be
// used again, when its last holder lets go. So a frame makes and frees no memory of its own for them, whoever lets it
// go and wherever.
//
// What lives in a block and what does not: only what is written for the frame. A record kept for a later frame is moved
// out of it first (Writer::keep), and a memo's outputs were never in it, so nothing kept holds a frame's block. Nothing
// in a block is destroyed one by one, but for what shares something from outside it (owns()).
#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <new>
#include <type_traits>
#include <utility>
#include <vector>

namespace palladion::scene {

class FrameBlocks;

/// One frame's memory, taken from the front to the back by the worker that writes the frame, and read by any thread
/// that holds it once the frame is out.
class FrameBlock {
 public:
  ~FrameBlock();
  FrameBlock(const FrameBlock&) = delete;
  FrameBlock& operator=(const FrameBlock&) = delete;

  void* take(std::size_t bytes, std::size_t align) {
    const std::uintptr_t at = (next_ + (align - 1)) & ~std::uintptr_t(align - 1);
    if (at + bytes > end_) return take_more(bytes, align);
    next_ = at + bytes;
    return taken(at, bytes);
  }
  /// Room for n values, none of them made.
  template <class T>
  T* array(std::size_t n) {
    static_assert(alignof(T) <= kAlign);
    return static_cast<T*>(take(n * sizeof(T), alignof(T)));
  }
  /// What was taken last is free again from `end` on.
  void give_back(void* end);
  /// `made`, a value in this block that shares something from outside it: destroyed when the block is let go.
  template <class T>
  void owns(T* made) {
    owners_.push_back({made, [](void* p) { static_cast<T*>(p)->~T(); }});
  }
  /// `value`, moved into this block, which owns it: the pointer holds nothing.
  template <class T>
  std::shared_ptr<const T> make(T value) {
    T* made = new (array<T>(1)) T(std::move(value));
    owns(made);
    return {std::shared_ptr<const T>(), made};
  }
  /// The bytes taken from it, with what the ends of its chunks lost.
  std::size_t used() const { return bytes() - (end_ - next_); }
  /// The bytes it holds.
  std::size_t bytes() const {
    std::size_t out = 0;
    for (const Chunk& c : chunks_) out += c.bytes;
    return out;
  }

 private:
  friend class FrameBlocks;
  explicit FrameBlock(FrameBlocks& home) : home_(home) {}
  static constexpr std::size_t kAlign = 64;
  struct Chunk {
    std::byte* at;
    std::size_t bytes;
  };
  void* take_more(std::size_t bytes, std::size_t align);
  static void* taken(std::uintptr_t at, std::size_t bytes);
  void free_chunks();
  /// Destroys what it owns and makes it ready to be written again, in one chunk that holds what this frame took.
  void clear();

  FrameBlocks& home_;  // outlives it: whoever lets it go holds its home (FrameBlocks::take)
  std::uintptr_t next_ = 0, end_ = 0;
  std::vector<Chunk> chunks_;
  struct Owner {
    void* made;
    void (*destroy)(void*);
  };
  std::vector<Owner> owners_;
  std::size_t first_ = 0;      // the bytes its first chunk is made with
  std::size_t last_used_ = 0;  // by the frame before
};

/// A worker's blocks: what is held by frames, and the few kept for reuse, the last let go first. A block is taken by the
/// worker and let go by any thread, each once a frame.
class FrameBlocks : public std::enable_shared_from_this<FrameBlocks> {
 public:
  /// Kept for reuse, at most: blocks, and bytes over all of them. What is let go past either is freed.
  static constexpr std::size_t kSpare = 8;
  static constexpr std::size_t kSpareBytes = std::size_t(64) << 20;

  FrameBlocks() = default;
  ~FrameBlocks();
  FrameBlocks(const FrameBlocks&) = delete;
  FrameBlocks& operator=(const FrameBlocks&) = delete;

  std::shared_ptr<FrameBlock> take();
  /// No block is kept for reuse from now on (its worker is gone): those held go as they are let go.
  void close();

  struct Counts {
    std::size_t held = 0, held_bytes = 0;    // by frames, or by the worker
    std::size_t spare = 0, spare_bytes = 0;  // for reuse
    std::uint64_t made = 0, taken = 0;       // blocks made, and frames that took one
  };
  Counts counts() const;

 private:
  friend class FrameBlock;
  void back(FrameBlock* block);
  std::atomic<std::size_t> bytes_{0};  // of every chunk of every block
  mutable std::mutex mutex_;
  std::vector<std::unique_ptr<FrameBlock>> spare_;
  std::size_t spare_bytes_ = 0, held_ = 0;
  std::uint64_t made_ = 0, taken_ = 0;
  bool closed_ = false;
};

/// The allocator of an array a frame may write into its block (a Path32's points, a run's 3D draws):
/// the heap's, or a frame block's, whose memory goes with the block. A copy is the heap's, whatever it
/// was copied from, so what is copied out of a block does not need it.
template <class T>
struct BlockAllocator {
  using value_type = T;
  using propagate_on_container_move_assignment = std::true_type;
  using propagate_on_container_swap = std::true_type;
  using is_always_equal = std::false_type;

  BlockAllocator() = default;
  explicit BlockAllocator(FrameBlock* b) : block(b) {}
  template <class U>
  BlockAllocator(const BlockAllocator<U>& o) : block(o.block) {}
  BlockAllocator select_on_container_copy_construction() const { return {}; }

  T* allocate(std::size_t n) { return block ? block->array<T>(n) : std::allocator<T>{}.allocate(n); }
  void deallocate(T* p, std::size_t n) {
    if (!block) std::allocator<T>{}.deallocate(p, n);
  }
  bool operator==(const BlockAllocator&) const = default;

  FrameBlock* block = nullptr;
};
template <class T>
using BlockArray = std::vector<T, BlockAllocator<T>>;

}  // namespace palladion::scene
