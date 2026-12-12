// The bound on the upload staging pool that the battery asserts on the devices (battery/staging_test.cpp) and the
// policy test proves against a GPU whose pace changes from frame to frame (staging_test.cpp,
// ABoundHoldsWhateverTheGpusPace): one definition for both (C1 K2.h; the policy is src/staging.h).
//
// The most chunks the battery's frames can hold at once, per size, with n frames in flight, whatever the GPU's pace.
// How the battery's Frames drives the pool (the policy test's Sim does the same): a frame is one submission, whose one
// upload (writeTexture, staged on both backends) takes a chunk of its own; FrameSlots settles frame f - n before frame
// f is staged, so at most n - 1 frames' chunks are busy then; and a new chunk is allocated only when every chunk the
// upload fits (the open one, then free ones within the fit limit) is busy.
//  - Equal frames: n chunks.
//  - Two sizes in turn, disjoint (5 and 12 MiB: neither fits the other's chunks): a size's chunks are busy only under
//    frames of that size, at most (n - 1) / 2 of the n - 1 in flight, so (n - 1) / 2 + 1 chunks of each.
//  - Two sizes in turn, nested (5 and 8 MiB: a 5 MiB upload fits an 8 MiB chunk within the fit limit): an 8 MiB chunk
//    is allocated only when every 8 MiB chunk is busy, so n of them; a 5 MiB chunk only when every chunk is busy, and
//    from the second frame on an 8 MiB chunk is always held (each 8 MiB frame reads one, well within the window), so
//    max(1, n - 1) of them.
// Releases only lower these. A chunk is released only once kIdleSubmissions submissions have passed since it was last
// read, so each chunk freed was held over more than kIdleSubmissions frames: by frame f (from 0) at most
// bound x (f + 1) / kIdleSubmissions are freed, and what is allocated is what is held plus what was freed. Which of the
// bound's chunks a run takes, and whether it frees any, depends on the pace (a GPU that keeps up leaves the surplus to
// idle out; one that falls behind needs it again): those are observations. The constructor's chunk (Vulkan stages its
// uniform write; Metal writes it in place) is the baseline.
#pragma once

#include "../src/staging.h"

#include <algorithm>
#include <cstdint>

namespace palladion::rhi::detail::staging_bound {

struct Bound {
    uint64_t small = 0, big = 0;  // chunks of the smaller size's chunk size, and of the larger's (0 for equal frames)
    uint64_t total() const { return small + big; }
};

// Frames of `small` bytes, or of `small` and `big` bytes in turn, the first frame `small`.
inline Bound liveBound(uint32_t n, uint64_t small, uint64_t big) {
    using staging::chunkSize;
    if (chunkSize(small) == chunkSize(big)) return {n, 0};
    if (chunkSize(big) <= staging::kFitLimit * chunkSize(small)) return {std::max<uint64_t>(1, n - 1), n};  // nested
    return {(n - 1) / 2 + 1, (n - 1) / 2 + 1};                                                               // disjoint
}

}  // namespace palladion::rhi::detail::staging_bound
