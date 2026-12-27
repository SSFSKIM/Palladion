#include "palladion/gpu/packed_module.h"

#include <zstd.h>

#include <cstdio>
#include <cstdlib>
#include <utility>

namespace palladion::gpu {
namespace {
[[noreturn]] void damaged(const std::string& id, const char* what) {
    std::fprintf(stderr, "palladion: the code of shader module %s can't be unpacked (%s): this program's file is damaged, build it again\n",
                 id.c_str(), what);
    std::abort();
}

template <class Bytes>
void unpack(const std::string& id, std::span<const uint8_t> packed, Bytes& out) {
    const unsigned long long size = ZSTD_getFrameContentSize(packed.data(), packed.size());
    if (size == ZSTD_CONTENTSIZE_UNKNOWN || size == ZSTD_CONTENTSIZE_ERROR || size > (1ull << 30)) damaged(id, "no frame");
    out.resize(size);
    const size_t n = ZSTD_decompress(out.data(), out.size(), packed.data(), packed.size());
    if (ZSTD_isError(n)) damaged(id, ZSTD_getErrorName(n));
    if (n != size) damaged(id, "it is shorter than it says");
}
}  // namespace

std::shared_ptr<ShaderModule> unpackedModule(std::string id, std::span<const uint8_t> spirv, std::span<const uint8_t> msl) {
    auto m = std::make_shared<ShaderModule>();
    m->id = std::move(id);
    unpack(m->id, spirv, m->spirv);
    if (const char* dir = std::getenv("PLD_SPV"))  // trial: a module's code from a file in place of what was built
        if (std::FILE* f = std::fopen((std::string(dir) + "/" + m->id + ".spv").c_str(), "rb")) {
            m->spirv.clear();
            uint8_t some[4096];
            for (size_t n; (n = std::fread(some, 1, sizeof some, f)) > 0;) m->spirv.insert(m->spirv.end(), some, some + n);
            std::fclose(f);
            std::fprintf(stderr, "PLD_SPV: %s, %zu bytes\n", m->id.c_str(), m->spirv.size());
        }
    unpack(m->id, msl, m->msl);
    return m;
}
}  // namespace palladion::gpu
