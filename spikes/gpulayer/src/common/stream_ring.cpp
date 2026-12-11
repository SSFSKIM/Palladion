// StreamRing (palladion/gpu/gpu.h).
#include <stdexcept>

#include "palladion/gpu/gpu.h"

namespace palladion::gpu {

void StreamRing::retire(bool block, uint64_t need) {
    const uint64_t cap = arena_->desc.size;
    while (!spans_.empty()) {
        const Span& s = spans_.front();
        const bool done = dev_.completed(s.serial);
        if (!done) {
            if (!block || head_ + need - tail_ <= cap) return;
            dev_.settle(s.serial);
        }
        tail_ = s.end;
        spans_.erase(spans_.begin());
    }
}

StreamAlloc StreamRing::alloc(uint64_t size, uint64_t align) {
    const uint64_t cap = arena_->desc.size;
    if (size > cap) throw std::length_error("StreamRing: a request larger than the ring");
    if (align == 0) align = 1;
    uint64_t pos = (head_ + align - 1) / align * align;
    if (pos % cap + size > cap) pos = (pos / cap + 1) * cap;  // wrap: never straddle the end
    const uint64_t need = pos + size - head_;
    if (pos + size - open_ > cap) throw std::length_error("StreamRing: one batch larger than the ring");
    retire(false, 0);
    if (pos + size - tail_ > cap) retire(true, need);
    if (pos + size - tail_ > cap) throw std::length_error("StreamRing: no room once every closed batch retired");
    head_ = pos + size;
    StreamAlloc a;
    a.arena = arena_;
    a.offset = pos % cap;
    a.cpu = arena_->cpu + a.offset;
    a.gpu = arena_->gpu + a.offset;
    return a;
}

void StreamRing::close(SubmitSerial serial) {
    if (head_ == open_) return;
    spans_.push_back({open_, head_, serial});
    open_ = head_;
}

}  // namespace palladion::gpu
