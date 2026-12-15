// The bound on one dispatch's case (f), one dispatch at a time: graph-check's comparison of each dispatch's estimate
// (exec.h, Cost; PassSite::estimate_ps) with its measured GPU time. One rule, shared by N3's graph-check arm over its
// fixture nodes and the advisor's n4-view3d arm over engine.view3d. Test-only: pld_graph_dispatch_timing links
// pld_graph alone and is in no production library.
//
// The contract:
//  - The unit is from an instance made with InstanceContext::time_each_dispatch, so each dispatch (a Work pass that is
//    not a Copy or a Fill) lies between two Timestamp passes of its own. Call after the wait on the unit's last
//    submission, with the device it ran on, its recording and a name the lines start with.
//  - `keep` chooses the dispatches by their PassSite (its work, an index into Instance::works, and its template); none
//    keeps every dispatch.
//  - A "dispatch" here is a graph pass: one record call, which may make up to its Cost::dispatches dispatches. Its
//    bracket spans them all and its estimate is their sum (exec.h, Cost), so the two are compared as they are.
//  - Each kept dispatch gets one line: its estimate over its measured interval. The rule fails only on an underestimate
//    (measured above the estimate); a high estimate and a dispatch with no estimate are lines and never failures.
//  - A bracketed dispatch whose stamps the device did not answer (Vulkan answers 64 stamps a list) counts in
//    `unanswered`, apart from the failures; the caller fails its arm when it is above 0 ("the device did not answer N of
//    M brackets; lower the dispatch count"), so the rule never compares the first dispatches alone.
//  - A kept dispatch without a bracket of its own (an instance made without the option) is `error`, not compared; a
//    device whose facts report no timestamps compares nothing and says so in `lines`.
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "palladion/gpu/gpu.h"
#include "palladion/graph/instance.h"

namespace palladion::graph::check {

/// One kept dispatch as the rule saw it.
struct DispatchTime {
  std::uint32_t pass = 0;            // its index in the unit's passes
  std::uint32_t work = 0, tmpl = 0;  // PassSite::work and ::tmpl
  std::string label;                 // the unit's label for it
  std::optional<std::uint64_t> estimate_ps;  // none where its template declares no Cost
  std::optional<std::uint64_t> measured_ns;  // none where the device did not answer both of its stamps
  bool underestimate = false;                // measured above the estimate
};

struct DispatchTimes {
  bool timestamps = false;               // the device reports timestamps; false: nothing was read
  std::vector<DispatchTime> dispatches;  // every kept dispatch, in pass order
  std::size_t compared = 0;              // of those, estimated and measured
  std::size_t unanswered = 0;            // of those, bracketed and not measured: a stamp the device did not answer
  std::vector<std::string> lines;        // one per kept dispatch (or one saying the device has no timestamps)
  std::vector<std::string> failures;     // one per underestimate
  std::string error;                     // a kept dispatch without a bracket of its own
};

using DispatchFilter = std::function<bool(const PassSite&)>;

DispatchTimes dispatch_times(const gpu::Device& device, const Unit& unit, const gpu::Recording& recording,
                             std::string_view name, const DispatchFilter& keep = {});

}  // namespace palladion::graph::check
