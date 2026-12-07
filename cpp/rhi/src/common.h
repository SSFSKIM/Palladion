// What both backends share: the error count, the base objects that carry what the interface rules need, the checks of
// those rules, and the list of resource uses a pass or copy declares, from which each backend derives its
// synchronisation (C1 FD7 rule 1). Internal to cpp/rhi.
#pragma once

#include "palladion/rhi/rhi.h"

#include <atomic>
#include <cstdarg>
#include <cstdint>
#include <functional>
#include <vector>

namespace palladion::rhi::detail {

// Validation, device and interface-rule errors, with the first messages on stderr.
class Errors {
public:
    void report(const char* fmt, ...) __attribute__((format(printf, 2, 3)));
    uint32_t count() const { return count_.load(std::memory_order_relaxed); }
    std::function<void(const char*)> sink;  // DeviceOptions::onError; set before the device is used

private:
    std::atomic<uint32_t> count_{0};
};

struct LayoutBase : BindGroupLayout {
    std::vector<BindGroupLayoutEntry> entries;
    const BindGroupLayoutEntry* find(uint32_t binding) const;
};

// What one binding of a group lets shaders touch.
struct GroupResource {
    Texture* texture = nullptr;
    Buffer* buffer = nullptr;
    BindingType type = BindingType::UniformBuffer;
    uint32_t visibility = 0;
};

struct GroupBase : BindGroup {
    const LayoutBase* layout = nullptr;
    std::vector<GroupResource> resources;  // in binding order; samplers included (no texture or buffer)
};

struct RenderPipelineBase : RenderPipeline {
    std::vector<const LayoutBase*> layouts;
    std::vector<uint32_t> vertexStrides;
    uint32_t sampleCount = 1;
};
struct ComputePipelineBase : ComputePipeline {
    std::vector<const LayoutBase*> layouts;
};

// Checks of the descriptions, reported to `errors`. Each returns false when the description is unusable.
bool checkTextureDesc(Errors&, const TextureDesc&, const Caps&);
bool checkBufferDesc(Errors&, const BufferDesc&);
bool checkLayoutDesc(Errors&, const BindGroupLayoutDesc&);
// Fills group->resources from desc (the layout's entries, each bound once, with a resource of the right kind).
bool fillGroup(Errors&, const BindGroupDesc&, GroupBase* group);
bool checkCopyTextureToBuffer(Errors&, Texture* src, Buffer* dst, uint64_t dstOffset, uint32_t bytesPerRow);
bool checkCopyBufferToBuffer(Errors&, Buffer* src, uint64_t srcOffset, Buffer* dst, uint64_t dstOffset, uint64_t size);
bool checkClearBuffer(Errors&, Buffer*, uint64_t offset, uint64_t size);
bool checkWriteBuffer(Errors&, Buffer*, uint64_t offset, uint64_t size);
bool checkWriteTexture(Errors&, Texture*, uint32_t bytesPerRow);

// ---------------------------------------------------------------------------------------------------------------------
// Uses: what a pass or copy touches, derived only from its declaration.
// ---------------------------------------------------------------------------------------------------------------------

enum UseStage : uint32_t {
    kUseVertexInput = 1u << 0,   // vertex and index fetch
    kUseVertexShader = 1u << 1,
    kUseFragmentShader = 1u << 2,
    kUseComputeShader = 1u << 3,
    kUseColorAttachment = 1u << 4,  // load, store, blend, resolve
    kUseDepthAttachment = 1u << 5,  // load, store, test
    kUseCopy = 1u << 6,
};

// The state a texture must be in for a use (Vulkan maps it to an image layout).
enum class TextureState : uint8_t { Sampled, Storage, ColorAttachment, DepthAttachment, DepthReadOnly, CopySrc, CopyDst };

struct Use {
    Texture* texture = nullptr;
    Buffer* buffer = nullptr;
    uint32_t stages = 0;  // UseStage bits
    bool write = false;
    bool discard = false;  // textures: the previous contents are not needed
    TextureState state = TextureState::Sampled;
};

// Uses of every resource a bind group lets the given shader stages touch (ShaderStage bits). Storage textures and
// writable storage buffers are writes.
void appendGroupUses(std::vector<Use>&, const GroupBase&, uint32_t shaderStages);
void appendRenderPassUses(std::vector<Use>&, const RenderPassDesc&);
void appendComputePassUses(std::vector<Use>&, const ComputePassDesc&);

// ---------------------------------------------------------------------------------------------------------------------
// The declaration rules of one pass while it is recorded.
// ---------------------------------------------------------------------------------------------------------------------

class PassRules {
public:
    // Checks the declaration itself (attachments, and no texture both attachment and binding).
    void beginRender(Errors&, const RenderPassDesc&);
    void beginCompute(Errors&, const ComputePassDesc&);
    void setRenderPipeline(const RenderPipelineBase*);
    void setComputePipeline(const ComputePipelineBase*);
    // Each returns false (after an error) when the call must not reach the backend.
    bool setBindGroup(Errors&, uint32_t index, BindGroup*);
    bool setVertexBuffer(Errors&, uint32_t slot, Buffer*, uint64_t offset);
    bool setIndexBuffer(Errors&, Buffer*, uint64_t offset);
    bool draw(Errors&, bool indexed);
    bool dispatch(Errors&);
    bool active() const { return kind_ != Kind::None; }
    void end() { kind_ = Kind::None; }
    const char* label() const { return label_; }

private:
    enum class Kind : uint8_t { None, Render, Compute };
    bool pipelineReady(Errors&, const char* call);
    Kind kind_ = Kind::None;
    const char* label_ = "";
    std::vector<BindGroup*> groups_;
    std::vector<Buffer*> vertexBuffers_, indexBuffers_;
    const RenderPipelineBase* render_ = nullptr;
    const ComputePipelineBase* compute_ = nullptr;
    const GroupBase* set_[kMaxBindGroups] = {};
    uint32_t vertexSlotsSet_ = 0;
    bool indexSet_ = false;
};

// Backend entry points (each defined in its backend's translation units; absent backends return null).
std::unique_ptr<Device> createVulkanDevice(const DeviceOptions&);
std::unique_ptr<Device> createMetalDevice(const DeviceOptions&);

// Timestamps of completed submissions, kept for the last kKeep submissions that wrote any.
class TimestampHistory {
public:
    static constexpr size_t kKeep = 256;
    void add(SubmitSerial, std::vector<uint64_t> ns);
    bool read(SubmitSerial, std::span<uint64_t> out) const;

private:
    std::vector<std::pair<SubmitSerial, std::vector<uint64_t>>> ring_;
    size_t next_ = 0;
};

}  // namespace palladion::rhi::detail
