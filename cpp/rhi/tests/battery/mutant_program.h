// The mutant differential (gate K2.e): what one run on Vulkan did, as the symbolic checker's program. The backend's
// trace (palladion/rhi/vulkan/sync_trace.h) gives what it recorded to synchronise, in its own Vulkan masks, and where
// each pass, copy, clear and upload begins; the test gives what each pass touched (differential_test.cpp, from the
// script and what the RHI documents of each command, nothing from the derivation). Built here into a sc::Program
// without anything from src/common.*, so that the checker judges the run against the specifications.
#pragma once
#include <array>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

#include "../sync_model.h"
#include "palladion/rhi/vulkan/sync_trace.h"

namespace battery::mutants {

namespace sc = palladion::rhi::symcheck;

// One access of a pass, in the model's bits (sc::vk): of a resource (a VkBuffer or VkImage handle), or (resource 0)
// work in a stage that touched nothing tracked. `ran`: the work ran (false: a draw or dispatch was recorded that runs
// nothing, a zero-count dispatch or a draw of no area, which validation cannot tell from one that runs).
struct Touch {
    uint64_t resource = 0;
    uint32_t stage = 0, access = 0;
    bool write = false, ran = true;
    uint32_t part = 0;  // a buffer's disjoint range, numbered from 1 (0: all of it), when it is touched in parts
};

struct Record {
    bool unit = false;  // the test's: the touches of the pass whose boundary came last; else the backend's event
    palladion::rhi::vulkan::TraceEvent event;
    std::vector<Touch> touches;
};

// Collects both sides in order (the backend reports from its recording thread and from its completion thread).
struct Trace {
    std::mutex m;
    std::vector<Record> records;
    void device(const palladion::rhi::vulkan::TraceEvent& e) {
        std::lock_guard g(m);
        records.push_back({false, e, {}});
    }
    void unit(std::vector<Touch> t) {
        std::lock_guard g(m);
        records.push_back({true, {}, std::move(t)});
    }
};

struct Built {
    sc::Program program;
    std::string error;  // the trace and the touches did not fit together, or a mask has a bit the model lacks
    std::vector<std::pair<uint64_t, uint32_t>> handles;  // resource id -> its handle and part
    // Per program event: a batch's serial (0: an observation), and the highest value the host had read from each
    // queue's timeline before it (validation takes such a read as a host wait for that queue's batches).
    std::vector<palladion::rhi::SubmitSerial> serials;
    std::vector<std::array<palladion::rhi::SubmitSerial, 2>> hostRead;
};

// `issued`: every recorded draw and dispatch counts as run (what validation sees); else only the work that ran.
Built build(const std::vector<Record>&, bool issued);

}  // namespace battery::mutants
