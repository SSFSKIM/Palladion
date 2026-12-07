#include "common.h"

#include "palladion/rhi/shader.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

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
    if (dev.caps().backend == Backend::Metal)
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

bool checkTextureDesc(Errors& err, const TextureDesc& d, const Caps& caps) {
    if (d.format == Format::Undefined || d.width == 0 || d.height == 0 || d.usage == 0) {
        err.report("texture '%s': a format, a size and a usage are required", d.label);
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

bool fillGroup(Errors& err, const BindGroupDesc& d, GroupBase* g) {
    if (!d.layout) {
        err.report("bind group '%s': no layout", d.label);
        return false;
    }
    const LayoutInfo* layout = static_cast<const LayoutBase*>(d.layout)->info.get();
    g->layout = static_cast<const LayoutBase*>(d.layout)->info;
    g->resources.clear();
    std::vector<BindGroupLayoutEntry> sorted = layout->entries;
    std::sort(sorted.begin(), sorted.end(), [](auto& a, auto& b) { return a.binding < b.binding; });
    for (const BindGroupLayoutEntry& le : sorted) {
        const BindGroupEntry* e = nullptr;
        for (const BindGroupEntry& x : d.entries)
            if (x.binding == le.binding) {
                if (e) {
                    err.report("bind group '%s': binding %u is given twice", d.label, le.binding);
                    return false;
                }
                e = &x;
            }
        if (!e) {
            err.report("bind group '%s': binding %u of its layout is not given", d.label, le.binding);
            return false;
        }
        GroupResource r;
        r.type = le.type;
        r.visibility = le.visibility;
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
                if (e->offset + e->size > e->buffer->desc.size || e->offset >= e->buffer->desc.size) {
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
        g->resources.push_back(r);
    }
    for (const BindGroupEntry& x : d.entries)
        if (!layout->find(x.binding)) {
            err.report("bind group '%s': binding %u is not in its layout", d.label, x.binding);
            return false;
        }
    return true;
}

bool checkCopyTextureToBuffer(Errors& err, Texture* src, Buffer* dst, uint64_t dstOffset, uint32_t bytesPerRow) {
    if (!src || !dst) {
        err.report("copyTextureToBuffer: null operand");
        return false;
    }
    const TextureDesc& t = src->desc;
    if (!(t.usage & kTexCopySrc) || t.sampleCount != 1) {
        err.report("copyTextureToBuffer: texture '%s' needs copy-source usage and one sample", t.label);
        return false;
    }
    if (!(dst->desc.usage & kBufCopyDst)) {
        err.report("copyTextureToBuffer: buffer '%s' needs copy-destination usage", dst->desc.label);
        return false;
    }
    if (bytesPerRow % 256 || bytesPerRow % formatInfo(t.format).bytesPerTexel ||
        bytesPerRow < t.width * formatInfo(t.format).bytesPerTexel ||
        dstOffset + uint64_t(bytesPerRow) * t.height > dst->desc.size) {
        err.report("copyTextureToBuffer: rows of %u bytes from %llu do not fit texture '%s' into buffer '%s' "
                   "(a multiple of 256, at least a row)",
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
    if (so + size > src->desc.size || dso + size > dst->desc.size || (so | dso | size) % 4 || size == 0) {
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
    if (!b || !(b->desc.usage & kBufCopyDst) || (offset | size) % 4 || offset + size > b->desc.size || size == 0) {
        err.report("clearBuffer: needs a copy-destination buffer and an in-bounds range, multiples of 4");
        return false;
    }
    return true;
}

bool checkWriteBuffer(Errors& err, Buffer* b, uint64_t offset, uint64_t size) {
    if (!b || !(b->desc.usage & kBufCopyDst) || offset + size > b->desc.size || (offset | size) % 4) {
        err.report("writeBuffer: needs a copy-destination buffer and an in-bounds range, multiples of 4");
        return false;
    }
    return true;
}

bool checkWriteTexture(Errors& err, Texture* t, uint32_t bytesPerRow) {
    if (!t || !(t->desc.usage & kTexCopyDst) || t->desc.sampleCount != 1 || formatInfo(t->desc.format).depth ||
        bytesPerRow < t->desc.width * formatInfo(t->desc.format).bytesPerTexel ||
        bytesPerRow % formatInfo(t->desc.format).bytesPerTexel) {
        err.report("writeTexture: needs a single-sample colour texture with copy-destination usage and rows of whole "
                   "texels, each at least a texture row");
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

void appendGroupUses(std::vector<Use>& out, const GroupBase& g, uint32_t shaderStages) {
    for (const GroupResource& r : g.resources) {
        const uint32_t stages = shaderUseStages(r.visibility & shaderStages);
        if (!stages || (!r.texture && !r.buffer)) continue;
        Use u;
        u.texture = r.texture;
        u.buffer = r.buffer;
        u.stages = stages;
        u.write = r.type == BindingType::StorageBuffer || r.type == BindingType::StorageTexture;
        u.state = r.type == BindingType::StorageTexture ? TextureState::Storage : TextureState::Sampled;
        u.access = r.type == BindingType::UniformBuffer ? kAccUniform
                   : u.write                            ? kAccShaderRead | kAccShaderWrite
                                                        : kAccShaderRead;
        out.push_back(u);
    }
}

void appendRenderPassUses(std::vector<Use>& out, const RenderPassDesc& d) {
    for (const ColorAttachment& c : d.color) {
        Use u;
        u.texture = c.texture;
        u.stages = kUseColorAttachment;
        u.write = true;
        u.discard = c.load != LoadOp::Load;
        u.state = TextureState::ColorAttachment;
        u.access = kAccColorRead | kAccColorWrite;  // blending reads, whatever the load
        out.push_back(u);
        if (c.resolveTarget) {
            Use r = u;
            r.texture = c.resolveTarget;
            r.discard = true;
            r.access = kAccColorWrite;
            out.push_back(r);
        }
    }
    if (d.depth.texture) {
        Use u;
        u.texture = d.depth.texture;
        u.stages = kUseDepthAttachment;
        u.write = !d.depth.readOnly;
        u.discard = !d.depth.readOnly && d.depth.load != LoadOp::Load;
        u.state = d.depth.readOnly ? TextureState::DepthReadOnly : TextureState::DepthAttachment;
        u.access = d.depth.readOnly ? kAccDepthRead : kAccDepthRead | kAccDepthWrite;
        out.push_back(u);
    }
    for (BindGroup* g : d.bindGroups) appendGroupUses(out, *static_cast<const GroupBase*>(g), kStageVertex | kStageFragment);
    for (Buffer* b : d.vertexBuffers)
        out.push_back({nullptr, b, kUseVertexInput, false, false, TextureState::Sampled, kAccVertexAttribute});
    for (Buffer* b : d.indexBuffers)
        out.push_back({nullptr, b, kUseVertexInput, false, false, TextureState::Sampled, kAccIndex});
}

void appendComputePassUses(std::vector<Use>& out, const ComputePassDesc& d) {
    for (BindGroup* g : d.bindGroups) appendGroupUses(out, *static_cast<const GroupBase*>(g), kStageCompute);
}

Use copySourceUse(Texture* t) { return {t, nullptr, kUseCopy, false, false, TextureState::CopySrc, kAccTransferRead}; }
Use copySourceUse(Buffer* b) { return {nullptr, b, kUseCopy, false, false, TextureState::Sampled, kAccTransferRead}; }
Use copyDestinationUse(Buffer* b) {
    return {nullptr, b, kUseCopy, true, false, TextureState::Sampled, kAccTransferWrite};
}
Use clearUse(Buffer* b) { return {nullptr, b, kUseClear, true, false, TextureState::Sampled, kAccTransferWrite}; }
Use uploadUse(Buffer* b) { return {nullptr, b, kUseCopy, true, false, TextureState::Sampled, kAccTransferWrite}; }
Use uploadUse(Texture* t) { return {t, nullptr, kUseCopy, true, true, TextureState::CopyDst, kAccTransferWrite}; }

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
    Texture* conflict = nullptr;
    for (const Use& u : uses) {
        auto it = std::find_if(out.begin(), out.end(), [&](const Use& o) {
            return u.texture ? o.texture == u.texture : (!o.texture && o.buffer == u.buffer);
        });
        if (it == out.end()) {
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
void deriveOne(Derived& out, const Use& u, uint32_t q, uint64_t batch, SameLayout same, SyncCore& st) {
    const uint32_t p = 1 - q;
    SyncLocal& L = st.local[q];
    // A layout change rewrites the texture, so it is a write here even under a read.
    const bool transition = u.texture && same != noLayouts && (!st.initialized || !same(st.state, u.state));
    // The other queue. Its last write, before this queue's first use since (later uses chain from that one's wait),
    // or its reads since the last write, before a write: a wait on its batch, which also makes the memory visible.
    const bool waitedWrite = st.writeBatch && st.writeQueue == p && !L.writeStages && !L.readStages;
    if (waitedWrite) addWait(out, st.writeBatch, u.stages);
    const bool waitedRead = (u.write || transition) && st.readBatch[p];
    if (waitedRead) addWait(out, st.readBatch[p], u.stages);

    if (transition) {
        Transition t;
        t.texture = u.texture;
        t.fromUndefined = !st.initialized || u.discard;
        t.from = st.state;
        t.to = u.state;
        // After a wait, from the wait's stages, so the change follows it.
        t.dep.srcStages = L.writeStages | L.readStages | (waitedWrite || waitedRead ? u.stages : 0u);
        t.dep.srcAccess = L.writeAccess;
        t.dep.dstStages = u.stages;
        t.dep.dstAccess = u.access;
        out.transitions.push_back(t);
        // The change is a write: later users wait for it.
        L = {};
        L.writeStages = u.stages;
        if (u.write) {
            L.writeAccess = u.access & kAccWrites;
        } else {
            L.readStages = u.stages;
            L.addVisible(u.stages, u.access);
        }
    } else if (u.write) {
        const uint32_t src = L.writeStages | L.readStages;
        if (src) out.add({src, L.writeAccess, u.stages, u.access});
        L = {};
        L.writeStages = u.stages;
        L.writeAccess = u.access & kAccWrites;
    } else if (waitedWrite) {
        L.writeStages = u.stages;  // later uses on this queue chain from the wait
        L.addVisible(u.stages, ~0u);
        L.readStages = u.stages;
    } else {
        if (L.writeStages && !L.covers(u.stages, u.access)) {
            out.add({L.writeStages, L.writeAccess, u.stages, u.access});
            L.addVisible(u.stages, u.access);
        }
        L.readStages |= u.stages;
    }

    if (u.texture) {
        st.initialized = true;
        st.state = u.state;
    }
    if (u.write || transition) {
        st.writeQueue = q;
        st.writeBatch = batch;
        st.readBatch[q] = st.readBatch[p] = 0;
        st.local[p] = {};
    }
    if (!u.write) st.readBatch[q] = batch;
}

}  // namespace

void derive(Derived& out, std::span<const Use> merged, uint32_t queue, uint64_t batch, bool encoder, SameLayout same,
            StateOf stateOf) {
    for (const Use& u : merged) {
        SyncState& s = stateOf(u);
        if (encoder && s.encoderBatch != batch) {
            s.encoderBatch = batch;
            s.beforeEncoder = s.now;
            s.encoderQueue = queue;
            s.encoderStages = s.encoderAccess = 0;
            s.encoderWrote = false;
        }
        deriveOne(out, u, queue, batch, same, s.now);
        if (encoder) {
            s.encoderStages |= u.stages;
            s.encoderAccess |= u.access;
            s.encoderWrote = s.encoderWrote || u.write;
        }
    }
}

void deriveUpload(UploadSync& out, const Use& u, uint64_t batch, uint64_t encoderBatch, SameLayout same,
                  SyncState& s) {
    const bool encoderUsed = encoderBatch && s.encoderBatch == encoderBatch;
    SyncCore& base = encoderUsed ? s.beforeEncoder : s.now;
    Derived d;
    const bool intra = base.writeBatch == batch;  // an earlier upload of this batch wrote it
    deriveOne(d, u, 0, batch, same, base);
    if (intra) {
        out.intra = out.intra || d.barrier();
    } else {
        for (const Dependency& m : d.memory) out.leading.add(m);
        out.leading.transitions.insert(out.leading.transitions.end(), d.transitions.begin(), d.transitions.end());
    }
    for (const QueueWait& w : d.waits) addWait(out.leading, w.batch, w.dstStages);
    if (!encoderUsed) return;
    // The encoder's earlier use runs after this upload.
    out.encoderUsed = true;
    if (s.encoderQueue == 0) {
        out.trailingStages |= s.encoderStages;
        out.trailingAccess |= s.encoderAccess;
    }
    if (s.encoderWrote) return;  // the encoder's write stays the last one
    // The upload is the last write; the encoder's reads follow it (made visible by the trailing dependency or, on the
    // copy queue, by its wait for the uploads' submission).
    SyncCore& st = s.now;
    const uint32_t q = s.encoderQueue;
    st.writeQueue = 0;
    st.writeBatch = batch;
    st.readBatch[1 - q] = 0;
    st.local[0] = {};
    st.local[0].writeStages = kUseCopy;
    st.local[0].writeAccess = kAccTransferWrite;
    if (q == 0) {
        st.local[0].readStages = s.encoderStages;
        st.local[0].addVisible(s.encoderStages, s.encoderAccess);
    }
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
    uint32_t w = 0, h = 0, samples = 0;
    auto attachment = [&](Texture* t, const char* what) {
        if (!t) return;
        if (!(t->desc.usage & kTexRenderAttachment)) err.report("pass '%s': %s '%s' lacks attachment usage", label_, what, t->desc.label);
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
            (c.resolveTarget->desc.sampleCount != 1 || !c.texture || c.texture->desc.sampleCount == 1 ||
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
            for (const ColorAttachment& c : d.color)
                if (r.texture == c.texture || r.texture == c.resolveTarget)
                    err.report("pass '%s': texture '%s' is both an attachment and a binding", label_, r.texture->desc.label);
            if (r.texture == d.depth.texture && !(d.depth.readOnly && r.type == BindingType::Texture))
                err.report("pass '%s': depth texture '%s' is bound while attached writable", label_, r.texture->desc.label);
        }
    }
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
        if (!le || !kind || le->multisampled != u.multisampled || !(le->visibility & e.stage)) {
            err.report("pipeline '%s': entry point %s uses group %u binding %u, which the pipeline's layouts %s",
                       pipeline, e.name, u.group, u.binding,
                       !le     ? "do not have"
                       : !kind ? "declare as another kind (or read-only where the shader writes)"
                       : le->multisampled != u.multisampled ? "declare with another sample count"
                                                            : "do not make visible to its stage");
            return false;
        }
    }
    return true;
}

void TimestampHistory::add(SubmitSerial s, std::vector<uint64_t> ns) {
    if (ring_.size() < kKeep) {
        ring_.emplace_back(s, std::move(ns));
        return;
    }
    ring_[next_] = {s, std::move(ns)};
    next_ = (next_ + 1) % kKeep;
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
