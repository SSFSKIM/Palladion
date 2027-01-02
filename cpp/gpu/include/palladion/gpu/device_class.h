// Device classes and the facts a device reports beside its class (the design's NX8; the plan's "NX8 — device
// classes"). Includes nothing else of the layer: a test, or N3's resolution of a preset, fills DeviceFacts by hand
// with no device. The names DeviceClass and DeviceFacts and the two ids are fixed: N3 puts the class in the preset key
// and so in the render key.
#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace palladion::gpu {

// Ids are stable and never reused. Every pass implementation and every lowering choice that can change a bit of a
// frame is the same for two devices of one class, so the class, and not the backend, is what a preset is resolved by.
// A device that meets neither class does not open; there is no fallback class. A class is appended when a pass first
// needs a guarantee no present class gives; Phase 1 adds none.
enum class DeviceClass : uint32_t {
    // Metal 4 on an Apple GPU of family Apple7 or later. Guaranteed: tile memory (imageblocks, raster order groups,
    // tile pipelines), argument tables, GPU addresses and resource ids, residency sets, unified memory. The mini
    // (Apple8) and the MacBook (Apple7).
    AppleTile = 1,
    // Vulkan 1.3 or later with the layer's required features (the list M2 fixes in the capability manifest). Nothing is
    // guaranteed about tile memory, memory topology or queue count. The L4; the Vulkan-on-Metal pre-flight (KosmicKrisp
    // on the mini); the CPU driver.
    VulkanCore = 2,
};

// "apple_tile", "vulkan_core"; "unknown" for a value that is neither.
const char* className(DeviceClass);
// The class of a name className gives, or none.
std::optional<DeviceClass> classNamed(const std::string&);

enum class Backend : uint8_t { Metal, Vulkan };
const char* backendName(Backend);  // "metal", "vulkan"
enum class Executor : uint8_t { Hardware, Translated, Cpu };
enum EncoderInterop : uint32_t { kInteropVideoToolbox = 1u << 0, kInteropNvenc = 1u << 1 };

constexpr uint32_t kAppleVendorId = 0x106B;  // a Vulkan driver whose vendor id is Apple's runs on an Apple GPU
// Metal's groups per dimension: no query exists and no tighter limit is confirmed (a dispatch's MTLSize counts are
// NSUInteger; the mini's Metal ran 65,536 groups in one dimension), so a Metal device reports the API's own bound until
// one is. Vulkan's comes from maxComputeWorkGroupCount.
constexpr uint32_t kMetalMaxDispatch = 0xFFFFFFFFu;
// The largest drawable index value on any backend (DeviceLimits::maxDrawIndexValue). Metal's: no query exists and
// Apple's feature set tables give no such row; its documentation of drawIndexedPrimitives (MTLRenderCommandEncoder)
// makes 0xFFFFFFFF, "the largest unsigned integer possible for indexType", a sentinel that "finishes the current
// primitive and begins drawing a new one", so the largest value that names a vertex is one below it. A Vulkan device's
// fact is capped at it, so a mesh one backend draws, the other draws too.
constexpr uint32_t kMaxDrawIndexValue = 0xFFFFFFFEu;

struct DeviceLimits {
    uint64_t maxSlotBytes = 0;  // the largest single slot or binding
    // No texture lies across a multiple of this many bytes, counted from the start of the memory it is placed in, and
    // the layer places none so; a texture larger than it is refused by name. A power of two. 0: the device has no such
    // border. NVIDIA's is 4 GiB: a frame's textures in one memory of 5632 MB lost the card where images lay across or
    // past its 4 GiB, on an L4 (driver 615.71.10) and an L40S (620.70.06), and were drawn from memories of 4 GiB with no
    // image across two. Buffers past 4 GiB of one memory did no harm. DeviceOptions::textureBorder sets it for a test.
    uint64_t textureBorder = 0;
    uint32_t maxTextureExtent = 0;
    uint32_t maxDispatch[3] = {0, 0, 0};  // groups per dimension
    uint32_t timestampsPerSubmission = 0, timestampsInFlight = 0;
    // The largest uint32 index value an indexed draw may hold (PassEncoder::drawIndexed). Metal: kMaxDrawIndexValue.
    // Vulkan: kMaxDrawIndexValue where the device has fullDrawIndexUint32 (the layer enables it where present), else
    // maxDrawIndexedIndexValue (at least 2^24 - 1), never above kMaxDrawIndexValue.
    uint32_t maxDrawIndexValue = 0;
    // How much memory the device has for the GPU's work, whatever holds it now (Metal: recommendedMaxWorkingSetSize,
    // MTLDevice.h; Vulkan: the size of the device-local heap). What the system leaves this process of it moves, and is met
    // elsewhere (gpu.h, Room, "The system's budget").
    uint64_t memoryBudget = 0;
    bool operator==(const DeviceLimits&) const = default;
};

// Multisampling by format and use, for exactly the textures the 3D view makes (not a table of every format). Each mask
// is one fact, in sampleCounts' form (bit n: 2^n samples), and each states one creation: a 2D texture of that format,
// one level and one layer, optimal tiling, no flags, with exactly that use. A multisampled texture of any other format,
// use, level count or layer count is refused by name where it is made (msaaRefusal, gpu.h); nothing a mask does not
// state is a default.
//  - Vulkan: one vkGetPhysicalDeviceImageFormatProperties each, for the combined usage the layer creates (a target that
//    is also sampled is one query with both usages; separate queries intersected do not state the combined image).
//  - Metal has no per-format query (supportsTextureSampleCount: is format-blind): a count is stated where
//    supportsTextureSampleCount: allows it and Apple's pixel-format table gives the format MSAA (and Color, for a colour
//    format) in the device's family. Apple states shader reads as independent of format, so on Metal a sampled target's
//    mask adds no condition to the target's; the battery proves the combined creation.
//  - The trace device states 1, 2 and 4 samples everywhere, and standard locations.
struct MsaaFacts {
    // Depth32Float as a depth target only (kTexDepthTarget; with kTexTransient too, memoryless on apple_tile).
    uint32_t targetDepth32Float = 0;
    // A target that a shader also reads per sample: kTexColorTarget | kTexSampled (Vulkan: COLOR_ATTACHMENT | SAMPLED;
    // for R32Uint the integer colour-target limit is part of the one query), and for Depth32Float kTexDepthTarget |
    // kTexSampled (DEPTH_STENCIL_ATTACHMENT | SAMPLED).
    uint32_t sampledTargetRGBA16Float = 0;
    uint32_t sampledTargetR32Uint = 0;
    uint32_t sampledTargetDepth32Float = 0;
    // RGBA32Uint, and RGBA8UnormSrgb, as a colour target that lives in tile memory alone (kTexColorTarget | kTexTransient), or
    // has memory that the GPU goes to where a pass outgrows its own (kTexColorTarget): what a tile kernel reads. Zero where a
    // device has none (TileFacts).
    uint32_t transientTargetRGBA32Uint = 0;
    uint32_t transientTargetRGBA8UnormSrgb = 0;
    // Samples sit at Vulkan's standard locations (Vulkan: VkPhysicalDeviceLimits::standardSampleLocations; Metal: the
    // default 4x positions are the standard 4x ones, as cpp/rhi compares them). No creation is refused for it: the layer
    // depends on no position, and a pass whose shaders do states the need when its preset is resolved.
    bool standardSampleLocations = false;
    bool operator==(const MsaaFacts&) const = default;
};

// Tile kernels in a Render pass (gpu.h, PassEncoder::tile): a pass whose attachments stay in tile memory, read whole by a
// kernel that runs once a tile after the draws before it. How much a tile holds was measured, not read from a
// documented limit: a 32 x 16 tile whose pixels held more was accepted by Metal and gave garbage. So each figure is the
// largest that was seen to work for that one size, at 4 samples (docs/doperpowers/ledgers/2026-12-05-p1-s3-findings.md,
// F4, an M1 Max and an M2 Pro), and any other size, sample count or larger figure is refused by name until it is
// measured (tileRefusal, gpu.h). Zero: the device has no tile kernels.
struct TileFacts {
    uint32_t pixelBytes16x16 = 0;  // a pixel's bytes over all colour attachments and all its samples
    uint32_t pixelBytes32x16 = 0;
    // An attachment's `resolve` (gpu.h, Attachment): a multisampled depth target's sample 0 written to a one-sample
    // target as the pass ends. Metal has it; the Vulkan backend does not build it.
    bool depthResolve = false;
    bool operator==(const TileFacts&) const = default;
};

// Acceleration structures and ray queries in compute kernels (gpu.h, "Rays"): a capability, which no class has. A device
// is opened for it (DeviceOptions::rays); the calls work where `enabled` says so and are refused by name everywhere
// else. A pass that asks rays states the need as a predicate over `enabled` when its preset is resolved.
//  - Vulkan: VK_KHR_acceleration_structure and VK_KHR_ray_query, with their features.
//  - Metal: MTLDevice supportsRaytracing.
//  - The trace device supports it on both classes.
struct RayFacts {
    bool supported = false;       // the device can, whether or not it was opened for it
    bool enabled = false;         // supported, and asked for as it opened. The figures below are zero otherwise.
    uint32_t structureAlign = 0;  // a structure's offset in its slot is a multiple of it (at most 256 on Vulkan)
    uint32_t scratchAlign = 0;    // so is a build's scratch offset
    uint32_t instanceBytes = 0;   // one instance's record in a top-level build's Stream slot
    bool absentInstances = false;  // a record of no structure is left out of a build that a kernel wrote it for (palladion.gpu.rays, writeNoInstance)
    uint32_t maxGeometries = 0;   // sets of triangles in one bottom-level structure
    uint64_t maxTriangles = 0;    // in one bottom-level structure
    uint64_t maxInstances = 0;    // in one top-level structure
    bool setTransforms = false;   // TriangleDesc::transformed. Metal: no (matrices by their rows need Apple9).
    bool operator==(const RayFacts&) const = default;
};

// What a device reports beside its class. A fact may set tuning and splits only, and neither changes a bit: where a
// frame target lives, the upload route by size, frames per submission, frames in flight, the transfer queue, and,
// where a limit forces structure (a band count from the largest binding), the split size. Each is a tuning field of the
// resolved preset, outside the preset key. A pass implementation that needs more than its class guarantees (the present
// transparency resolve needs a subgroup of 32 and 4x multisampling) states the need as a predicate over these facts,
// checked when the preset is resolved; resolution fails by name on a device that lacks it, and nothing falls through to
// another implementation. The pushed block is 128 bytes on every class and is no fact.
struct DeviceFacts {
    Backend backend = Backend::Vulkan;
    std::string adapter, driver;  // with the backend, the fingerprint (what the render epoch hashes)
    uint32_t apiVersion = 0;      // Vulkan: VK_MAKE_API_VERSION(0, major, minor, patch); Metal: 4
    uint32_t vendorId = 0;        // Vulkan: VkPhysicalDeviceProperties::vendorID; 0 on Metal
    bool appleGpu = false;        // Metal, or a Vulkan driver on an Apple GPU (Apple's vendor id, or KosmicKrisp)
    uint32_t appleFamily = 0;     // 7 for Apple7, 8 for Apple8, ...; 0 where unknown
    bool requiredFeatures = false;  // Vulkan: every feature of the vulkan_core list
    Executor executor = Executor::Hardware;
    bool unifiedMemory = false;
    bool deviceLocalMapped = false;
    uint64_t deviceLocalMappedBytes = 0;
    bool transferQueue = false;
    // How far from a buffer's bytes a shader may read or write by a pointer into it, though nothing is there: a read gives 0 and
    // a write is dropped. 32 GiB is any index of 32 bits, which SPIR-V takes with its sign, of elements of 16 bytes. 0: such an
    // access is not defined, and can hold the GPU for seconds or lose the device. Exported surfaces and textures are not meant,
    // nor is what is made once a process holds more than the card has. Nobody is told of an access that is let through, and the
    // picture is wrong: what finds it is the guard (DeviceOptions::guard) on the software driver, so the suites under it stay.
    // The addresses are the process's: a device open beside the first may have none.
    uint64_t strayReach = 0;
    uint32_t subgroupSize = 0;
    uint32_t sampleCounts = 1;  // bit n: 2^n samples per pixel supported for a colour target (by format and use: msaa)
    MsaaFacts msaa;
    TileFacts tile;
    RayFacts rays;
    uint32_t encoderInterop = 0;  // EncoderInterop bits
    // A Vulkan device on an Apple GPU (KosmicKrisp) reports none, by the layer's decision: its timestamps do not bracket
    // the work (cpp/rhi measured it), so none is given out rather than a wrong one.
    bool timestamps = false;
    DeviceLimits limits;
    // Reported only (none enables or changes anything): whether a conversion through a real 16-bit float type could
    // round to nearest-even and keep denormals, per executor, before anyone builds on it. Vulkan: the shaderFloat16
    // feature (VkPhysicalDeviceVulkan12Features; the layer does not enable it) and the float-controls properties
    // shaderRoundingModeRTEFloat16 and shaderDenormPreserveFloat16 (VkPhysicalDeviceVulkan12Properties): a module may
    // declare that rounding mode, and that denormal mode, for width 16. Metal and the trace device: all false. These are
    // Vulkan's feature and properties, which do not exist there; Metal's `half` is in every shader, and its API reports
    // neither its conversions' rounding nor its denormals, so nothing is claimed. False never means "rounds otherwise".
    bool shaderFloat16 = false;
    bool roundingModeRTEFloat16 = false;
    bool denormPreserveFloat16 = false;

    std::string fingerprint() const;  // "<backend>|<adapter>|<driver>"
    bool operator==(const DeviceFacts&) const = default;
};

// The class a device with these facts reports, or none when it meets neither class's requirement: Metal on an Apple
// GPU of family 7 or later is apple_tile; Vulkan 1.3 or later with the required features is vulkan_core.
std::optional<DeviceClass> classOf(const DeviceFacts&);

}  // namespace palladion::gpu
