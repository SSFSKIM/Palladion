// The battery's harness: one device per process, the manifest, PNG output.
#include "battery.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>

namespace battery {
namespace {

struct Run {
    Backend backend = Backend::Vulkan;
    bool validation = true;
    bool requireGpu = false;
    bool spirvCross = false;  // Metal through SPIRV-Cross (root I6's fallback route)
    // Metal with the debug layer (API validation) and without shader validation, for the pipeline cache's case: an
    // archive of shader-validated pipelines does not load again, so the cache is off under shader validation.
    bool apiValidationOnly = false;
    uint32_t consumerErrors = 0;  // validation errors of the hand-off case's own Vulkan consumer device
    std::string out;  // "": no files
    std::unique_ptr<Device> dev;
    std::map<std::string, uint64_t> gpuNs;
    std::map<std::string, std::string> frames;  // name -> FNV-1a of the pixels
    std::map<std::string, std::string> observations;
};
Run& run() {
    static Run r;
    return r;
}

std::string runName() { return std::string(backendName(run().backend)) + (run().spirvCross ? "-spirv-cross" : ""); }
std::string backendDir() { return run().out + "/" + runName(); }

std::string jsonString(const std::string& s) {
    std::string o = "\"";
    for (char c : s) {
        if (c == '"' || c == '\\') o += '\\';
        if (static_cast<unsigned char>(c) < 0x20) {
            char buf[8];
            std::snprintf(buf, sizeof buf, "\\u%04x", c);
            o += buf;
            continue;
        }
        o += c;
    }
    return o + "\"";
}

uint32_t crc32(const uint8_t* p, size_t n, uint32_t crc = 0) {
    static const std::array<uint32_t, 256> table = [] {
        std::array<uint32_t, 256> t{};
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    crc = ~crc;
    for (size_t i = 0; i < n; ++i) crc = table[(crc ^ p[i]) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

void writeManifest() {
    Run& r = run();
    if (r.out.empty() || !r.dev) return;
    const Caps& c = r.dev->caps();
    std::string j = "{\n";
    j += "  \"backend\": " + jsonString(backendName(r.backend)) + ",\n";
    const char* route = r.backend != Backend::Metal ? "null" : c.spirvCrossMsl ? "\"spirv-cross\"" : "\"slang\"";
    j += std::string("  \"msl_route\": ") + route + ",\n";
    j += "  \"adapter\": " + jsonString(c.adapter) + ",\n";
    j += "  \"driver\": " + jsonString(c.driverVersion) + ",\n";
    j += std::string("  \"validation\": ") + (c.validation ? "true" : "false") + ",\n";
    j += "  \"errors\": " + std::to_string(r.dev->errorCount() + r.consumerErrors) + ",\n";
    const SyncCounters k = r.dev->syncCounters();
    j += "  \"sync\": {\"passes\": " + std::to_string(k.passes) + ", \"barriers\": " + std::to_string(k.barriers) +
         ", \"full_barriers\": " + std::to_string(k.fullBarriers) +
         ", \"layout_barriers\": " + std::to_string(k.layoutBarriers) +
         ", \"memory_dependencies\": " + std::to_string(k.memoryDependencies) +
         ", \"execution_dependencies\": " + std::to_string(k.executionDependencies) +
         ", \"layout_transitions\": " + std::to_string(k.layoutTransitions) +
         ", \"host_barriers\": " + std::to_string(k.hostBarriers) + ", \"queue_waits\": " + std::to_string(k.queueWaits) +
         ", \"staging_chunks\": " + std::to_string(k.stagingChunks) +
         ", \"staging_chunks_freed\": " + std::to_string(k.stagingChunksFreed) +
         ", \"staging_bytes_held\": " + std::to_string(k.stagingBytesHeld) + "},\n";
    j += "  \"capabilities\": {";
    const char* csep = "\n";
    for (auto& [k, v] : c.manifest) {
        j += csep + std::string("    ") + jsonString(k) + ": " + jsonString(v);
        csep = ",\n";
    }
    j += "\n  },\n";
    j += "  \"gpu_ns\": {";
    const char* sep = "\n";
    for (auto& [k, v] : r.gpuNs) {
        j += sep + std::string("    ") + jsonString(k) + ": " + std::to_string(v);
        sep = ",\n";
    }
    j += "\n  },\n  \"frames\": {";
    sep = "\n";
    for (auto& [k, v] : r.frames) {
        j += sep + std::string("    ") + jsonString(k) + ": " + jsonString(v);
        sep = ",\n";
    }
    j += "\n  },\n  \"observations\": {";
    sep = "\n";
    for (auto& [k, v] : r.observations) {
        j += sep + std::string("    ") + jsonString(k) + ": " + jsonString(v);
        sep = ",\n";
    }
    j += "\n  }\n}\n";
    std::ofstream(backendDir() + "/manifest.json") << j;
}

}  // namespace

Device* device() { return run().dev.get(); }
bool validating() { return run().validation; }
void recordConsumerErrors(uint32_t n) { run().consumerErrors += n; }

std::unique_ptr<Device> makeDevice(DeviceOptions o) {
    o.validation = run().validation;
    o.spirvCrossMsl = run().spirvCross;
    o.copyQueue = o.copyQueue && copyQueueWanted();
    return createDevice(run().backend, o);
}
bool copyQueueWanted() {
    const char* v = std::getenv("PALLADION_COPY_QUEUE");
    return !v || std::strcmp(v, "0") != 0;
}
bool requireCopyQueue() {
    const char* v = std::getenv("PALLADION_REQUIRE_COPY_QUEUE");
    return v && std::strcmp(v, "1") == 0 && copyQueueWanted();
}

void recordGpuTime(const std::string& name, uint64_t ns) { run().gpuNs[name] = ns; }
void recordObservation(const std::string& key, const std::string& value) { run().observations[key] = value; }

void recordFrame(const std::string& name, uint32_t w, uint32_t h, const uint8_t* rgba8, size_t rowBytes) {
    uint64_t hash = 1469598103934665603ull;
    for (uint32_t y = 0; y < h; ++y)
        for (uint32_t x = 0; x < w * 4; ++x) {
            hash ^= rgba8[y * rowBytes + x];
            hash *= 1099511628211ull;
        }
    char hex[17];
    std::snprintf(hex, sizeof hex, "%016llx", (unsigned long long)hash);
    run().frames[name] = hex;
    if (run().out.empty()) return;
    const std::vector<uint8_t> png = encodePng(w, h, rgba8, rowBytes);
    std::ofstream(backendDir() + "/frames/" + name + ".png", std::ios::binary)
        .write(reinterpret_cast<const char*>(png.data()), std::streamsize(png.size()));
}

std::vector<uint8_t> encodePng(uint32_t w, uint32_t h, const uint8_t* rgba8, size_t rowBytes) {
    std::vector<uint8_t> raw;  // filter byte 0 + row
    raw.reserve(size_t(h) * (w * 4 + 1));
    for (uint32_t y = 0; y < h; ++y) {
        raw.push_back(0);
        raw.insert(raw.end(), rgba8 + y * rowBytes, rgba8 + y * rowBytes + w * 4);
    }
    std::vector<uint8_t> z = {0x78, 0x01};  // zlib, stored blocks
    uint32_t a = 1, b = 0;
    for (uint8_t v : raw) {
        a = (a + v) % 65521;
        b = (b + a) % 65521;
    }
    for (size_t off = 0; off < raw.size() || off == 0; off += 65535) {
        const size_t n = std::min<size_t>(65535, raw.size() - off);
        z.push_back(off + n == raw.size() ? 1 : 0);
        z.push_back(uint8_t(n));
        z.push_back(uint8_t(n >> 8));
        z.push_back(uint8_t(~n));
        z.push_back(uint8_t(~n >> 8));
        z.insert(z.end(), raw.begin() + off, raw.begin() + off + n);
        if (raw.empty()) break;
    }
    const uint32_t adler = (b << 16) | a;
    for (int s = 24; s >= 0; s -= 8) z.push_back(uint8_t(adler >> s));

    std::vector<uint8_t> png = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    auto chunk = [&](const char* type, const std::vector<uint8_t>& data) {
        const uint32_t n = uint32_t(data.size());
        for (int s = 24; s >= 0; s -= 8) png.push_back(uint8_t(n >> s));
        std::vector<uint8_t> body(type, type + 4);
        body.insert(body.end(), data.begin(), data.end());
        png.insert(png.end(), body.begin(), body.end());
        const uint32_t crc = crc32(body.data(), body.size());
        for (int s = 24; s >= 0; s -= 8) png.push_back(uint8_t(crc >> s));
    };
    std::vector<uint8_t> ihdr;
    for (uint32_t v : {w, h})
        for (int s = 24; s >= 0; s -= 8) ihdr.push_back(uint8_t(v >> s));
    ihdr.insert(ihdr.end(), {8, 6, 0, 0, 0});  // 8-bit RGBA, no interlace
    chunk("IHDR", ihdr);
    chunk("IDAT", z);
    chunk("IEND", {});
    return png;
}

float halfToFloat(uint16_t h) {
    const uint32_t sign = uint32_t(h >> 15) << 31, exp = (h >> 10) & 0x1F, man = h & 0x3FF;
    uint32_t bits;
    if (exp == 0) {
        if (man == 0) {
            bits = sign;
        } else {  // subnormal
            float f = std::ldexp(float(man), -24);
            return sign ? -f : f;
        }
    } else if (exp == 31) {
        bits = sign | 0x7F800000u | (man << 13);
    } else {
        bits = sign | ((exp + 112) << 23) | (man << 13);
    }
    float f;
    std::memcpy(&f, &bits, 4);
    return f;
}

BindGroupEntry bindBuffer(uint32_t binding, Buffer* b) {
    BindGroupEntry e;
    e.binding = binding;
    e.buffer = b;
    return e;
}
BindGroupEntry bindTexture(uint32_t binding, Texture* t) {
    BindGroupEntry e;
    e.binding = binding;
    e.texture = t;
    return e;
}
BindGroupEntry bindSampler(uint32_t binding, Sampler* s) {
    BindGroupEntry e;
    e.binding = binding;
    e.sampler = s;
    return e;
}

void Case::SetUp() {
    dev_ = device();
    if (!dev_) {
        if (run().requireGpu) FAIL() << "no " << backendName(run().backend) << " device, and PALLADION_REQUIRE_GPU=1";
        GTEST_SKIP() << "no " << backendName(run().backend) << " device here";
    }
    errorsBefore_ = dev_->errorCount();
}
void Case::TearDown() {
    if (dev_) EXPECT_EQ(dev_->errorCount(), errorsBefore_) << "backend or interface errors in this case";
}
Case::~Case() {
    for (auto it = cleanup_.rbegin(); it != cleanup_.rend(); ++it) (*it)();
}

Buffer* Case::buffer(uint64_t size, uint32_t usage, const char* label, const void* init) {
    Buffer* b = dev_->createBuffer({size, usage | (init ? uint32_t(kBufCopyDst) : 0u), label});
    if (!b) return nullptr;
    cleanup_.push_back([d = dev_, b] { d->destroy(b); });
    if (init) dev_->writeBuffer(b, 0, init, size);
    return b;
}
Texture* Case::texture(const TextureDesc& d) {
    Texture* t = dev_->createTexture(d);
    if (t) cleanup_.push_back([d = dev_, t] { d->destroy(t); });
    return t;
}
BindGroupLayout* Case::layout(const ShaderSource& s, uint32_t g) {
    BindGroupLayout* l = createBindGroupLayout(*dev_, s, g);
    if (l) cleanup_.push_back([d = dev_, l] { d->destroy(l); });
    return l;
}
std::vector<BindGroupLayout*> Case::layouts(const ShaderSource& s) {
    std::vector<BindGroupLayout*> out;
    for (uint32_t g = 0; g < s.groups.size(); ++g) out.push_back(layout(s, g));
    return out;
}
BindGroup* Case::group(BindGroupLayout* l, std::initializer_list<BindGroupEntry> entries, const char* label) {
    return group(l, std::span<const BindGroupEntry>(entries.begin(), entries.size()), label);
}
BindGroup* Case::group(BindGroupLayout* l, std::span<const BindGroupEntry> entries, const char* label) {
    BindGroup* g = dev_->createBindGroup({l, entries, label});
    if (g) cleanup_.push_back([d = dev_, g] { d->destroy(g); });
    return g;
}
Texture* Case::view(Texture* t, const TextureViewDesc& vd) {
    Texture* v = dev_->createTextureView(t, vd);
    if (v) cleanup_.push_back([d = dev_, v] { d->destroy(v); });
    return v;
}
ShaderModule* Case::module(const ShaderSource& s) {
    ShaderModule* m = createShaderModule(*dev_, s);
    if (m) cleanup_.push_back([d = dev_, m] { d->destroy(m); });
    return m;
}
RenderPipeline* Case::pipeline(const RenderPipelineDesc& pd) {
    RenderPipeline* p = dev_->createRenderPipeline(pd);
    if (p) cleanup_.push_back([d = dev_, p] { d->destroy(p); });
    return p;
}
ComputePipeline* Case::pipeline(const ComputePipelineDesc& pd) {
    ComputePipeline* p = dev_->createComputePipeline(pd);
    if (p) cleanup_.push_back([d = dev_, p] { d->destroy(p); });
    return p;
}
Sampler* Case::sampler(const SamplerDesc& sd) {
    Sampler* s = dev_->createSampler(sd);
    if (s) cleanup_.push_back([d = dev_, s] { d->destroy(s); });
    return s;
}

void Case::identicalUnderOracle(const std::function<void(std::vector<uint8_t>&)>& body) {
    std::vector<uint8_t> derived, oracle;
    body(derived);
    if (HasFatalFailure()) return;
    DeviceOptions o;
    o.sync = SyncMode::Oracle;
    std::unique_ptr<Device> od = makeDevice(o);
    ASSERT_TRUE(od) << "the oracle's device";
    Device* saved = dev_;
    const size_t mark = cleanup_.size();
    dev_ = od.get();
    body(oracle);
    while (cleanup_.size() > mark) {  // its objects go before it does
        cleanup_.back()();
        cleanup_.pop_back();
    }
    dev_ = saved;
    EXPECT_EQ(od->errorCount(), 0u) << "errors on the oracle's device";
    size_t first = 0;
    while (first < derived.size() && first < oracle.size() && derived[first] == oracle[first]) ++first;
    EXPECT_TRUE(derived == oracle) << "derived synchronisation differs from the oracle: " << derived.size() << " and "
                                   << oracle.size() << " bytes, first difference at byte " << first;
}

SubmitSerial Case::submitTimed(CommandEncoder* enc, const std::string& name, uint32_t first) {
    const uint32_t last = enc->writeTimestamp();
    const SubmitSerial s = dev_->submit(enc);
    dev_->wait(s);
    if (onRunDevice() && dev_->caps().timestamps && first != ~0u && last != ~0u) {
        std::vector<uint64_t> ts(last + 1);
        if (dev_->readTimestamps(s, ts)) recordGpuTime(name, ts[last] - ts[first]);
    }
    return s;
}

bool NegativeDevice::create() {
    DeviceOptions o;
    o.validation = run().validation;
    o.onError = [this](const char* m) { messages.emplace_back(m); };
    o.spirvCrossMsl = run().spirvCross;
    o.copyQueue = copyQueueWanted();
    dev = createDevice(run().backend, o);
    return dev != nullptr;
}

}  // namespace battery

int main(int argc, char** argv) {
    ::testing::InitGoogleTest(&argc, argv);
    using namespace battery;
    Run& r = run();
    bool backendGiven = false;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--backend" && i + 1 < argc) {
            const std::string b = argv[++i];
            if (b != "metal" && b != "vulkan") {
                std::fprintf(stderr, "--backend metal|vulkan\n");
                return 2;
            }
            r.backend = b == "metal" ? Backend::Metal : Backend::Vulkan;
            backendGiven = true;
        } else if (a == "--out" && i + 1 < argc) {
            r.out = argv[++i];
        } else if (a == "--no-validation") {
            r.validation = false;
        } else if (a == "--spirv-cross") {
            r.spirvCross = true;
        } else if (a == "--api-validation-only") {
            r.apiValidationOnly = true;
            r.validation = false;  // the device's validation option asks for shader validation too
        } else {
            std::fprintf(stderr, "unknown argument %s\n", a.c_str());
            return 2;
        }
    }
    if (!backendGiven) {
        std::fprintf(stderr,
                     "usage: %s --backend metal|vulkan [--out DIR] [--no-validation | --api-validation-only] "
                     "[--spirv-cross]\n",
                     argv[0]);
        return 2;
    }
    if ((r.spirvCross || r.apiValidationOnly) && r.backend != Backend::Metal) {
        std::fprintf(stderr, "--spirv-cross and --api-validation-only are Metal's\n");
        return 2;
    }
    const char* req = std::getenv("PALLADION_REQUIRE_GPU");
    r.requireGpu = req && std::strcmp(req, "1") == 0;
    DeviceOptions o;
    o.validation = r.validation;
    o.spirvCrossMsl = r.spirvCross;
    o.copyQueue = copyQueueWanted();
    r.dev = createDevice(r.backend, o);
    if (r.dev) {
        const Caps& c = r.dev->caps();
        std::string validation = c.validation ? "on" : "off";
        for (auto& [k, v] : c.manifest)
            if (k == "validation" && !c.validation) validation = v;  // Metal's debug layer alone: "api"
        std::printf("[battery] %s on %s (%s), validation %s\n", runName().c_str(), c.adapter.c_str(),
                    c.driverVersion.c_str(), validation.c_str());
        std::string m;
        for (auto& [k, v] : c.manifest) m += (m.empty() ? "" : ", ") + k + "=" + v;
        std::printf("[battery] capability manifest: %s\n", m.c_str());
        if ((r.validation && !c.validation) || (r.apiValidationOnly && validation != "api")) {
            std::fprintf(stderr, "[battery] the requested validation is not active (%s)\n", validation.c_str());
            return 1;
        }
        if (!r.out.empty()) std::filesystem::create_directories(backendDir() + "/frames");
    }
    const int rc = RUN_ALL_TESTS();
    int errors = 0;
    if (r.dev) {
        errors = int(r.dev->errorCount() + r.consumerErrors);
        writeManifest();
        const SyncCounters k = r.dev->syncCounters();
        std::printf("[battery] %s: %llu passes and copies, %llu barriers (%llu full, %llu at layout changes), "
                    "%llu queue waits\n",
                    runName().c_str(), (unsigned long long)k.passes, (unsigned long long)k.barriers,
                    (unsigned long long)k.fullBarriers, (unsigned long long)k.layoutBarriers,
                    (unsigned long long)k.queueWaits);
        // A layout change is a full barrier on its queue (counted apart, in layoutBarriers); no other is derived.
        if (k.fullBarriers) {
            std::fprintf(stderr, "[battery] derived synchronisation recorded a full barrier\n");
            ++errors;
        }
        std::printf("[battery] %s: %d backend errors\n", runName().c_str(), errors);
        r.dev.reset();
    }
    return rc != 0 || errors != 0 ? 1 : 0;
}
