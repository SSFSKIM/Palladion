// The upload staging pool (C1 K2.h), shared by both backends: which chunk an upload is copied into, the size of a new
// chunk, and when a chunk is given back. The backend owns the native memory (allocates, maps, frees, counts it); this
// owns the policy. The bound it keeps is stated in rhi.h, beside SyncCounters::stagingBytesHeld.
#pragma once

#include "palladion/rhi/rhi.h"

#include <bit>
#include <cstdint>
#include <deque>
#include <vector>

namespace palladion::rhi::detail {

namespace staging {
// The smallest chunk. Small uploads share one, so a frame of uniforms takes one chunk, not one per upload.
inline constexpr uint64_t kMinChunk = 4ull << 20;
// A new chunk is rounded up to one of this many sizes per doubling, so a slowly growing frame keeps fitting the chunks
// it has until it grows by an eighth (a ramp adds chunks in the log of its size ratio), at most 12.5% over the request.
inline constexpr uint64_t kSizesPerDoubling = 8;
// An upload takes a free chunk at most this many times the size it would allocate. Once uploads shrink past it, the
// large chunks go idle and are given back instead of being kept busy by small uploads.
inline constexpr uint64_t kFitLimit = 2;
// "Recent": a free chunk that none of the last this many submissions read is given back. A steady pipeline's chunks
// are read every few submissions and never go idle; a burst's surplus (#277's sustained loop of 20 back-to-back
// submissions) is returned within a 64-frame render.
inline constexpr SubmitSerial kIdleSubmissions = 64;
// The floor: up to this many idle kMinChunk chunks stay (16 MiB), so small uploads after a quiet spell allocate
// nothing.
inline constexpr uint32_t kFloorChunks = 4;

// The size of the chunk a request of `request` bytes allocates.
constexpr uint64_t chunkSize(uint64_t request) {
    if (request <= kMinChunk) return kMinChunk;
    const uint64_t step = (uint64_t(1) << (63 - std::countl_zero(request))) / kSizesPerDoubling;
    return (request + step - 1) / step * step;
}
}  // namespace staging

// Chunks move open (filled since the last submission) -> busy (submitted, stamped with the serial that reads them)
// -> free (that serial completed) -> open again, or released. Busy chunks are in serial order, so the free list is
// too (oldest first): the trim and the tie-break read it from the back.
template <class Native>
class StagingPool {
public:
    struct Chunk {
        Native native{};
        uint8_t* mapped = nullptr;
        uint64_t size = 0;        // usable bytes
        uint64_t bytes = 0;       // the memory it holds (what stagingBytesHeld counts), set by the backend
        uint64_t used = 0;
        SubmitSerial serial = 0;  // the last submission that read it
    };
    struct Slice {
        Chunk* chunk = nullptr;  // null: refused (a new chunk was needed and could not be allocated)
        uint64_t offset = 0;
    };

    // Whether an upload of `size` bytes fits the open chunk (else the backend collects first, then calls take).
    bool fits(uint64_t size) const { return !open_.empty() && open_.back().used + size <= open_.back().size; }

    // Room for `size` bytes (a multiple of 16): in the open chunk, else the best-fitting free chunk within kFitLimit
    // (the smallest; on a tie the one read most recently, so the surplus stays idle and is given back), else a new
    // chunk. alloc(Chunk&, uint64_t request, bool retry) -> bool makes one of chunk.size bytes (it may lower size to no
    // less than the request, to meet a device limit) and fills native, mapped and bytes; on failure the idle free
    // chunks are released (release(Chunk&)) and it is tried once more, with retry true (a backend that releases memory
    // lazily makes those releases take effect first).
    template <class Alloc, class Release>
    Slice take(uint64_t size, Alloc&& alloc, Release&& release) {
        if (!fits(size)) {
            const uint64_t want = staging::chunkSize(size);
            size_t best = free_.size();
            for (size_t i = free_.size(); i-- > 0;) {
                const uint64_t s = free_[i].size;
                if (s >= size && s <= staging::kFitLimit * want && (best == free_.size() || s < free_[best].size))
                    best = i;
            }
            Chunk c;
            if (best != free_.size()) {
                c = free_[best];
                free_.erase(free_.begin() + std::ptrdiff_t(best));
            } else {
                c.size = want;
                if (!alloc(c, size, false)) {
                    if (free_.empty()) return {};
                    for (Chunk& f : free_) release(f);
                    free_.clear();
                    c = Chunk{};
                    c.size = want;
                    if (!alloc(c, size, true)) return {};
                }
            }
            c.used = 0;
            open_.push_back(c);
        }
        Chunk& c = open_.back();
        const uint64_t offset = c.used;
        c.used += size;
        return {&c, offset};
    }

    // The open chunks are read by submission `serial`.
    void submitted(SubmitSerial serial) {
        for (Chunk& c : open_) {
            c.serial = serial;
            busy_.push_back(c);
        }
        open_.clear();
    }

    // Every submission through `done` has completed and `last` is the last submitted: completed chunks become free,
    // and free chunks none of the last kIdleSubmissions submissions read are released, but for the floor.
    template <class Release>
    void collect(SubmitSerial done, SubmitSerial last, Release&& release) {
        while (!busy_.empty() && busy_.front().serial <= done) {
            free_.push_back(busy_.front());
            busy_.pop_front();
        }
        uint32_t floor = 0;
        size_t keep = free_.size();  // free_[keep..] are kept, newest last; the rest move down past the released
        for (size_t i = free_.size(); i-- > 0;) {
            Chunk& c = free_[i];
            const bool recent = c.serial + staging::kIdleSubmissions > last;
            if (recent || (c.size == staging::kMinChunk && floor < staging::kFloorChunks)) {
                floor += !recent;
                if (--keep != i) free_[keep] = c;
            } else {
                release(c);
            }
        }
        free_.erase(free_.begin(), free_.begin() + std::ptrdiff_t(keep));
    }

    // Device teardown, once nothing is in flight.
    template <class Release>
    void releaseAll(Release&& release) {
        for (Chunk& c : open_) release(c);
        for (Chunk& c : busy_) release(c);
        for (Chunk& c : free_) release(c);
        open_.clear();
        busy_.clear();
        free_.clear();
    }

    size_t chunks() const { return open_.size() + busy_.size() + free_.size(); }

private:
    std::vector<Chunk> open_;
    std::deque<Chunk> busy_;
    std::vector<Chunk> free_;
};

}  // namespace palladion::rhi::detail
