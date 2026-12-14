// The backends' free lists: a handle (a command buffer, an allocator, a command pool, a table, a chunk) or an index (a
// descriptor slot, a table entry) has one owner at a time, and the free list is that owner while nothing else holds it.
// A handle given back while the list already holds it is a defect of its owners' bookkeeping: carried on, two later
// owners would record into one object, which the platform's debug layer may catch and nothing else does. So each give
// is checked, and a second give is a named fatal on every build, validated or not, with the pool's name and the value
// in the message, so the log line finds the owner. Plain C++ so the CPU tests judge it (tests/pools_test.cpp).
//
// A give is on the frame's path (a list's destructor, a completion) and stays O(1) however much the list holds: a
// handle's membership is an open-addressed set beside the list, an index's a bit. Neither allocates once the list has
// reached its largest size. The caller holds its own lock (a backend gives back into several lists under one).
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <utility>
#include <vector>

namespace palladion::gpu::detail {

[[noreturn]] inline void poolFatal(const char* pool, const char* what, uint64_t value) {
    std::fprintf(stderr, "palladion gpu: %s: 0x%llx %s\n", pool, (unsigned long long)value, what);
    std::fflush(stderr);
    std::abort();
}

// A set of nonzero 64-bit keys: linear probing at most half full, deletion by backward shift (no tombstones, so a
// probe's length depends only on the load). `probes` counts the slots looked at, for the CPU test of a give's work.
class KeySet {
public:
    bool insert(uint64_t k) {
        if (2 * (size_ + 1) > slots_.size()) grow();
        for (size_t i = home(k);; i = next(i)) {
            ++probes;
            if (slots_[i] == k) return false;
            if (slots_[i] == 0) {
                slots_[i] = k, ++size_;
                return true;
            }
        }
    }
    bool erase(uint64_t k) {
        if (slots_.empty()) return false;
        size_t i = home(k);
        for (;; i = next(i)) {
            ++probes;
            if (slots_[i] == 0) return false;
            if (slots_[i] == k) break;
        }
        // Backward shift: each later key of the run moves into the hole unless its home lies cyclically in (hole, it].
        for (size_t j = next(i);; j = next(j)) {
            if (slots_[j] == 0) break;
            const size_t h = home(slots_[j]);
            if (((j - h) & mask()) >= ((j - i) & mask())) slots_[i] = slots_[j], i = j;
        }
        slots_[i] = 0, --size_;
        return true;
    }
    void clear() { slots_.assign(slots_.size(), 0), size_ = 0; }
    size_t size() const { return size_; }
    size_t capacity() const { return slots_.size(); }
    uint64_t probes = 0;

private:
    static uint64_t mix(uint64_t k) {  // splitmix64's finaliser: aligned pointers' low bits are all zero
        k ^= k >> 30, k *= 0xbf58476d1ce4e5b9ull;
        k ^= k >> 27, k *= 0x94d049bb133111ebull;
        return k ^ (k >> 31);
    }
    size_t mask() const { return slots_.size() - 1; }
    size_t home(uint64_t k) const { return size_t(mix(k)) & mask(); }
    size_t next(size_t i) const { return (i + 1) & mask(); }
    void grow() {
        std::vector<uint64_t> old = std::exchange(slots_, std::vector<uint64_t>(std::max<size_t>(16, 2 * slots_.size()), 0));
        size_ = 0;
        for (uint64_t k : old)
            if (k) insert(k);
    }
    std::vector<uint64_t> slots_;
    size_t size_ = 0;
};

// A free list of handles. `Key` maps a handle to a nonzero 64-bit identity (its pointer, its Vulkan handle); a null
// handle is never given (the caller keeps it out). take() hands out the last given (warm in caches), or H{} if empty.
template <class H, class Key>
class HandlePool {
public:
    explicit HandlePool(const char* name) : name_(name) {}
    H take() {
        if (free_.empty()) return H{};
        H h = std::move(free_.back());
        free_.pop_back();
        held_.erase(Key{}(h));
        return h;
    }
    // Whether it was kept: a pool that keeps nothing answers false, and the caller lets the handle go.
    bool give(H h) {
        const uint64_t k = Key{}(h);
        if (k == 0) poolFatal(name_, "(a null handle) given back", 0);
        if (keepsNothing_) return false;
        if (!held_.insert(k)) poolFatal(name_, "given back while already in the pool", k);
        free_.push_back(std::move(h));
        return true;
    }
    // From here on nothing given back is kept, so every take finds it empty and the caller makes a fresh handle (Metal's
    // command buffers under validation, device_mtl.mm). Set once, before the first give.
    void keepNothing() { keepsNothing_ = true; }
    bool keepsNothing() const { return keepsNothing_; }
    void clear() { free_.clear(), held_.clear(); }
    size_t size() const { return free_.size(); }
    bool empty() const { return free_.empty(); }
    auto begin() { return free_.begin(); }
    auto end() { return free_.end(); }
    const KeySet& keys() const { return held_; }  // the CPU test's view of the work and the storage
    size_t capacity() const { return free_.capacity(); }

private:
    const char* name_;
    std::vector<H> free_;
    KeySet held_;
    bool keepsNothing_ = false;
};

// A free list of dense indices in [first, cap): one bit per index handed out says whether the list holds it. take()
// hands out a freed index, else the next never used, else `none`. Giving an index never handed out, or one already
// free, is a named fatal (two textures on one slot or entry: wrong pixels no validation names).
class IndexPool {
public:
    explicit IndexPool(const char* name) : name_(name) {}
    // The range, set once before the first take (a backend learns its cap as it opens). Sized here, never again.
    void limit(uint32_t first, uint32_t cap) {
        first_ = next_ = first, cap_ = cap;
        free_.clear();
        bits_.assign((size_t(cap) + 63) / 64, 0);
    }
    uint32_t take(uint32_t none) {
        if (!free_.empty()) {
            const uint32_t i = free_.back();
            free_.pop_back();
            bits_[i >> 6] &= ~(uint64_t(1) << (i & 63));
            return i;
        }
        return next_ < cap_ ? next_++ : none;
    }
    void give(uint32_t i) {
        if (i < first_ || i >= next_) poolFatal(name_, "freed but never handed out", i);
        uint64_t& w = bits_[i >> 6];
        const uint64_t b = uint64_t(1) << (i & 63);
        if (w & b) poolFatal(name_, "freed while already free", i);
        w |= b;
        free_.push_back(i);
    }
    size_t size() const { return free_.size(); }

private:
    const char* name_;
    uint32_t first_ = 0, next_ = 0, cap_ = 0;
    std::vector<uint32_t> free_;
    std::vector<uint64_t> bits_;
};

}  // namespace palladion::gpu::detail
