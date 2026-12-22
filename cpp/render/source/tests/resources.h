// What a delivery run used besides wall time. Shared by both renderers'
// programs, so that neither is counted by a mechanism of its own.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace palladion::render::source::rate {

// Calls into the Vulkan driver, over the process (driver_memory.cpp, linked
// into the program). Zero on Metal, where nothing is counted.
struct DriverMemory {
  std::uint64_t allocations = 0, frees = 0, bytes = 0;
};
DriverMemory driver_memory();

// Linux only, else empty. `ran`: on a CPU. `queued`: runnable, waiting for
// one. The rest of a thread's wall time it was blocked or asleep. A thread
// that ends between two snapshots is missing from their difference.
struct Thread {
  int id = 0;
  std::string name;
  std::uint64_t ran_ns = 0, queued_ns = 0;
};
std::vector<Thread> threads();
std::string threads_json(const std::vector<Thread>& before, const std::vector<Thread>& after);

}  // namespace palladion::render::source::rate
