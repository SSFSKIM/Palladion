// Test-only hooks into either backend (C1 K2.g). Nothing in the engine includes this header: only tests and the
// conformance battery do.
#pragma once

#include "palladion/rhi/rhi.h"

namespace palladion::rhi::testing {

// Makes submission `serial` fail as if the GPU had reported an error for it (on Metal through the commit-feedback
// path a real error takes, on Vulkan as the failure core Vulkan cannot report short of a lost device): wait throws
// SubmissionFailed, notifyCompleted's callbacks get SubmitOutcome::Failed, mapRead refuses what it wrote and
// readTimestamps its timestamps, and the error is counted. The serial may be in the future, in flight or completed (a
// completed one fails from now on). `device` is one createDevice returned, not a wrapper.
void failSubmission(Device& device, SubmitSerial serial);

// Metal only (an error elsewhere: Vulkan's completion is the device's timeline, which a fault loses with the device).
// The queue does not signal the completion event for submission `serial` (not yet submitted), as when a fault loses
// the signal: its commit feedback still completes it.
void loseCompletionSignal(Device& device, SubmitSerial serial);
// The commit feedback of submission `serial` is ignored, as if it never arrived: once the bound passes, the
// submission's outcome is a failure.
void dropFeedback(Device& device, SubmitSerial serial);

// The next `n` allocations of an upload staging chunk fail, as when the device cannot back them (both backends). An
// upload that needs a new chunk then releases the pool's idle chunks and tries once more, which takes another of the
// n; failing that it is refused (rhi.h, SyncCounters::stagingBytesHeld). Uploads that fit chunks the pool holds are
// untouched.
void failStagingAllocations(Device& device, uint32_t n);

}  // namespace palladion::rhi::testing
