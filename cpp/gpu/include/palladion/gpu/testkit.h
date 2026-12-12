// The GPU battery's harness (pld_gpu_testkit, linked by GPU tests only; the plan's "What this child gives other
// children's tests"): a device of the executor the process was started for, under validation; the zero-error check;
// a case run under SyncMode::Derived and SyncMode::Oracle and compared; the poison mode's two runs; the capability
// manifest; and, for the battery, the backend's test hooks. cpp/gpu/testkit/run_battery.sh runs a test binary over
// the executors of its host, one process each, with the battery's watchdog and its refusal to start behind an earlier
// process of its own.
//
// It makes no mutated device: a mutation (gpu.h, Mutation) is the battery's own, under PALLADION_GPU_MUTATIONS=1,
// which only that script sets, with kernels that carry the mutation-safe mark.
#pragma once

#include "palladion/gpu/gpu.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace palladion::gpu::testkit {

// The executor this process runs on, as run_battery.sh names it in PALLADION_GPU_EXECUTOR: "metal", "kosmickrisp"
// (Vulkan on macOS), "vulkan" (a Linux GPU) or "lavapipe" (the CPU driver, M4). Unset: the host's default ("metal" on
// macOS, "vulkan" elsewhere).
std::string executor();
// Whether the executor runs on an Apple GPU (Metal, or KosmicKrisp): where the hang rule binds.
bool appleGpu();

// The options of a device of this process's executor, under its validation: Vulkan's Khronos layer with
// synchronisation validation and its shader-access heuristic, or Metal's debug layer and shader validation (read from
// the environment when the process started). PALLADION_GPU_API_VALIDATION_ONLY=1 (the script's pipeline-cache run on
// Metal) asks for no shader validation; PALLADION_GPU_NO_VALIDATION=1 (the script's cost run) for none.
DeviceOptions options();
// A device of this process's executor with `o` (its backend, adapter and validation set from options() unless the
// caller set them). Null, with `why`, when none opens.
std::unique_ptr<Device> open(DeviceOptions o = options(), std::string* why = nullptr);
// Opens one with `opts` as `dev`, or skips the test (fails it under PALLADION_REQUIRE_GPU=1, which the script sets).
#define PLD_GPU_OPEN(dev, opts)                                                          \
    std::string dev##Why_;                                                               \
    auto dev = ::palladion::gpu::testkit::open((opts), &dev##Why_);                      \
    if (!dev) {                                                                          \
        if (::palladion::gpu::testkit::required()) FAIL() << "no device: " << dev##Why_; \
        GTEST_SKIP() << "no device: " << dev##Why_;                                      \
    }                                                                                    \
    ::palladion::gpu::testkit::Drained dev##Drained_(dev)
// Before the device it guards closes (declared after it, after the case's recordings went): waits for a mark, so a
// case that ends early, at a failed assertion, closes as the contract asks (gpu.h, Device) and reports its own
// failure.
struct Drained {
    explicit Drained(std::unique_ptr<Device>& d) : d_(d) {}
    ~Drained() {
        if (!d_) return;
        try {
            d_->wait(d_->mark());
        } catch (const SubmissionFailed&) {
        }
    }
    Drained(const Drained&) = delete;
    Drained& operator=(const Drained&) = delete;
    std::unique_ptr<Device>& d_;
};
bool required();

// The zero-error rule: no error counted on the device since it opened.
::testing::AssertionResult noErrors(const Device&);

// The directory the script gives for artifacts (PALLADION_GPU_ARTIFACTS/<executor>, created), or empty.
std::string artifacts();
// The capability manifest of the device (JSON: the backend's facts, features and limits, and its class), written to
// artifacts()/manifest-<kind>.json when there is a directory, <kind> the run's validation as the device reports it
// (shader-validation, api-validation, no-validation).
std::string manifest(Device&);
void writeManifest(Device&);
// The reason the manifest's exclusions give for `name` (what the executor cannot do that a case would test), or
// empty. A case that needs it skips naming it.
std::string exclusion(Device&, const std::string& name);

// A frame for `graph` alone: its need on this device, admitted on the frame budget. Null, with an ADD_FAILURE, when
// it is not admitted.
std::shared_ptr<Frame> admit(Device&, const PassGraph&);

// What a case captures: the bytes of the slots it reads back, in an order the case fixes.
using Captures = std::vector<std::vector<uint8_t>>;
// A case: records and submits its work on the device it is given, waits, and returns what it read back.
using Case = std::function<Captures(Device&)>;
// The case run on a device under Derived and on one under Oracle (each with `base`'s other options), compared
// capture by capture; each device ends with zero errors, the Derived one recorded no full dependency and the Oracle one
// some, and on each the case captured something, with a nonzero byte (else the comparison would be vacuous).
::testing::AssertionResult derivedEqualsOracle(const Case&, DeviceOptions base = options());
// The case run twice under the poison mode with two patterns. Equal when nothing read what it did not write and no
// pass leaned on a discarded target; `equal` says which.
::testing::AssertionResult poisonRuns(const Case&, bool& equal, DeviceOptions base = options());
// A short account of the first difference between two captures, or empty.
std::string difference(const Captures& a, const Captures& b);

// Timed rows (design section 17): the device's validation as the backend set it up, for every timing line ("validation
// off", or "validation ON (api, shader: <what was read>)"), and the refusal a row measured without validation makes
// when its device validates anyway (the case fails, so the process exits non-zero).
std::string validationTag(const Device&);
::testing::AssertionResult unvalidated(const Device&);

// The backend's test hooks, for the battery (not for rendering).
enum class Hook : uint8_t { FailSubmission, LoseCompletionSignal, DropFeedback };
bool armNext(Device&, Hook);                   // the next submission; false where the backend has no such hook
uint64_t fullBarriers(Device&);                // full dependencies the backend recorded
uint64_t bufferAddress(Device&, uint64_t buffer);  // the API's GPU address of a backend buffer object
struct CacheStats {
    uint64_t hits = 0, misses = 0;
};
CacheStats pipelineCacheStats(Device&);  // pipelines found in, and missing from, the cache the device opened with
// Metal: the commits of a recently completed submission, in order, each its GPU start and end in host seconds (from its
// commit feedback; 0 where Metal reported none). Empty elsewhere, and for a submission long done.
std::vector<std::pair<double, double>> commitTimes(Device&, Serial);
// The submissions the device has recorded timing work of their own for (Vulkan: a submission's two timestamp writes,
// their query set and command buffers; DeviceOptions::submissionTiming). Zero elsewhere.
uint64_t submissionTimingWork(Device&);
// The command buffers the device put back for reuse that were never committed (Metal; 0 elsewhere): a reused one that
// was never committed runs its next commit zero-length.
uint64_t commandBuffersRecycledUncommitted(Device&);

// Vulkan: the objects a Native pass records against (the validation control's classic descriptor set). Null on Metal.
struct VulkanObjects {
    void* instance = nullptr;        // VkInstance
    void* physicalDevice = nullptr;  // VkPhysicalDevice
    void* device = nullptr;          // VkDevice
    uint32_t queueFamily = 0;
};
const VulkanObjects* vulkanObjects(Device&);

}  // namespace palladion::gpu::testkit
