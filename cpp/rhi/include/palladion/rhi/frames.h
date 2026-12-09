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
#include <memory>
#include <span>
#include <vector>

namespace palladion::rhi {

// One owner, used from the thread that records (acquire, release, drain and the destructor are not thread-safe among
// themselves; only the `retired` callbacks run elsewhere). Not copyable or movable: the callbacks in flight belong to
// this one rotation.
class FrameSlots {
public:
    FrameSlots(Device&, uint32_t slots);  // slots >= 1: the frames in flight
    FrameSlots(const FrameSlots&) = delete;
    FrameSlots& operator=(const FrameSlots&) = delete;
    uint32_t slots() const { return uint32_t(serials_.size()); }

    ~FrameSlots();  // drains

    // The next slot in rotation, once the frame that last held it has completed (or failed: reuse needs only its end,
    // Device::settle) and its `retired` callback returned. The one call here that may block, and only while every
    // slot is in flight. Never throws.
    uint32_t acquire();
    // Ends the frame holding `slot`: `last` is its last submission, on either queue (every submission of the frame
    // comes before it). `retired`, if given, runs once that submission has completed, with its outcome, on the
    // device's notification thread (Device::notifyCompleted: it must not call into the Device); on
    // SubmitOutcome::Completed it may read the slot's resources (the pointer of a readback buffer taken earlier with
    // mapRead), which no later frame touches before it returns; on Failed nothing the frame wrote may be used.
    void release(uint32_t slot, SubmitSerial last, std::function<void(SubmitOutcome)> retired = {}) {
        release(slot, std::span<const SubmitSerial>(&last, 1), std::move(retired));
    }
    // The same for a frame of several submissions (`serials` in increasing order, the last its last): the outcome
    // `retired` gets is Failed if any of them failed (a failed render followed by a good copy on the copy queue
    // included).
    void release(uint32_t slot, std::span<const SubmitSerial> serials, std::function<void(SubmitOutcome)> retired = {});
    // The last submission of the frame that last held `slot` (0: none yet).
    SubmitSerial serial(uint32_t slot) const { return serials_[slot]; }
    // Blocks until every frame released so far has ended and its callback returned. Never throws.
    void drain();

private:
    struct Retiring;
    Device& dev_;
    std::vector<SubmitSerial> serials_;
    std::shared_ptr<Retiring> retiring_;  // shared with the callbacks in flight
    uint32_t next_ = 0;
    SubmitSerial last_ = 0;
};

}  // namespace palladion::rhi
