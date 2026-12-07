#include "palladion/rhi/frames.h"

#include <algorithm>

namespace palladion::rhi {

FrameSlots::FrameSlots(Device& dev, uint32_t slots) : dev_(dev), serials_(std::max(1u, slots), 0) {}

uint32_t FrameSlots::acquire() {
    const uint32_t slot = next_;
    next_ = (next_ + 1) % slots();
    if (serials_[slot]) dev_.wait(serials_[slot]);
    return slot;
}

void FrameSlots::release(uint32_t slot, SubmitSerial last, std::function<void()> retired) {
    serials_[slot] = last;
    last_ = std::max(last_, last);
    if (retired) dev_.notifyCompleted(last, std::move(retired));
}

void FrameSlots::drain() {
    if (last_) dev_.wait(last_);
}

}  // namespace palladion::rhi
