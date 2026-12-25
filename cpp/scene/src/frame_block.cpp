#include "palladion/scene/frame_block.h"

#include <algorithm>
#include <utility>

#if defined(__SANITIZE_ADDRESS__)
#define PLD_SCENE_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define PLD_SCENE_ASAN 1
#endif
#endif
#ifdef PLD_SCENE_ASAN
#include <sanitizer/asan_interface.h>
#endif

namespace palladion::scene {

namespace {

constexpr std::size_t kFirstChunk = std::size_t(16) << 10;

// What no frame has taken is out of bounds under the address sanitizer, so a read of a frame let go is found.
void forbid([[maybe_unused]] const void* at, [[maybe_unused]] std::size_t bytes) {
#ifdef PLD_SCENE_ASAN
  __asan_poison_memory_region(at, bytes);
#endif
}
void allow([[maybe_unused]] const void* at, [[maybe_unused]] std::size_t bytes) {
#ifdef PLD_SCENE_ASAN
  __asan_unpoison_memory_region(at, bytes);
#endif
}

}  // namespace

FrameBlock::~FrameBlock() { free_chunks(); }

void* FrameBlock::taken(std::uintptr_t at, std::size_t bytes) {
  void* p = reinterpret_cast<void*>(at);
  allow(p, bytes);
  return p;
}

void FrameBlock::give_back(void* end) {
  forbid(end, next_ - reinterpret_cast<std::uintptr_t>(end));
  next_ = reinterpret_cast<std::uintptr_t>(end);
}

void* FrameBlock::take_more(std::size_t bytes, std::size_t align) {
  const std::size_t size = std::max({bytes, chunks_.empty() ? first_ : this->bytes(), kFirstChunk});  // twice as much
  auto* at = static_cast<std::byte*>(::operator new(size, std::align_val_t(kAlign)));
  chunks_.push_back({at, size});
  home_.bytes_.fetch_add(size, std::memory_order_relaxed);
  forbid(at, size);
  next_ = reinterpret_cast<std::uintptr_t>(at);
  end_ = next_ + size;
  return take(bytes, align);
}

void FrameBlock::free_chunks() {
  for (const Chunk& c : chunks_) {
    allow(c.at, c.bytes);
    ::operator delete(c.at, std::align_val_t(kAlign));
    home_.bytes_.fetch_sub(c.bytes, std::memory_order_relaxed);
  }
  chunks_.clear();
  next_ = end_ = 0;
}

void FrameBlock::clear() {
  for (const Owner& o : owners_) o.destroy(o.made);
  owners_.clear();
  const std::size_t now = used(), need = std::max(now, std::exchange(last_used_, now));
  if (chunks_.size() > 1 || bytes() > std::max(4 * need, kFirstChunk)) {
    // Its next frame's first chunk is one that would have held this frame, or one no longer far too large.
    free_chunks();
    first_ = need + need / 4;
  } else if (!chunks_.empty()) {
    next_ = reinterpret_cast<std::uintptr_t>(chunks_[0].at);
    forbid(chunks_[0].at, chunks_[0].bytes);
  }
}

FrameBlocks::~FrameBlocks() = default;

std::shared_ptr<FrameBlock> FrameBlocks::take() {
  std::unique_ptr<FrameBlock> block;
  {
    std::lock_guard lock(mutex_);
    ++taken_;
    ++held_;
    if (spare_.empty()) {
      ++made_;
    } else {
      block = std::move(spare_.back());
      spare_.pop_back();
      spare_bytes_ -= block->bytes();
    }
  }
  if (!block) block.reset(new FrameBlock(*this));
  return {block.release(), [home = shared_from_this()](FrameBlock* b) { home->back(b); }};
}

void FrameBlocks::back(FrameBlock* b) {
  std::unique_ptr<FrameBlock> block(b);
  block->clear();
  const std::size_t bytes = block->bytes();
  std::lock_guard lock(mutex_);
  --held_;
  if (closed_ || spare_.size() >= kSpare || spare_bytes_ + bytes > kSpareBytes) return;
  spare_bytes_ += bytes;
  spare_.push_back(std::move(block));
}

void FrameBlocks::close() {
  std::vector<std::unique_ptr<FrameBlock>> spare;
  std::lock_guard lock(mutex_);
  closed_ = true;
  spare.swap(spare_);
  spare_bytes_ = 0;
}

FrameBlocks::Counts FrameBlocks::counts() const {
  std::lock_guard lock(mutex_);
  return {held_, bytes_.load(std::memory_order_relaxed) - spare_bytes_, spare_.size(), spare_bytes_, made_, taken_};
}

}  // namespace palladion::scene
