// A gate a test closes on the device's queue and opens from the CPU (Metal only: gate_mtl.mm, through the backend's
// test hook). Work submitted while it is closed does not start on the GPU until it is opened, so what the CPU does in
// between precedes that work by program order.
#pragma once

#include "palladion/rhi/rhi.h"

namespace battery {

using namespace palladion::rhi;

class QueueGate {
public:
    explicit QueueGate(Device&);
    ~QueueGate();  // opens it
    QueueGate(const QueueGate&) = delete;
    QueueGate& operator=(const QueueGate&) = delete;
    void close();  // every later submission waits
    void open();

private:
    struct Impl;
    Device& dev_;
    Impl* impl_;
};

}  // namespace battery
