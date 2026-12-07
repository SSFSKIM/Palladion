// Frames in flight (C1 FD7 rule 2: the renderer owns its frame slots, and holds them with this).
//
// A frame takes a slot, records into that slot's own resources (the uniforms it uploads, the buffers it reads back,
// anything a later frame would overwrite before this one is read) and submits without waiting. It ends with its last
// submission; the slot is handed out again only once that submission has completed. Resources the frames share
// (render targets, accumulators) need no slot: the backend's derived synchronisation orders successive frames' passes
// on them, as it orders passes within a frame. Frames complete, and their `retired` callbacks run, in the order they
// were released, since a serial completes only with every earlier one. Frames in flight are output-neutral (FD8:
// a tuning field outside the preset key); the conformance battery proves 1, 2 and 3 identical.
#pragma once

#include "palladion/rhi/rhi.h"

#include <cstdint>
#include <functional>
#include <vector>

namespace palladion::rhi {

class FrameSlots {
public:
    FrameSlots(Device&, uint32_t slots);  // slots >= 1: the frames in flight
    uint32_t slots() const { return uint32_t(serials_.size()); }

    // The next slot in rotation, once the frame that last held it has completed. The one call here that may block
    // (Device::wait), and only while every slot is in flight.
    uint32_t acquire();
    // Ends the frame holding `slot`: `last` is its last submission, on either queue (every submission of the frame
    // comes before it). `retired`, if given, runs once that submission has completed, on the device's notification
    // thread (Device::notifyCompleted: it must not call into the Device).
    void release(uint32_t slot, SubmitSerial last, std::function<void()> retired = {});
    // The last submission of the frame that last held `slot` (0: none yet).
    SubmitSerial serial(uint32_t slot) const { return serials_[slot]; }
    // Blocks until every frame released so far has completed.
    void drain();

private:
    Device& dev_;
    std::vector<SubmitSerial> serials_;
    uint32_t next_ = 0;
    SubmitSerial last_ = 0;
};

}  // namespace palladion::rhi
