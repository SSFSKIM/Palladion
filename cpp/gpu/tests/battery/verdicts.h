// Rules of the battery whose branches are checked on the CPU (verdicts_test.cpp, in pld_gpu_battery_flow): who carries
// a mutation arm and the line that says so (Mutations.InListAndEarlierListShow), and the pipeline cache's verdict
// across processes (PipelineCache.ReloadsAcrossProcesses). Pure functions: no device.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace palladion::gpu::battery {

// ---- Mutation arms (the plan's L40S row: the looser form, one rule on every device) ---------------------------------

// The symbolic checker's witness each arm rests on where the device does not detect it: a case of
// pld_gpu_symcheck_test (tests/symcheck_test.cpp), whose body is symwitness::run (tests/symcheck_witness.h). The
// battery runs that same body in its own process before it names the witness as the carrier;
// SymCheckWitness.TheCasesTheBatteryCitesExist holds that each name is a case there.
inline constexpr const char* kInListWitness = "SymCheckWitness.InList";
inline constexpr const char* kEarlierListWitness = "SymCheckWitness.EarlierList";

struct ArmCounts {
    bool earlierList = false;     // the arm: earlier-list, else in-list
    uint32_t pair = 0, runs = 0;  // the writer-reader pair: runs that differ from its baseline, of `runs`
    uint32_t seeds = 0, n = 0;    // the generator's fixed seeds that differ from Oracle, of `n`
    // The earlier-list arm's alone (the in-list arm prints "-" for both): the constructed pair's mutant runs that read
    // wrong, of `k`; the seeds that differ from Oracle each on a new device, of `n` (measured, never detection).
    uint32_t constructed = 0, k = 0, fresh = 0;
    // False: the device ran no trials of the arm (the earlier-list workload excluded by the manifest's leadingBarrier),
    // so the witness alone can carry it and every count prints "-".
    bool trials = true;
};
// Whether the device detected the arm, each arm by its own measure as before the looser form: in-list, a fixed seed of
// the generator differed (C12's writer, 2026-12-12); earlier-list, any pair, seeded or constructed (the #343 item,
// ruling 5).
bool deviceDetects(const ArmCounts&);
const char* armWitness(const ArmCounts&);
// Who carries the arm: the device where it detects it; else the witness, only where the battery ran the witness case
// itself and it passed (`witnessStood`: a registered name is not enough); else nothing, and the arm fails.
enum class Carrier { Device, Witness, None };
Carrier carrier(const ArmCounts&, bool witnessStood);
// The one fixed line M7's closing greps (the plan's L40S row), never reworded:
// `[gpu-battery] mutation-arm <in-list|earlier-list>: carried by <device|witness>; pair <p> of <runs>, seeds <s> of
// <n>, constructed <c> of <k>, fresh <f> of <n>; <executor> (<adapter>, driver <driver>)`, the in-list arm's
// constructed and fresh counts each "-", and an arm with no device trials "pair -, seeds -, constructed -, fresh -".
// Printed only for an arm that is carried (`c` not None).
std::string armLine(const ArmCounts&, Carrier c, const std::string& executor, const std::string& adapter,
                    const std::string& driver);

// ---- The pipeline cache across processes ----------------------------------------------------------------------------

// One child of PipelineCache.ReloadsAcrossProcesses: what it reported (Child.MakePipelines' lines) and what the cache
// directory held after it.
// The Vulkan pipeline cache's header (VkPipelineCacheHeaderVersionOne): a reloaded cache that holds no more kept none of
// the data it was offered.
inline constexpr uint64_t kVulkanPipelineCacheHeaderBytes = 32;

struct CacheProcess {
    uint64_t hits = 0, misses = 0;
    double driverMs = 0;  // the driver's own creation time, summed (Vulkan's creation feedback; 0 on Metal)
    // The cache the device opened with (testkit::CacheStats' initial fields): reported by Vulkan only. Accepted needs
    // initialHeldBytes above kVulkanPipelineCacheHeaderBytes as well as initialAccepted. Metal and the
    // trace device report none, and the verdict reads them as it did before the L40S row.
    bool initialReported = false, initialAccepted = false;
    uint64_t initialBytes = 0, initialHeldBytes = 0;
    uint64_t dirBytes = 0;  // the cache directory after the process: its files' bytes, and how many
    uint32_t dirFiles = 0;
};
struct CacheVerdict {
    std::vector<std::string> failures;  // each a failure of the case
    std::string skip;                   // non-empty: the case is reported skipped by it (after any failure)
};
// [0], [1], [2]: the processes with the cache, in order; [3]: the cache off, run after [0].
CacheVerdict cacheVerdict(const std::array<CacheProcess, 4>&);

}  // namespace palladion::gpu::battery
