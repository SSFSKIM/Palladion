// The production reference (prod2d.h): GpuResolve and production's composite module on palladion::rhi, following
// cpp/render/frame/src/frame.cpp's composite(), write_uniforms(), submit() and read() for a 2D-only one-step frame.
#include "prod2d.h"

#include <cstring>
#include <stdexcept>
#include <string>

#include "palladion/render/tier0/gpu_resolve.h"
#include "palladion/rhi/frames.h"
#include "palladion/rhi/shader.h"
#include "palladion/shaders/pld_frame_shaders.h"

namespace pgl {

using namespace palladion::rhi;
namespace t0 = palladion::render::tier0;

namespace {
constexpr uint64_t kUniformStride = 256;
struct CompositeUniforms {  // composite_common.slang
    uint32_t size[4];
    uint32_t overlay[4];
    float background[4];
    uint32_t view[4];
};
static_assert(sizeof(CompositeUniforms) == 64);
}  // namespace

struct Prod2D::Impl {
    Device& dev;
    uint32_t W, H;
    t0::GpuResolve resolve;
    FrameSlots slots;
    ShaderModule* module = nullptr;
    BindGroupLayout* layout = nullptr;
    ComputePipeline* pipeline = nullptr;
    Buffer* dummy = nullptr;
    Buffer* readBuf = nullptr;
    SubmitSerial made = 0;
    struct Slot {
        Texture* target = nullptr;
        Buffer* uniforms = nullptr;
        std::vector<BindGroup*> groups;
        SubmitSerial serial = 0;
    };
    std::vector<Slot> slot;
    uint32_t next = 0;

    Impl(Device& d, uint32_t w, uint32_t h, uint32_t n) : dev(d), W(w), H(h), resolve(d, n), slots(d, n), made(d.lastSubmitted()), slot(n) {
        const ShaderSource& src = palladion::render::frame::shaders::composite_2d_one();
        module = createShaderModule(dev, src);
        layout = module ? createBindGroupLayout(dev, src, 0) : nullptr;
        if (!module || !layout) throw std::runtime_error("prod2d: the composite module");
        ComputePipelineDesc d2;
        BindGroupLayout* ls[] = {layout};
        d2.bindGroupLayouts = ls;
        d2.compute = {module, "csComposite2D"};
        d2.label = src.name;
        pipeline = dev.createComputePipeline(d2);
        dummy = dev.createBuffer({16, kBufStorage, "frame.dummy"});
        if (!pipeline || !dummy) throw std::runtime_error("prod2d: the composite pipeline");
        for (Slot& s : slot) {
            TextureDesc td;
            td.format = Format::RGBA8Unorm;
            td.width = W;
            td.height = H;
            td.usage = kTexStorage | kTexSampled | kTexCopySrc;
            td.label = "frame.target";
            s.target = dev.createTexture(td);
            s.uniforms = dev.createBuffer({kUniformStride, kBufUniform | kBufCopyDst, "frame.uniforms"});
            if (!s.target || !s.uniforms) throw std::runtime_error("prod2d: a slot");
        }
    }
    ~Impl() {
        slots.drain();
        for (Slot& s : slot) {
            for (BindGroup* g : s.groups) dev.destroy(g);
            if (s.target) dev.destroy(s.target);
            if (s.uniforms) dev.destroy(s.uniforms);
        }
        for (Buffer* b : {dummy, readBuf})
            if (b) dev.destroy(b);
        if (pipeline) dev.destroy(pipeline);
        if (layout) dev.destroy(layout);
        if (module) dev.destroy(module);
    }
};

Prod2D::Prod2D(Device& d, uint32_t w, uint32_t h, uint32_t n) : impl_(std::make_unique<Impl>(d, w, h, n ? n : 1)) {}
Prod2D::~Prod2D() = default;

uint32_t Prod2D::submit(const t0::StripBuffer& sb, const std::array<float, 3>& bg, uint32_t viewId) {
    Impl& I = *impl_;
    const t0::StripBuffer* steps[] = {&sb};
    I.resolve.check(steps, false);
    const uint32_t index = I.slots.acquire();
    if (index != I.next) throw std::logic_error("prod2d: the slot rotation went out of step");
    I.next = (index + 1) % uint32_t(I.slot.size());
    Impl::Slot& s = I.slot[index];
    CommandEncoder* enc = I.dev.beginCommands();
    const t0::GpuOutput y5 = I.resolve.record(*enc, index, steps, false);
    for (BindGroup* g : s.groups) I.dev.destroy(g);
    s.groups.clear();
    // FrameRenderer::write_uniforms, steps = 1.
    std::vector<uint8_t> bytes(kUniformStride, 0);
    CompositeUniforms u{};
    u.size[0] = I.W;
    u.size[1] = I.H;
    u.size[2] = 0;
    u.size[3] = 1;
    u.overlay[0] = y5.steps;
    u.overlay[1] = 0;
    u.overlay[2] = 0;
    u.overlay[3] = 0;
    for (int c = 0; c < 3; ++c) u.background[c] = bg[size_t(c)];
    u.view[0] = viewId;
    std::memcpy(bytes.data(), &u, sizeof u);
    I.dev.writeBuffer(s.uniforms, 0, bytes.data(), bytes.size());
    // FrameRenderer::composite, kOne, 2D.
    BindGroupEntry e0[3];
    e0[0] = {0, s.uniforms, 0, sizeof(CompositeUniforms)};
    e0[1] = {1, y5.overlay ? y5.overlay : I.dummy, 0, y5.overlay ? uint64_t(y5.steps) * I.W * I.H * 16 : 0};
    e0[2] = {2, nullptr, 0, 0, s.target};
    BindGroup* g0 = I.dev.createBindGroup({I.layout, std::span<const BindGroupEntry>(e0, 3), "frame.composite"});
    if (!g0) throw std::runtime_error("prod2d: composite bind group");
    s.groups.push_back(g0);
    BindGroup* both[] = {g0};
    ComputePass* c = enc->beginComputePass({std::span<BindGroup* const>(both, 1), "frame.composite"});
    if (!c) throw std::runtime_error("prod2d: the composite pass was refused");
    c->setPipeline(I.pipeline);
    c->setBindGroup(0, g0);
    c->dispatch((I.W + 7) / 8, (I.H + 7) / 8, 1);
    c->end();
    s.serial = I.dev.submit(enc);
    I.slots.release(index, s.serial);
    return index;
}

void Prod2D::finish(uint32_t slot) {
    Impl& I = *impl_;
    I.dev.wait(I.slot[slot].serial);
    if (I.dev.failedBetween(I.made, I.slot[slot].serial)) throw std::runtime_error("prod2d: a submission failed");
}

void Prod2D::read(uint32_t slot, std::vector<uint8_t>& rgba) {
    Impl& I = *impl_;
    const uint32_t row = (I.W * 4 + 255) / 256 * 256;
    const uint64_t bytes = uint64_t(row) * I.H;
    if (!I.readBuf) {
        I.readBuf = I.dev.createBuffer({bytes, kBufReadback | kBufCopyDst, "frame.read.rgba"});
        if (!I.readBuf) throw std::runtime_error("prod2d: the read buffer");
    }
    CommandEncoder* enc = I.dev.beginCommands();
    enc->copyTextureToBuffer(I.slot[slot].target, I.readBuf, 0, row);
    const SubmitSerial copy = I.dev.submit(enc);
    I.dev.wait(copy);
    if (I.dev.failedBetween(I.made, copy)) throw std::runtime_error("prod2d: a submission failed");
    const uint8_t* p = static_cast<const uint8_t*>(I.dev.mapRead(I.readBuf));
    if (!p) throw std::runtime_error("prod2d: the read buffer was refused");
    rgba.resize(size_t(I.W) * I.H * 4);
    for (uint32_t y = 0; y < I.H; ++y) std::memcpy(&rgba[size_t(y) * I.W * 4], p + size_t(y) * row, size_t(I.W) * 4);
}

SubmitSerial Prod2D::serial(uint32_t slot) const { return impl_->slot[slot].serial; }

}  // namespace pgl
