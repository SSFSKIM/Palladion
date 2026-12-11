// The device core: every state machine of gpu.h (budgets, admission and growth, frames, recordings, products,
// resident ranges, surfaces, uploads, submission, completion, outcome propagation and error attribution), shared by
// every backend. A backend allocates memory, records the lowered commands of a submission and reports when it ended;
// it keeps no state the interface promises anything about.
#pragma once

#include "derive.h"

#include <condition_variable>
#include <optional>
#include <span>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace palladion::gpu::detail {

// Every piece of memory a slot, a stream region, a staging copy or a product component takes is rounded up to this.
constexpr uint64_t kAlign = 256;
inline uint64_t alignUp(uint64_t x) { return (x + kAlign - 1) & ~(kAlign - 1); }

// ---------------------------------------------------------------------------------------------------------------------
// What a backend provides
// ---------------------------------------------------------------------------------------------------------------------

enum class MemKind : uint8_t { Scratch, Stream, Readback, Textures, Resident, Staging, Product, Surface };
const char* memKindName(MemKind);

// One backend allocation. address == gpuAddress(buffer) (location().offset is relative to it).
struct Allocation {
    uint64_t id = 0;  // unique for the device's life: a memory identity
    uint64_t buffer = 0, address = 0;
    std::byte* cpu = nullptr;  // mapped kinds
    uint64_t bytes = 0;
    MemKind kind = MemKind::Scratch;
};

// One upload of a submission's head: a staged copy into a resident range.
struct UploadRec {
    uint64_t range = 0;    // the range's allocation id (its memory identity)
    uint64_t offset = 0, bytes = 0;
    std::string label;
};

// One segment as submitted: its graph, the memory each slot is bound to, the resident memory its recording pinned,
// and the commands of each list, then those after the segment's last list.
struct SegmentRec {
    uint64_t recording = 0;
    uint64_t frame = 0;
    uint32_t segment = 0;
    std::shared_ptr<const PassGraph> graph;
    std::vector<Location> slotPlace;   // per slot: the backend buffer and offset of its memory (buffer 0: none)
    std::vector<uint64_t> pinned;      // allocation ids of the resident ranges pinned when it was submitted
    std::vector<std::vector<Command>> lists;
    std::vector<Command> end;
};

struct SubmissionRec {
    Serial serial = 0;
    uint32_t queue = 0;  // 0: main; 1: transfer
    bool mark = false;   // no work (Device::mark)
    // Main queue: the upload batch at its head (BeginEncoder on Metal, the copies as Command::Pass with `pass` an index
    // into `uploads`, then the upload dependency). Transfer queue: the copies alone.
    std::vector<Command> head;
    std::vector<UploadRec> uploads;
    // Transfer-queue submissions this one waits for (Vulkan), each at the stages that wait (the layer's stage bits; a
    // backend records them as the wait's stage mask).
    struct Wait {
        Serial serial = 0;
        uint32_t stages = 0;
    };
    std::vector<Wait> waits;
    std::vector<SegmentRec> segments;
};

class Core;

class BackendImpl {
public:
    virtual ~BackendImpl() = default;
    virtual DeviceFacts facts() const = 0;
    // False when the device refuses the memory (a refusal after admission: the caller reports it by name).
    virtual bool allocate(MemKind, uint64_t bytes, Allocation& out) = 0;
    virtual void free(const Allocation&) = 0;
    // Records and commits a submission; never blocks. Reports its end through Core::backendFinished.
    virtual void submit(const std::shared_ptr<const SubmissionRec>&) = 0;
    // Under SyncMode::Oracle, after submit: returns once the submission has ended (Core::backendFinished called).
    virtual void drain(Serial) = 0;
    virtual std::shared_ptr<Pipeline> computePipeline(const ComputePipelineDesc&, std::string& error) = 0;
    virtual std::shared_ptr<Pipeline> renderPipeline(const RenderPipelineDesc&, std::string& error) = 0;
    // The value a shader's DescriptorHandle<T> takes for a texture in this memory (sampled, or storage).
    virtual uint64_t textureHandle(const Allocation&, uint64_t offset, bool storage) = 0;
    // A Timestamp pass's value, once its submission completed.
    virtual uint64_t timestamp(Serial, uint32_t pass) = 0;

    Core* core = nullptr;
};

// The device made over a backend (the trace device's and, from M2, Metal's and Vulkan's), of the class its facts
// report, or of `forced` (the trace device, whose test gives the class). Null, with `error`, for no class.
std::unique_ptr<Device> makeDevice(std::unique_ptr<BackendImpl>, const DeviceOptions&, std::string* error,
                                   std::optional<DeviceClass> forced = std::nullopt);

// ---------------------------------------------------------------------------------------------------------------------
// The core's entry points for backends and test hooks
// ---------------------------------------------------------------------------------------------------------------------

class Core {
public:
    virtual ~Core() = default;
    // A submission ended on the GPU: cleanly, or failed with the device's verdict (`what`, counted as one error).
    virtual void backendFinished(Serial, bool failed, const std::string& what) = 0;
    // The device is lost: every outstanding submission fails (Vulkan's lost device).
    virtual void backendLost(const std::string& what) = 0;
    // A backend or validation error: counted against the submission this thread is making, else the recording whose
    // list this thread is recording, else every outstanding submission (and the next one if none is).
    virtual void raise(const std::string& what) = 0;
    // An encoder surface of these planes in memory the backend allocates (the trace device's; M5's testing::surfaces).
    virtual std::shared_ptr<Surface> makeSurface(std::vector<PlaneDesc>, std::string label) = 0;
    // The CPU's view of a frame-local, product or surface slot of a recording (mapped memory; the trace device's
    // memory is all mapped): where a test writes what the GPU would have.
    virtual std::span<std::byte> slotBytes(Recording&, uint32_t slot) = 0;
};

// The device's core, for its backend and for tests.
Core& coreOf(Device&);

}  // namespace palladion::gpu::detail
