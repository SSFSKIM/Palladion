// A CPU-released gate on the Metal device's queue (handoff_test.cpp's early hand-off control): every submission made
// after close() waits on the GPU until open() runs.
#include "gate.h"

#include "../../src/metal/test_hooks.h"
#include "palladion/rhi/metal/native.h"

namespace battery {

struct QueueGate::Impl {
    id<MTLSharedEvent> event;
    uint64_t value = 0;
};

QueueGate::QueueGate(Device& d) : dev_(d), impl_(new Impl) {
    @autoreleasepool {
        impl_->event = [metal::device(d) newSharedEvent];
    }
}
QueueGate::~QueueGate() {
    open();
    delete impl_;
}
void QueueGate::close() {
    @autoreleasepool {
        metal::test::waitOnQueue(dev_, impl_->event, ++impl_->value);
    }
}
void QueueGate::open() {
    @autoreleasepool {
        if (impl_->event.signaledValue < impl_->value) impl_->event.signaledValue = impl_->value;
    }
}

}  // namespace battery
