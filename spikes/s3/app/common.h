// Shared by the spike's executables: backend selection, shader loading, small helpers.
#pragma once
#include "rhi/rhi.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace app {

inline std::vector<uint8_t> readFile(const std::string& path, bool required = true) {
    std::vector<uint8_t> data;
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) {
        if (required) { fprintf(stderr, "cannot read %s\n", path.c_str()); exit(2); }
        return data;
    }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    data.resize(size_t(n));
    if (n && fread(data.data(), 1, size_t(n), f) != size_t(n)) { fprintf(stderr, "short read %s\n", path.c_str()); exit(2); }
    fclose(f);
    return data;
}

inline std::unique_ptr<rhi::Device> createDevice(const std::string& backend, const rhi::DeviceOptions& opt) {
#if S3_METAL
    if (backend == "metal") return rhi::createMetal4Device(opt);
#endif
#if S3_VULKAN
    if (backend == "vulkan") return rhi::createVulkanDevice(opt);
#endif
#if S3_WEBGPU
    if (backend == "webgpu") return rhi::createWebGPUDevice(opt);
#endif
    fprintf(stderr, "backend '%s' is not built into this binary\n", backend.c_str());
    exit(2);
}

// Shader variants are the compilation paths under test (tools/build_shaders.py):
//   vulkan: spirv | metal: metal (Slang direct), msl-cross | webgpu: wgsl (Slang direct), wgsl-naga, wgsl-tint
inline std::string defaultVariant(const std::string& backend) { return backend == "vulkan" ? "spirv" : backend == "metal" ? "metal" : "wgsl"; }

class ShaderLib {
public:
    ShaderLib(rhi::Device* dev, std::string dir, std::string variant) : dev_(dev), dir_(std::move(dir)), variant_(std::move(variant)) {}
    // Returns null (and counts a failure) when the variant has no output for this entry point.
    rhi::ShaderModule* get(const char* entry, rhi::ShaderStage stage) {
        auto it = cache_.find(entry);
        if (it != cache_.end()) return it->second;
        // A variant name may carry a sample-count suffix (spirv8, metal8: tools/build_shaders.py --samples 8).
        auto is = [&](const char* p) { return variant_.rfind(p, 0) == 0; };
        const char* ext = is("spirv") ? ".spv" : (is("metal") || is("msl-cross")) ? ".metal" : ".wgsl";
        std::string path = dir_ + "/" + variant_ + "/" + entry + ext;
        std::vector<uint8_t> code = readFile(path, false);
        rhi::ShaderModule* m = nullptr;
        if (code.empty()) {
            fprintf(stderr, "[shaders] missing %s\n", path.c_str());
            missing_++;
        } else {
            code.push_back(0);  // text payloads are NUL-terminated for the backends that take strings
            rhi::ShaderModuleDesc d;
            d.code = std::span<const uint8_t>(code.data(), code.size() - 1);
            d.entryPoint = entry;
            d.stage = stage;
            d.label = entry;
            m = dev_->createShaderModule(d);
            if (!m) missing_++;
        }
        cache_[entry] = m;
        return m;
    }
    int missing() const { return missing_; }
    const std::string& variant() const { return variant_; }
    const std::string& dir() const { return dir_; }
private:
    rhi::Device* dev_;
    std::string dir_, variant_;
    std::map<std::string, rhi::ShaderModule*> cache_;
    int missing_ = 0;
};

inline float halfToFloat(uint16_t h) {
    uint32_t s = (h >> 15) & 1, e = (h >> 10) & 0x1F, m = h & 0x3FF;
    if (e == 0) return (s ? -1.0f : 1.0f) * std::ldexp(float(m), -24);
    if (e == 31) return m ? NAN : (s ? -INFINITY : INFINITY);
    return (s ? -1.0f : 1.0f) * std::ldexp(float(m | 0x400), int(e) - 25);
}

inline const char* argValue(int argc, char** argv, const char* name, const char* def) {
    for (int i = 1; i + 1 < argc; ++i) if (!strcmp(argv[i], name)) return argv[i + 1];
    return def;
}
inline bool argFlag(int argc, char** argv, const char* name) {
    for (int i = 1; i < argc; ++i) if (!strcmp(argv[i], name)) return true;
    return false;
}

} // namespace app
