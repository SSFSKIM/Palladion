// Test-only hooks into the Metal backend. They are not part of the native seam (C1 FD7, palladion/rhi/metal/native.h):
// only the conformance battery includes this header, and nothing in the engine may.
#pragma once
#import <Metal/Metal.h>

#include "palladion/rhi/rhi.h"

#include <chrono>
#include <span>
#include <utility>
#include <vector>

namespace palladion::rhi::metal::test {

// Encodes a wait for `event` to reach `value` on the device's queue, so every later submission waits on the GPU until
// the CPU signals it (handoff_test.cpp's early hand-off control). It goes around the RHI's submission accounting:
// test-only.
void waitOnQueue(Device&, id<MTLSharedEvent> event, uint64_t value);

// Makes submission `s`'s command buffer `piece` (with timestamps a submission commits a piece per timestamp and the
// last) wait on the queue until `event` reaches `value`: its earlier pieces run, it and every later one do not.
// `separate`: an empty command buffer is committed between the earlier piece's queue operations and the wait.
void holdPiece(Device&, SubmitSerial s, uint32_t piece, id<MTLSharedEvent> event, uint64_t value, bool separate);

// Makes the next `n` argument tables a pass asks for under the debug layer fail to allocate (the pass is refused).
void failArgumentTables(Device&, uint32_t n);

// Every command buffer the device holds: those kept for reuse, under validation those its submissions keep until they
// are collected, and the open encoder's (a submission's uploads take theirs inside submit and give it back there).
size_t commandBuffersHeld(Device&);

// The command allocator's rule (MtlDev::poolAllocator), under validation (`on`; zeros otherwise): an allocator goes back
// for reuse, which resets it, only once no command buffer begun from it lives. pooledWithLive: allocators put back
// for reuse while one lived; takenWithLive: allocators taken for reuse while one lived (both 0 but for
// poolAllocatorBeforeItsCommandBuffers); waited: allocators that waited after their submission let its command buffers
// go; waiting: those waiting now. The device first collects the completed submissions and puts back every waiting
// allocator whose command buffers have all gone, as its next take would.
struct AllocatorRule {
    bool on = false;
    uint64_t pooledWithLive = 0, takenWithLive = 0, waited = 0, waiting = 0;
};
AllocatorRule allocatorRule(Device&);
// Under validation: while on, the device keeps a reference of its own to each command buffer a collected submission
// lets go, as Metal may hold one past the completion, so their allocators wait; off lets them go. False without it.
bool holdCommandBuffers(Device&, bool on);
// Under validation: the next submission, when collected, has the rule's check run on its allocators where the order
// before the rule put them back (before its command buffers go), and pooledWithLive counts what that order would have
// put back live; the allocators then go back by the rule. False without it.
bool poolAllocatorBeforeItsCommandBuffers(Device&);

// A tracked submission's commits' GPU start and end (host time, seconds): for one with timestamps a piece per timestamp
// and the last, for another its one commit (empty when it is not tracked: the bracket check, settleBrackets).
// committedAt is its first commit's host time. setPieceTimes replaces the times, as many as there are (false
// otherwise), as arrived or not yet arrived, and has the submissions up to it checked again at the next read, so the
// check can be shown times the GPU does not produce on demand.
std::vector<std::pair<double, double>> pieceTimes(Device&, SubmitSerial);
double committedAt(Device&, SubmitSerial);
// What detail::confirmTables is told of submission s's outcome, without waiting (MtlDev::outcome): 0 pending,
// 1 succeeded, 2 failed.
int tableOutcome(Device&, SubmitSerial);
// How many of a tracked submission's commits have had their feedback arrive, without waiting (0 when not tracked).
uint32_t commitsReported(Device&, SubmitSerial);
bool setPieceTimes(Device&, SubmitSerial, std::span<const std::pair<double, double>>, bool arrived = true);

// The time (seconds) settleBrackets takes no queued wait to time out within, counted from a submission's first commit
// (kQueuedWaitHolds): the rhi-gpu-hang job holds a wait past 1.5 times it, so raising it past what Metal holds fails.
double queuedWaitHolds();

// Makes the commit feedback of submission `s` and every later one count as never arrived, and every drain wait `wait`
// for it, so a case can show a lost feedback without waiting the 10 s. Drain s's feedback first (pieceTimes): one that
// arrives afterwards counts again. The device is spent for timing afterwards.
void loseFeedbackFrom(Device&, SubmitSerial s, std::chrono::milliseconds wait);

}  // namespace palladion::rhi::metal::test
