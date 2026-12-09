// A gate a test closes on the device's queue and opens from the CPU (Metal only: gate_mtl.mm, through the backend's
// test hook). Work submitted while it is closed does not start on the GPU until it is opened, so what the CPU does in
// between precedes that work by program order.
//
// It holds for at most `maxHold` (2 s unless a case states its own): open() fails the case past it. Metal releases a
// queued wait that is held too long, silently, and the work behind it runs (measured 3.9 to 4.2 s on the mini, rhi.h at
// writeTimestamp), so a gate held that long no longer holds anything back and the case would prove nothing.
#pragma once

#include "palladion/rhi/rhi.h"

#include <chrono>

namespace battery {

using namespace palladion::rhi;

class QueueGate {
public:
    explicit QueueGate(Device&, std::chrono::milliseconds maxHold = std::chrono::seconds(2));
    ~QueueGate();  // opens it
    QueueGate(const QueueGate&) = delete;
    QueueGate& operator=(const QueueGate&) = delete;
    void close();  // every later submission waits
    // Submission `s` (not yet submitted) runs its command buffers before `piece` (a piece per timestamp, then the
    // last); that piece and everything after it wait. `separate`: an empty commit stands between the earlier piece's
    // queue operations and the gate's wait.
    void closeBeforePiece(SubmitSerial s, uint32_t piece, bool separate = false);
    void open();

private:
    struct Impl;
    Device& dev_;
    Impl* impl_;
    std::chrono::milliseconds maxHold_;
    std::chrono::steady_clock::time_point closedAt_{};  // of the hold not yet opened (epoch when none)
};

}  // namespace battery
