#include "palladion/rhi/frames.h"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <mutex>

namespace palladion::rhi {

// Which slots have a callback that has not returned yet.
struct FrameSlots::Retiring {
    std::mutex mutex;
    std::condition_variable cv;
    std::vector<bool> pending;
    void waitFor(uint32_t slot) {
        std::unique_lock lock(mutex);
        cv.wait(lock, [&] { return !pending[slot]; });
    }
};

FrameSlots::FrameSlots(Device& dev, uint32_t slots)
    : dev_(dev), serials_(std::max(1u, slots), 0), retiring_(std::make_shared<Retiring>()) {
    retiring_->pending.assign(serials_.size(), false);
}

FrameSlots::~FrameSlots() { drain(); }

uint32_t FrameSlots::acquire() {
    const uint32_t slot = next_;
    next_ = (next_ + 1) % slots();
    if (serials_[slot]) dev_.settle(serials_[slot]);  // reuse orders only: the frame's reader checked its outcome
    retiring_->waitFor(slot);
    return slot;
}

void FrameSlots::release(uint32_t slot, std::span<const SubmitSerial> serials, std::function<void(SubmitOutcome)> retired) {
    const SubmitSerial last = serials.empty() ? 0 : serials.back();
    serials_[slot] = last;
    last_ = std::max(last_, last);
    if (!retired || !last) return;
    {
        std::lock_guard lock(retiring_->mutex);
        retiring_->pending[slot] = true;
    }
    // The earlier submissions' outcomes reach the last one's callback: callbacks registered in serial order run in
    // that order (Device::notifyCompleted).
    auto failed = std::make_shared<std::atomic<bool>>(false);
    for (size_t i = 0; i + 1 < serials.size(); ++i)
        dev_.notifyCompleted(serials[i], [failed](SubmitOutcome o) {
            if (o == SubmitOutcome::Failed) failed->store(true);
        });
    dev_.notifyCompleted(last, [r = retiring_, slot, failed, fn = std::move(retired)](SubmitOutcome outcome) {
        fn(failed->load() ? SubmitOutcome::Failed : outcome);
        {
            std::lock_guard lock(r->mutex);
            r->pending[slot] = false;
        }
        r->cv.notify_all();
    });
}

void FrameSlots::drain() {
    if (last_) dev_.settle(last_);
    for (uint32_t s = 0; s < slots(); ++s) retiring_->waitFor(s);
}

}  // namespace palladion::rhi
