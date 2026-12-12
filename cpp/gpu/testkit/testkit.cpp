// The GPU battery's harness (palladion/gpu/testkit.h).
#include "palladion/gpu/testkit.h"

#include "../src/backends.h"
#include "../src/core.h"

#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace palladion::gpu::testkit {

namespace {
bool envOn(const char* name) {
    const char* v = std::getenv(name);
    return v && std::strcmp(v, "1") == 0;
}
}  // namespace

std::string executor() {
    if (const char* e = std::getenv("PALLADION_GPU_EXECUTOR"); e && *e) return e;
#ifdef __APPLE__
    return "metal";
#else
    return "vulkan";
#endif
}

bool appleGpu() {
    const std::string e = executor();
    return e == "metal" || e == "kosmickrisp";
}

bool required() { return envOn("PALLADION_REQUIRE_GPU"); }

DeviceOptions options() {
    DeviceOptions o;
    const std::string e = executor();
    o.backend = e == "metal" ? Backend::Metal : Backend::Vulkan;
    if (e == "lavapipe") o.adapter = "llvmpipe";
    o.validation = !envOn("PALLADION_GPU_API_VALIDATION_ONLY") && !envOn("PALLADION_GPU_NO_VALIDATION");
    return o;
}

std::unique_ptr<Device> open(DeviceOptions o, std::string* why) {
    const DeviceOptions base = options();
    if (!o.backend) o.backend = base.backend;
    if (o.adapter.empty()) o.adapter = base.adapter;
    std::string error;
    std::unique_ptr<Device> d = Device::create(o, &error);
    if (!d && why) *why = error;
    return d;
}

::testing::AssertionResult noErrors(const Device& d) {
    const uint64_t n = d.errorCount();
    if (n == 0) return ::testing::AssertionSuccess();
    return ::testing::AssertionFailure() << n << " backend or interface error(s) counted on the " << executor()
                                         << " device (the zero-error rule)";
}

std::string artifacts() {
    const char* root = std::getenv("PALLADION_GPU_ARTIFACTS");
    if (!root || !*root) return {};
    std::filesystem::path p = std::filesystem::path(root) / executor();
    std::error_code ec;
    std::filesystem::create_directories(p, ec);
    return ec ? std::string() : p.string();
}

std::string manifest(Device& d) {
    std::string m = detail::backendOf(d).manifest();
    // The class the device opened as, and the executor, beside the backend's own report.
    std::ostringstream o;
    o << "{\"executor\":\"" << executor() << "\",\"deviceClass\":\"" << className(d.deviceClass())
      << "\",\"timestamps\":" << (d.facts().timestamps ? "true" : "false") << ",\"backend\":" << m << "}";
    return o.str();
}

std::string exclusion(Device& d, const std::string& name) {
    const std::string m = detail::backendOf(d).manifest();
    const std::string head = "\"exclusions\":{";
    const size_t at = m.find(head);
    if (at == std::string::npos) return {};
    // The object's entries are "name":"reason" pairs, and no reason holds a quote or a brace.
    const size_t end = m.find('}', at + head.size());
    const std::string key = "\"" + name + "\":\"";
    const size_t k = m.find(key, at + head.size());
    if (k == std::string::npos || k > end) return {};
    const size_t from = k + key.size();
    return m.substr(from, m.find('"', from) - from);
}

void writeManifest(Device& d) {
    const std::string dir = artifacts();
    if (dir.empty()) return;
    // Named by the run's kind, as the device reports its validation, so one executor's runs do not overwrite each other.
    const ValidationState v = d.validationState();
    const char* kind = v.shader ? "shader-validation" : v.api ? "api-validation" : "no-validation";
    std::ofstream(dir + "/manifest-" + kind + ".json") << manifest(d) << "\n";
}

std::shared_ptr<Frame> admit(Device& d, const PassGraph& g) {
    const Reservation r = d.need(g);
    Admission a = d.admit(d.frameBudget(), r);
    if (!a.frame) ADD_FAILURE() << "a frame of " << r.total() << " bytes was not admitted: " << a.what;
    return a.frame;
}

std::string difference(const Captures& a, const Captures& b) {
    if (a.size() != b.size())
        return "the runs captured " + std::to_string(a.size()) + " and " + std::to_string(b.size()) + " slots";
    for (size_t i = 0; i < a.size(); ++i) {
        if (a[i].size() != b[i].size())
            return "capture " + std::to_string(i) + ": " + std::to_string(a[i].size()) + " and " +
                   std::to_string(b[i].size()) + " bytes";
        for (size_t k = 0; k < a[i].size(); ++k)
            if (a[i][k] != b[i][k]) {
                std::ostringstream o;
                o << "capture " << i << ", byte " << k << ": " << int(a[i][k]) << " and " << int(b[i][k]);
                return o.str();
            }
    }
    return {};
}

namespace {
// A case that captured nothing, or a capture with no bytes, would make every comparison of it pass.
std::string emptyCapture(const Captures& c) {
    if (c.empty()) return "the case captured nothing";
    for (size_t i = 0; i < c.size(); ++i)
        if (c[i].empty()) return "capture " + std::to_string(i) + " is empty";
    return {};
}
// So would captures that hold only zeros (memory nothing wrote, on both devices).
bool allZero(const Captures& c) {
    for (const auto& x : c)
        for (uint8_t b : x)
            if (b) return false;
    return true;
}
}  // namespace

::testing::AssertionResult derivedEqualsOracle(const Case& run, DeviceOptions base) {
    Captures out[2];
    for (int i = 0; i < 2; ++i) {
        DeviceOptions o = base;
        o.sync = i == 0 ? SyncMode::Derived : SyncMode::Oracle;
        std::string why;
        auto d = open(o, &why);
        Drained drained(d);
        if (!d) return ::testing::AssertionFailure() << "no device: " << why;
        out[i] = run(*d);
        if (auto r = noErrors(*d); !r) return r;
        if (const std::string e = emptyCapture(out[i]); !e.empty())
            return ::testing::AssertionFailure() << (i == 0 ? "Derived: " : "Oracle: ") << e;
        if (allZero(out[i]))
            return ::testing::AssertionFailure() << (i == 0 ? "Derived" : "Oracle") << ": no captured byte is nonzero";
        if (i == 0 && fullBarriers(*d) != 0)
            return ::testing::AssertionFailure() << "the Derived device recorded " << fullBarriers(*d)
                                                 << " full dependencies";
        if (i == 1 && fullBarriers(*d) == 0)
            return ::testing::AssertionFailure() << "the Oracle device recorded no full dependency: it ran as Derived";
    }
    if (const std::string diff = difference(out[0], out[1]); !diff.empty())
        return ::testing::AssertionFailure() << "Derived and Oracle differ: " << diff;
    return ::testing::AssertionSuccess();
}

::testing::AssertionResult poisonRuns(const Case& run, bool& equal, DeviceOptions base) {
    Captures out[2];
    const uint32_t patterns[2] = {0xDEADBEEFu, 0x13579BDFu};
    for (int i = 0; i < 2; ++i) {
        DeviceOptions o = base;
        o.poison = true;
        o.poisonPattern = patterns[i];
        std::string why;
        auto d = open(o, &why);
        Drained drained(d);
        if (!d) return ::testing::AssertionFailure() << "no device: " << why;
        out[i] = run(*d);
        if (auto r = noErrors(*d); !r) return r;
        if (const std::string e = emptyCapture(out[i]); !e.empty())
            return ::testing::AssertionFailure() << "pattern " << i << ": " << e;
    }
    equal = difference(out[0], out[1]).empty();
    return ::testing::AssertionSuccess();
}

std::string validationTag(const Device& d) {
    const ValidationState v = d.validationState();
    if (!v.on()) return "validation off";
    return std::string("validation ON (") + (v.api ? "api" : "") + (v.api && v.shader ? ", " : "") +
           (v.shader ? "shader" : "") + ": " + v.detail + ")";
}

::testing::AssertionResult unvalidated(const Device& d) {
    if (!d.validationState().on()) return ::testing::AssertionSuccess();
    return ::testing::AssertionFailure() << "a row measured without validation, on a device with " << validationTag(d)
                                         << ": refused";
}

bool armNext(Device& d, Hook h) {
    using H = detail::BackendImpl::Hook;
    return detail::backendOf(d).armNext(h == Hook::FailSubmission         ? H::FailSubmission
                                        : h == Hook::LoseCompletionSignal ? H::LoseCompletionSignal
                                                                          : H::DropFeedback);
}

uint64_t fullBarriers(Device& d) { return detail::backendOf(d).fullBarriers(); }
uint64_t bufferAddress(Device& d, uint64_t buffer) { return detail::backendOf(d).bufferAddress(buffer); }

CacheStats pipelineCacheStats(Device& d) {
    const auto s = detail::backendOf(d).cacheStats();
    return {s.hits, s.misses};
}

std::vector<std::pair<double, double>> commitTimes(Device& d, Serial s) { return detail::backendOf(d).commitTimes(s); }

uint64_t submissionTimingWork(Device& d) { return detail::backendOf(d).submissionTimingWork(); }
uint64_t commandBuffersRecycledUncommitted(Device& d) {
    return detail::backendOf(d).commandBuffersRecycledUncommitted();
}

const VulkanObjects* vulkanObjects(Device& d) {
    static thread_local VulkanObjects v;
    const auto* h = static_cast<const detail::VulkanHandles*>(detail::backendOf(d).nativeHandles());
    if (!h) return nullptr;
    v = {h->instance, h->physicalDevice, h->device, h->queueFamily};
    return &v;
}

}  // namespace palladion::gpu::testkit
