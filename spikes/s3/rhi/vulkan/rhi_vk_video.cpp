// Palladion S3 spike — Vulkan Video encode (H.265 Main, AV1 Main; 8-bit 4:2:0) behind rhi::VideoEncoder.
//
// One encoder = one video session on the device's encode queue. Per frame (encode()):
//   wait (GPU) on the device timeline for `ready` -> copy the NV12 buffer's two planes into this slot's source picture
//   (G8_B8R8_2PLANE_420_UNORM, rows past the picture replicated up to the input granularity) -> encode with constant QP
//   into this slot's host-visible bitstream buffer, feedback query for offset/size -> signal the encoder's own timeline.
// receive() waits for the oldest frame on that timeline and returns
//   H.265: VPS/SPS/PPS (key frames) + the slice NAL units, Annex B;
//   AV1:   temporal delimiter + sequence header (key frames) + the frame OBU(s).
// GOP: a key frame every desc.gop frames, P frames in between with one reference (the previous frame). Two DPB slots
// in one two-layer DPB image; slot = frame index within the GOP mod 2.
// Parameter sets are built here from the std structs and read back with vkGetEncodedVideoSessionParametersKHR, so
// whatever the implementation overrode is what the stream carries.
// Colour: BT.709 primaries and matrix, sRGB transfer (13), limited range, chroma sited at the centre (H.265 type 1; AV1
// has no code for it and says unknown).
// S3_VV_CAPS=1 prints the capabilities; S3_VV_TUNING selects the tuning mode (experiment); S3_VV_TIMING=1 times the copy and the encode on the encode queue and prints the
// means when the encoder is destroyed.
#include "rhi_vk_internal.h"

#include <algorithm>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace rhi::vkx {
namespace {

#define VV_CHECK(x)                                                                                 \
    do {                                                                                            \
        VkResult _r = (x);                                                                          \
        if (_r != VK_SUCCESS) {                                                                     \
            fprintf(stderr, "[vulkan-video] %s failed: %d (%s:%d)\n", #x, int(_r), __FILE__, __LINE__); \
            abort();                                                                                \
        }                                                                                           \
    } while (0)

uint32_t alignUp(uint32_t v, uint32_t a) { return a ? (v + a - 1) / a * a : v; }
uint32_t bitLength(uint32_t v) { uint32_t n = 0; while (v) { ++n; v >>= 1; } return n; }

struct Fns {
    PFN_vkGetPhysicalDeviceVideoCapabilitiesKHR caps;
    PFN_vkGetPhysicalDeviceVideoFormatPropertiesKHR formats;
    PFN_vkGetPhysicalDeviceVideoEncodeQualityLevelPropertiesKHR quality;
    PFN_vkCreateVideoSessionKHR createSession;
    PFN_vkDestroyVideoSessionKHR destroySession;
    PFN_vkGetVideoSessionMemoryRequirementsKHR sessionMemReq;
    PFN_vkBindVideoSessionMemoryKHR bindSessionMem;
    PFN_vkCreateVideoSessionParametersKHR createParams;
    PFN_vkDestroyVideoSessionParametersKHR destroyParams;
    PFN_vkGetEncodedVideoSessionParametersKHR getEncodedParams;
    PFN_vkCmdBeginVideoCodingKHR begin;
    PFN_vkCmdEndVideoCodingKHR end;
    PFN_vkCmdControlVideoCodingKHR control;
    PFN_vkCmdEncodeVideoKHR encode;
};

class VkVideoEncoderImpl final : public VideoEncoder {
public:
    VideoContext c;
    VideoEncoderDesc d;
    Fns f{};
    bool av1 = false, ok = false;

    // profile (one chain, used everywhere a profile list is required)
    VkVideoEncodeUsageInfoKHR usage{VK_STRUCTURE_TYPE_VIDEO_ENCODE_USAGE_INFO_KHR};
    VkVideoEncodeH265ProfileInfoKHR h265Profile{VK_STRUCTURE_TYPE_VIDEO_ENCODE_H265_PROFILE_INFO_KHR};
    VkVideoEncodeAV1ProfileInfoKHR av1Profile{VK_STRUCTURE_TYPE_VIDEO_ENCODE_AV1_PROFILE_INFO_KHR};
    VkVideoProfileInfoKHR profile{VK_STRUCTURE_TYPE_VIDEO_PROFILE_INFO_KHR};
    VkVideoProfileListInfoKHR profileList{VK_STRUCTURE_TYPE_VIDEO_PROFILE_LIST_INFO_KHR};
    // caps
    VkVideoEncodeH265CapabilitiesKHR h265Caps{VK_STRUCTURE_TYPE_VIDEO_ENCODE_H265_CAPABILITIES_KHR};
    VkVideoEncodeAV1CapabilitiesKHR av1Caps{VK_STRUCTURE_TYPE_VIDEO_ENCODE_AV1_CAPABILITIES_KHR};
    VkVideoEncodeCapabilitiesKHR encCaps{VK_STRUCTURE_TYPE_VIDEO_ENCODE_CAPABILITIES_KHR};
    VkVideoCapabilitiesKHR caps{VK_STRUCTURE_TYPE_VIDEO_CAPABILITIES_KHR};
    VkFormat picFormat = VK_FORMAT_G8_B8R8_2PLANE_420_UNORM;
    VkImageCreateFlags srcCreateFlags = 0, dpbCreateFlags = 0;

    VkExtent2D real{}, padded{}, image{};   // picture, input-granularity extent the encoder reads, allocated image extent
    uint32_t quality = 0, qp = 0;
    VkVideoSessionKHR session = VK_NULL_HANDLE;
    std::vector<VkDeviceMemory> sessionMem;
    VkVideoSessionParametersKHR params = VK_NULL_HANDLE;
    std::vector<uint8_t> header;   // H.265 VPS/SPS/PPS or AV1 sequence header OBU
    bool saoEnabled = false;

    VkImage dpb = VK_NULL_HANDLE;
    VkDeviceMemory dpbMem = VK_NULL_HANDLE;
    VkImageView dpbView = VK_NULL_HANDLE;
    bool dpbInitialized = false;

    struct Slot {
        VkImage src = VK_NULL_HANDLE;
        VkDeviceMemory srcMem = VK_NULL_HANDLE;
        VkImageView srcView = VK_NULL_HANDLE;
        VkBuffer bs = VK_NULL_HANDLE;
        VkDeviceMemory bsMem = VK_NULL_HANDLE;
        const uint8_t* bsMap = nullptr;
        VkCommandBuffer cmd = VK_NULL_HANDLE;
        bool key = false;
    };
    std::vector<Slot> slots;
    VkDeviceSize bsSize = 0;
    VkQueryPool feedback = VK_NULL_HANDLE, timestamps = VK_NULL_HANDLE;
    VkCommandPool pool = VK_NULL_HANDLE;
    VkSemaphore done = VK_NULL_HANDLE;   // value n+1 = frame n encoded
    double tsPeriodNs = 1.0;
    bool timing = false;
    double copyMsSum = 0, encodeMsSum = 0;
    uint64_t timedFrames = 0;

    std::mutex mu;
    std::condition_variable cv;
    uint64_t submitted = 0, received = 0;
    bool rcActive = false;   // after the first control: BeginCoding must restate the rate-control state

    // AV1 reference state: order hint held by each of the 8 reference frame slots, and the reference info per DPB slot.
    uint8_t vbiOrderHint[STD_VIDEO_AV1_NUM_REF_FRAMES] = {};
    StdVideoEncodeAV1ReferenceInfo av1RefInfo[2]{};
    StdVideoEncodeH265ReferenceInfo h265RefInfo[2]{};
    StdVideoEncodeAV1ExtensionHeader av1Ext{};

    uint32_t findMemory(uint32_t bits, VkMemoryPropertyFlags want, VkMemoryPropertyFlags fallback) {
        for (VkMemoryPropertyFlags fl : {want, fallback})
            for (uint32_t i = 0; i < c.memProps->memoryTypeCount; ++i)
                if ((bits & (1u << i)) && (c.memProps->memoryTypes[i].propertyFlags & fl) == fl) return i;
        fprintf(stderr, "[vulkan-video] no memory type\n");
        abort();
    }
    VkDeviceMemory allocate(const VkMemoryRequirements& mr, VkMemoryPropertyFlags want, VkMemoryPropertyFlags fallback, VkMemoryPropertyFlags* got = nullptr) {
        VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        ai.allocationSize = mr.size;
        ai.memoryTypeIndex = findMemory(mr.memoryTypeBits, want, fallback);
        if (got) *got = c.memProps->memoryTypes[ai.memoryTypeIndex].propertyFlags;
        VkDeviceMemory m;
        VV_CHECK(vkAllocateMemory(c.dev, &ai, nullptr, &m));
        return m;
    }

    VkVideoEncodeRateControlInfoKHR rcInfo(VkVideoEncodeH265RateControlInfoKHR& h, VkVideoEncodeAV1RateControlInfoKHR& a) const {
        h = {VK_STRUCTURE_TYPE_VIDEO_ENCODE_H265_RATE_CONTROL_INFO_KHR};
        h.flags = VK_VIDEO_ENCODE_H265_RATE_CONTROL_REGULAR_GOP_BIT_KHR | VK_VIDEO_ENCODE_H265_RATE_CONTROL_REFERENCE_PATTERN_FLAT_BIT_KHR;
        h.gopFrameCount = d.gop;
        h.idrPeriod = d.gop;
        a = {VK_STRUCTURE_TYPE_VIDEO_ENCODE_AV1_RATE_CONTROL_INFO_KHR};
        a.flags = VK_VIDEO_ENCODE_AV1_RATE_CONTROL_REGULAR_GOP_BIT_KHR | VK_VIDEO_ENCODE_AV1_RATE_CONTROL_REFERENCE_PATTERN_FLAT_BIT_KHR;
        a.gopFrameCount = d.gop;
        a.keyFramePeriod = d.gop;
        VkVideoEncodeRateControlInfoKHR r{VK_STRUCTURE_TYPE_VIDEO_ENCODE_RATE_CONTROL_INFO_KHR};
        r.pNext = av1 ? static_cast<const void*>(&a) : static_cast<const void*>(&h);
        r.rateControlMode = VK_VIDEO_ENCODE_RATE_CONTROL_MODE_DISABLED_BIT_KHR;
        return r;
    }

    VkVideoEncoderImpl(const VideoContext& ctx, const VideoEncoderDesc& desc) : c(ctx), d(desc) {
        av1 = d.codec == VideoCodec::AV1;
        timing = getenv("S3_VV_TIMING") != nullptr;
        if (d.gop == 0) d.gop = 1;
        if (d.maxInFlight == 0) d.maxInFlight = 1;
        if (d.width % 2 || d.height % 2) { fprintf(stderr, "[vulkan-video] odd picture size\n"); return; }
        real = {d.width, d.height};
#define LOADI(field, name) f.field = (decltype(f.field))vkGetInstanceProcAddr(c.instance, name)
#define LOADD(field, name) f.field = (decltype(f.field))vkGetDeviceProcAddr(c.dev, name)
        LOADI(caps, "vkGetPhysicalDeviceVideoCapabilitiesKHR");
        LOADI(formats, "vkGetPhysicalDeviceVideoFormatPropertiesKHR");
        LOADI(quality, "vkGetPhysicalDeviceVideoEncodeQualityLevelPropertiesKHR");
        LOADD(createSession, "vkCreateVideoSessionKHR");
        LOADD(destroySession, "vkDestroyVideoSessionKHR");
        LOADD(sessionMemReq, "vkGetVideoSessionMemoryRequirementsKHR");
        LOADD(bindSessionMem, "vkBindVideoSessionMemoryKHR");
        LOADD(createParams, "vkCreateVideoSessionParametersKHR");
        LOADD(destroyParams, "vkDestroyVideoSessionParametersKHR");
        LOADD(getEncodedParams, "vkGetEncodedVideoSessionParametersKHR");
        LOADD(begin, "vkCmdBeginVideoCodingKHR");
        LOADD(end, "vkCmdEndVideoCodingKHR");
        LOADD(control, "vkCmdControlVideoCodingKHR");
        LOADD(encode, "vkCmdEncodeVideoKHR");
#undef LOADI
#undef LOADD
        if (!f.caps || !f.createSession || !f.encode) { fprintf(stderr, "[vulkan-video] entry points missing\n"); return; }

        // ---- profile and capabilities
        usage.videoContentHints = VK_VIDEO_ENCODE_CONTENT_RENDERED_BIT_KHR;
        usage.tuningMode = VK_VIDEO_ENCODE_TUNING_MODE_DEFAULT_KHR;   // S3_VV_TUNING=1..4: high quality, low latency, ultra low latency, lossless
        if (const char* t = getenv("S3_VV_TUNING")) usage.tuningMode = VkVideoEncodeTuningModeKHR(atoi(t));
        h265Profile.pNext = &usage;
        h265Profile.stdProfileIdc = STD_VIDEO_H265_PROFILE_IDC_MAIN;
        av1Profile.pNext = &usage;
        av1Profile.stdProfile = STD_VIDEO_AV1_PROFILE_MAIN;
        profile.pNext = av1 ? static_cast<const void*>(&av1Profile) : static_cast<const void*>(&h265Profile);
        profile.videoCodecOperation = av1 ? VK_VIDEO_CODEC_OPERATION_ENCODE_AV1_BIT_KHR : VK_VIDEO_CODEC_OPERATION_ENCODE_H265_BIT_KHR;
        profile.chromaSubsampling = VK_VIDEO_CHROMA_SUBSAMPLING_420_BIT_KHR;
        profile.lumaBitDepth = profile.chromaBitDepth = VK_VIDEO_COMPONENT_BIT_DEPTH_8_BIT_KHR;
        profileList.profileCount = 1;
        profileList.pProfiles = &profile;
        encCaps.pNext = av1 ? static_cast<void*>(&av1Caps) : static_cast<void*>(&h265Caps);
        caps.pNext = &encCaps;
        VkResult r = f.caps(c.phys, &profile, &caps);
        if (r != VK_SUCCESS) { fprintf(stderr, "[vulkan-video] %s Main 8-bit 4:2:0 not supported (%d)\n", av1 ? "AV1" : "H.265", int(r)); return; }
        quality = std::min(d.quality, encCaps.maxQualityLevels ? encCaps.maxQualityLevels - 1 : 0);
        if (!(encCaps.rateControlModes & VK_VIDEO_ENCODE_RATE_CONTROL_MODE_DISABLED_BIT_KHR)) { fprintf(stderr, "[vulkan-video] constant QP not supported\n"); return; }
        if (av1) {
            qp = std::clamp(d.qp, av1Caps.minQIndex, av1Caps.maxQIndex);
            if (!(av1Caps.singleReferenceNameMask & 1)) { fprintf(stderr, "[vulkan-video] AV1 LAST_FRAME reference not supported\n"); return; }
        } else {
            qp = uint32_t(std::clamp(int32_t(d.qp), h265Caps.minQp, h265Caps.maxQp));
            if (h265Caps.maxPPictureL0ReferenceCount < 1) { fprintf(stderr, "[vulkan-video] H.265 P pictures not supported\n"); return; }
        }
        VkExtent2D g = encCaps.encodeInputPictureGranularity;
        padded = {alignUp(real.width, std::max(g.width, av1 ? 1u : 8u)), alignUp(real.height, std::max(g.height, av1 ? 1u : 8u))};
        image = {alignUp(padded.width, caps.pictureAccessGranularity.width), alignUp(padded.height, caps.pictureAccessGranularity.height)};
        if (image.width > caps.maxCodedExtent.width || image.height > caps.maxCodedExtent.height || padded.width < caps.minCodedExtent.width ||
            padded.height < caps.minCodedExtent.height) {
            fprintf(stderr, "[vulkan-video] %ux%u outside the coded extent range\n", real.width, real.height);
            return;
        }
        if (!pickFormats()) return;
        if (getenv("S3_VV_CAPS")) printCaps();

        // ---- session
        VkVideoSessionCreateInfoKHR si{VK_STRUCTURE_TYPE_VIDEO_SESSION_CREATE_INFO_KHR};
        si.queueFamilyIndex = c.encodeFamily;
        si.pVideoProfile = &profile;
        si.pictureFormat = picFormat;
        si.maxCodedExtent = image;
        si.referencePictureFormat = picFormat;
        si.maxDpbSlots = 2;
        si.maxActiveReferencePictures = 1;
        si.pStdHeaderVersion = &caps.stdHeaderVersion;
        VV_CHECK(f.createSession(c.dev, &si, nullptr, &session));
        uint32_t n = 0;
        VV_CHECK(f.sessionMemReq(c.dev, session, &n, nullptr));
        std::vector<VkVideoSessionMemoryRequirementsKHR> req(n, {VK_STRUCTURE_TYPE_VIDEO_SESSION_MEMORY_REQUIREMENTS_KHR});
        VV_CHECK(f.sessionMemReq(c.dev, session, &n, req.data()));
        std::vector<VkBindVideoSessionMemoryInfoKHR> binds;
        for (auto& q : req) {
            VkDeviceMemory m = allocate(q.memoryRequirements, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0);
            sessionMem.push_back(m);
            VkBindVideoSessionMemoryInfoKHR b{VK_STRUCTURE_TYPE_BIND_VIDEO_SESSION_MEMORY_INFO_KHR};
            b.memoryBindIndex = q.memoryBindIndex;
            b.memory = m;
            b.memorySize = q.memoryRequirements.size;
            binds.push_back(b);
        }
        VV_CHECK(f.bindSessionMem(c.dev, session, uint32_t(binds.size()), binds.data()));

        if (!(av1 ? createParamsAV1() : createParamsH265())) return;
        createResources();
        ok = true;
    }

    bool pickFormats() {
        auto query = [&](VkImageUsageFlags u, VkImageUsageFlags* allowed, VkImageCreateFlags* flags, bool print) {
            VkPhysicalDeviceVideoFormatInfoKHR fi{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VIDEO_FORMAT_INFO_KHR};
            fi.pNext = &profileList;
            fi.imageUsage = u;
            uint32_t n = 0;
            if (f.formats(c.phys, &fi, &n, nullptr) != VK_SUCCESS) return false;
            std::vector<VkVideoFormatPropertiesKHR> props(n, {VK_STRUCTURE_TYPE_VIDEO_FORMAT_PROPERTIES_KHR});
            if (f.formats(c.phys, &fi, &n, props.data()) != VK_SUCCESS) return false;
            bool found = false;
            for (auto& p : props) {
                if (print)
                    fprintf(stderr, "[vulkan-video][caps] format query usage=0x%x: format %d tiling %d type %d createFlags 0x%x imageUsageFlags 0x%x (storage %s, transfer-dst %s)\n",
                            u, int(p.format), int(p.imageTiling), int(p.imageType), p.imageCreateFlags, p.imageUsageFlags,
                            (p.imageUsageFlags & VK_IMAGE_USAGE_STORAGE_BIT) ? "yes" : "no", (p.imageUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT) ? "yes" : "no");
                if (p.format == picFormat && p.imageTiling == VK_IMAGE_TILING_OPTIMAL && !found) {
                    *allowed = p.imageUsageFlags;
                    *flags = p.imageCreateFlags;
                    found = true;
                }
            }
            return found;
        };
        bool print = getenv("S3_VV_CAPS") != nullptr;
        VkImageUsageFlags srcAllowed = 0, dpbAllowed = 0;
        if (!query(VK_IMAGE_USAGE_VIDEO_ENCODE_SRC_BIT_KHR, &srcAllowed, &srcCreateFlags, print)) { fprintf(stderr, "[vulkan-video] NV12 not an encode source format\n"); return false; }
        if (!query(VK_IMAGE_USAGE_VIDEO_ENCODE_DPB_BIT_KHR, &dpbAllowed, &dpbCreateFlags, print)) { fprintf(stderr, "[vulkan-video] NV12 not an encode DPB format\n"); return false; }
        if (!(srcAllowed & VK_IMAGE_USAGE_TRANSFER_DST_BIT)) { fprintf(stderr, "[vulkan-video] the encode source cannot be a copy destination\n"); return false; }
        // The returned create flags are the ones the format allows; request none of them (the defaults suffice here).
        srcCreateFlags = dpbCreateFlags = 0;
        return true;
    }

    void printCaps() {
        fprintf(stderr, "[vulkan-video][caps] %s Main 8-bit 4:2:0: flags 0x%x (separate reference images %s) minCodedExtent %ux%u maxCodedExtent %ux%u pictureAccessGranularity %ux%u\n",
                av1 ? "AV1" : "H.265", caps.flags, (caps.flags & VK_VIDEO_CAPABILITY_SEPARATE_REFERENCE_IMAGES_BIT_KHR) ? "yes" : "no", caps.minCodedExtent.width,
                caps.minCodedExtent.height, caps.maxCodedExtent.width, caps.maxCodedExtent.height, caps.pictureAccessGranularity.width, caps.pictureAccessGranularity.height);
        fprintf(stderr, "[vulkan-video][caps]   maxDpbSlots %u maxActiveReferencePictures %u minBitstreamBufferOffsetAlignment %llu minBitstreamBufferSizeAlignment %llu std header %s %u\n",
                caps.maxDpbSlots, caps.maxActiveReferencePictures, (unsigned long long)caps.minBitstreamBufferOffsetAlignment,
                (unsigned long long)caps.minBitstreamBufferSizeAlignment, caps.stdHeaderVersion.extensionName, caps.stdHeaderVersion.specVersion);
        fprintf(stderr, "[vulkan-video][caps]   encode: flags 0x%x rateControlModes 0x%x maxRateControlLayers %u maxBitrate %llu maxQualityLevels %u encodeInputPictureGranularity %ux%u supportedEncodeFeedbackFlags 0x%x\n",
                encCaps.flags, encCaps.rateControlModes, encCaps.maxRateControlLayers, (unsigned long long)encCaps.maxBitrate, encCaps.maxQualityLevels,
                encCaps.encodeInputPictureGranularity.width, encCaps.encodeInputPictureGranularity.height, encCaps.supportedEncodeFeedbackFlags);
        if (av1)
            fprintf(stderr, "[vulkan-video][caps]   av1: flags 0x%x maxLevel %d codedPictureAlignment %ux%u maxTiles %ux%u superblockSizes 0x%x maxSingleReferenceCount %u singleReferenceNameMask 0x%x "
                            "maxUnidirectionalCompound %u maxBidirectionalCompound %u minQIndex %u maxQIndex %u prefers/requiresGopRemainingFrames %u/%u stdSyntaxFlags 0x%x\n",
                    av1Caps.flags, int(av1Caps.maxLevel), av1Caps.codedPictureAlignment.width, av1Caps.codedPictureAlignment.height, av1Caps.maxTiles.width, av1Caps.maxTiles.height,
                    av1Caps.superblockSizes, av1Caps.maxSingleReferenceCount, av1Caps.singleReferenceNameMask, av1Caps.maxUnidirectionalCompoundReferenceCount,
                    av1Caps.maxBidirectionalCompoundReferenceCount, av1Caps.minQIndex, av1Caps.maxQIndex, av1Caps.prefersGopRemainingFrames, av1Caps.requiresGopRemainingFrames,
                    av1Caps.stdSyntaxFlags);
        else
            fprintf(stderr, "[vulkan-video][caps]   h265: flags 0x%x maxLevelIdc %d maxSliceSegmentCount %u maxTiles %ux%u ctbSizes 0x%x transformBlockSizes 0x%x maxPPictureL0ReferenceCount %u "
                            "maxBPictureL0ReferenceCount %u maxL1ReferenceCount %u maxSubLayerCount %u minQp %d maxQp %d prefers/requiresGopRemainingFrames %u/%u stdSyntaxFlags 0x%x\n",
                    h265Caps.flags, int(h265Caps.maxLevelIdc), h265Caps.maxSliceSegmentCount, h265Caps.maxTiles.width, h265Caps.maxTiles.height, h265Caps.ctbSizes,
                    h265Caps.transformBlockSizes, h265Caps.maxPPictureL0ReferenceCount, h265Caps.maxBPictureL0ReferenceCount, h265Caps.maxL1ReferenceCount,
                    h265Caps.maxSubLayerCount, h265Caps.minQp, h265Caps.maxQp, h265Caps.prefersGopRemainingFrames, h265Caps.requiresGopRemainingFrames, h265Caps.stdSyntaxFlags);
        for (uint32_t q = 0; q < encCaps.maxQualityLevels; ++q) {
            VkPhysicalDeviceVideoEncodeQualityLevelInfoKHR qi{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VIDEO_ENCODE_QUALITY_LEVEL_INFO_KHR};
            qi.pVideoProfile = &profile;
            qi.qualityLevel = q;
            VkVideoEncodeH265QualityLevelPropertiesKHR hq{VK_STRUCTURE_TYPE_VIDEO_ENCODE_H265_QUALITY_LEVEL_PROPERTIES_KHR};
            VkVideoEncodeAV1QualityLevelPropertiesKHR aq{VK_STRUCTURE_TYPE_VIDEO_ENCODE_AV1_QUALITY_LEVEL_PROPERTIES_KHR};
            VkVideoEncodeQualityLevelPropertiesKHR qp{VK_STRUCTURE_TYPE_VIDEO_ENCODE_QUALITY_LEVEL_PROPERTIES_KHR};
            qp.pNext = av1 ? static_cast<void*>(&aq) : static_cast<void*>(&hq);
            if (f.quality && f.quality(c.phys, &qi, &qp) == VK_SUCCESS)
                fprintf(stderr, "[vulkan-video][caps]   quality level %u: preferredRateControlMode 0x%x preferredRateControlLayerCount %u\n", q, qp.preferredRateControlMode,
                        qp.preferredRateControlLayerCount);
        }
    }

    bool readHeader(const void* codecGetInfo) {
        VkVideoEncodeSessionParametersGetInfoKHR gi{VK_STRUCTURE_TYPE_VIDEO_ENCODE_SESSION_PARAMETERS_GET_INFO_KHR};
        gi.pNext = codecGetInfo;
        gi.videoSessionParameters = params;
        VkVideoEncodeH265SessionParametersFeedbackInfoKHR hfb{VK_STRUCTURE_TYPE_VIDEO_ENCODE_H265_SESSION_PARAMETERS_FEEDBACK_INFO_KHR};
        VkVideoEncodeSessionParametersFeedbackInfoKHR fb{VK_STRUCTURE_TYPE_VIDEO_ENCODE_SESSION_PARAMETERS_FEEDBACK_INFO_KHR};
        if (!av1) fb.pNext = &hfb;
        size_t size = 0;
        VV_CHECK(f.getEncodedParams(c.dev, &gi, &fb, &size, nullptr));
        header.resize(size);
        VV_CHECK(f.getEncodedParams(c.dev, &gi, &fb, &size, header.data()));
        header.resize(size);
        if (getenv("S3_VV_CAPS")) {
            fprintf(stderr, "[vulkan-video][caps]   encoded parameters: %zu bytes, overrides %u", size, fb.hasOverrides);
            if (!av1) fprintf(stderr, " (VPS %u SPS %u PPS %u)", hfb.hasStdVPSOverrides, hfb.hasStdSPSOverrides, hfb.hasStdPPSOverrides);
            fprintf(stderr, ", first bytes");
            for (size_t i = 0; i < std::min<size_t>(8, size); ++i) fprintf(stderr, " %02x", header[i]);
            fprintf(stderr, "\n");
        }
        return size > 0;
    }

    bool createParamsH265() {
        uint32_t ctb = (h265Caps.ctbSizes & VK_VIDEO_ENCODE_H265_CTB_SIZE_64_BIT_KHR) ? 64 : (h265Caps.ctbSizes & VK_VIDEO_ENCODE_H265_CTB_SIZE_32_BIT_KHR) ? 32 : 16;
        uint32_t minTb = (h265Caps.transformBlockSizes & VK_VIDEO_ENCODE_H265_TRANSFORM_BLOCK_SIZE_4_BIT_KHR) ? 4 : (h265Caps.transformBlockSizes & VK_VIDEO_ENCODE_H265_TRANSFORM_BLOCK_SIZE_8_BIT_KHR) ? 8 : 16;
        uint32_t maxTb = (h265Caps.transformBlockSizes & VK_VIDEO_ENCODE_H265_TRANSFORM_BLOCK_SIZE_32_BIT_KHR) ? 32 : (h265Caps.transformBlockSizes & VK_VIDEO_ENCODE_H265_TRANSFORM_BLOCK_SIZE_16_BIT_KHR) ? 16 : 8;
        saoEnabled = (h265Caps.stdSyntaxFlags & VK_VIDEO_ENCODE_H265_STD_SAMPLE_ADAPTIVE_OFFSET_ENABLED_FLAG_SET_BIT_KHR) != 0;
        StdVideoH265LevelIdc level = uint64_t(real.width) * real.height <= 2228224ull ? STD_VIDEO_H265_LEVEL_IDC_4_1 : STD_VIDEO_H265_LEVEL_IDC_5_1;

        StdVideoH265ProfileTierLevel ptl{};
        ptl.flags.general_progressive_source_flag = 1;
        ptl.flags.general_frame_only_constraint_flag = 1;
        ptl.general_profile_idc = STD_VIDEO_H265_PROFILE_IDC_MAIN;
        ptl.general_level_idc = level;
        StdVideoH265DecPicBufMgr dpbm{};
        dpbm.max_dec_pic_buffering_minus1[0] = 1;
        StdVideoH265HrdParameters hrd{};

        StdVideoH265VideoParameterSet vps{};
        vps.flags.vps_temporal_id_nesting_flag = 1;
        vps.flags.vps_sub_layer_ordering_info_present_flag = 1;
        vps.pDecPicBufMgr = &dpbm;
        vps.pHrdParameters = &hrd;
        vps.pProfileTierLevel = &ptl;

        StdVideoH265SequenceParameterSetVui vui{};
        vui.flags.video_signal_type_present_flag = 1;
        vui.flags.colour_description_present_flag = 1;
        vui.flags.chroma_loc_info_present_flag = 1;
        vui.flags.vui_timing_info_present_flag = 1;
        vui.video_format = 5;
        vui.colour_primaries = 1;
        vui.transfer_characteristics = 13;
        vui.matrix_coeffs = 1;
        vui.chroma_sample_loc_type_top_field = vui.chroma_sample_loc_type_bottom_field = 1;
        vui.vui_num_units_in_tick = 1;
        vui.vui_time_scale = d.fps;
        StdVideoH265ShortTermRefPicSet noStrps{};
        StdVideoH265LongTermRefPicsSps noLtr{};

        StdVideoH265SequenceParameterSet sps{};
        sps.flags.sps_temporal_id_nesting_flag = 1;
        sps.flags.sps_sub_layer_ordering_info_present_flag = 1;
        sps.flags.sample_adaptive_offset_enabled_flag = saoEnabled;
        sps.flags.vui_parameters_present_flag = 1;
        sps.flags.conformance_window_flag = padded.width != real.width || padded.height != real.height;
        sps.chroma_format_idc = STD_VIDEO_H265_CHROMA_FORMAT_IDC_420;
        sps.pic_width_in_luma_samples = padded.width;
        sps.pic_height_in_luma_samples = padded.height;
        sps.log2_max_pic_order_cnt_lsb_minus4 = 4;
        sps.log2_min_luma_coding_block_size_minus3 = 0;
        sps.log2_diff_max_min_luma_coding_block_size = uint8_t(bitLength(ctb) - 1 - 3);
        sps.log2_min_luma_transform_block_size_minus2 = uint8_t(bitLength(minTb) - 1 - 2);
        sps.log2_diff_max_min_luma_transform_block_size = uint8_t(bitLength(maxTb) - bitLength(minTb));
        sps.max_transform_hierarchy_depth_inter = sps.max_transform_hierarchy_depth_intra = uint8_t(bitLength(ctb) - bitLength(minTb));
        sps.conf_win_right_offset = (padded.width - real.width) / 2;
        sps.conf_win_bottom_offset = (padded.height - real.height) / 2;
        sps.pProfileTierLevel = &ptl;
        sps.pDecPicBufMgr = &dpbm;
        sps.pShortTermRefPicSet = &noStrps;
        sps.pLongTermRefPicsSps = &noLtr;
        sps.pSequenceParameterSetVui = &vui;

        StdVideoH265PictureParameterSet pps{};
        pps.flags.pps_loop_filter_across_slices_enabled_flag = 1;
        pps.init_qp_minus26 = 0;

        VkVideoEncodeH265SessionParametersAddInfoKHR add{VK_STRUCTURE_TYPE_VIDEO_ENCODE_H265_SESSION_PARAMETERS_ADD_INFO_KHR};
        add.stdVPSCount = 1;
        add.pStdVPSs = &vps;
        add.stdSPSCount = 1;
        add.pStdSPSs = &sps;
        add.stdPPSCount = 1;
        add.pStdPPSs = &pps;
        VkVideoEncodeH265SessionParametersCreateInfoKHR hci{VK_STRUCTURE_TYPE_VIDEO_ENCODE_H265_SESSION_PARAMETERS_CREATE_INFO_KHR};
        hci.maxStdVPSCount = hci.maxStdSPSCount = hci.maxStdPPSCount = 1;
        hci.pParametersAddInfo = &add;
        VkVideoEncodeQualityLevelInfoKHR qli{VK_STRUCTURE_TYPE_VIDEO_ENCODE_QUALITY_LEVEL_INFO_KHR};
        qli.pNext = &hci;
        qli.qualityLevel = quality;
        VkVideoSessionParametersCreateInfoKHR ci{VK_STRUCTURE_TYPE_VIDEO_SESSION_PARAMETERS_CREATE_INFO_KHR};
        ci.pNext = &qli;
        ci.videoSession = session;
        VV_CHECK(f.createParams(c.dev, &ci, nullptr, &params));

        VkVideoEncodeH265SessionParametersGetInfoKHR hgi{VK_STRUCTURE_TYPE_VIDEO_ENCODE_H265_SESSION_PARAMETERS_GET_INFO_KHR};
        hgi.writeStdVPS = hgi.writeStdSPS = hgi.writeStdPPS = VK_TRUE;
        return readHeader(&hgi);
    }

    bool createParamsAV1() {
        StdVideoAV1ColorConfig cc{};
        cc.flags.color_description_present_flag = 1;
        cc.flags.color_range = 0;
        cc.BitDepth = 8;
        cc.subsampling_x = cc.subsampling_y = 1;
        cc.color_primaries = STD_VIDEO_AV1_COLOR_PRIMARIES_BT_709;
        cc.transfer_characteristics = STD_VIDEO_AV1_TRANSFER_CHARACTERISTICS_SRGB;
        cc.matrix_coefficients = STD_VIDEO_AV1_MATRIX_COEFFICIENTS_BT_709;
        cc.chroma_sample_position = STD_VIDEO_AV1_CHROMA_SAMPLE_POSITION_UNKNOWN;
        StdVideoAV1SequenceHeader seq{};
        seq.flags.enable_order_hint = 1;
        seq.flags.use_128x128_superblock = 0;
        seq.seq_profile = STD_VIDEO_AV1_PROFILE_MAIN;
        seq.frame_width_bits_minus_1 = uint8_t(bitLength(real.width - 1) - 1);
        seq.frame_height_bits_minus_1 = uint8_t(bitLength(real.height - 1) - 1);
        seq.max_frame_width_minus_1 = uint16_t(real.width - 1);
        seq.max_frame_height_minus_1 = uint16_t(real.height - 1);
        seq.order_hint_bits_minus_1 = 7;
        seq.seq_force_integer_mv = 2;            // SELECT_INTEGER_MV
        seq.seq_force_screen_content_tools = 0;  // content is rendered imagery, not screen content
        seq.pColorConfig = &cc;
        StdVideoEncodeAV1DecoderModelInfo dm{};
        StdVideoEncodeAV1OperatingPointInfo op{};
        op.seq_level_idx = uint64_t(real.width) * real.height <= 2228224ull ? STD_VIDEO_AV1_LEVEL_4_1 : STD_VIDEO_AV1_LEVEL_5_1;
        VkVideoEncodeAV1SessionParametersCreateInfoKHR aci{VK_STRUCTURE_TYPE_VIDEO_ENCODE_AV1_SESSION_PARAMETERS_CREATE_INFO_KHR};
        aci.pStdSequenceHeader = &seq;
        aci.pStdDecoderModelInfo = &dm;
        aci.stdOperatingPointCount = 1;
        aci.pStdOperatingPoints = &op;
        VkVideoEncodeQualityLevelInfoKHR qli{VK_STRUCTURE_TYPE_VIDEO_ENCODE_QUALITY_LEVEL_INFO_KHR};
        qli.pNext = &aci;
        qli.qualityLevel = quality;
        VkVideoSessionParametersCreateInfoKHR ci{VK_STRUCTURE_TYPE_VIDEO_SESSION_PARAMETERS_CREATE_INFO_KHR};
        ci.pNext = &qli;
        ci.videoSession = session;
        VV_CHECK(f.createParams(c.dev, &ci, nullptr, &params));
        return readHeader(nullptr);
    }

    VkImage makeImage(VkImageUsageFlags usageFlags, uint32_t layers, VkImageCreateFlags flags, VkDeviceMemory* mem) {
        VkImageCreateInfo ii{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ii.pNext = &profileList;
        ii.flags = flags;
        ii.imageType = VK_IMAGE_TYPE_2D;
        ii.format = picFormat;
        ii.extent = {image.width, image.height, 1};
        ii.mipLevels = 1;
        ii.arrayLayers = layers;
        ii.samples = VK_SAMPLE_COUNT_1_BIT;
        ii.tiling = VK_IMAGE_TILING_OPTIMAL;
        ii.usage = usageFlags;
        ii.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        ii.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        VkImage img;
        VV_CHECK(vkCreateImage(c.dev, &ii, nullptr, &img));
        VkMemoryRequirements mr;
        vkGetImageMemoryRequirements(c.dev, img, &mr);
        *mem = allocate(mr, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0);
        VV_CHECK(vkBindImageMemory(c.dev, img, *mem, 0));
        return img;
    }
    VkImageView makeView(VkImage img, uint32_t layers, VkImageUsageFlags viewUsage) {
        VkImageViewUsageCreateInfo vu{VK_STRUCTURE_TYPE_IMAGE_VIEW_USAGE_CREATE_INFO};
        vu.usage = viewUsage;
        VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vi.pNext = &vu;
        vi.image = img;
        vi.viewType = layers > 1 ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D;
        vi.format = picFormat;
        vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, layers};
        VkImageView v;
        VV_CHECK(vkCreateImageView(c.dev, &vi, nullptr, &v));
        return v;
    }

    void createResources() {
        dpb = makeImage(VK_IMAGE_USAGE_VIDEO_ENCODE_DPB_BIT_KHR, 2, dpbCreateFlags, &dpbMem);
        dpbView = makeView(dpb, 2, VK_IMAGE_USAGE_VIDEO_ENCODE_DPB_BIT_KHR);

        VkCommandPoolCreateInfo cpi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        cpi.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        cpi.queueFamilyIndex = c.encodeFamily;
        VV_CHECK(vkCreateCommandPool(c.dev, &cpi, nullptr, &pool));

        // Worst case for one frame: the uncompressed picture plus headroom, aligned as the profile requires.
        bsSize = VkDeviceSize(image.width) * image.height * 3 / 2 + (1u << 20);
        if (caps.minBitstreamBufferSizeAlignment) bsSize = (bsSize + caps.minBitstreamBufferSizeAlignment - 1) / caps.minBitstreamBufferSizeAlignment * caps.minBitstreamBufferSizeAlignment;
        slots.resize(d.maxInFlight);
        for (auto& s : slots) {
            s.src = makeImage(VK_IMAGE_USAGE_VIDEO_ENCODE_SRC_BIT_KHR | VK_IMAGE_USAGE_TRANSFER_DST_BIT, 1, srcCreateFlags, &s.srcMem);
            s.srcView = makeView(s.src, 1, VK_IMAGE_USAGE_VIDEO_ENCODE_SRC_BIT_KHR);
            VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
            bi.pNext = &profileList;
            bi.size = bsSize;
            bi.usage = VK_BUFFER_USAGE_VIDEO_ENCODE_DST_BIT_KHR;
            VV_CHECK(vkCreateBuffer(c.dev, &bi, nullptr, &s.bs));
            VkMemoryRequirements mr;
            vkGetBufferMemoryRequirements(c.dev, s.bs, &mr);
            VkMemoryPropertyFlags got = 0;
            s.bsMem = allocate(mr, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT,
                               VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, &got);
            VV_CHECK(vkBindBufferMemory(c.dev, s.bs, s.bsMem, 0));
            void* p;
            VV_CHECK(vkMapMemory(c.dev, s.bsMem, 0, VK_WHOLE_SIZE, 0, &p));
            s.bsMap = static_cast<const uint8_t*>(p);
            VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
            ai.commandPool = pool;
            ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
            ai.commandBufferCount = 1;
            VV_CHECK(vkAllocateCommandBuffers(c.dev, &ai, &s.cmd));
        }

        VkQueryPoolVideoEncodeFeedbackCreateInfoKHR fci{VK_STRUCTURE_TYPE_QUERY_POOL_VIDEO_ENCODE_FEEDBACK_CREATE_INFO_KHR};
        fci.pNext = &profile;
        fci.encodeFeedbackFlags = VK_VIDEO_ENCODE_FEEDBACK_BITSTREAM_BUFFER_OFFSET_BIT_KHR | VK_VIDEO_ENCODE_FEEDBACK_BITSTREAM_BYTES_WRITTEN_BIT_KHR;
        VkQueryPoolCreateInfo qpi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
        qpi.pNext = &fci;
        qpi.queryType = VK_QUERY_TYPE_VIDEO_ENCODE_FEEDBACK_KHR;
        qpi.queryCount = d.maxInFlight;
        VV_CHECK(vkCreateQueryPool(c.dev, &qpi, nullptr, &feedback));
        if (timing) {
            VkQueryPoolCreateInfo tpi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
            tpi.queryType = VK_QUERY_TYPE_TIMESTAMP;
            tpi.queryCount = 3 * d.maxInFlight;
            VV_CHECK(vkCreateQueryPool(c.dev, &tpi, nullptr, &timestamps));
            VkPhysicalDeviceProperties pp;
            vkGetPhysicalDeviceProperties(c.phys, &pp);
            tsPeriodNs = pp.limits.timestampPeriod;
        }

        VkSemaphoreTypeCreateInfo sti{VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO};
        sti.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
        VkSemaphoreCreateInfo sci{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        sci.pNext = &sti;
        VV_CHECK(vkCreateSemaphore(c.dev, &sci, nullptr, &done));
    }

    ~VkVideoEncoderImpl() override {
        if (done) {
            VkSemaphoreWaitInfo wi{VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO};
            wi.semaphoreCount = 1;
            wi.pSemaphores = &done;
            wi.pValues = &submitted;
            vkWaitSemaphores(c.dev, &wi, UINT64_MAX);
        }
        if (timing && timedFrames)
            fprintf(stderr, "[vulkan-video] encode queue, %llu frames: copy %.3f ms, encode %.3f ms (means)\n", (unsigned long long)timedFrames, copyMsSum / timedFrames,
                    encodeMsSum / timedFrames);
        for (auto& s : slots) {
            vkDestroyImageView(c.dev, s.srcView, nullptr);
            vkDestroyImage(c.dev, s.src, nullptr);
            vkFreeMemory(c.dev, s.srcMem, nullptr);
            vkDestroyBuffer(c.dev, s.bs, nullptr);
            vkFreeMemory(c.dev, s.bsMem, nullptr);
        }
        if (pool) vkDestroyCommandPool(c.dev, pool, nullptr);
        if (feedback) vkDestroyQueryPool(c.dev, feedback, nullptr);
        if (timestamps) vkDestroyQueryPool(c.dev, timestamps, nullptr);
        if (done) vkDestroySemaphore(c.dev, done, nullptr);
        if (dpbView) vkDestroyImageView(c.dev, dpbView, nullptr);
        if (dpb) vkDestroyImage(c.dev, dpb, nullptr);
        if (dpbMem) vkFreeMemory(c.dev, dpbMem, nullptr);
        if (params) f.destroyParams(c.dev, params, nullptr);
        if (session) f.destroySession(c.dev, session, nullptr);
        for (auto m : sessionMem) vkFreeMemory(c.dev, m, nullptr);
    }

    static void imageBarrier(VkCommandBuffer cmd, VkImage img, uint32_t layers, VkImageLayout from, VkImageLayout to, VkPipelineStageFlags2 ss, VkAccessFlags2 sa,
                             VkPipelineStageFlags2 ds, VkAccessFlags2 da) {
        VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        b.srcStageMask = ss;
        b.srcAccessMask = sa;
        b.dstStageMask = ds;
        b.dstAccessMask = da;
        b.oldLayout = from;
        b.newLayout = to;
        b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        b.image = img;
        b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, layers};
        VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        di.imageMemoryBarrierCount = 1;
        di.pImageMemoryBarriers = &b;
        vkCmdPipelineBarrier2(cmd, &di);
    }

    bool encode(Buffer* src, uint32_t pitch, SubmitSerial ready) override {
        if (!ok || !src || pitch % 256 || pitch < real.width) return false;
        uint64_t n;
        {
            std::unique_lock<std::mutex> lk(mu);
            cv.wait(lk, [&] { return submitted - received < d.maxInFlight; });
            n = submitted;
        }
        Slot& s = slots[n % d.maxInFlight];
        const uint32_t inGop = uint32_t(n % d.gop);
        const bool key = inGop == 0;
        const uint32_t setupSlot = inGop % 2, refSlot = (inGop + 1) % 2;
        s.key = key;
        VkCommandBuffer cmd = s.cmd;
        VV_CHECK(vkResetCommandBuffer(cmd, 0));
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        VV_CHECK(vkBeginCommandBuffer(cmd, &bi));
        const uint32_t q = uint32_t(n % d.maxInFlight);
        vkCmdResetQueryPool(cmd, feedback, q, 1);
        if (timestamps) {
            vkCmdResetQueryPool(cmd, timestamps, 3 * q, 3);
            vkCmdWriteTimestamp2(cmd, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, timestamps, 3 * q);
        }

        // ---- NV12 buffer -> source picture (rows and columns past the picture replicate the last row / column)
        imageBarrier(cmd, s.src, 1, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_VIDEO_ENCODE_BIT_KHR, 0, VK_PIPELINE_STAGE_2_COPY_BIT,
                     VK_ACCESS_2_TRANSFER_WRITE_BIT);
        // The DPB: initialised once; afterwards the previous frame's reconstruction (written by the previous submission's
        // encode) must be visible to this encode's reference read, and the slot being overwritten must be done being read.
        imageBarrier(cmd, dpb, 2, dpbInitialized ? VK_IMAGE_LAYOUT_VIDEO_ENCODE_DPB_KHR : VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_VIDEO_ENCODE_DPB_KHR,
                     VK_PIPELINE_STAGE_2_VIDEO_ENCODE_BIT_KHR, VK_ACCESS_2_VIDEO_ENCODE_WRITE_BIT_KHR, VK_PIPELINE_STAGE_2_VIDEO_ENCODE_BIT_KHR,
                     VK_ACCESS_2_VIDEO_ENCODE_READ_BIT_KHR | VK_ACCESS_2_VIDEO_ENCODE_WRITE_BIT_KHR);
        dpbInitialized = true;
        std::vector<VkBufferImageCopy> regions;
        const VkDeviceSize chromaBase = VkDeviceSize(pitch) * real.height;
        auto plane = [&](VkImageAspectFlags aspect, VkDeviceSize base, uint32_t rowTexels, uint32_t w, uint32_t h, uint32_t pw, uint32_t ph, uint32_t texelBytes) {
            VkBufferImageCopy r{};
            r.bufferOffset = base;
            r.bufferRowLength = rowTexels;
            r.imageSubresource = {aspect, 0, 0, 1};
            r.imageExtent = {w, h, 1};
            regions.push_back(r);
            for (uint32_t y = h; y < ph; ++y) {   // replicate the last row
                VkBufferImageCopy e = r;
                e.bufferOffset = base + VkDeviceSize(h - 1) * rowTexels * texelBytes;
                e.imageOffset = {0, int32_t(y), 0};
                e.imageExtent = {w, 1, 1};
                regions.push_back(e);
            }
            for (uint32_t x = w; x < pw; ++x) {   // replicate the last column (rows below the picture included)
                VkBufferImageCopy e = r;
                e.bufferOffset = base + VkDeviceSize(w - 1) * texelBytes;
                e.imageOffset = {int32_t(x), 0, 0};
                e.imageExtent = {1, h, 1};
                regions.push_back(e);
            }
        };
        plane(VK_IMAGE_ASPECT_PLANE_0_BIT, 0, pitch, real.width, real.height, padded.width, padded.height, 1);
        plane(VK_IMAGE_ASPECT_PLANE_1_BIT, chromaBase, pitch / 2, real.width / 2, real.height / 2, padded.width / 2, padded.height / 2, 2);
        vkCmdCopyBufferToImage(cmd, c.nativeBuffer(src), s.src, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, uint32_t(regions.size()), regions.data());
        imageBarrier(cmd, s.src, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_VIDEO_ENCODE_SRC_KHR, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                     VK_PIPELINE_STAGE_2_VIDEO_ENCODE_BIT_KHR, VK_ACCESS_2_VIDEO_ENCODE_READ_BIT_KHR);
        if (timestamps) vkCmdWriteTimestamp2(cmd, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, timestamps, 3 * q + 1);

        // ---- picture resources
        VkVideoPictureResourceInfoKHR srcRes{VK_STRUCTURE_TYPE_VIDEO_PICTURE_RESOURCE_INFO_KHR};
        srcRes.codedExtent = real;
        srcRes.imageViewBinding = s.srcView;
        VkVideoPictureResourceInfoKHR setupRes{VK_STRUCTURE_TYPE_VIDEO_PICTURE_RESOURCE_INFO_KHR};
        setupRes.codedExtent = real;
        setupRes.baseArrayLayer = setupSlot;
        setupRes.imageViewBinding = dpbView;
        VkVideoPictureResourceInfoKHR refRes = setupRes;
        refRes.baseArrayLayer = refSlot;

        // ---- codec picture info
        VkVideoEncodeH265DpbSlotInfoKHR hSetupDpb{VK_STRUCTURE_TYPE_VIDEO_ENCODE_H265_DPB_SLOT_INFO_KHR}, hRefDpb{VK_STRUCTURE_TYPE_VIDEO_ENCODE_H265_DPB_SLOT_INFO_KHR};
        VkVideoEncodeAV1DpbSlotInfoKHR aSetupDpb{VK_STRUCTURE_TYPE_VIDEO_ENCODE_AV1_DPB_SLOT_INFO_KHR}, aRefDpb{VK_STRUCTURE_TYPE_VIDEO_ENCODE_AV1_DPB_SLOT_INFO_KHR};
        // H.265
        StdVideoEncodeH265SliceSegmentHeader sh{};
        VkVideoEncodeH265NaluSliceSegmentInfoKHR slice{VK_STRUCTURE_TYPE_VIDEO_ENCODE_H265_NALU_SLICE_SEGMENT_INFO_KHR};
        StdVideoEncodeH265ReferenceListsInfo lists{};
        StdVideoH265ShortTermRefPicSet rps{};
        StdVideoEncodeH265LongTermRefPics ltr{};
        StdVideoEncodeH265PictureInfo hpic{};
        VkVideoEncodeH265PictureInfoKHR hInfo{VK_STRUCTURE_TYPE_VIDEO_ENCODE_H265_PICTURE_INFO_KHR};
        // AV1
        StdVideoAV1Quantization quant{};
        StdVideoAV1LoopFilter lf{};
        StdVideoAV1CDEF cdef{};
        StdVideoAV1LoopRestoration lr{};
        StdVideoAV1GlobalMotion gm{};
        StdVideoEncodeAV1PictureInfo apic{};
        VkVideoEncodeAV1PictureInfoKHR aInfo{VK_STRUCTURE_TYPE_VIDEO_ENCODE_AV1_PICTURE_INFO_KHR};
        const void* picInfo;
        if (!av1) {
            sh.flags.first_slice_segment_in_pic_flag = 1;
            sh.flags.slice_sao_luma_flag = sh.flags.slice_sao_chroma_flag = saoEnabled;
            sh.flags.collocated_from_l0_flag = 1;
            sh.slice_type = key ? STD_VIDEO_H265_SLICE_TYPE_I : STD_VIDEO_H265_SLICE_TYPE_P;
            sh.MaxNumMergeCand = 5;
            sh.slice_qp_delta = int8_t(int32_t(qp) - 26);
            slice.constantQp = int32_t(qp);
            slice.pStdSliceSegmentHeader = &sh;
            lists.num_ref_idx_l0_active_minus1 = 0;
            for (int i = 0; i < STD_VIDEO_H265_MAX_NUM_LIST_REF; ++i) lists.RefPicList0[i] = lists.RefPicList1[i] = STD_VIDEO_H265_NO_REFERENCE_PICTURE;
            if (!key) {
                lists.RefPicList0[0] = uint8_t(refSlot);
                rps.num_negative_pics = 1;
                rps.delta_poc_s0_minus1[0] = 0;
                rps.used_by_curr_pic_s0_flag = 1;
            }
            hpic.flags.is_reference = 1;
            hpic.flags.IrapPicFlag = key;
            hpic.flags.pic_output_flag = 1;
            hpic.pic_type = key ? STD_VIDEO_H265_PICTURE_TYPE_IDR : STD_VIDEO_H265_PICTURE_TYPE_P;
            hpic.PicOrderCntVal = int32_t(inGop);
            hpic.pRefLists = &lists;
            hpic.pShortTermRefPicSet = &rps;
            hpic.pLongTermRefPics = &ltr;
            hInfo.naluSliceSegmentEntryCount = 1;
            hInfo.pNaluSliceSegmentEntries = &slice;
            hInfo.pStdPictureInfo = &hpic;
            picInfo = &hInfo;
            h265RefInfo[setupSlot] = {};
            h265RefInfo[setupSlot].pic_type = hpic.pic_type;
            h265RefInfo[setupSlot].PicOrderCntVal = hpic.PicOrderCntVal;
            hSetupDpb.pStdReferenceInfo = &h265RefInfo[setupSlot];
            hRefDpb.pStdReferenceInfo = &h265RefInfo[refSlot];
        } else {
            // The 8 AV1 reference frame slots: a key frame refreshes all; P frame k (within the GOP) refreshes slot k % 2
            // and predicts from slot (k - 1) % 2. DPB slot index == AV1 reference frame slot index for 0 and 1.
            const uint8_t orderHint = uint8_t(inGop & 0xFF);
            quant.base_q_idx = uint8_t(qp);
            lf.update_mode_delta = 1;
            static const int8_t refDeltas[STD_VIDEO_AV1_TOTAL_REFS_PER_FRAME] = {1, 0, 0, 0, -1, 0, -1, -1};
            memcpy(lf.loop_filter_ref_deltas, refDeltas, sizeof refDeltas);
            for (int p = 0; p < 3; ++p) {
                lr.FrameRestorationType[p] = STD_VIDEO_AV1_FRAME_RESTORATION_TYPE_NONE;
                lr.LoopRestorationSize[p] = 1;
            }
            apic.flags.error_resilient_mode = key;
            apic.flags.show_frame = 1;
            apic.flags.showable_frame = !key;
            apic.frame_type = key ? STD_VIDEO_AV1_FRAME_TYPE_KEY : STD_VIDEO_AV1_FRAME_TYPE_INTER;
            apic.current_frame_id = setupSlot;
            apic.order_hint = orderHint;
            apic.primary_ref_frame = key ? STD_VIDEO_AV1_PRIMARY_REF_NONE : 0;
            apic.refresh_frame_flags = key ? 0xFF : uint8_t(1u << setupSlot);
            apic.render_width_minus_1 = uint16_t(real.width - 1);
            apic.render_height_minus_1 = uint16_t(real.height - 1);
            apic.interpolation_filter = STD_VIDEO_AV1_INTERPOLATION_FILTER_EIGHTTAP;
            apic.TxMode = STD_VIDEO_AV1_TX_MODE_SELECT;
            for (int i = 0; i < int(STD_VIDEO_AV1_NUM_REF_FRAMES); ++i) apic.ref_order_hint[i] = vbiOrderHint[i];
            for (int i = 0; i < int(STD_VIDEO_AV1_REFS_PER_FRAME); ++i) apic.ref_frame_idx[i] = key ? 0 : int8_t(refSlot);
            apic.pTileInfo = nullptr;   // implementation-chosen tiling
            apic.pQuantization = &quant;
            apic.pSegmentation = nullptr;   // segmentation not used (and not supported on the L4: validation requires NULL)
            apic.pLoopFilter = &lf;
            apic.pCDEF = &cdef;
            apic.pLoopRestoration = &lr;
            apic.pGlobalMotion = &gm;
            apic.pExtensionHeader = &av1Ext;
            aInfo.predictionMode = key ? VK_VIDEO_ENCODE_AV1_PREDICTION_MODE_INTRA_ONLY_KHR : VK_VIDEO_ENCODE_AV1_PREDICTION_MODE_SINGLE_REFERENCE_KHR;
            aInfo.rateControlGroup = key ? VK_VIDEO_ENCODE_AV1_RATE_CONTROL_GROUP_INTRA_KHR : VK_VIDEO_ENCODE_AV1_RATE_CONTROL_GROUP_PREDICTIVE_KHR;
            aInfo.constantQIndex = qp;
            aInfo.pStdPictureInfo = &apic;
            for (int i = 0; i < VK_MAX_VIDEO_AV1_REFERENCES_PER_FRAME_KHR; ++i) aInfo.referenceNameSlotIndices[i] = -1;
            if (!key) aInfo.referenceNameSlotIndices[0] = int32_t(refSlot);   // LAST_FRAME
            picInfo = &aInfo;
            av1RefInfo[setupSlot] = {};
            av1RefInfo[setupSlot].RefFrameId = setupSlot;
            av1RefInfo[setupSlot].frame_type = apic.frame_type;
            av1RefInfo[setupSlot].OrderHint = orderHint;
            av1RefInfo[setupSlot].pExtensionHeader = &av1Ext;
            aSetupDpb.pStdReferenceInfo = &av1RefInfo[setupSlot];
            aRefDpb.pStdReferenceInfo = &av1RefInfo[refSlot];
            for (int i = 0; i < int(STD_VIDEO_AV1_NUM_REF_FRAMES); ++i)
                if (apic.refresh_frame_flags & (1u << i)) vbiOrderHint[i] = orderHint;
        }

        // ---- reference slots: the reference (P only), then the setup picture (slot -1 in BeginCoding: being activated)
        VkVideoReferenceSlotInfoKHR setup{VK_STRUCTURE_TYPE_VIDEO_REFERENCE_SLOT_INFO_KHR};
        setup.pNext = av1 ? static_cast<const void*>(&aSetupDpb) : static_cast<const void*>(&hSetupDpb);
        setup.slotIndex = int32_t(setupSlot);
        setup.pPictureResource = &setupRes;
        VkVideoReferenceSlotInfoKHR ref{VK_STRUCTURE_TYPE_VIDEO_REFERENCE_SLOT_INFO_KHR};
        ref.pNext = av1 ? static_cast<const void*>(&aRefDpb) : static_cast<const void*>(&hRefDpb);
        ref.slotIndex = int32_t(refSlot);
        ref.pPictureResource = &refRes;
        VkVideoReferenceSlotInfoKHR beginSlots[2];
        uint32_t nBegin = 0;
        if (!key) { beginSlots[nBegin] = ref; beginSlots[nBegin].pNext = nullptr; ++nBegin; }
        beginSlots[nBegin] = setup;
        beginSlots[nBegin].pNext = nullptr;
        beginSlots[nBegin].slotIndex = -1;
        ++nBegin;

        VkVideoEncodeH265RateControlInfoKHR hrc, hrc2;
        VkVideoEncodeAV1RateControlInfoKHR arc, arc2;
        VkVideoEncodeRateControlInfoKHR rcBegin = rcInfo(hrc, arc), rcControl = rcInfo(hrc2, arc2);
        VkVideoBeginCodingInfoKHR begin{VK_STRUCTURE_TYPE_VIDEO_BEGIN_CODING_INFO_KHR};
        begin.pNext = rcActive ? &rcBegin : nullptr;
        begin.videoSession = session;
        begin.videoSessionParameters = params;
        begin.referenceSlotCount = nBegin;
        begin.pReferenceSlots = beginSlots;
        f.begin(cmd, &begin);
        if (!rcActive) {
            VkVideoEncodeQualityLevelInfoKHR qli{VK_STRUCTURE_TYPE_VIDEO_ENCODE_QUALITY_LEVEL_INFO_KHR};
            qli.pNext = &rcControl;
            qli.qualityLevel = quality;
            VkVideoCodingControlInfoKHR ctl{VK_STRUCTURE_TYPE_VIDEO_CODING_CONTROL_INFO_KHR};
            ctl.pNext = &qli;
            ctl.flags = VK_VIDEO_CODING_CONTROL_RESET_BIT_KHR | VK_VIDEO_CODING_CONTROL_ENCODE_RATE_CONTROL_BIT_KHR | VK_VIDEO_CODING_CONTROL_ENCODE_QUALITY_LEVEL_BIT_KHR;
            f.control(cmd, &ctl);
            rcActive = true;
        }
        VkVideoEncodeInfoKHR ei{VK_STRUCTURE_TYPE_VIDEO_ENCODE_INFO_KHR};
        ei.pNext = picInfo;
        ei.dstBuffer = s.bs;
        ei.dstBufferOffset = 0;
        ei.dstBufferRange = bsSize;
        ei.srcPictureResource = srcRes;
        ei.pSetupReferenceSlot = &setup;
        ei.referenceSlotCount = key ? 0 : 1;
        ei.pReferenceSlots = key ? nullptr : &ref;
        vkCmdBeginQuery(cmd, feedback, q, 0);
        f.encode(cmd, &ei);
        vkCmdEndQuery(cmd, feedback, q);
        VkVideoEndCodingInfoKHR endInfo{VK_STRUCTURE_TYPE_VIDEO_END_CODING_INFO_KHR};
        f.end(cmd, &endInfo);
        if (timestamps) vkCmdWriteTimestamp2(cmd, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, timestamps, 3 * q + 2);

        // The bitstream is read by the host after the completion wait.
        VkBufferMemoryBarrier2 hb{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2};
        hb.srcStageMask = VK_PIPELINE_STAGE_2_VIDEO_ENCODE_BIT_KHR;
        hb.srcAccessMask = VK_ACCESS_2_VIDEO_ENCODE_WRITE_BIT_KHR;
        hb.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT;
        hb.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
        hb.srcQueueFamilyIndex = hb.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        hb.buffer = s.bs;
        hb.size = VK_WHOLE_SIZE;
        VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        di.bufferMemoryBarrierCount = 1;
        di.pBufferMemoryBarriers = &hb;
        vkCmdPipelineBarrier2(cmd, &di);
        VV_CHECK(vkEndCommandBuffer(cmd));

        VkSemaphoreSubmitInfo wait{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
        wait.semaphore = c.timeline;
        wait.value = ready;
        wait.stageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
        VkSemaphoreSubmitInfo signal{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
        signal.semaphore = done;
        signal.value = n + 1;
        signal.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        VkCommandBufferSubmitInfo cbi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
        cbi.commandBuffer = cmd;
        VkSubmitInfo2 si{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
        si.waitSemaphoreInfoCount = ready ? 1 : 0;
        si.pWaitSemaphoreInfos = &wait;
        si.commandBufferInfoCount = 1;
        si.pCommandBufferInfos = &cbi;
        si.signalSemaphoreInfoCount = 1;
        si.pSignalSemaphoreInfos = &signal;
        {
            std::lock_guard<std::mutex> qlk(*c.queueMutex);   // encoders of one device share its encode queue
            VV_CHECK(vkQueueSubmit2(c.encodeQueue, 1, &si, VK_NULL_HANDLE));
        }
        {
            std::lock_guard<std::mutex> lk(mu);
            submitted = n + 1;
        }
        cv.notify_all();
        return true;
    }

    bool receive(std::vector<uint8_t>& out) override {
        uint64_t n;
        {
            std::lock_guard<std::mutex> lk(mu);
            if (received == submitted) return false;
            n = received;
        }
        uint64_t value = n + 1;
        VkSemaphoreWaitInfo wi{VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO};
        wi.semaphoreCount = 1;
        wi.pSemaphores = &done;
        wi.pValues = &value;
        VV_CHECK(vkWaitSemaphores(c.dev, &wi, UINT64_MAX));
        const uint32_t q = uint32_t(n % d.maxInFlight);
        Slot& s = slots[q];
        struct { uint32_t offset, bytes; int32_t status; } fb{};
        VkResult r = vkGetQueryPoolResults(c.dev, feedback, q, 1, sizeof fb, &fb, sizeof fb, VK_QUERY_RESULT_WITH_STATUS_BIT_KHR);
        bool good = r == VK_SUCCESS && fb.status == VK_QUERY_RESULT_STATUS_COMPLETE_KHR && VkDeviceSize(fb.offset) + fb.bytes <= bsSize;
        if (!good) fprintf(stderr, "[vulkan-video] frame %llu: feedback result %d status %d offset %u bytes %u\n", (unsigned long long)n, int(r), fb.status, fb.offset, fb.bytes);
        out.clear();
        if (good) {
            if (av1) { out.push_back(0x12); out.push_back(0x00); }   // temporal delimiter OBU (has_size_field, size 0)
            if (s.key) out.insert(out.end(), header.begin(), header.end());
            out.insert(out.end(), s.bsMap + fb.offset, s.bsMap + fb.offset + fb.bytes);
        }
        if (timestamps) {
            uint64_t t[3] = {};
            if (vkGetQueryPoolResults(c.dev, timestamps, 3 * q, 3, sizeof t, t, 8, VK_QUERY_RESULT_64_BIT) == VK_SUCCESS) {
                const uint64_t mask = 0xFFFFFFFFull;   // 32 valid bits on the encode queue
                copyMsSum += double((t[1] - t[0]) & mask) * tsPeriodNs * 1e-6;
                encodeMsSum += double((t[2] - t[1]) & mask) * tsPeriodNs * 1e-6;
                timedFrames++;
            }
        }
        {
            std::lock_guard<std::mutex> lk(mu);
            received = n + 1;
        }
        cv.notify_all();
        return good;
    }
};

} // namespace

VideoEncoder* createVideoEncoder(const VideoContext& c, const VideoEncoderDesc& d) {
    auto* e = new VkVideoEncoderImpl(c, d);
    if (!e->ok) {
        delete e;
        return nullptr;
    }
    return e;
}

} // namespace rhi::vkx
