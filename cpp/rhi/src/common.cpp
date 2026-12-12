#include "common.h"

#include "palladion/rhi/shader.h"
#include "palladion/rhi/testing.h"

#include <fcntl.h>
#include <pthread.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unordered_map>

namespace palladion::rhi {

const FormatInfo& formatInfo(Format f) {
    static const FormatInfo table[] = {
        /* Undefined      */ {0, false, false, "undefined"},
        /* R8Unorm        */ {1, false, false, "r8unorm"},
        /* RG8Unorm       */ {2, false, false, "rg8unorm"},
        /* RGBA8Unorm     */ {4, false, false, "rgba8unorm"},
        /* RGBA8UnormSrgb */ {4, false, false, "rgba8unorm-srgb"},
        /* BGRA8Unorm     */ {4, false, false, "bgra8unorm"},
        /* RGBA8Uint      */ {4, false, true, "rgba8uint"},
        /* R16Uint        */ {2, false, true, "r16uint"},
        /* RG16Uint       */ {4, false, true, "rg16uint"},
        /* R16Float       */ {2, false, false, "r16float"},
        /* RG16Float      */ {4, false, false, "rg16float"},
        /* RGBA16Float    */ {8, false, false, "rgba16float"},
        /* R16Unorm       */ {2, false, false, "r16unorm"},
        /* RG16Unorm      */ {4, false, false, "rg16unorm"},
        /* R32Uint        */ {4, false, true, "r32uint"},
        /* R32Float       */ {4, false, false, "r32float"},
        /* RG32Float      */ {8, false, false, "rg32float"},
        /* RGBA32Float    */ {16, false, false, "rgba32float"},
        /* Depth32Float   */ {4, true, false, "depth32float"},
    };
    static_assert(sizeof table / sizeof table[0] == size_t(Format::Depth32Float) + 1);
    const auto i = static_cast<size_t>(f);
    return table[i < sizeof table / sizeof table[0] ? i : 0];
}

const char* backendName(Backend b) { return b == Backend::Metal ? "metal" : "vulkan"; }

std::span<const Backend> builtBackends() {
#if defined(__APPLE__)
    static constexpr Backend kBuilt[] = {Backend::Metal, Backend::Vulkan};
#else
    static constexpr Backend kBuilt[] = {Backend::Vulkan};
#endif
    return kBuilt;
}

std::unique_ptr<Device> createDevice(Backend b, const DeviceOptions& opt) {
    if (b == Backend::Vulkan) return detail::createVulkanDevice(opt);
#if defined(__APPLE__)
    return detail::createMetalDevice(opt);
#else
    std::fprintf(stderr, "[rhi] the Metal backend is not built on this platform\n");
    return nullptr;
#endif
}

const ShaderEntryPoint* ShaderSource::entryPoint(std::string_view n) const {
    for (const ShaderEntryPoint& e : entryPoints)
        if (n == e.name) return &e;
    return nullptr;
}

ShaderModule* createShaderModule(Device& dev, const ShaderSource& src) {
    ShaderModuleDesc d;
    d.entryPoints = src.entryPoints;
    d.label = src.name;
    if (dev.caps().backend == Backend::Metal && dev.caps().spirvCrossMsl)
        d.codePerEntry = src.mslSpirvCross;
    else if (dev.caps().backend == Backend::Metal)
        d.code = std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(src.msl.data()), src.msl.size());
    else
        d.code = src.spirv;
    return dev.createShaderModule(d);
}

BindGroupLayout* createBindGroupLayout(Device& dev, const ShaderSource& src, uint32_t group) {
    if (group >= src.groups.size()) {
        std::fprintf(stderr, "[rhi] shader module %s has no bind group %u\n", src.name, group);
        return nullptr;
    }
    BindGroupLayoutDesc d;
    d.entries = src.groups[group].entries;
    d.label = src.groups[group].type;
    return dev.createBindGroupLayout(d);
}

namespace detail {

void Errors::report(const char* fmt, ...) {
    const uint32_t n = count_.fetch_add(1, std::memory_order_relaxed) + 1;
    if (!sink && n > 50) return;
    char message[2048];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(message, sizeof message, fmt, ap);
    va_end(ap);
    if (sink) {
        sink(message);
        return;
    }
    std::fprintf(stderr, "[rhi] error: %s\n", message);
    if (n == 50) std::fputs("[rhi] further errors are counted, not printed\n", stderr);
}

const BindGroupLayoutEntry* LayoutInfo::find(uint32_t binding) const {
    for (const BindGroupLayoutEntry& e : entries)
        if (e.binding == binding) return &e;
    return nullptr;
}

uint32_t argumentSlot(const LayoutInfo& l, uint32_t binding) {
    uint32_t slot = binding;
    for (const BindGroupLayoutEntry& e : l.entries)
        if (e.binding < binding && e.arrayCount > 1) slot += e.arrayCount - 1;
    return slot;
}
uint32_t argumentSlots(const LayoutInfo& l) {
    uint32_t end = 0;
    for (const BindGroupLayoutEntry& e : l.entries) end = std::max(end, argumentSlot(l, e.binding) + std::max(1u, e.arrayCount));
    return end;
}

bool checkTextureDesc(Errors& err, const TextureDesc& d, const Caps& caps) {
    if (d.format == Format::Undefined || d.width == 0 || d.height == 0 || d.usage == 0) {
        err.report("texture '%s': a format, a size and a usage are required", d.label);
        return false;
    }
    if (std::max(d.width, d.height) > caps.maxTextureDimension2D) {  // Metal aborts the process on such a descriptor
        err.report("texture '%s': %ux%u exceeds the device's %u a side", d.label, d.width, d.height,
                   caps.maxTextureDimension2D);
        return false;
    }
    if (!(caps.sampleCounts & d.sampleCount) || (d.sampleCount & (d.sampleCount - 1))) {
        err.report("texture '%s': sample count %u is not in the device's counts (0x%x)", d.label, d.sampleCount,
                   caps.sampleCounts);
        return false;
    }
    if (d.sampleCount > 1 && (d.usage & (kTexStorage | kTexCopySrc | kTexCopyDst))) {
        err.report("texture '%s': a multisampled texture is an attachment or a Load source only", d.label);
        return false;
    }
    if ((d.usage & kTexStorage) && formatInfo(d.format).depth) {
        err.report("texture '%s': a depth texture cannot be a storage texture", d.label);
        return false;
    }
    uint32_t maxMips = 1;
    while ((std::max(d.width, d.height) >> maxMips) > 0) ++maxMips;
    const bool layersOk = d.dimension == TextureDimension::D2        ? d.arrayLayers == 1
                          : d.dimension == TextureDimension::Cube    ? d.arrayLayers == 6 && d.width == d.height
                                                                     : d.arrayLayers >= 1;
    if (d.mipLevels == 0 || d.mipLevels > maxMips || !layersOk ||
        (d.sampleCount > 1 && (d.mipLevels > 1 || d.dimension != TextureDimension::D2))) {
        err.report("texture '%s': %u mips and %u layers do not fit its size, dimension and sample count", d.label,
                   d.mipLevels, d.arrayLayers);
        return false;
    }
    return true;
}

bool checkTextureViewDesc(Errors& err, const TextureBase& t, const TextureViewDesc& v) {
    const TextureDesc& d = t.desc;
    const bool cube = v.arrayLayers == 6 && d.dimension == TextureDimension::Cube;  // only a Cube is cube-compatible
    const bool layersOk = v.dimension == TextureDimension::D2     ? v.arrayLayers == 1
                          : v.dimension == TextureDimension::Cube ? cube
                                                                  : v.arrayLayers >= 1;
    // Compared by subtraction: the sums could wrap.
    if (t.root != &t || t.imported || v.mipLevels == 0 || v.baseMip >= d.mipLevels ||
        v.mipLevels > d.mipLevels - v.baseMip || !layersOk || v.baseLayer >= d.arrayLayers ||
        v.arrayLayers > d.arrayLayers - v.baseLayer || (d.sampleCount > 1 && v.dimension != TextureDimension::D2)) {
        err.report("texture view '%s' of '%s': mips %u+%u and layers %u+%u as %s do not fit the texture (a view is "
                   "made of a texture, not of a view or an imported surface; a cube view of a cube texture)",
                   v.label, d.label, v.baseMip, v.mipLevels, v.baseLayer, v.arrayLayers,
                   v.dimension == TextureDimension::D2 ? "2D" : v.dimension == TextureDimension::Cube ? "a cube" : "an array");
        return false;
    }
    return true;
}

TextureDesc viewDesc(const TextureBase& t, const TextureViewDesc& v) {
    TextureDesc d = t.desc;
    d.width = mipSize(d.width, v.baseMip);
    d.height = mipSize(d.height, v.baseMip);
    d.mipLevels = v.mipLevels;
    d.arrayLayers = v.arrayLayers;
    d.dimension = v.dimension;
    d.label = v.label;
    return d;
}

bool checkSamplerDesc(Errors& err, const SamplerDesc& d) {
    if (!(d.minLod >= 0.0f) || !(d.maxLod >= d.minLod)) {
        err.report("sampler '%s': the level-of-detail range [%g, %g] is empty", d.label, double(d.minLod), double(d.maxLod));
        return false;
    }
    return true;
}

bool checkBufferDesc(Errors& err, const BufferDesc& d) {
    if (d.size == 0 || d.usage == 0) {
        err.report("buffer '%s': a size and a usage are required", d.label);
        return false;
    }
    return true;
}

bool checkLayoutDesc(Errors& err, const BindGroupLayoutDesc& d) {
    for (size_t i = 0; i < d.entries.size(); ++i)
        for (size_t j = i + 1; j < d.entries.size(); ++j)
            if (d.entries[i].binding == d.entries[j].binding) {
                err.report("bind group layout '%s': binding %u appears twice", d.label, d.entries[i].binding);
                return false;
            }
    return true;
}

bool fillGroup(Errors& err, const BindGroupDesc& d, GroupBase* g, uint32_t maxArrayCount) {
    if (!d.layout) {
        err.report("bind group '%s': no layout", d.label);
        return false;
    }
    const LayoutInfo* layout = static_cast<const LayoutBase*>(d.layout)->info.get();
    g->layout = static_cast<const LayoutBase*>(d.layout)->info;
    g->resources.clear();
    g->hasTable = false;
    std::vector<BindGroupLayoutEntry> sorted = layout->entries;
    std::sort(sorted.begin(), sorted.end(), [](auto& a, auto& b) { return a.binding < b.binding; });
    // The entries by binding and element: one lookup each, however large a table.
    std::unordered_map<uint64_t, const BindGroupEntry*> given;
    given.reserve(d.entries.size());
    for (const BindGroupEntry& x : d.entries)
        if (!given.emplace(uint64_t(x.binding) << 32 | x.arrayElement, &x).second) {
            err.report("bind group '%s': binding %u element %u is given twice", d.label, x.binding, x.arrayElement);
            return false;
        }
    for (const BindGroupLayoutEntry& le : sorted) {
        if (le.arrayCount) {
            if (le.type != BindingType::Texture && le.type != BindingType::StorageBufferReadOnly &&
                le.type != BindingType::Sampler) {
                err.report("bind group '%s': binding %u is an array of a writable kind; an array binding is a resource "
                           "table of textures, read-only storage buffers or samplers", d.label, le.binding);
                return false;
            }
            if (le.arrayCount > maxArrayCount) {
                err.report("bind group '%s': binding %u has %u elements, more than the device's %u", d.label,
                           le.binding, le.arrayCount, maxArrayCount);
                return false;
            }
            g->hasTable = true;
        }
        for (uint32_t el = 0; el < std::max(1u, le.arrayCount); ++el) {
            const auto found = given.find(uint64_t(le.binding) << 32 | el);
            const BindGroupEntry* e = found == given.end() ? nullptr : found->second;
            if (!e) {
                err.report("bind group '%s': binding %u element %u of its layout is not given", d.label, le.binding, el);
                return false;
            }
            GroupResource r;
            r.type = le.type;
            r.visibility = le.visibility;
            r.table = le.arrayCount != 0;
            r.element = el;
            r.binding = le.binding;
            switch (le.type) {
                case BindingType::UniformBuffer:
                case BindingType::StorageBufferReadOnly:
                case BindingType::StorageBuffer: {
                    const uint32_t need = le.type == BindingType::UniformBuffer ? kBufUniform : kBufStorage;
                    if (!e->buffer || !(e->buffer->desc.usage & need)) {
                        err.report("bind group '%s': binding %u needs a buffer with %s usage", d.label, le.binding,
                                   need == kBufUniform ? "uniform" : "storage");
                        return false;
                    }
                    if (e->offset >= e->buffer->desc.size || e->size > e->buffer->desc.size - e->offset) {
                        err.report("bind group '%s': binding %u's range lies outside buffer '%s'", d.label, le.binding,
                                   e->buffer->desc.label);
                        return false;
                    }
                    r.buffer = e->buffer;
                    break;
                }
                case BindingType::Texture:
                case BindingType::StorageTexture: {
                    const bool storage = le.type == BindingType::StorageTexture;
                    Texture* t = e->texture;
                    if (!t || !(t->desc.usage & (storage ? kTexStorage : kTexSampled))) {
                        err.report("bind group '%s': binding %u needs a texture with %s usage", d.label, le.binding,
                                   storage ? "storage" : "sampled");
                        return false;
                    }
                    if ((t->desc.sampleCount > 1) != (!storage && le.multisampled)) {
                        err.report("bind group '%s': binding %u is %s but texture '%s' has %u samples", d.label,
                                   le.binding, le.multisampled ? "multisampled" : "single-sample", t->desc.label,
                                   t->desc.sampleCount);
                        return false;
                    }
                    if (t->desc.dimension != le.dimension || (storage && t->desc.mipLevels != 1)) {
                        err.report("bind group '%s': binding %u takes a %s%s; texture '%s' is not one (bind a view)",
                                   d.label, le.binding,
                                   le.dimension == TextureDimension::D2     ? "2D texture"
                                   : le.dimension == TextureDimension::Cube ? "cube"
                                                                            : "2D array",
                                   storage ? " of one mip" : "", t->desc.label);
                        return false;
                    }
                    r.texture = t;
                    break;
                }
                case BindingType::Sampler:
                    if (!e->sampler) {
                        err.report("bind group '%s': binding %u needs a sampler", d.label, le.binding);
                        return false;
                    }
                    break;
            }
            // A table's resources are untracked, so nothing that can be handed off may be in one (rule 3 tracks it).
            const bool handOffable =
                (r.buffer && (r.buffer->desc.usage & kBufExport)) || (r.texture && rootOf(r.texture)->imported);
            if (r.table && handOffable) {
                err.report("bind group '%s': binding %u element %u is a resource that can be handed off (an exported "
                           "buffer or an imported surface), which a resource table cannot hold",
                           d.label, le.binding, el);
                return false;
            }
            g->resources.push_back(r);
        }
    }
    for (const BindGroupEntry& x : d.entries) {
        const BindGroupLayoutEntry* le = layout->find(x.binding);
        if (!le || x.arrayElement >= std::max(1u, le->arrayCount)) {
            err.report("bind group '%s': binding %u element %u is not in its layout", d.label, x.binding, x.arrayElement);
            return false;
        }
    }
    return true;
}

bool checkCopyTextureToBuffer(Errors& err, Texture* src, Buffer* dst, uint64_t dstOffset, uint32_t bytesPerRow) {
    if (!src || !dst) {
        err.report("copyTextureToBuffer: null operand");
        return false;
    }
    const TextureDesc& t = src->desc;
    if (!(t.usage & kTexCopySrc) || t.sampleCount != 1 || !static_cast<TextureBase*>(src)->single()) {
        err.report("copyTextureToBuffer: texture '%s' needs copy-source usage, one sample, one mip and one layer (a view "
                   "selects one)", t.label);
        return false;
    }
    if (!(dst->desc.usage & kBufCopyDst)) {
        err.report("copyTextureToBuffer: buffer '%s' needs copy-destination usage", dst->desc.label);
        return false;
    }
    // The offset is a whole texel (Vulkan VUID 07975), and a multiple of 4 for depth (07978).
    const FormatInfo& f = formatInfo(t.format);
    const uint32_t offsetAlign = f.depth ? 4u : f.bytesPerTexel;
    if (bytesPerRow % 256 || bytesPerRow % f.bytesPerTexel || bytesPerRow < t.width * f.bytesPerTexel ||
        dstOffset % offsetAlign || dstOffset > dst->desc.size ||
        uint64_t(bytesPerRow) * t.height > dst->desc.size - dstOffset) {
        err.report("copyTextureToBuffer: rows of %u bytes from %llu do not fit texture '%s' into buffer '%s' "
                   "(a multiple of 256, at least a row, from an offset that is a whole texel, 4 bytes for depth)",
                   bytesPerRow, (unsigned long long)dstOffset, t.label, dst->desc.label);
        return false;
    }
    return true;
}

bool checkCopyQueueTextureToBuffer(Errors& err, Texture* src, uint64_t dstOffset) {
    if (formatInfo(src->desc.format).depth || dstOffset % 4) {
        err.report("copyTextureToBuffer: a copy encoder copies colour textures to offsets that are multiples of 4 "
                   "(texture '%s' at %llu; use an encoder of Queue::Main)",
                   src->desc.label, (unsigned long long)dstOffset);
        return false;
    }
    return true;
}

bool checkCopyBufferToBuffer(Errors& err, Buffer* src, uint64_t so, Buffer* dst, uint64_t dso, uint64_t size) {
    if (!src || !dst || !(src->desc.usage & kBufCopySrc) || !(dst->desc.usage & kBufCopyDst)) {
        err.report("copyBufferToBuffer: needs a copy-source and a copy-destination buffer");
        return false;
    }
    if (so > src->desc.size || size > src->desc.size - so || dso > dst->desc.size || size > dst->desc.size - dso ||
        (so | dso | size) % 4 || size == 0) {
        err.report("copyBufferToBuffer: range out of bounds or not a multiple of 4 ('%s' -> '%s')", src->desc.label,
                   dst->desc.label);
        return false;
    }
    if (src == dst && so < dso + size && dso < so + size) {
        err.report("copyBufferToBuffer: overlapping ranges in buffer '%s'", src->desc.label);
        return false;
    }
    return true;
}

bool checkClearBuffer(Errors& err, Buffer* b, uint64_t offset, uint64_t size) {
    if (!b || !(b->desc.usage & kBufCopyDst) || (offset | size) % 4 || offset > b->desc.size ||
        size > b->desc.size - offset || size == 0) {
        err.report("clearBuffer: needs a copy-destination buffer and an in-bounds range, multiples of 4");
        return false;
    }
    return true;
}

bool checkWriteBuffer(Errors& err, Buffer* b, uint64_t offset, uint64_t size) {
    if (!b || !(b->desc.usage & kBufCopyDst) || offset > b->desc.size || size > b->desc.size - offset ||
        (offset | size) % 4) {
        err.report("writeBuffer: needs a copy-destination buffer and an in-bounds range, multiples of 4");
        return false;
    }
    return true;
}

bool checkWriteTexture(Errors& err, Texture* t, uint32_t bytesPerRow) {
    if (!t || !(t->desc.usage & kTexCopyDst) || t->desc.sampleCount != 1 || formatInfo(t->desc.format).depth ||
        !static_cast<TextureBase*>(t)->single() ||
        bytesPerRow < t->desc.width * formatInfo(t->desc.format).bytesPerTexel ||
        bytesPerRow % formatInfo(t->desc.format).bytesPerTexel) {
        err.report("writeTexture: needs one mip of one layer of a single-sample colour texture with copy-destination "
                   "usage, and rows of whole texels, each at least a texture row");
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------------------------------------------------

namespace {
uint32_t shaderUseStages(uint32_t visibility) {
    uint32_t s = 0;
    if (visibility & kStageVertex) s |= kUseVertexShader;
    if (visibility & kStageFragment) s |= kUseFragmentShader;
    if (visibility & kStageCompute) s |= kUseComputeShader;
    return s;
}
}  // namespace

TextureState shaderState(const Texture* root) {
    return root->desc.usage & kTexStorage ? TextureState::Storage : TextureState::Sampled;
}

namespace {
// The stages of g's table that need no declaration: synced, or settled in command buffer `cmd`.
uint32_t coveredStages(const GroupBase& g, uint64_t cmd) {
    uint32_t s = g.tableSynced;
    if (cmd)
        for (uint32_t i = 0; i < std::size(g.tableCovered); ++i)
            if (g.tableCovered[i] == cmd) s |= 1u << i;
    return s;
}
}  // namespace

void appendGroupUses(std::vector<Use>& out, const GroupBase& g, uint32_t shaderStages, uint64_t cmd) {
    // A table's resources are used until the group has been declared for these stages once (Metal: until confirmed,
    // releaseTables).
    const uint32_t tableStages = g.hasTable ? shaderStages & ~coveredStages(g, cmd) : 0u;
    for (const GroupResource& r : g.resources) {
        const uint32_t stages = shaderUseStages(r.visibility & (r.table ? tableStages : ~0u) & shaderStages);
        if (!stages || (!r.texture && !r.buffer)) continue;
        Use u;
        u.texture = rootOf(r.texture);
        u.buffer = r.buffer;
        u.stages = stages;
        u.write = r.type == BindingType::StorageBuffer || r.type == BindingType::StorageTexture;
        u.state = u.texture ? shaderState(u.texture) : TextureState::Sampled;
        u.access = r.type == BindingType::UniformBuffer ? kAccUniform
                   : u.write                            ? kAccShaderRead | kAccShaderWrite
                                                        : kAccShaderRead;
        out.push_back(u);
    }
}

void markTablesSynced(std::span<BindGroup* const> groups, uint32_t shaderStages) {
    for (BindGroup* g : groups) static_cast<const GroupBase*>(g)->tableSynced |= shaderStages;
}

void confirmTables(std::span<BindGroup* const> groups, const std::function<SettleOutcome(SubmitSerial)>& outcome) {
    for (BindGroup* g : groups) {
        const auto* x = static_cast<const GroupBase*>(g);
        if (!x || !x->hasTable) continue;
        for (uint32_t i = 0; i < std::size(x->tablePending); ++i) {
            auto& pending = x->tablePending[i];
            size_t kept = 0;
            bool synced = false;
            for (size_t k = 0; k < pending.size() && !synced; ++k) {
                const TableSettle& t = *pending[k];
                // Not yet submitted (the open encoder's): pending. Abandoned: no serial, so it leaves.
                const SettleOutcome o = t.abandoned ? SettleOutcome::Failed
                                        : t.serial  ? outcome(t.serial)
                                                    : SettleOutcome::Pending;
                synced = o == SettleOutcome::Succeeded;
                if (o == SettleOutcome::Pending) pending[kept++] = std::move(pending[k]);
            }
            if (synced) {
                x->tableSynced |= 1u << i;
                x->tableCovered[i] = 0;
                std::vector<std::shared_ptr<TableSettle>>().swap(pending);  // its storage freed
            } else {
                pending.resize(kept);
            }
        }
    }
}

Dependency releaseTables(std::span<BindGroup* const> groups, uint32_t shaderStages, StateOf stateOf, uint64_t cmd,
                         std::shared_ptr<TableSettle>& submission) {
    Dependency d;
    for (BindGroup* g : groups) {
        const auto* x = static_cast<const GroupBase*>(g);
        if (!x || !x->hasTable) continue;
        const uint32_t unsynced = shaderStages & ~coveredStages(*x, cmd);
        if (!unsynced) continue;
        if (!submission) submission = std::make_shared<TableSettle>();
        // Distinct submissions: one encoder's passes are recorded together, so its record is the latest if present.
        for (uint32_t i = 0; i < std::size(x->tableCovered); ++i)
            if (unsynced >> i & 1) {
                x->tableCovered[i] = cmd;
                auto& pending = x->tablePending[i];
                if (pending.empty() || pending.back() != submission) pending.push_back(submission);
            }
        for (const GroupResource& r : x->resources) {
            const uint32_t stages = shaderUseStages(r.visibility & unsynced);
            if (!r.table || !stages || (!r.texture && !r.buffer)) continue;
            Use u;
            u.texture = rootOf(r.texture);
            u.buffer = r.buffer;
            const SyncLocal& L = stateOf(u).now.local[0];  // Metal derives every encoder on one queue
            if (!L.writeStages) continue;
            d.srcStages |= L.writeStages;
            d.srcAccess |= L.writeAccess;
            d.dstStages |= stages;
            d.dstAccess |= r.type == BindingType::UniformBuffer ? kAccUniform : kAccShaderRead;
        }
    }
    return d;
}

bool appendNativeUses(Errors& err, std::vector<Use>& out, const NativePassDesc& d, bool tileStage) {
    bool ok = true;
    for (const NativeUse& n : d.uses) {
        if (!n.texture == !n.buffer || !n.stages || (n.stages & ~0xFFu) || (!tileStage && (n.stages & kNativeTile))) {
            err.report("native pass '%s': each use names one texture or buffer and the stages that touch it%s", d.label,
                       !tileStage && (n.stages & kNativeTile) ? " (this backend has no tile stage)" : "");
            ok = false;
            continue;
        }
        const bool write = n.access == Access::Write;
        Use u;
        u.texture = rootOf(n.texture);
        u.buffer = n.buffer;
        u.write = write;
        if (n.stages & kNativeVertexInput) u.stages |= kUseVertexInput, u.access |= kAccVertexAttribute | kAccIndex;
        if (n.stages & kNativeVertex) u.stages |= kUseVertexShader;
        if (n.stages & kNativeFragment) u.stages |= kUseFragmentShader;
        if (n.stages & kNativeCompute) u.stages |= kUseComputeShader;
        if (n.stages & kNativeTile) u.stages |= kUseTile;
        if (n.stages & (kNativeVertex | kNativeFragment | kNativeCompute | kNativeTile))
            u.access |= kAccShaderRead | (n.buffer ? kAccUniform : 0u) | (write ? kAccShaderWrite : 0u);
        if (n.stages & kNativeColorAttachment) u.stages |= kUseColorAttachment, u.access |= kAccColorRead | (write ? kAccColorWrite : 0u);
        if (n.stages & kNativeDepthAttachment) u.stages |= kUseDepthAttachment, u.access |= kAccDepthRead | (write ? kAccDepthWrite : 0u);
        // Write lets the pass read as well: a copy within one buffer reads what it writes.
        if (n.stages & kNativeCopy)
            u.stages |= kUseCopy, u.access |= kAccTransferRead | (write ? kAccTransferWrite : 0u);
        if (u.texture) {
            // One state for the whole pass, as for interface passes.
            const uint32_t shader = n.stages & (kNativeVertex | kNativeFragment | kNativeCompute | kNativeTile);
            const int kinds = int(shader != 0) + int((n.stages & kNativeColorAttachment) != 0) +
                              int((n.stages & kNativeDepthAttachment) != 0) + int((n.stages & kNativeCopy) != 0);
            if (kinds != 1 || (n.stages & kNativeVertexInput)) {
                err.report("native pass '%s': texture '%s' is used one way in a pass (a shader resource, an attachment "
                           "or a copy operand)", d.label, n.texture->desc.label);
                ok = false;
                continue;
            }
            u.state = shader ? (write ? TextureState::Storage : shaderState(u.texture))
                      : (n.stages & kNativeColorAttachment) ? TextureState::ColorAttachment
                      : (n.stages & kNativeDepthAttachment) ? (write ? TextureState::DepthAttachment : TextureState::DepthReadOnly)
                      : write                               ? TextureState::CopyDst
                                                            : TextureState::CopySrc;
            if (u.state == TextureState::Storage && !(u.texture->desc.usage & kTexStorage)) {
                err.report("native pass '%s': texture '%s' is written by shaders without storage usage", d.label,
                           n.texture->desc.label);
                ok = false;
                continue;
            }
        }
        out.push_back(u);
    }
    return ok;
}

void appendRenderPassUses(std::vector<Use>& out, const RenderPassDesc& d, uint64_t cmd) {
    for (const ColorAttachment& c : d.color) {
        Use u;
        u.texture = rootOf(c.texture);
        u.stages = kUseColorAttachment;
        u.write = true;
        u.discard = c.load != LoadOp::Load && static_cast<TextureBase*>(c.texture)->whole();
        u.state = TextureState::ColorAttachment;
        u.access = kAccColorRead | kAccColorWrite;  // blending reads, whatever the load
        out.push_back(u);
        if (c.resolveTarget) {
            Use r = u;
            r.texture = rootOf(c.resolveTarget);
            r.discard = static_cast<TextureBase*>(c.resolveTarget)->whole();
            r.access = kAccColorWrite;
            out.push_back(r);
        }
    }
    if (d.depth.texture) {
        Use u;
        u.texture = rootOf(d.depth.texture);
        u.stages = kUseDepthAttachment;
        u.write = !d.depth.readOnly;
        u.discard = !d.depth.readOnly && d.depth.load != LoadOp::Load && static_cast<TextureBase*>(d.depth.texture)->whole();
        u.state = d.depth.readOnly ? TextureState::DepthReadOnly : TextureState::DepthAttachment;
        u.access = d.depth.readOnly ? kAccDepthRead : kAccDepthRead | kAccDepthWrite;
        out.push_back(u);
    }
    for (BindGroup* g : d.bindGroups)
        appendGroupUses(out, *static_cast<const GroupBase*>(g), kStageVertex | kStageFragment, cmd);
    for (Buffer* b : d.vertexBuffers)
        out.push_back({nullptr, b, kUseVertexInput, false, false, TextureState::Sampled, kAccVertexAttribute});
    for (Buffer* b : d.indexBuffers)
        out.push_back({nullptr, b, kUseVertexInput, false, false, TextureState::Sampled, kAccIndex});
}

void appendComputePassUses(std::vector<Use>& out, const ComputePassDesc& d, uint64_t cmd) {
    for (BindGroup* g : d.bindGroups) appendGroupUses(out, *static_cast<const GroupBase*>(g), kStageCompute, cmd);
}

Use copySourceUse(Texture* t) {
    return {rootOf(t), nullptr, kUseCopy, false, false, TextureState::CopySrc, kAccTransferRead};
}
Use copySourceUse(Buffer* b) { return {nullptr, b, kUseCopy, false, false, TextureState::Sampled, kAccTransferRead}; }
Use copyDestinationUse(Buffer* b) {
    return {nullptr, b, kUseCopy, true, false, TextureState::Sampled, kAccTransferWrite};
}
Use clearUse(Buffer* b) { return {nullptr, b, kUseClear, true, false, TextureState::Sampled, kAccTransferWrite}; }
Use uploadUse(Buffer* b) { return {nullptr, b, kUseCopy, true, false, TextureState::Sampled, kAccTransferWrite}; }
Use uploadUse(Texture* t) {
    return {rootOf(t), nullptr, kUseCopy, true, static_cast<TextureBase*>(t)->whole(), TextureState::CopyDst,
            kAccTransferWrite};
}

bool checkResourceUses(Errors& err, std::span<const Use> merged, StateOf stateOf, const char* what, bool copyQueue) {
    bool ok = true;
    for (const Use& u : merged) {
        const SyncState& st = stateOf(u);
        const char* label = u.texture ? u.texture->desc.label : u.buffer->desc.label;
        if (copyQueue && u.buffer && (u.buffer->desc.usage & kBufExport)) {
            err.report("%s: exported buffer '%s' is used on the main queue only", what, label);
            ok = false;
        } else if (st.held) {
            err.report("%s: '%s' is handed off and not taken back", what, label);
            ok = false;
        } else if (st.table &&
                   (u.write || (u.texture && u.state != TextureState::Sampled && u.state != TextureState::Storage))) {
            err.report("%s: '%s' is in a resource table, so shaders only read it", what, label);
            ok = false;
        }
    }
    return ok;
}

bool admitUses(Errors& err, std::vector<Use>& uses, StateOf stateOf, const char* what, bool copyQueue) {
    bool ok = true;
    if (Texture* t = mergeUses(uses)) {
        err.report("%s: texture '%s' is used in two states", what, t->desc.label);
        ok = false;
    }
    if (!checkResourceUses(err, uses, stateOf, what, copyQueue)) ok = false;
    if (!ok) uses.clear();
    return ok;
}

bool checkUploadTarget(Errors& err, const SyncState& st, const char* label) {
    if (st.held || st.table || st.reacquiring) {
        err.report("upload into '%s', which is %s", label,
                   st.held    ? "handed off"
                   : st.table ? "in a resource table (read-only)"
                              : "taken back by the open encoder (upload after submitting it)");
        return false;
    }
    return true;
}

void markTables(const GroupBase& g, StateOf stateOf) {
    for (const GroupResource& r : g.resources) {
        if (!r.table || (!r.texture && !r.buffer)) continue;
        Use u;
        u.texture = rootOf(r.texture);
        u.buffer = r.buffer;
        stateOf(u).table = true;
    }
}

uint8_t layoutClass(TextureState s) {
    switch (s) {
        case TextureState::Sampled:
        case TextureState::DepthReadOnly: return 0;  // read-only
        case TextureState::Storage: return 1;        // general
        case TextureState::ColorAttachment:
        case TextureState::DepthAttachment: return 2;  // attachment
        case TextureState::CopySrc: return 3;
        case TextureState::CopyDst: break;
    }
    return 4;
}
bool sameVulkanLayout(TextureState a, TextureState b) { return layoutClass(a) == layoutClass(b); }
bool noLayouts(TextureState, TextureState) { return true; }

Texture* mergeUses(std::vector<Use>& uses) {
    std::vector<Use> out;
    out.reserve(uses.size());
    Texture* conflict = nullptr;
    // Indexed by resource once there are many (a table's first declaration); a scan is cheaper below that.
    constexpr size_t kScan = 32;
    std::unordered_map<const void*, size_t> index;
    if (uses.size() > kScan) index.reserve(uses.size());
    for (const Use& u : uses) {
        const void* key = u.texture ? static_cast<const void*>(u.texture) : static_cast<const void*>(u.buffer);
        Use* it = nullptr;
        if (uses.size() > kScan) {
            auto [at, added] = index.emplace(key, out.size());
            if (!added) it = &out[at->second];
        } else {
            for (Use& o : out)
                if ((u.texture ? static_cast<const void*>(o.texture) : static_cast<const void*>(o.buffer)) == key &&
                    !o.texture == !u.texture) {
                    it = &o;
                    break;
                }
        }
        if (!it) {
            out.push_back(u);
            continue;
        }
        if (u.texture && layoutClass(it->state) != layoutClass(u.state) && !conflict) conflict = u.texture;
        it->stages |= u.stages;
        it->access |= u.access;
        it->write = it->write || u.write;
        it->discard = it->discard && u.discard;
        if (u.write && u.texture) it->state = u.state;  // a written state wins (one layout class either way)
    }
    uses.swap(out);
    return conflict;
}

// ---------------------------------------------------------------------------------------------------------------------

bool SyncLocal::covers(uint32_t stages, uint32_t access) const {
    for (uint8_t i = 0; i < visibleCount; ++i)
        if ((visible[i].stages & stages) == stages && (visible[i].access & access) == access) return true;
    return false;
}
void SyncLocal::addVisible(uint32_t stages, uint32_t access) {
    for (uint8_t i = 0; i < visibleCount; ++i)
        if (visible[i].stages == stages) {
            visible[i].access |= access;
            return;
        }
    if (visibleCount < std::size(visible)) {
        visible[visibleCount++] = {stages, access};
    } else {
        visible[std::size(visible) - 1] = {stages, access};  // forgetting one only costs a later barrier
    }
}

void Derived::add(const Dependency& d) {
    for (Dependency& m : memory)
        if (m.srcStages == d.srcStages && m.dstStages == d.dstStages) {
            m.srcAccess |= d.srcAccess;
            m.dstAccess |= d.dstAccess;
            return;
        }
    memory.push_back(d);
}

namespace {

void addWait(Derived& out, uint64_t batch, uint32_t stages) {
    for (QueueWait& w : out.waits)
        if (w.batch == batch) {
            w.dstStages |= stages;
            return;
        }
    out.waits.push_back({batch, stages});
}

// One merged use of queue q, batch `batch`, against `st`; advances st.
void deriveOne(Derived& out, const Use& u, uint32_t q, uint64_t batch, SameLayout same, SyncCore& st,
               const Ordering& o) {
    SyncLocal& L = st.local[q];
    // A layout change rewrites the texture, so it is a write here even under a read.
    const bool transition = u.texture && same != noLayouts && (!st.initialized || !same(st.state, u.state));
    if (transition) {
        Transition t;
        t.texture = u.texture;
        t.fromUndefined = !st.initialized || u.discard;
        t.initialized = st.initialized;
        t.from = st.state;
        t.to = u.state;
        // The rule (Phase 1 G3): a layout change is a barrier from ALL_COMMANDS with every memory write to
        // ALL_COMMANDS with every memory access, on its queue, and the image's state on that queue restarts there.
        // ALL_COMMANDS is relative to the queue ("all operations performed by all commands supported on the queue it
        // is used with"), so it means the copy queue's own commands there, and takes in what no use declares (a
        // native pass's blit) and the queue's other layout transitions. Everything earlier on the queue then
        // happens-before the change and everything later, and is visible to it. A wait on the other queue that the
        // change needs is at ALL_COMMANDS too: a transition is in no pipeline stage, so a wait at the use's stages
        // orders it only through an operation run between them, of which there may be none. Why the destination
        // stays whole: only the change's own barrier's second scope orders the transition before later work.
        // Narrowed to this use's stages, a later use in another stage is ordered after it only through the next
        // transition of the image, and the order of two transitions carries no other command (the sync model's
        // V2b): the class K2.d's review found three times.
        consume(st, q, batch, u.stages, u.access, true, o, out, nullptr, kUseAllCommands);
        t.dep = {kUseAllCommands, kAccAllMemory, kUseAllCommands, kAccAllMemory};
        out.transitions.push_back(t);
        // This queue's obligations restart from the change: the change itself, a write (its batch is what the other
        // queue waits for, and that wait covers everything earlier here), covered for every later use here unless
        // this use writes (its own write comes after the barrier: later users wait for it).
        L.writeStages = L.writeAccess = L.readStages = 0;
        L.readBatch = 0;
        produce(L, u.stages, u.write ? u.access : 0u, batch, o);
        if (!u.write) {
            L.addVisible(allStagesOn(q), allAccessOn(q));
            L.readStages |= u.stages;
            L.readBatch = batch;
        }
    } else {
        const Dependency d = consume(st, q, batch, u.stages, u.access, u.write, o, out);
        if (d.srcStages) out.add(d);
        if (u.write) produce(L, u.stages, u.access, batch, o);
        if (u.write && o.mutation == SyncMutation::DeclaredWriteDropsWait) st.local[1 - q] = {};
    }
    if (u.texture) {
        st.initialized = true;
        st.state = u.state;
    }
}

}  // namespace

SyncMutation mutationOf(SyncMode m) {
    switch (m) {
        case SyncMode::MutationSecondReaderUnordered: return SyncMutation::SecondReaderUnordered;
        case SyncMode::MutationDeclaredWriteReplaces: return SyncMutation::DeclaredWriteReplaces;
        case SyncMode::MutationLateUploadDropped: return SyncMutation::LateUploadDropped;
        case SyncMode::MutationCompletionRetiresWrites: return SyncMutation::CompletionRetiresWrites;
        case SyncMode::MutationDeclaredWriteDropsWait: return SyncMutation::DeclaredWriteDropsWait;
        case SyncMode::MutationOwnWriteMasksOtherQueue: return SyncMutation::OwnWriteMasksOtherQueue;
        default: return SyncMutation::None;
    }
}

void produce(SyncLocal& L, uint32_t stages, uint32_t access, uint64_t batch, const Ordering& o) {
    L.through = std::max(L.through, o.serial);
    if (o.mutation == SyncMutation::DeclaredWriteReplaces) L.writeStages = L.writeAccess = L.readStages = 0;
    // A new write: no consumer is covered for it yet.
    L.visibleCount = 0;
    L.scope = 0;
    L.writeStages |= stages;
    L.writeAccess |= access & kAccWrites;
    L.writeBatch = batch;
}

Dependency consume(SyncLocal& L, uint32_t stages, uint32_t access, bool write, uint64_t batch, const Ordering& o) {
    L.through = std::max(L.through, o.serial);
    if (write) return {L.writeStages | L.readStages, L.writeAccess, stages, access};
    Dependency d{0, 0, stages, access};
    if (L.writeStages) {
        // A per-encoder barrier covers its own encoder only.
        const bool inScope = L.scope == o.scope || o.mutation == SyncMutation::SecondReaderUnordered;
        if (!inScope || !L.covers(stages, access)) {
            d.srcStages = L.writeStages;
            d.srcAccess = L.writeAccess;
            if (!inScope) L.scope = o.scope, L.visibleCount = 0;
            L.addVisible(stages, access);
        }
    }
    L.readStages |= stages;
    L.readBatch = batch;
    return d;
}

Dependency consume(SyncCore& st, uint32_t q, uint64_t batch, uint32_t stages, uint32_t access, bool write,
                   const Ordering& o, Derived& out, bool* waited, uint32_t waitStages) {
    SyncLocal& L = st.local[q];
    const SyncLocal& P = st.local[1 - q];
    bool any = false;
    const uint32_t at = waitStages ? waitStages : stages;
    // Not yet covered by a wait on that batch at `covered` (one at every command covers all).
    auto uncovered = [at](uint32_t covered) { return !(covered & kUseAllCommands) && (at & ~covered); };
    // The other queue's writes: a wait on the latest batch that wrote, at the stages not yet covered (its signal
    // follows every earlier batch of that queue; the wait covers every later command here at its stages).
    // `any`: this use follows the other queue's work through a wait, emitted now or earlier.
    if (P.writeStages && !(o.mutation == SyncMutation::OwnWriteMasksOtherQueue && L.writeStages)) {
        if (L.waitFor != P.writeBatch) L.waitFor = P.writeBatch, L.waitStages = 0;
        if (uncovered(L.waitStages)) {
            addWait(out, P.writeBatch, at);
            L.waitStages |= at;
        }
        any = true;
    }
    // Its reads, before a write here: a wait on the latest batch that read, at the stages not yet covered.
    if (write && P.readStages) {
        if (L.readWaitFor != P.readBatch) L.readWaitFor = P.readBatch, L.readWaitStages = 0;
        if (uncovered(L.readWaitStages)) {
            addWait(out, P.readBatch, at);
            L.readWaitStages |= at;
        }
        any = true;
    }
    if (waited) *waited = any;
    return consume(L, stages, access, write, batch, o);
}

void retire(SyncCore& st, const Ordering& o) {
    for (SyncLocal& L : st.local)
        if (L.through && L.through <= o.completed) {
            if (o.mutation == SyncMutation::CompletionRetiresWrites) L = {};
            L.readStages = 0, L.readBatch = 0;
        }
}

void retire(SyncCore& st) { st = SyncCore{}; }

void derive(Derived& out, std::span<const Use> merged, uint32_t queue, uint64_t batch, bool encoder, SameLayout same,
            StateOf stateOf, const Ordering& o) {
    for (const Use& u : merged) {
        SyncState& s = stateOf(u);
        retire(s.now, o);
        if (encoder && s.encoderBatch != batch) {
            s.encoderBatch = batch;
            s.beforeEncoder = s.now;
            s.encoderQueue = queue;
            s.encoderStages = s.encoderAccess = 0;
            s.encoderWrote = false;
        }
        deriveOne(out, u, queue, batch, same, s.now, o);
        if (encoder) {
            s.encoderStages |= u.stages;
            s.encoderAccess |= u.access;
            s.encoderWrote = s.encoderWrote || u.write;
        }
    }
}

void deriveUpload(UploadSync& out, const Use& u, uint64_t batch, uint64_t encoderBatch, SameLayout same,
                  SyncState& s, const Ordering& ordering) {
    Ordering o = ordering;
    o.scope = 0;  // an upload is a write: nothing to order per encoder
    retire(s.now, o);
    const bool encoderUsed = encoderBatch && s.encoderBatch == encoderBatch;
    SyncCore& base = encoderUsed ? s.beforeEncoder : s.now;
    Derived d;
    const bool intra = base.local[0].writeBatch == batch;  // an earlier upload of this batch wrote it
    deriveOne(d, u, 0, batch, same, base, o);
    if (intra) {
        // After the batch's earlier copy of it, within the uploads' encoder. The rest of the obligations were ordered
        // before every copy of the batch by the leading dependency of that earlier copy, and they have gained only this
        // batch's copies since.
        SyncLocal copies;
        produce(copies, kUseCopy, kAccTransferWrite, batch, o);
        out.intra = consume(copies, u.stages, u.access, true, batch, o);
    } else {
        for (const Dependency& m : d.memory) out.leading.add(m);
        out.leading.transitions.insert(out.leading.transitions.end(), d.transitions.begin(), d.transitions.end());
    }
    for (const QueueWait& w : d.waits) addWait(out.leading, w.batch, w.dstStages);
    if (!encoderUsed) return;  // the upload entered the live obligations above
    out.encoderUsed = true;
    // The upload's waits on the other queue go before the open encoder's submission (in it, or in the uploads' own
    // submission ahead of it), so their coverage holds for the live state too, while it names the same batch.
    SyncLocal& live = s.now.local[0];
    const SyncLocal& other = s.now.local[1];
    const SyncLocal& b = base.local[0];
    if (b.waitFor && b.waitFor == other.writeBatch) {
        if (live.waitFor != b.waitFor) live.waitFor = b.waitFor, live.waitStages = 0;
        live.waitStages |= b.waitStages;
    }
    if (b.readWaitFor && b.readWaitFor == other.readBatch) {
        if (live.readWaitFor != b.readWaitFor) live.readWaitFor = b.readWaitFor, live.readWaitStages = 0;
        live.readWaitStages |= b.readWaitStages;
    }
    // The encoder's earlier uses run after the upload: they wait for it (a copy-queue encoder waits for the uploads'
    // submission instead).
    if (s.encoderQueue == 0) {
        SyncLocal upload;
        produce(upload, kUseCopy, kAccTransferWrite, batch, o);
        out.trailing.merge(consume(upload, s.encoderStages, s.encoderAccess, s.encoderWrote, batch, o));
    }
    // In the live obligations the upload is a write like any other, though it runs before the encoder's uses.
    SyncLocal& L = s.now.local[0];
    if (!(o.mutation == SyncMutation::LateUploadDropped && s.encoderWrote))
        produce(L, kUseCopy, kAccTransferWrite, batch, o);
    // Where the encoder only read it on this queue, its reads follow the upload, made visible to them by the trailing
    // dependency, whose second scope is every later command (a per-encoder consumer never counts this coverage).
    if (!s.encoderWrote && s.encoderQueue == 0) L.addVisible(s.encoderStages, s.encoderAccess);
}

// ---------------------------------------------------------------------------------------------------------------------

void PassRules::beginRender(Errors& err, const RenderPassDesc& d) {
    *this = PassRules{};
    kind_ = Kind::Render;
    label_ = d.label;
    groups_.assign(d.bindGroups.begin(), d.bindGroups.end());
    depthReadOnly_ = d.depth.texture && d.depth.readOnly;
    vertexBuffers_.assign(d.vertexBuffers.begin(), d.vertexBuffers.end());
    indexBuffers_.assign(d.indexBuffers.begin(), d.indexBuffers.end());
    for (Buffer* b : vertexBuffers_)
        if (!b) err.report("pass '%s': a null vertex buffer is declared", label_);
    for (Buffer* b : indexBuffers_)
        if (!b) err.report("pass '%s': a null index buffer is declared", label_);
    uint32_t w = 0, h = 0, samples = 0;
    auto attachment = [&](Texture* t, const char* what) {
        if (!t) return;
        if (!(t->desc.usage & kTexRenderAttachment)) err.report("pass '%s': %s '%s' lacks attachment usage", label_, what, t->desc.label);
        if (!static_cast<TextureBase*>(t)->single())
            err.report("pass '%s': %s '%s' has more than one mip or layer (attach a view of one)", label_, what,
                       t->desc.label);
        if (w == 0) {
            w = t->desc.width;
            h = t->desc.height;
            samples = t->desc.sampleCount;
        } else if (t->desc.width != w || t->desc.height != h || t->desc.sampleCount != samples) {
            err.report("pass '%s': attachments differ in size or sample count ('%s')", label_, t->desc.label);
        }
    };
    for (const ColorAttachment& c : d.color) {
        if (!c.texture) err.report("pass '%s': a colour attachment without a texture", label_);
        attachment(c.texture, "colour attachment");
        if (c.resolveTarget &&
            (c.resolveTarget->desc.sampleCount != 1 || !static_cast<TextureBase*>(c.resolveTarget)->single() ||
             !c.texture || c.texture->desc.sampleCount == 1 ||
             c.resolveTarget->desc.format != c.texture->desc.format || c.resolveTarget->desc.width != c.texture->desc.width ||
             c.resolveTarget->desc.height != c.texture->desc.height || formatInfo(c.texture->desc.format).integer))
            err.report("pass '%s': a resolve target needs a multisampled non-integer source of its format and size",
                       label_);
    }
    attachment(d.depth.texture, "depth attachment");
    if (d.depth.texture && !formatInfo(d.depth.texture->desc.format).depth)
        err.report("pass '%s': depth attachment '%s' has a colour format", label_, d.depth.texture->desc.label);
    if (w == 0) err.report("pass '%s': a render pass needs an attachment", label_);
    // A texture is an attachment or a binding, never both (a read-only depth attachment may be sampled).
    for (BindGroup* g : d.bindGroups) {
        if (!g) {
            err.report("pass '%s': a null bind group is declared", label_);
            continue;
        }
        for (const GroupResource& r : static_cast<const GroupBase*>(g)->resources) {
            if (!r.texture) continue;
            const TextureBase* root = rootOf(r.texture);
            for (const ColorAttachment& c : d.color)
                if ((c.texture && root == rootOf(c.texture)) || (c.resolveTarget && root == rootOf(c.resolveTarget)))
                    err.report("pass '%s': texture '%s' is both an attachment and a binding", label_, r.texture->desc.label);
            if (d.depth.texture && root == rootOf(d.depth.texture) && !(d.depth.readOnly && r.type == BindingType::Texture))
                err.report("pass '%s': depth texture '%s' is bound while attached writable", label_, r.texture->desc.label);
        }
    }
}

void PassRules::beginNative(const NativePassDesc& d) {
    *this = PassRules{};
    kind_ = Kind::Native;
    label_ = d.label;
}

void PassRules::beginCompute(Errors& err, const ComputePassDesc& d) {
    *this = PassRules{};
    kind_ = Kind::Compute;
    label_ = d.label;
    groups_.assign(d.bindGroups.begin(), d.bindGroups.end());
    for (BindGroup* g : d.bindGroups)
        if (!g) err.report("pass '%s': a null bind group is declared", label_);
}

bool PassRules::setRenderPipeline(Errors& err, const RenderPipelineBase* p) {
    if (p->depthWrite && depthReadOnly_) {
        err.report("pass '%s': a depth-writing pipeline in a pass whose depth attachment is read-only", label_);
        return false;
    }
    render_ = p;
    for (auto& s : set_) s = nullptr;  // groups are rebound for the new pipeline's layouts
    return true;
}
void PassRules::setComputePipeline(const ComputePipelineBase* p) {
    compute_ = p;
    for (auto& s : set_) s = nullptr;
}

bool PassRules::pipelineReady(Errors& err, const char* call) {
    if (kind_ == Kind::Render ? render_ != nullptr : compute_ != nullptr) return true;
    err.report("pass '%s': %s before setPipeline", label_, call);
    return false;
}

bool PassRules::setBindGroup(Errors& err, uint32_t index, BindGroup* g) {
    if (!pipelineReady(err, "setBindGroup")) return false;
    if (!g || std::find(groups_.begin(), groups_.end(), g) == groups_.end()) {
        err.report("pass '%s': sets bind group %u, which the pass did not declare", label_, index);
        return false;
    }
    const auto& layouts = kind_ == Kind::Render ? render_->layouts : compute_->layouts;
    if (index >= layouts.size()) {
        err.report("pass '%s': bind group index %u is beyond the pipeline's %zu layouts", label_, index, layouts.size());
        return false;
    }
    const auto* group = static_cast<const GroupBase*>(g);
    const LayoutInfo* want = layouts[index].get();
    bool ok = group->layout->entries.size() == want->entries.size();
    for (const BindGroupLayoutEntry& e : want->entries) {
        const BindGroupLayoutEntry* have = group->layout->find(e.binding);
        // The group's visibility must cover the pipeline's: synchronisation is derived from the group's.
        ok = ok && have && have->type == e.type && have->multisampled == e.multisampled &&
             have->dimension == e.dimension && have->arrayCount == e.arrayCount &&
             (have->visibility & e.visibility) == e.visibility;
    }
    if (!ok) {
        err.report("pass '%s': bind group %u's layout does not match the pipeline's layout at that index", label_, index);
        return false;
    }
    set_[index] = group;
    return true;
}

bool PassRules::setVertexBuffer(Errors& err, uint32_t slot, Buffer* b, uint64_t offset) {
    if (!pipelineReady(err, "setVertexBuffer")) return false;
    if (!b || std::find(vertexBuffers_.begin(), vertexBuffers_.end(), b) == vertexBuffers_.end()) {
        err.report("pass '%s': setVertexBuffer(%u) with a buffer the pass did not declare", label_, slot);
        return false;
    }
    if (!(b->desc.usage & kBufVertex) || offset >= b->desc.size || slot >= kMaxVertexBuffers) {
        err.report("pass '%s': setVertexBuffer(%u): buffer '%s' needs vertex usage and an offset inside it", label_,
                   slot, b->desc.label);
        return false;
    }
    vertexSlotsSet_ |= 1u << slot;
    return true;
}

bool PassRules::setIndexBuffer(Errors& err, Buffer* b, uint64_t offset) {
    if (!b || std::find(indexBuffers_.begin(), indexBuffers_.end(), b) == indexBuffers_.end()) {
        err.report("pass '%s': setIndexBuffer with a buffer the pass did not declare", label_);
        return false;
    }
    if (!(b->desc.usage & kBufIndex) || offset >= b->desc.size) {
        err.report("pass '%s': setIndexBuffer: buffer '%s' needs index usage and an offset inside it", label_, b->desc.label);
        return false;
    }
    indexSet_ = true;
    return true;
}

bool PassRules::draw(Errors& err, bool indexed) {
    if (!pipelineReady(err, indexed ? "drawIndexed" : "draw")) return false;
    for (size_t i = 0; i < render_->layouts.size(); ++i)
        if (!set_[i] && (render_->usedGroups >> i & 1)) {
            err.report("pass '%s': draw with bind group %zu of the pipeline unset", label_, i);
            return false;
        }
    for (size_t i = 0; i < render_->vertexStrides.size(); ++i)
        if (!(vertexSlotsSet_ & (1u << i))) {
            err.report("pass '%s': draw with vertex buffer slot %zu of the pipeline unset", label_, i);
            return false;
        }
    if (indexed && !indexSet_) {
        err.report("pass '%s': drawIndexed without an index buffer", label_);
        return false;
    }
    return true;
}

bool PassRules::dispatch(Errors& err) {
    if (!pipelineReady(err, "dispatch")) return false;
    for (size_t i = 0; i < compute_->layouts.size(); ++i)
        if (!set_[i] && (compute_->usedGroups >> i & 1)) {
            err.report("pass '%s': dispatch with bind group %zu of the pipeline unset", label_, i);
            return false;
        }
    return true;
}

// ---------------------------------------------------------------------------------------------------------------------

const ShaderEntryPoint* ModuleBase::find(const char* name) const {
    for (const ShaderEntryPoint& e : entries)
        if (std::strcmp(e.name, name) == 0) return &e;
    return nullptr;
}

void ModuleBase::copyEntries(std::span<const ShaderEntryPoint> in) {
    names_.assign(in.size(), {});
    uses_.assign(in.size(), {});
    entries.assign(in.begin(), in.end());
    for (size_t i = 0; i < in.size(); ++i) {
        names_[i] = in[i].name;
        uses_[i].assign(in[i].bindings.begin(), in[i].bindings.end());
    }
    for (size_t i = 0; i < in.size(); ++i) {
        entries[i].name = names_[i].c_str();
        entries[i].bindings = uses_[i];
    }
}

bool spirvDeclaresCapability(std::span<const uint8_t> spirv, uint32_t capability) {
    const size_t n = spirv.size() / 4;
    auto word = [&](size_t i) {
        uint32_t w;
        std::memcpy(&w, spirv.data() + 4 * i, 4);
        return w;
    };
    for (size_t i = 5; i < n;) {  // after the 5-word header; capabilities come first
        const uint32_t count = word(i) >> 16, op = word(i) & 0xFFFF;
        if (count == 0 || op != 17 /* OpCapability */) return false;
        if (i + 1 < n && word(i + 1) == capability) return true;
        i += count;
    }
    return false;
}

std::vector<LayoutRef> layoutRefs(std::span<BindGroupLayout* const> ls) {
    std::vector<LayoutRef> out;
    for (BindGroupLayout* l : ls) out.push_back(static_cast<const LayoutBase*>(l)->info);
    return out;
}

uint32_t usedGroups(const ShaderEntryPoint& e) {
    uint32_t m = 0;
    for (const ShaderBindingUse& u : e.bindings) m |= 1u << u.group;
    return m;
}

bool checkEntryBindings(Errors& err, const char* pipeline, const ShaderEntryPoint& e,
                        std::span<BindGroupLayout* const> layouts) {
    for (const ShaderBindingUse& u : e.bindings) {
        const BindGroupLayoutEntry* le =
            u.group < layouts.size() && layouts[u.group] ? static_cast<const LayoutBase*>(layouts[u.group])->info->find(u.binding)
                                                         : nullptr;
        const bool kind = le && (le->type == u.type || (le->type == BindingType::StorageBuffer &&
                                                        u.type == BindingType::StorageBufferReadOnly));
        const bool shape = le && le->dimension == u.dimension && le->arrayCount == u.arrayCount;
        if (!le || !kind || le->multisampled != u.multisampled || !shape || !(le->visibility & e.stage)) {
            err.report("pipeline '%s': entry point %s uses group %u binding %u, which the pipeline's layouts %s",
                       pipeline, e.name, u.group, u.binding,
                       !le     ? "do not have"
                       : !kind ? "declare as another kind (or read-only where the shader writes)"
                       : le->multisampled != u.multisampled ? "declare with another sample count"
                       : !shape                             ? "declare with another dimension or array size"
                                                            : "do not make visible to its stage");
            return false;
        }
    }
    for (uint32_t g = 0; g < 32; ++g)
        if ((e.declaredGroups >> g & 1) && (g >= layouts.size() || !layouts[g])) {
            err.report("pipeline '%s': entry point %s declares group %u in its Metal code, which the pipeline's layouts "
                       "leave out (Metal needs every group its code declares bound, used or not)",
                       pipeline, e.name, g);
            return false;
        }
    return true;
}

bool DeviceBase::refuseRead(const SyncState& st, const char* label) {
    // No mapping is handed out before every writer whose bytes may survive has an outcome: a pointer taken while the
    // last writer runs would read an earlier failed writer's bytes that it leaves in place.
    const SubmitSerial last = std::max(st.writtenBy, st.uploadedBy);
    if (last) settle(last);
    for (SubmitSerial by : {st.writtenBy, st.uploadedBy}) {
        if (!by) continue;
        const std::optional<std::string> f = failure(by);
        if (!f) continue;
        errorSink().report("mapRead: buffer '%s' was last written by submission %llu, which failed (%s): nothing of it "
                           "is read", label, (unsigned long long)by, f->c_str());
        return true;
    }
    // An earlier writer whose bytes a later partial write left in place.
    if (!last || !st.coveredFrom || st.coveredFrom >= last) return false;
    if (!failedBetween(st.coveredFrom - 1, last - 1)) return false;
    for (SubmitSerial s = st.coveredFrom; s < last; ++s)
        if (const std::optional<std::string> f = failure(s)) {
            errorSink().report("mapRead: buffer '%s': submission %llu failed (%s), between the last write that covered "
                               "all of the buffer and its last writer: nothing of it is read", label,
                               (unsigned long long)s, f->c_str());
            break;
        }
    return true;
}

bool copiesWhole(const Texture* src, const Buffer* dst, uint64_t dstOffset, uint32_t bytesPerRow) {
    return dstOffset == 0 && bytesPerRow == uint64_t(src->desc.width) * formatInfo(src->desc.format).bytesPerTexel &&
           uint64_t(bytesPerRow) * src->desc.height >= dst->desc.size;
}

void stallAbort(const char* format, ...) {
    char text[512];
    va_list args;
    va_start(args, format);
    const int n = std::vsnprintf(text, sizeof text, format, args);
    va_end(args);
    // Written only where the write cannot wait on a reader: a regular file (a log, a test's capture: O_NONBLOCK does
    // not apply, and no reader holds it back), or anything else once fd 2 is made non-blocking. A destination that
    // cannot be made so (fcntl failed) gets no diagnostic; the abort happens regardless. A reader that has gone (a
    // closed pipe) would raise SIGPIPE, whose default ends the process before the abort: blocked on this thread from
    // here to the abort, so the write only fails.
    sigset_t sigpipe;
    sigemptyset(&sigpipe);
    sigaddset(&sigpipe, SIGPIPE);
    (void)pthread_sigmask(SIG_BLOCK, &sigpipe, nullptr);
    struct stat st{};
    const bool regular = fstat(STDERR_FILENO, &st) == 0 && S_ISREG(st.st_mode);
    const int flags = regular ? -1 : fcntl(STDERR_FILENO, F_GETFL);
    const bool nonBlocking = flags != -1 && fcntl(STDERR_FILENO, F_SETFL, flags | O_NONBLOCK) != -1;
    if (n > 0 && (regular || nonBlocking)) (void)!write(STDERR_FILENO, text, std::min<size_t>(size_t(n), sizeof text - 1));
    // fd 2's file status is shared with whatever else holds the open file (a parent shell, a pipe's writer): put it back.
    if (nonBlocking) (void)fcntl(STDERR_FILENO, F_SETFL, flags);
    std::abort();
}

void noteReadbackWrite(SyncState& st, SubmitSerial s, bool whole) {
    if (whole || !st.coveredFrom) st.coveredFrom = s;
}

bool DeviceBase::refuseTimestamps(SubmitSerial s) {
    const std::optional<std::string> f = failure(s);
    if (!f) return false;
    errorSink().report("readTimestamps: submission %llu failed (%s)", (unsigned long long)s, f->c_str());
    return true;
}

void noteReadbackWrites(std::vector<Buffer*>& out, std::span<const Use> merged) {
    for (const Use& u : merged)
        if (u.buffer && u.write && (u.buffer->desc.usage & kBufReadback) &&
            std::find(out.begin(), out.end(), u.buffer) == out.end())
            out.push_back(u.buffer);
}

SubmitSerial TimestampHistory::add(SubmitSerial s, std::vector<uint64_t> ns) {
    if (ring_.size() < kKeep) {
        ring_.emplace_back(s, std::move(ns));
        return 0;
    }
    const SubmitSerial dropped = ring_[next_].first;
    ring_[next_] = {s, std::move(ns)};
    next_ = (next_ + 1) % kKeep;
    return dropped;
}

bool TimestampHistory::read(SubmitSerial s, std::span<uint64_t> out) const {
    if (out.empty()) return true;
    for (const auto& [serial, ns] : ring_)
        if (serial == s) {
            if (out.size() > ns.size()) return false;
            std::copy_n(ns.begin(), out.size(), out.begin());
            return true;
        }
    return false;
}

}  // namespace detail
}  // namespace palladion::rhi

namespace palladion::rhi::testing {

void failSubmission(Device& device, SubmitSerial serial) {
    auto* d = dynamic_cast<detail::DeviceBase*>(&device);
    if (!d) {
        std::fprintf(stderr, "[rhi] testing::failSubmission: not a backend's device\n");
        std::abort();
    }
    d->injectFailure(serial);
}

namespace {
detail::DeviceBase& base(Device& device, const char* hook) {
    auto* d = dynamic_cast<detail::DeviceBase*>(&device);
    if (!d) {
        std::fprintf(stderr, "[rhi] testing::%s: not a backend's device\n", hook);
        std::abort();
    }
    return *d;
}
}  // namespace

void loseCompletionSignal(Device& device, SubmitSerial serial) {
    base(device, "loseCompletionSignal").loseCompletionSignal(serial);
}
void dropFeedback(Device& device, SubmitSerial serial) { base(device, "dropFeedback").dropFeedback(serial); }
void failStagingAllocations(Device& device, uint32_t n) { base(device, "failStagingAllocations").stagingFailures = n; }

}  // namespace palladion::rhi::testing
