// A CPU-released gate on the Metal device's queue (handoff_test.cpp's early hand-off control): every submission made
// after close() waits on the GPU until open() runs.
#include "gate.h"

#include "../../src/metal/test_hooks.h"
#include "palladion/rhi/metal/native.h"

#include <gtest/gtest.h>

namespace battery {

struct QueueGate::Impl {
    id<MTLSharedEvent> event;
    uint64_t value = 0;
};

QueueGate::QueueGate(Device& d, std::chrono::milliseconds maxHold) : dev_(d), impl_(new Impl), maxHold_(maxHold) {
    @autoreleasepool {
        impl_->event = [metal::device(d) newSharedEvent];
    }
}
QueueGate::~QueueGate() {
    open();
    delete impl_;
}
void QueueGate::close() {
    // Before the wait is queued: Metal's time-out may count from then.
    if (closedAt_ == std::chrono::steady_clock::time_point{}) closedAt_ = std::chrono::steady_clock::now();
    @autoreleasepool {
        metal::test::waitOnQueue(dev_, impl_->event, ++impl_->value);
    }
}
void QueueGate::closeBeforePiece(SubmitSerial s, uint32_t piece, bool separate) {
    if (closedAt_ == std::chrono::steady_clock::time_point{}) closedAt_ = std::chrono::steady_clock::now();
    @autoreleasepool {
        metal::test::holdPiece(dev_, s, piece, impl_->event, ++impl_->value, separate);
    }
}
void QueueGate::open() {
    @autoreleasepool {
        if (impl_->event.signaledValue < impl_->value) impl_->event.signaledValue = impl_->value;
    }
    if (closedAt_ == std::chrono::steady_clock::time_point{}) return;
    const auto held = std::chrono::steady_clock::now() - closedAt_;
    closedAt_ = {};
    if (held > maxHold_)
        ADD_FAILURE() << "the queue gate was held "
                      << std::chrono::duration_cast<std::chrono::milliseconds>(held).count() << " ms, past its "
                      << maxHold_.count() << " ms: Metal may have released the work behind it (gate.h)";
}

}  // namespace battery
