// Today's 2D frame path on the GPU layer (frame2d.h).
#include "frame2d.h"

#include "common/base.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cstddef>
#include <cstring>
#include <map>
#include <stdexcept>
#include <string>

#include "palladion/media/video.h"
#include "palladion/rhi/shader.h"
#include "palladion/shaders/pld_frame_shaders.h"
#include "palladion/shaders/pld_tier0_shaders.h"

namespace palladion::gpu::shaders {
#define PGL_DECL(n)                     \
    std::span<const uint8_t> n##_spirv(); \
    std::string_view n##_msl();
#define PGL_DECL_NC(n) PGL_DECL(n) PGL_DECL(n##_nc)
#define PGL_DECL_FORMS(n) PGL_DECL_NC(n) PGL_DECL_NC(n##_buf) PGL_DECL_NC(n##_p1) PGL_DECL_NC(n##_p1_buf) \
    PGL_DECL_NC(n##_p2) PGL_DECL_NC(n##_p2_buf)
PGL_DECL_FORMS(resolve)
PGL_DECL_FORMS(fused2d)
PGL_DECL_NC(composite2d)
PGL_DECL_NC(composite2d_buf)
PGL_DECL_NC(paint_product)
PGL_DECL_NC(fused_nv12)
PGL_DECL_NC(convert_nv12)
PGL_DECL(util)
}  // namespace palladion::gpu::shaders

namespace pgl {

namespace sh = palladion::gpu::shaders;
namespace rhi = palladion::rhi;

namespace {

struct Code {
    std::span<const uint8_t> spirv;
    std::string_view msl;
};

const std::map<std::string, Code>& registry() {
#define PGL_REG(n) {#n, {sh::n##_spirv(), sh::n##_msl()}},
#define PGL_REG_NC(n) PGL_REG(n) PGL_REG(n##_nc)
#define PGL_REG_FORMS(n) PGL_REG_NC(n) PGL_REG_NC(n##_buf) PGL_REG_NC(n##_p1) PGL_REG_NC(n##_p1_buf) \
    PGL_REG_NC(n##_p2) PGL_REG_NC(n##_p2_buf)
    static const std::map<std::string, Code> r = {PGL_REG_FORMS(resolve) PGL_REG_FORMS(fused2d) PGL_REG_NC(composite2d)
                                                      PGL_REG_NC(composite2d_buf) PGL_REG_NC(paint_product)
                                                          PGL_REG_NC(fused_nv12) PGL_REG_NC(convert_nv12) PGL_REG(util)};
    return r;
}

constexpr uint32_t kGroupThreads = 256;  // tier0_resolve_common.slang's kGroup
constexpr uint32_t kPaintKindPackage = 0x80;

uint64_t align256(uint64_t x) { return (x + 255) / 256 * 256; }

// The pushed blocks, as the generated MSL and SPIR-V lay them out (frame/port_shaders.py).
struct ResolvePush {
    StepUniforms u;
    uint64_t words, paints, overlay, entity;  // entity: the NV12 fused form's conversion parameters
    float background[4];
    uint64_t target;
    uint64_t paint;  // package paint form 1: the product's sampled handle; form 2: the parameters' address
};
static_assert(offsetof(ResolvePush, background) == 96 && offsetof(ResolvePush, target) == 112 && sizeof(ResolvePush) == 128);
struct CompositePush {
    CompositeUniforms u;
    uint64_t overlay, target;
};
static_assert(sizeof(CompositePush) == 80);
struct ConvertPush {
    ConvertUniforms u;
    uint64_t src, nv12;
};
static_assert(sizeof(ConvertPush) == 80);
struct Nv12Params {  // fused_nv12.slang's PglNv12Params
    ConvertUniforms u;
    uint32_t mode[4];
    float lut[256];
};
struct GrainParams {  // paint.slang's
    float colorA[4], colorB[4];
    float scale;
    uint32_t seed, pad0, pad1;
};
static_assert(sizeof(GrainParams) == 48);
struct PaintPush {  // paint_kernel.slang's PaintKernelParams
    uint64_t product;
    uint32_t size[2];
    GrainParams params;
};
static_assert(sizeof(PaintPush) == 64);
struct UtilPush {
    uint64_t token, table;
    uint32_t value, pad;
    uint64_t wtex, rtex;
};
static_assert(sizeof(UtilPush) == 40);

// The harness's fixed test paint (the dispatcher's brief).
constexpr GrainParams kGrain{{0.92f, 0.85f, 0.70f, 1.0f}, {0.55f, 0.62f, 0.80f, 1.0f}, 24.0f, 7u, 0u, 0u};

gpu::legacy::Kind kindOf(rhi::BindingType t) {
    using gpu::legacy::Kind;
    switch (t) {
        case rhi::BindingType::UniformBuffer: return Kind::Uniform;
        case rhi::BindingType::StorageBufferReadOnly: return Kind::StorageRead;
        case rhi::BindingType::StorageBuffer: return Kind::StorageWrite;
        case rhi::BindingType::StorageTexture: return Kind::StorageTexture;
        case rhi::BindingType::Texture: return Kind::SampledTexture;
        default: throw std::runtime_error("frame2d: a production binding the legacy binder does not carry");
    }
}

}  // namespace

double createPipelineMs(gpu::Device& dev, const std::string& module, const char* entry, uint32_t tx, uint32_t ty) {
    auto it = registry().find(module);
    if (it == registry().end()) throw std::runtime_error("frame2d: no shader module " + module);
    gpu::ComputePipelineDesc d;
    d.code.spirv = it->second.spirv;
    d.code.msl = it->second.msl;
    d.code.entry = entry;
    d.code.threads[0] = tx;
    d.code.threads[1] = ty;
    d.code.threads[2] = 1;
    d.label = entry;
    const auto t0 = std::chrono::steady_clock::now();
    gpu::ComputePipeline* p = dev.createComputePipeline(d);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    if (!p) throw std::runtime_error("frame2d: the device refused " + module + "." + entry);
    dev.destroy(p);
    return ms;
}

std::string unsupported(const Frame2DOptions& o) {
    if (o.output == Output::Nv12 && o.target != Target::Texture)
        return "the NV12 chain composites into a texture the conversion reads (--target texture)";
    if (o.target == Target::BufferReadback && o.upload == Upload::Copy && false) return "";
    if (o.binding == Binding::Groups) {
        if (o.fused) return "production has no fused module: --binding groups runs production's own modules";
        if (o.target != Target::Texture) return "production's composite writes a texture: --binding groups needs --target texture";
        if (o.output != Output::Rgba8) return "production's conversion is not on the legacy binder here: --binding groups is RGBA8 only";
        if (o.paintForm != 0) return "production has no package paint: --binding groups needs --package-paint form=0";
        if (o.noContract) return "production's modules have no contraction-off variant: --binding groups excludes --no-contract";
    }
    if (o.output == Output::Nv12 && o.paintForm != 0) return "the NV12 chain has no package-paint variant";
    if (o.paintForm < 0 || o.paintForm > 2) return "--package-paint form is 0, 1 or 2";
    if (o.paintEvery == 0) return "--package-paint every is at least 1";
    if (o.nv12Table && (o.output != Output::Nv12 || !o.fused)) return "--nv12-table applies to the fused NV12 chain";
    return "";
}

std::string describe(const Frame2DOptions& o) {
    std::string s = std::string("{\"fused\": ") + (o.fused ? "true" : "false") + ", \"target\": \"" +
                    (o.target == Target::Texture ? "texture" : o.target == Target::Buffer ? "buffer" : "buffer-readback") +
                    "\", \"upload\": \"" + (o.upload == Upload::Direct ? "direct" : "copy") + "\", \"binding\": \"" +
                    (o.binding == Binding::Root ? "root" : "groups") + "\", \"output\": \"" +
                    (o.output == Output::Rgba8 ? "rgba8" : "nv12") + "\", \"nv12_table\": " + (o.nv12Table ? "true" : "false") +
                    ", \"paint_form\": " + std::to_string(o.paintForm) + ", \"paint_every\": " + std::to_string(o.paintEvery) +
                    ", \"no_contract\": " + (o.noContract ? "true" : "false") + "}";
    return s;
}

ConvertUniforms convertRows(uint32_t width, uint32_t height, uint32_t pitch) {
    // cpp/media/src/convert.cpp's rows(), verbatim in its arithmetic.
    using palladion::media::kVideoTags;
    const double kr = kVideoTags.kr, kb = kVideoTags.kb, kg = 1.0 - kr - kb;
    const double ys = kVideoTags.fullRange ? 255.0 : 219.0, yo = kVideoTags.fullRange ? 0.0 : 16.0;
    const double cs = kVideoTags.fullRange ? 255.0 : 224.0;
    const double cb[3] = {-kr / (2 * (1 - kb)), -kg / (2 * (1 - kb)), 0.5};
    const double cr[3] = {0.5, -kg / (2 * (1 - kr)), -kb / (2 * (1 - kr))};
    ConvertUniforms r{};
    const double y[3] = {kr, kg, kb};
    for (int i = 0; i < 3; ++i) {
        r.yRow[i] = float(y[i] * ys);
        r.cbRow[i] = float(cb[i] * cs);
        r.crRow[i] = float(cr[i] * cs);
    }
    r.yRow[3] = float(yo);
    r.cbRow[3] = r.crRow[3] = 128.0f;
    r.size[0] = width;
    r.size[1] = height;
    r.size[2] = pitch;
    return r;
}

// ---------------------------------------------------------------------------------------------------------------------
// TicketRing
// ---------------------------------------------------------------------------------------------------------------------

void TicketRing::retire(bool block, uint64_t need) {
    const uint64_t cap = arena_->desc.size;
    while (!spans_.empty()) {
        Span& s = spans_.front();
        gpu::SubmitSerial serial = s.ticket->peek();
        const bool done = serial && dev_.completed(serial);
        if (!done) {
            if (!block || head_ + need - tail_ <= cap) return;
            ++waits_;
            serial = s.ticket->get();
            dev_.settle(serial);
        }
        tail_ = s.end;
        spans_.pop_front();
    }
}

gpu::StreamAlloc TicketRing::alloc(uint64_t size, uint64_t align) {
    const uint64_t cap = arena_->desc.size;
    if (size > cap) throw std::length_error("TicketRing: a request larger than the ring (raise --ring-mb)");
    if (align == 0) align = 1;
    uint64_t pos = (head_ + align - 1) / align * align;
    if (pos % cap + size > cap) pos = (pos / cap + 1) * cap;  // never straddle the end
    const uint64_t need = pos + size - head_;
    if (pos + size - open_ > cap) throw std::length_error("TicketRing: one list's uploads exceed the ring (raise --ring-mb)");
    retire(false, 0);
    if (pos + size - tail_ > cap) retire(true, need);
    if (pos + size - tail_ > cap) throw std::length_error("TicketRing: no room once every closed list retired");
    head_ = pos + size;
    gpu::StreamAlloc a;
    a.arena = arena_;
    a.offset = pos % cap;
    a.cpu = arena_->cpu + a.offset;
    a.gpu = arena_->gpu + a.offset;
    return a;
}

void TicketRing::close(std::shared_ptr<Ticket> t) {
    if (head_ == open_) return;
    spans_.push_back({open_, head_, std::move(t)});
    open_ = head_;
}

// ---------------------------------------------------------------------------------------------------------------------
// Slot
// ---------------------------------------------------------------------------------------------------------------------

namespace {
bool needY5(const Frame2DOptions& o) { return !o.fused; }
bool needTexture(const Frame2DOptions& o) { return o.output == Output::Nv12 || o.target == Target::Texture; }
uint64_t scratchBytesOf(uint32_t W, uint32_t H, const Frame2DOptions& o) {
    uint64_t b = 0;
    if (needY5(o)) b += align256(uint64_t(W) * H * 16);
    if (o.output == Output::Rgba8 && o.target == Target::Buffer) b += align256(uint64_t(W) * H * 4);
    return b;
}
uint32_t pitchOf(uint32_t W, const Frame2DOptions& o) {
    if (o.output == Output::Nv12) return W;
    return o.target == Target::Texture ? uint32_t(align256(uint64_t(W) * 4)) : W * 4;
}
uint64_t readbackBytesOf(uint32_t W, uint32_t H, const Frame2DOptions& o) {
    if (o.output == Output::Nv12) return uint64_t(W) * H * 3 / 2;
    return uint64_t(pitchOf(W, o)) * H;
}
}  // namespace

Slot::Slot(gpu::Device& d, uint32_t W, uint32_t H, const Frame2DOptions& o)
    : dev_(d), fs_(d, scratchBytesOf(W, H, o), readbackBytesOf(W, H, o)), width_(W), height_(H), pitch_(pitchOf(W, o)),
      output_(o.output) {
    if (needY5(o)) y5 = fs_.scratch(uint64_t(W) * H * 16, "frame.y5");
    if (needTexture(o)) {
        gpu::TextureDesc td;
        td.format = gpu::Format::RGBA8Unorm;
        td.width = W;
        td.height = H;
        td.usage = gpu::kTexStorage | gpu::kTexCopySrc | (o.output == Output::Nv12 ? gpu::kTexSampled : 0u);
        td.label = "frame.target";
        texture = fs_.texture(td);
    }
    if (o.paintForm == 1) {
        gpu::TextureDesc td;
        td.format = gpu::Format::RGBA16Float;
        td.width = W;
        td.height = H;
        td.usage = gpu::kTexStorage | gpu::kTexSampled;
        td.label = "paint.product";
        product = fs_.texture(td);
    }
    readback = fs_.readback(readbackBytesOf(W, H, o), "frame.readback");
    if (o.output == Output::Rgba8 && o.target == Target::Buffer) targetBuf = fs_.scratch(uint64_t(W) * H * 4, "frame.target");
    if (o.output == Output::Rgba8 && o.target == Target::BufferReadback) targetBuf = readback;
    complete_ = (!needY5(o) || y5) && (!needTexture(o) || texture) && (o.paintForm != 1 || product) && readback &&
                (o.output != Output::Rgba8 || o.target == Target::Texture || targetBuf);
}

Slot::~Slot() {
    if (upWords) dev_.destroy(upWords);
    if (upPaints) dev_.destroy(upPaints);
    if (upArena_) dev_.destroy(upArena_);
}

void Slot::acquire() {
    fs_.acquire();
    // The upload regions grow with the frames, so FrameSlot (which only bump-allocates) does not own them; they are
    // dead after acquire for the same reason its own regions are (the interface has no way to say so: a finding).
    for (gpu::Region* r : {upWords, upPaints})
        if (r) static_cast<gpu::detail::RegionBase*>(r)->sync.dead.store(true, std::memory_order_release);
}

void Slot::ensureUploads(uint64_t wordsBytes, uint64_t paintsBytes) {
    if (upArena_ && wordsBytes <= upWordsCap_ && paintsBytes <= upPaintsCap_) return;
    // The slot was acquired: its last frame completed, so nothing reads these any more (destroy is deferred anyway).
    if (upWords) dev_.destroy(upWords);
    if (upPaints) dev_.destroy(upPaints);
    if (upArena_) dev_.destroy(upArena_);
    upWordsCap_ = std::max<uint64_t>(std::bit_ceil(std::max<uint64_t>(wordsBytes, 256)), upWordsCap_);
    upPaintsCap_ = std::max<uint64_t>(std::bit_ceil(std::max<uint64_t>(paintsBytes, 256)), upPaintsCap_);
    upArena_ = dev_.createArena({upWordsCap_ + upPaintsCap_, gpu::Memory::Scratch, "frame.uploads"});
    if (!upArena_) throw std::runtime_error("frame2d: cannot allocate the upload scratch");
    upWords = dev_.createRegion(upArena_, 0, upWordsCap_, "frame.words");
    upPaints = dev_.createRegion(upArena_, upWordsCap_, upPaintsCap_, "frame.paints");
    if (!upWords || !upPaints) throw std::runtime_error("frame2d: cannot make the upload regions");
    upWords->ownership = gpu::Ownership::FrameLocal;
    upPaints->ownership = gpu::Ownership::FrameLocal;
    for (gpu::Region* r : {upWords, upPaints}) static_cast<gpu::detail::RegionBase*>(r)->sync.dead.store(true, std::memory_order_release);
}

const uint8_t* Slot::bytes() const { return readback->cpu(); }

uint64_t Slot::byteSize() const {
    if (output_ == Output::Nv12) return uint64_t(width_) * height_ * 3 / 2;
    return uint64_t(pitch_) * height_;
}

// ---------------------------------------------------------------------------------------------------------------------
// Frame2D
// ---------------------------------------------------------------------------------------------------------------------

struct Frame2D::Impl {
    gpu::Device& dev;
    gpu::ComputePipeline *simple = nullptr, *complex = nullptr;  // the resolve, or the fused resolve
    gpu::ComputePipeline* composite = nullptr;
    gpu::ComputePipeline* convert = nullptr;
    gpu::ComputePipeline* paint = nullptr;
    gpu::ComputePipeline *touch = nullptr, *unormStore = nullptr, *unormLoad = nullptr;
    gpu::Arena* constants = nullptr;  // Stream memory written once: the NV12 parameters, the paint's parameters
    uint64_t nv12Gpu = 0, grainGpu = 0;
    gpu::Arena* dummyArena = nullptr;  // legacy: the composite's overlay binding for an empty overlay (production's dummy_ro)
    std::vector<gpu::ComputePipeline*> owned;
    uint32_t resolvePushBytes = 120;
    explicit Impl(gpu::Device& d) : dev(d) {}
};

namespace {
gpu::ComputePipeline* make(gpu::Device& dev, const std::string& module, const char* entry, uint32_t tx, uint32_t ty,
                           std::vector<gpu::ComputePipeline*>& owned) {
    auto it = registry().find(module);
    if (it == registry().end()) throw std::runtime_error("frame2d: no shader module " + module);
    gpu::ComputePipelineDesc d;
    d.code.spirv = it->second.spirv;
    d.code.msl = it->second.msl;
    d.code.entry = entry;
    d.code.threads[0] = tx;
    d.code.threads[1] = ty;
    d.code.threads[2] = 1;
    d.label = entry;
    gpu::ComputePipeline* p = dev.createComputePipeline(d);
    if (!p) throw std::runtime_error("frame2d: the device refused " + module + "." + entry);
    owned.push_back(p);
    return p;
}

gpu::ComputePipeline* makeLegacy(gpu::Device& dev, const rhi::ShaderSource& src, const char* entry,
                                 std::vector<std::vector<gpu::legacy::Kind>>& kinds) {
    const rhi::ShaderEntryPoint* ep = src.entryPoint(entry);
    if (!ep) throw std::runtime_error(std::string("frame2d: production's module has no ") + entry);
    kinds.clear();
    for (const rhi::ShaderGroupLayout& g : src.groups) {
        std::vector<gpu::legacy::Kind> k;
        for (const rhi::BindGroupLayoutEntry& e : g.entries) {
            if (e.binding >= k.size()) k.resize(e.binding + 1, gpu::legacy::Kind::Uniform);
            k[e.binding] = kindOf(e.type);
        }
        kinds.push_back(std::move(k));
    }
    std::vector<gpu::legacy::Group> groups;
    for (const auto& k : kinds) groups.push_back({std::span<const gpu::legacy::Kind>(k)});
    gpu::legacy::PipelineDesc d;
    d.code.spirv = src.spirv;
    d.code.msl = src.msl;
    d.code.entry = entry;
    for (int i = 0; i < 3; ++i) d.code.threads[i] = ep->threadsPerGroup[i];
    d.groups = groups;
    d.label = entry;
    gpu::ComputePipeline* p = gpu::legacy::binder(dev).createComputePipeline(d);
    if (!p) throw std::runtime_error(std::string("frame2d: the legacy binder refused production's ") + entry);
    return p;
}
}  // namespace

Frame2D::Frame2D(gpu::Device& dev, uint32_t W, uint32_t H, const Frame2DOptions& o)
    : dev_(dev), width_(W), height_(H), opt_(o), impl_(std::make_unique<Impl>(dev)) {
    if (std::string why = unsupported(o); !why.empty()) throw std::invalid_argument("frame2d: " + why);
    if (o.output == Output::Nv12 && (W % 4 || H % 2)) throw std::invalid_argument("frame2d: NV12 needs a width that is a multiple of 4 and an even height");
    Impl& I = *impl_;
    const std::string nc = o.noContract ? "_nc" : "";
    const std::string pf = o.paintForm ? "_p" + std::to_string(o.paintForm) : "";
    const bool buf = o.output == Output::Rgba8 && o.target != Target::Texture;
    I.resolvePushBytes = o.paintForm ? 128 : 120;
    if (o.binding == Binding::Groups) {
        std::vector<std::vector<gpu::legacy::Kind>> kinds;
        const rhi::ShaderSource& r = palladion::render::tier0::shaders::tier0_resolve();
        I.simple = makeLegacy(dev, r, "resolve_simple", kinds);
        I.complex = makeLegacy(dev, r, "resolve_complex", kinds);
        I.composite = makeLegacy(dev, palladion::render::frame::shaders::composite_2d_one(), "csComposite2D", kinds);
        I.owned = {I.simple, I.complex, I.composite};
        I.dummyArena = dev.createArena({256, gpu::Memory::Scratch, "frame.dummy"});
        if (!I.dummyArena) throw std::runtime_error("frame2d: dummy arena");
    } else if (o.output == Output::Nv12) {
        if (o.fused) {
            I.simple = make(dev, "fused_nv12" + nc, "fused_nv12_simple", kGroupThreads, 1, I.owned);
            I.complex = make(dev, "fused_nv12" + nc, "fused_nv12_complex", kGroupThreads, 1, I.owned);
        } else {
            I.simple = make(dev, "resolve" + nc, "resolve_simple", kGroupThreads, 1, I.owned);
            I.complex = make(dev, "resolve" + nc, "resolve_complex", kGroupThreads, 1, I.owned);
        }
        I.composite = make(dev, "composite2d" + nc, "csComposite2D", 8, 8, I.owned);
        I.convert = make(dev, "convert_nv12" + nc, "csBuffer", 16, 8, I.owned);
    } else {
        if (o.fused) {
            I.simple = make(dev, "fused2d" + pf + (buf ? "_buf" : "") + nc, "fused_simple", kGroupThreads, 1, I.owned);
            I.complex = make(dev, "fused2d" + pf + (buf ? "_buf" : "") + nc, "fused_complex", kGroupThreads, 1, I.owned);
        } else {
            I.simple = make(dev, "resolve" + pf + nc, "resolve_simple", kGroupThreads, 1, I.owned);
            I.complex = make(dev, "resolve" + pf + nc, "resolve_complex", kGroupThreads, 1, I.owned);
        }
        I.composite = make(dev, std::string("composite2d") + (buf ? "_buf" : "") + nc, "csComposite2D", 8, 8, I.owned);
    }
    if (o.paintForm == 1) I.paint = make(dev, "paint_product" + nc, "paint_product", 8, 8, I.owned);
    I.touch = make(dev, "util", "touch", 1, 1, I.owned);
    I.unormStore = make(dev, "util", "unormStore", 64, 1, I.owned);
    I.unormLoad = make(dev, "util", "unormLoad", 64, 1, I.owned);

    for (int c = 0; c < 256; ++c) table_[size_t(c)] = float(c) / 255.0f;
    if (o.output == Output::Nv12) {
        // The device's rgba8unorm round trip of every code (util.slang): what the unfused conversion reads.
        gpu::TextureDesc td;
        td.format = gpu::Format::RGBA8Unorm;
        td.width = 256;
        td.height = 1;
        td.usage = gpu::kTexStorage | gpu::kTexSampled;
        td.label = "unorm.table";
        gpu::Texture* t = dev.createTexture(td);
        gpu::Arena* rb = dev.createArena({4096, gpu::Memory::Readback, "unorm.table"});
        gpu::Region* r = rb ? dev.createRegion(rb, 0, 1024, "unorm.table") : nullptr;
        if (!t || !r) throw std::runtime_error("frame2d: cannot measure the unorm table");
        auto rec = dev.createRecorder();
        gpu::CommandList* l = rec->begin("unorm table");
        {
            const gpu::Use u[] = {{nullptr, t, gpu::Access::Overwrite}};
            gpu::ComputePass* p = l->beginCompute({u, "unorm store"});
            UtilPush up{};
            up.wtex = p->address(0);
            p->dispatch(I.unormStore, &up, sizeof up, 4);
            p->end();
        }
        {
            const gpu::Use u[] = {{nullptr, t, gpu::Access::Read}, {r, nullptr, gpu::Access::Overwrite}};
            gpu::ComputePass* p = l->beginCompute({u, "unorm load"});
            UtilPush up{};
            up.rtex = p->address(0);
            up.table = p->address(1);
            p->dispatch(I.unormLoad, &up, sizeof up, 4);
            p->end();
        }
        l->end();
        gpu::CommandList* ls[] = {l};
        dev.wait(dev.submit(ls));
        std::array<float, 256> measured{};
        std::memcpy(measured.data(), r->cpu(), 1024);
        tableIsDivision_ = std::memcmp(measured.data(), table_.data(), 1024) == 0;
        if (o.nv12Table) table_ = measured;
        dev.destroy(r);
        dev.destroy(rb);
        dev.destroy(t);
    }
    // Constants the GPU reads by address, written once.
    I.constants = dev.createArena({8192, gpu::Memory::Stream, "frame.constants"});
    if (!I.constants || !I.constants->cpu) throw std::runtime_error("frame2d: constants arena");
    Nv12Params np{};
    np.u = convertRows(W, H, W);
    np.mode[0] = o.nv12Table ? 1u : 0u;
    std::memcpy(np.lut, table_.data(), sizeof np.lut);
    std::memcpy(I.constants->cpu, &np, sizeof np);
    I.nv12Gpu = I.constants->gpu;
    std::memcpy(I.constants->cpu + 4096, &kGrain, sizeof kGrain);
    I.grainGpu = I.constants->gpu + 4096;
}

Frame2D::~Frame2D() {
    Impl& I = *impl_;
    for (gpu::ComputePipeline* p : I.owned) dev_.destroy(p);
    if (I.constants) dev_.destroy(I.constants);
    if (I.dummyArena) dev_.destroy(I.dummyArena);
}

uint64_t Frame2D::slotBytes() const {
    uint64_t b = scratchBytesOf(width_, height_, opt_) + readbackBytesOf(width_, height_, opt_);
    if (needTexture(opt_)) b += uint64_t(width_) * height_ * 4;
    if (opt_.paintForm == 1) b += uint64_t(width_) * height_ * 8;
    return b;
}

void Frame2D::pack(const t0::StripBuffer& sb, const std::array<float, 3>& bg, uint32_t viewId, TicketRing& ring,
                   std::vector<uint32_t>& host, std::vector<t0::Paint>& hostPaints, FrameJob& j) {
    if (uint32_t(sb.width) != width_ || uint32_t(sb.height) != height_) throw std::invalid_argument("frame2d: a frame of another size");
    const uint32_t W = width_, H = height_;
    j.drawn = !sb.commands.empty();  // GpuResolve::check: a step draws when it has a command
    for (int c = 0; c < 3; ++c) j.background[c] = bg[size_t(c)];
    j.background[3] = 0;
    // FrameRenderer::write_uniforms for one step.
    j.cu = {};
    j.cu.size[0] = W;
    j.cu.size[1] = H;
    j.cu.size[2] = 0;
    j.cu.size[3] = 1;
    j.cu.overlay[0] = j.drawn ? 1u : 0u;
    j.cu.overlay[1] = 0;
    j.cu.overlay[2] = 0;
    j.cu.overlay[3] = 0;
    for (int c = 0; c < 3; ++c) j.cu.background[c] = bg[size_t(c)];
    j.cu.view[0] = viewId;
    j.wordsBytes = j.paintsBytes = 0;
    j.words = j.paints = j.legacyU = {};
    if (j.drawn) {
        // GpuResolve::record's packing: tiles, commands, data, simple, complex, in that order from 0; paints from 0.
        StepUniforms& u = j.su;
        u = {};
        u.tiles_x = uint32_t(sb.tiles_x);
        u.wide_w = uint32_t(sb.wide_w);
        u.width = W;
        u.height = H;
        const std::vector<uint32_t>* parts[] = {&sb.tiles, &sb.commands, &sb.data, &sb.simple, &sb.complex};
        uint32_t bases[5];
        uint64_t words = 0;
        for (int k = 0; k < 5; ++k) {
            bases[k] = uint32_t(words);
            words += parts[k]->size();
        }
        u.tile_base = bases[0];
        u.cmd_base = bases[1];
        u.data_base = bases[2];
        u.simple_base = bases[3];
        u.simple_n = uint32_t(sb.simple.size());
        u.complex_base = bases[4];
        u.complex_n = uint32_t(sb.complex.size());
        u.paint_base = 0;
        u.sample_bits = sb.sample_bits;
        u.out_base = 0;
        j.wordsBytes = words * 4;
        j.paintsBytes = sb.paints.size() * sizeof(t0::Paint);
        auto paintAt = [&](size_t i) {
            t0::Paint p = sb.paints[i];
            if (opt_.paintForm != 0 && i % opt_.paintEvery == 0) p.flags = (p.flags & ~255u) | kPaintKindPackage;
            return p;
        };
        if (opt_.upload == Upload::Direct) {
            // One CPU copy: the strips straight into the mapped memory the GPU reads.
            j.words = ring.alloc(j.wordsBytes);
            uint8_t* w = j.words.cpu;
            for (int k = 0; k < 5; ++k) {
                std::memcpy(w, parts[k]->data(), parts[k]->size() * 4);
                w += parts[k]->size() * 4;
            }
            if (j.paintsBytes) {
                j.paints = ring.alloc(j.paintsBytes);
                if (opt_.paintForm == 0) {
                    std::memcpy(j.paints.cpu, sb.paints.data(), j.paintsBytes);
                } else {
                    for (size_t i = 0; i < sb.paints.size(); ++i) {
                        const t0::Paint p = paintAt(i);
                        std::memcpy(j.paints.cpu + i * sizeof p, &p, sizeof p);
                    }
                }
            }
        } else {
            // Today's: packed into vectors (GpuResolve's words_host, paints_host), copied into Stream memory (the
            // backend's staging), then a GPU copy into the slot's Scratch (recordUploads).
            host.clear();
            for (int k = 0; k < 5; ++k) host.insert(host.end(), parts[k]->begin(), parts[k]->end());
            hostPaints.clear();
            for (size_t i = 0; i < sb.paints.size(); ++i) hostPaints.push_back(paintAt(i));
            j.slot->ensureUploads(j.wordsBytes, j.paintsBytes);
            j.words = ring.alloc(j.wordsBytes);
            std::memcpy(j.words.cpu, host.data(), j.wordsBytes);
            if (j.paintsBytes) {
                j.paints = ring.alloc(j.paintsBytes);
                std::memcpy(j.paints.cpu, hostPaints.data(), j.paintsBytes);
            }
        }
        const uint32_t tpg = kGroupThreads / (uint32_t(sb.wide_w) * uint32_t(t0::kTileRows));
        j.simpleGroups = uint32_t((sb.simple.size() + tpg - 1) / tpg);
        j.complexGroups = uint32_t((sb.complex.size() + tpg - 1) / tpg);
    }
    if (opt_.binding == Binding::Groups) {
        // Today's uniform buffers: the resolve's at +0, the composite's at +256.
        j.legacyU = ring.alloc(512);
        if (j.drawn) std::memcpy(j.legacyU.cpu, &j.su, sizeof j.su);
        std::memcpy(j.legacyU.cpu + 256, &j.cu, sizeof j.cu);
    }
}

void Frame2D::record(gpu::CommandList& l, std::span<FrameJob* const> jobs, std::vector<gpu::Use>& extra) {
    recordUploads(l, jobs);
    recordPaints(l, jobs, extra);
    recordResolves(l, jobs, extra);
    recordComposites(l, jobs, extra);
    recordConverts(l, jobs, extra);
    recordCopies(l, jobs);
}

void Frame2D::recordUploads(gpu::CommandList& l, std::span<FrameJob* const> jobs) {
    if (opt_.upload != Upload::Copy) return;
    for (FrameJob* j : jobs) {
        if (!j->drawn) continue;
        l.copy(j->words.arena, j->words.offset, j->slot->upWords, 0, j->wordsBytes);
        if (j->paintsBytes) l.copy(j->paints.arena, j->paints.offset, j->slot->upPaints, 0, j->paintsBytes);
    }
}

namespace {
// Appends `extra` (then clears it) to a pass's uses.
void withExtra(std::vector<gpu::Use>& uses, std::vector<gpu::Use>& extra) {
    uses.insert(uses.end(), extra.begin(), extra.end());
    extra.clear();
}
void dispatchSplit(gpu::ComputePass* p, gpu::ComputePipeline* pipe, const void* push, uint32_t bytes, uint32_t groups) {
    if (!groups) return;  // GpuResolve: `if (!count) continue;`
    p->dispatch(pipe, push, bytes, std::min(groups, 65535u), (groups + 65534u) / 65535u, 1);
}
}  // namespace

void Frame2D::recordPaints(gpu::CommandList& l, std::span<FrameJob* const> jobs, std::vector<gpu::Use>& extra) {
    if (opt_.paintForm != 1) return;
    for (FrameJob* j : jobs) {
        if (!j->drawn) continue;
        std::vector<gpu::Use> uses = {{nullptr, j->slot->product, gpu::Access::Overwrite}};
        withExtra(uses, extra);
        gpu::ComputePass* p = l.beginCompute({uses, "paint product"});
        PaintPush pp{};
        pp.product = p->address(0);
        pp.size[0] = width_;
        pp.size[1] = height_;
        pp.params = kGrain;
        p->dispatch(impl_->paint, &pp, sizeof pp, (width_ + 7) / 8, (height_ + 7) / 8);
        p->end();
    }
}

void Frame2D::recordResolves(gpu::CommandList& l, std::span<FrameJob* const> jobs, std::vector<gpu::Use>& extra) {
    Impl& I = *impl_;
    const bool copyUp = opt_.upload == Upload::Copy;
    for (FrameJob* j : jobs) {
        if (!j->drawn) continue;
        Slot& s = *j->slot;
        // Uses: the output first (Y5; the fused forms' target or NV12 words), then the uploads (copy mode) and the
        // paint product (form 1).
        std::vector<gpu::Use> uses;
        if (!opt_.fused) {
            uses.push_back({s.y5, nullptr, gpu::Access::Overwrite});
        } else if (opt_.output == Output::Nv12) {
            uses.push_back({s.readback, nullptr, gpu::Access::Overwrite});
        } else if (opt_.target == Target::Texture) {
            uses.push_back({nullptr, s.texture, gpu::Access::Overwrite});
        } else {
            uses.push_back({s.targetBuf, nullptr, gpu::Access::Overwrite});
        }
        const uint32_t wordsUse = uint32_t(uses.size());
        if (copyUp) {
            uses.push_back({s.upWords, nullptr, gpu::Access::Read});
            uses.push_back({s.upPaints, nullptr, gpu::Access::Read});
        }
        const uint32_t productUse = uint32_t(uses.size());
        if (opt_.paintForm == 1) uses.push_back({nullptr, s.product, gpu::Access::Read});
        withExtra(uses, extra);
        gpu::ComputePass* p = l.beginCompute({uses, opt_.fused ? "fused" : "tier0.resolve"});
        if (opt_.binding == Binding::Groups) {
            using gpu::legacy::Entry;
            const uint64_t wb = j->wordsBytes, pb = std::max<uint64_t>(j->paintsBytes, 16);
            Entry g0[4];
            g0[0] = {j->legacyU.arena, j->legacyU.offset, sizeof(StepUniforms), nullptr};
            if (copyUp) {
                g0[1] = {s.upWords->arena, s.upWords->offset, wb, nullptr};
                g0[2] = {s.upPaints->arena, s.upPaints->offset, pb, nullptr};
            } else {
                g0[1] = {j->words.arena, j->words.offset, wb, nullptr};
                g0[2] = {j->paints.arena, j->paints.offset, pb, nullptr};
            }
            g0[3] = {s.y5->arena, s.y5->offset, uint64_t(width_) * height_ * 16, nullptr};
            const std::span<const Entry> gs[] = {g0};
            auto& b = gpu::legacy::binder(dev_);
            for (auto [pipe, groups] : {std::pair{I.simple, j->simpleGroups}, std::pair{I.complex, j->complexGroups}}) {
                if (!groups) continue;
                b.dispatch(*p, pipe, gs, std::min(groups, 65535u), (groups + 65534u) / 65535u, 1);
            }
        } else {
            ResolvePush rp{};
            rp.u = j->su;
            rp.words = copyUp ? p->address(wordsUse) : j->words.gpu;
            rp.paints = copyUp ? p->address(wordsUse + 1) : j->paints.gpu;
            rp.overlay = opt_.fused ? 0 : p->address(0);
            rp.entity = opt_.output == Output::Nv12 && opt_.fused ? I.nv12Gpu : 0;
            for (int c = 0; c < 4; ++c) rp.background[c] = j->background[c];
            rp.target = opt_.fused ? p->address(0) : 0;
            if (opt_.paintForm == 1) rp.paint = p->address(productUse);
            if (opt_.paintForm == 2) rp.paint = I.grainGpu;
            dispatchSplit(p, I.simple, &rp, I.resolvePushBytes, j->simpleGroups);
            dispatchSplit(p, I.complex, &rp, I.resolvePushBytes, j->complexGroups);
        }
        p->end();
    }
}

void Frame2D::recordComposites(gpu::CommandList& l, std::span<FrameJob* const> jobs, std::vector<gpu::Use>& extra) {
    Impl& I = *impl_;
    for (FrameJob* j : jobs) {
        if (opt_.fused && j->drawn) continue;  // the fused pass wrote the output
        Slot& s = *j->slot;
        std::vector<gpu::Use> uses;
        if (opt_.output == Output::Nv12 || opt_.target == Target::Texture) uses.push_back({nullptr, s.texture, gpu::Access::Overwrite});
        else uses.push_back({s.targetBuf, nullptr, gpu::Access::Overwrite});
        const bool readY5 = j->drawn;  // unfused here (a drawn fused frame skipped above)
        if (readY5) uses.push_back({s.y5, nullptr, gpu::Access::Read});
        withExtra(uses, extra);
        gpu::ComputePass* p = l.beginCompute({uses, "frame.composite"});
        if (opt_.binding == Binding::Groups) {
            using gpu::legacy::Entry;
            Entry g0[3];
            g0[0] = {j->legacyU.arena, j->legacyU.offset + 256, sizeof(CompositeUniforms), nullptr};
            g0[1] = readY5 ? Entry{s.y5->arena, s.y5->offset, uint64_t(width_) * height_ * 16, nullptr}
                           : Entry{I.dummyArena, 0, 16, nullptr};
            g0[2] = {nullptr, 0, 0, s.texture};
            const std::span<const Entry> gs[] = {g0};
            gpu::legacy::binder(dev_).dispatch(*p, I.composite, gs, (width_ + 7) / 8, (height_ + 7) / 8, 1);
        } else {
            CompositePush cp{};
            cp.u = j->cu;
            cp.overlay = readY5 ? p->address(1) : 0;
            cp.target = p->address(0);
            p->dispatch(I.composite, &cp, sizeof cp, (width_ + 7) / 8, (height_ + 7) / 8);
        }
        p->end();
    }
}

void Frame2D::recordConverts(gpu::CommandList& l, std::span<FrameJob* const> jobs, std::vector<gpu::Use>& extra) {
    if (opt_.output != Output::Nv12) return;
    Impl& I = *impl_;
    for (FrameJob* j : jobs) {
        if (opt_.fused && j->drawn) continue;
        Slot& s = *j->slot;
        std::vector<gpu::Use> uses = {{nullptr, s.texture, gpu::Access::Read}, {s.readback, nullptr, gpu::Access::Overwrite}};
        withExtra(uses, extra);
        gpu::ComputePass* p = l.beginCompute({uses, "media.convert"});
        ConvertPush cp{};
        cp.u = convertRows(width_, height_, width_);
        cp.src = p->address(0);
        cp.nv12 = p->address(1);
        // csBuffer: one thread per 4x2 block, 16x8 threads a group.
        p->dispatch(I.convert, &cp, sizeof cp, (width_ / 4 + 15) / 16, (height_ / 2 + 7) / 8);
        p->end();
    }
}

void Frame2D::recordCopies(gpu::CommandList& l, std::span<FrameJob* const> jobs) {
    if (opt_.output != Output::Rgba8) return;
    for (FrameJob* j : jobs) {
        Slot& s = *j->slot;
        if (opt_.target == Target::Texture) l.copy(s.texture, s.readback, 0, s.pitch());
        else if (opt_.target == Target::Buffer) l.copy(s.targetBuf, 0, s.readback, 0, uint64_t(width_) * height_ * 4);
    }
}

void Frame2D::written(const FrameJob& j, std::vector<gpu::Use>& out) const {
    const Slot& s = *j.slot;
    auto region = [&](gpu::Region* r) {
        if (r) out.push_back({r, nullptr, gpu::Access::Read, gpu::kStageCompute});
    };
    auto texture = [&](gpu::Texture* t) {
        if (t) out.push_back({nullptr, t, gpu::Access::ReadWrite, gpu::kStageCompute});
    };
    if (j.drawn) region(s.y5);
    texture(s.texture);
    texture(s.product);
    if (s.targetBuf != s.readback) region(s.targetBuf);
    region(s.readback);
    if (opt_.upload == Upload::Copy && j.drawn) {
        region(s.upWords);
        region(s.upPaints);
    }
}

void Frame2D::recordTouch(gpu::CommandList& l, std::span<const gpu::Use> uses, uint32_t value) {
    gpu::ComputePass* p = l.beginCompute({uses, "serialize"});
    UtilPush up{};
    up.token = p->address(0);
    up.value = value;
    p->dispatch(impl_->touch, &up, sizeof up, 1);
    p->end();
}

}  // namespace pgl
