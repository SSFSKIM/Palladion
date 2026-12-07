// Palladion S3 spike — NVENC through CUDA (see nvenc.h).
#include "nvenc.h"

#include <ffnvcodec/dynlink_loader.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <thread>

namespace enc {

#define CU(x) ([&]() { CUresult _r = (x); if (_r != CUDA_SUCCESS) { const char* s = nullptr; if (cu->cuGetErrorName) cu->cuGetErrorName(_r, &s); fprintf(stderr, "[cuda] %s failed: %d %s\n", #x, int(_r), s ? s : ""); return false; } return true; }())
#define NV(x) ([&]() { NVENCSTATUS _r = (x); if (_r != NV_ENC_SUCCESS) { fprintf(stderr, "[nvenc] %s failed: %d %s\n", #x, int(_r), (fl.nvEncGetLastErrorString && enc) ? fl.nvEncGetLastErrorString(enc) : ""); return false; } return true; }())

struct Nvenc::Impl {
    CudaFunctions* cu = nullptr;
    NvencFunctions* nv = nullptr;
    NV_ENCODE_API_FUNCTION_LIST fl{NV_ENCODE_API_FUNCTION_LIST_VER};
    CUdevice device = 0;
    CUcontext ctx = nullptr;
    CUstream stream = nullptr;
    void* enc = nullptr;
    CUexternalSemaphore sem = nullptr;
    std::vector<CUexternalMemory> extMems;
    std::vector<void*> registered;
    std::vector<NV_ENC_INPUT_PTR> hostInputs;
    NvencConfig cfg;
    NV_ENC_BUFFER_FORMAT fmt = NV_ENC_BUFFER_FORMAT_NV12;
    std::vector<NV_ENC_OUTPUT_PTR> bitstreams;
    std::vector<NV_ENC_INPUT_PTR> mapped;   // per slot, registered input mapped for that slot's frame
    std::string desc;
    bool encode(NV_ENC_INPUT_PTR in, uint32_t pitch, uint32_t slot, uint64_t frame);
};

// Teardown in dependency order: NVENC resources, the session, the imported Vulkan objects, the context. Leaving the
// context to process exit hangs the exit (observed: CUDA's exit handlers with imported Vulkan memory still mapped).
Nvenc::~Nvenc() {
    if (!p_) return;
    Impl& I = *p_;
    auto* cu = I.cu;
    auto& fl = I.fl;
    void*& enc = I.enc;
    if (cu && I.ctx) cu->cuCtxPushCurrent(I.ctx);
    if (enc) {
        for (auto m : I.mapped) if (m) fl.nvEncUnmapInputResource(enc, m);
        for (auto r : I.registered) fl.nvEncUnregisterResource(enc, r);
        for (auto b : I.hostInputs) fl.nvEncDestroyInputBuffer(enc, b);
        for (auto b : I.bitstreams) fl.nvEncDestroyBitstreamBuffer(enc, b);
        fl.nvEncDestroyEncoder(enc);
    }
    if (cu) {
        if (I.stream) cu->cuStreamSynchronize(I.stream);
        if (I.sem) cu->cuDestroyExternalSemaphore(I.sem);
        for (auto m : I.extMems) cu->cuDestroyExternalMemory(m);
        if (I.stream) cu->cuStreamDestroy(I.stream);
        if (I.ctx) cu->cuCtxDestroy(I.ctx);
    }
    if (I.nv) nvenc_free_functions(&I.nv);
    if (I.cu) cuda_free_functions(&I.cu);
    delete p_;
}

bool Nvenc::open(const uint8_t uuid[16], const NvencConfig& cfg) {
    p_ = new Impl;
    Impl& I = *p_;
    I.cfg = cfg;
    auto*& cu = I.cu;
    auto& fl = I.fl;
    void*& enc = I.enc;
    if (cuda_load_functions(&I.cu, nullptr) < 0 || nvenc_load_functions(&I.nv, nullptr) < 0) { fprintf(stderr, "[nvenc] cannot load libcuda / libnvidia-encode\n"); return false; }
    if (!CU(cu->cuInit(0))) return false;
    int n = 0;
    if (!CU(cu->cuDeviceGetCount(&n))) return false;
    bool found = false;
    for (int i = 0; i < n && !found; ++i) {
        CUdevice d;
        CUuuid u;
        if (!CU(cu->cuDeviceGet(&d, i))) return false;
        if (!CU(cu->cuDeviceGetUuid(&u, d))) return false;
        if (!memcmp(u.bytes, uuid, 16)) { I.device = d; found = true; }
    }
    if (!found) { fprintf(stderr, "[nvenc] no CUDA device has the Vulkan device's UUID\n"); return false; }
    if (!CU(cu->cuCtxCreate(&I.ctx, CU_CTX_SCHED_BLOCKING_SYNC, I.device))) return false;
    if (!CU(cu->cuStreamCreate(&I.stream, CU_STREAM_NON_BLOCKING))) return false;
    uint32_t maxVer = 0;
    I.nv->NvEncodeAPIGetMaxSupportedVersion(&maxVer);
    if (I.nv->NvEncodeAPICreateInstance(&fl) != NV_ENC_SUCCESS) { fprintf(stderr, "[nvenc] NvEncodeAPICreateInstance failed\n"); return false; }

    NV_ENC_OPEN_ENCODE_SESSION_EX_PARAMS op{NV_ENC_OPEN_ENCODE_SESSION_EX_PARAMS_VER};
    op.device = I.ctx;
    op.deviceType = NV_ENC_DEVICE_TYPE_CUDA;
    op.apiVersion = NVENCAPI_VERSION;
    if (!NV(fl.nvEncOpenEncodeSessionEx(&op, &enc))) return false;

    const GUID codec = cfg.codec == rhi::VideoCodec::HEVC ? NV_ENC_CODEC_HEVC_GUID : NV_ENC_CODEC_AV1_GUID;
    const GUID presets[7] = {NV_ENC_PRESET_P1_GUID, NV_ENC_PRESET_P2_GUID, NV_ENC_PRESET_P3_GUID, NV_ENC_PRESET_P4_GUID, NV_ENC_PRESET_P5_GUID, NV_ENC_PRESET_P6_GUID, NV_ENC_PRESET_P7_GUID};
    const GUID preset = presets[std::min(std::max(cfg.preset, 1u), 7u) - 1];
    const NV_ENC_TUNING_INFO tuning = NV_ENC_TUNING_INFO_HIGH_QUALITY;
    NV_ENC_CAPS_PARAM cp{NV_ENC_CAPS_PARAM_VER};
    cp.capsToQuery = NV_ENC_CAPS_NUM_ENCODER_ENGINES;
    int engines = 0;
    fl.nvEncGetEncodeCaps(enc, codec, &cp, &engines);
    this->engines = uint32_t(engines);

    NV_ENC_PRESET_CONFIG pc{};
    pc.version = NV_ENC_PRESET_CONFIG_VER;
    pc.presetCfg.version = NV_ENC_CONFIG_VER;
    if (!NV(fl.nvEncGetEncodePresetConfigEx(enc, codec, preset, tuning, &pc))) return false;
    NV_ENC_CONFIG& c = pc.presetCfg;
    c.gopLength = cfg.gop;
    c.frameIntervalP = 1;   // I and P only, like the Vulkan Video encoder
    c.rcParams.rateControlMode = NV_ENC_PARAMS_RC_CONSTQP;
    c.rcParams.constQP = {cfg.qp, cfg.qp, cfg.qp};
    c.rcParams.enableLookahead = 0;
    if (cfg.codec == rhi::VideoCodec::HEVC) {
        auto& h = c.encodeCodecConfig.hevcConfig;
        h.idrPeriod = cfg.gop;
        h.repeatSPSPPS = 1;
        h.chromaFormatIDC = 1;
        h.inputBitDepth = h.outputBitDepth = NV_ENC_BIT_DEPTH_8;
        auto& v = h.hevcVUIParameters;
        v.videoSignalTypePresentFlag = 1;
        v.videoFormat = NV_ENC_VUI_VIDEO_FORMAT_UNSPECIFIED;
        v.videoFullRangeFlag = 0;
        v.colourDescriptionPresentFlag = 1;
        v.colourPrimaries = NV_ENC_VUI_COLOR_PRIMARIES_BT709;
        v.transferCharacteristics = NV_ENC_VUI_TRANSFER_CHARACTERISTIC_SRGB;
        v.colourMatrix = NV_ENC_VUI_MATRIX_COEFFS_BT709;
    } else {
        auto& a = c.encodeCodecConfig.av1Config;
        a.idrPeriod = cfg.gop;
        a.repeatSeqHdr = 1;
        a.chromaFormatIDC = 1;
        a.inputBitDepth = a.outputBitDepth = NV_ENC_BIT_DEPTH_8;
        a.colorPrimaries = NV_ENC_VUI_COLOR_PRIMARIES_BT709;
        a.transferCharacteristics = NV_ENC_VUI_TRANSFER_CHARACTERISTIC_SRGB;
        a.matrixCoefficients = NV_ENC_VUI_MATRIX_COEFFS_BT709;
        a.colorRange = 0;
    }
    NV_ENC_INITIALIZE_PARAMS ip{NV_ENC_INITIALIZE_PARAMS_VER};
    ip.encodeGUID = codec;
    ip.presetGUID = preset;
    ip.tuningInfo = tuning;
    ip.encodeWidth = ip.maxEncodeWidth = ip.darWidth = cfg.width;
    ip.encodeHeight = ip.maxEncodeHeight = ip.darHeight = cfg.height;
    ip.frameRateNum = cfg.fps;
    ip.frameRateDen = 1;
    ip.enablePTD = 1;
    ip.splitEncodeMode = cfg.split;
    ip.encodeConfig = &c;
    if (!NV(fl.nvEncInitializeEncoder(enc, &ip))) return false;
    I.fmt = cfg.format == InputFormat::NV12 ? NV_ENC_BUFFER_FORMAT_NV12 : NV_ENC_BUFFER_FORMAT_ABGR;
    for (uint32_t i = 0; i < cfg.slots; ++i) {
        NV_ENC_CREATE_BITSTREAM_BUFFER b{NV_ENC_CREATE_BITSTREAM_BUFFER_VER};
        if (!NV(fl.nvEncCreateBitstreamBuffer(enc, &b))) return false;
        I.bitstreams.push_back(b.bitstreamBuffer);
    }
    I.mapped.assign(cfg.slots, nullptr);
    // The input stream: NVENC's input processing (and so the encode) is ordered after our semaphore wait.
    if (cfg.ioStream && !NV(fl.nvEncSetIOCudaStreams(enc, (NV_ENC_CUSTREAM_PTR)&I.stream, (NV_ENC_CUSTREAM_PTR)&I.stream))) return false;
    char buf[256];
    snprintf(buf, sizeof buf, "NVENC API %u.%u (driver max %u.%u), %s P%u HQ const-QP %u, gop %u, %s input, split mode %u, %d engine(s)", NVENCAPI_MAJOR_VERSION, NVENCAPI_MINOR_VERSION,
             maxVer >> 4, maxVer & 15, cfg.codec == rhi::VideoCodec::HEVC ? "HEVC" : "AV1", cfg.preset, cfg.qp, cfg.gop, cfg.format == InputFormat::NV12 ? "NV12" : "ABGR", cfg.split, engines);
    I.desc = buf;
    return true;
}

std::string Nvenc::describe() const { return p_ ? p_->desc : ""; }

void Nvenc::bindThread() {
    auto* cu = p_->cu;
    CUcontext dummy; CU(cu->cuCtxPushCurrent(p_->ctx)); (void)dummy;
}

bool Nvenc::importBuffer(const rhi::ExportedMemory& m, uint64_t* devicePtr) {
    auto* cu = p_->cu;
    CUDA_EXTERNAL_MEMORY_HANDLE_DESC hd{};
    hd.type = CU_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD;
    hd.handle.fd = m.fd;
    hd.size = m.size;
    hd.flags = m.dedicated ? 0x1 /* CUDA_EXTERNAL_MEMORY_DEDICATED (cuda.h) */ : 0;
    CUexternalMemory em;
    if (!CU(cu->cuImportExternalMemory(&em, &hd))) return false;
    p_->extMems.push_back(em);
    CUDA_EXTERNAL_MEMORY_BUFFER_DESC bd{};
    bd.offset = 0;
    bd.size = m.size;
    CUdeviceptr ptr;
    if (!CU(cu->cuExternalMemoryGetMappedBuffer(&ptr, em, &bd))) return false;
    *devicePtr = ptr;
    return true;
}

bool Nvenc::importTimeline(int fd) {
    auto* cu = p_->cu;
    CUDA_EXTERNAL_SEMAPHORE_HANDLE_DESC hd{};
    hd.type = CU_EXTERNAL_SEMAPHORE_HANDLE_TYPE_TIMELINE_SEMAPHORE_FD;
    hd.handle.fd = fd;
    return CU(cu->cuImportExternalSemaphore(&p_->sem, &hd));
}

void* Nvenc::registerDevicePtr(uint64_t ptr, uint32_t pitch) {
    auto& fl = p_->fl;
    void*& enc = p_->enc;
    NV_ENC_REGISTER_RESOURCE r{NV_ENC_REGISTER_RESOURCE_VER};
    r.resourceType = NV_ENC_INPUT_RESOURCE_TYPE_CUDADEVICEPTR;
    r.resourceToRegister = reinterpret_cast<void*>(ptr);
    r.width = p_->cfg.width;
    r.height = p_->cfg.height;
    r.pitch = pitch;
    r.bufferFormat = p_->fmt;
    r.bufferUsage = NV_ENC_INPUT_IMAGE;
    if (!NV(fl.nvEncRegisterResource(enc, &r))) return nullptr;
    p_->registered.push_back(r.registeredResource);
    return r.registeredResource;
}

void* Nvenc::createHostInput() {
    auto& fl = p_->fl;
    void*& enc = p_->enc;
    NV_ENC_CREATE_INPUT_BUFFER b{NV_ENC_CREATE_INPUT_BUFFER_VER};
    b.width = p_->cfg.width;
    b.height = p_->cfg.height;
    b.bufferFmt = p_->fmt;
    if (!NV(fl.nvEncCreateInputBuffer(enc, &b))) return nullptr;
    p_->hostInputs.push_back(b.inputBuffer);
    return b.inputBuffer;
}

bool Nvenc::fillHostInput(void* input, const uint8_t* src, uint32_t srcPitch) {
    auto& fl = p_->fl;
    void*& enc = p_->enc;
    NV_ENC_LOCK_INPUT_BUFFER l{NV_ENC_LOCK_INPUT_BUFFER_VER};
    l.inputBuffer = input;
    if (!NV(fl.nvEncLockInputBuffer(enc, &l))) return false;
    const uint32_t W = p_->cfg.width, H = p_->cfg.height;
    uint8_t* dst = static_cast<uint8_t*>(l.bufferDataPtr);
    if (p_->fmt == NV_ENC_BUFFER_FORMAT_ABGR) {
        for (uint32_t y = 0; y < H; ++y) memcpy(dst + size_t(y) * l.pitch, src + size_t(y) * srcPitch, size_t(W) * 4);
    } else {   // NV12: the chroma plane follows the luma plane at height * pitch in both
        for (uint32_t y = 0; y < H + H / 2; ++y) memcpy(dst + size_t(y) * l.pitch, src + size_t(y) * srcPitch, W);
    }
    return NV(fl.nvEncUnlockInputBuffer(enc, input));
}

bool Nvenc::Impl::encode(NV_ENC_INPUT_PTR in, uint32_t pitch, uint32_t slot, uint64_t frame) {
    Impl& I = *this;
    NV_ENC_PIC_PARAMS pp{NV_ENC_PIC_PARAMS_VER};
    pp.inputBuffer = in;
    pp.bufferFmt = I.fmt;
    pp.inputWidth = I.cfg.width;
    pp.inputHeight = I.cfg.height;
    pp.inputPitch = pitch;
    pp.outputBitstream = I.bitstreams[slot];
    pp.pictureStruct = NV_ENC_PIC_STRUCT_FRAME;
    pp.inputTimeStamp = frame;
    return NV(fl.nvEncEncodePicture(enc, &pp));
}

bool Nvenc::encodeRegistered(void* registered, uint32_t pitch, uint64_t waitValue, uint32_t slot, uint64_t frame) {
    Impl& I = *p_;
    auto* cu = I.cu;
    auto& fl = I.fl;
    void*& enc = I.enc;
    if (waitValue) {
        CUDA_EXTERNAL_SEMAPHORE_WAIT_PARAMS wp{};
        wp.params.fence.value = waitValue;
        if (!CU(cu->cuWaitExternalSemaphoresAsync(&I.sem, &wp, 1, I.cfg.ioStream ? I.stream : nullptr))) return false;
    }
    NV_ENC_MAP_INPUT_RESOURCE m{NV_ENC_MAP_INPUT_RESOURCE_VER};
    m.registeredResource = registered;
    if (!NV(fl.nvEncMapInputResource(enc, &m))) return false;
    I.mapped[slot] = m.mappedResource;
    return I.encode(m.mappedResource, pitch, slot, frame);
}

bool Nvenc::encodeHost(void* input, uint32_t slot, uint64_t frame) {
    return p_->encode(static_cast<NV_ENC_INPUT_PTR>(input), 0, slot, frame);
}

bool Nvenc::receive(uint32_t slot, std::vector<uint8_t>& out, bool* keyFrame) {
    Impl& I = *p_;
    auto& fl = I.fl;
    void*& enc = I.enc;
    NV_ENC_LOCK_BITSTREAM lb{NV_ENC_LOCK_BITSTREAM_VER};
    lb.outputBitstream = I.bitstreams[slot];
    lb.doNotWait = 0;
    if (!NV(fl.nvEncLockBitstream(enc, &lb))) return false;
    const uint8_t* b = static_cast<const uint8_t*>(lb.bitstreamBufferPtr);
    out.insert(out.end(), b, b + lb.bitstreamSizeInBytes);
    if (keyFrame) *keyFrame = lb.pictureType == NV_ENC_PIC_TYPE_IDR || lb.pictureType == NV_ENC_PIC_TYPE_I;
    if (!NV(fl.nvEncUnlockBitstream(enc, I.bitstreams[slot]))) return false;
    if (I.mapped[slot]) {
        if (!NV(fl.nvEncUnmapInputResource(enc, I.mapped[slot]))) return false;
        I.mapped[slot] = nullptr;
    }
    return true;
}

bool Nvenc::finish() {
    Impl& I = *p_;
    auto& fl = I.fl;
    void*& enc = I.enc;
    NV_ENC_PIC_PARAMS pp{NV_ENC_PIC_PARAMS_VER};
    pp.encodePicFlags = NV_ENC_PIC_FLAG_EOS;
    return NV(fl.nvEncEncodePicture(enc, &pp));
}

// ---------------------------------------------------------------------------------------------------------
// NVML, loaded at run time (the subset of nvml.h this uses)
// ---------------------------------------------------------------------------------------------------------
struct GpuMonitor::Impl {
    void* lib = nullptr;
    void* dev = nullptr;
    std::thread th;
    std::atomic<bool> run{false};
    double tx = 0, rx = 0, encU = 0, gpuU = 0;
    uint32_t n = 0;
    int (*getPcie)(void*, int, unsigned*) = nullptr;
    int (*getEnc)(void*, unsigned*, unsigned*) = nullptr;
    int (*getUtil)(void*, unsigned*) = nullptr;   // nvmlUtilization_t {gpu, memory}
};

bool GpuMonitor::start(uint32_t periodMs) {
    p_ = new Impl;
    p_->lib = dlopen("libnvidia-ml.so.1", RTLD_NOW);
    if (!p_->lib) return false;
    auto init = (int (*)())dlsym(p_->lib, "nvmlInit_v2");
    auto byIndex = (int (*)(unsigned, void**))dlsym(p_->lib, "nvmlDeviceGetHandleByIndex_v2");
    p_->getPcie = (int (*)(void*, int, unsigned*))dlsym(p_->lib, "nvmlDeviceGetPcieThroughput");
    p_->getEnc = (int (*)(void*, unsigned*, unsigned*))dlsym(p_->lib, "nvmlDeviceGetEncoderUtilization");
    p_->getUtil = (int (*)(void*, unsigned*))dlsym(p_->lib, "nvmlDeviceGetUtilizationRates");
    if (!init || !byIndex || !p_->getPcie || init() != 0 || byIndex(0, &p_->dev) != 0) return false;
    p_->run = true;
    p_->th = std::thread([this, periodMs] {
        while (p_->run) {
            unsigned tx = 0, rx = 0, eu = 0, sp = 0, u[2] = {0, 0};
            p_->getPcie(p_->dev, 0 /*TX*/, &tx);   // each call samples over 20 ms (nvml.h), KB/s
            p_->getPcie(p_->dev, 1 /*RX*/, &rx);
            if (p_->getEnc) p_->getEnc(p_->dev, &eu, &sp);
            if (p_->getUtil) p_->getUtil(p_->dev, u);
            p_->tx += tx; p_->rx += rx; p_->encU += eu; p_->gpuU += u[0]; p_->n++;
            std::this_thread::sleep_for(std::chrono::milliseconds(periodMs));
        }
    });
    return true;
}

void GpuMonitor::stop() {
    if (!p_ || !p_->run) return;
    p_->run = false;
    p_->th.join();
    if (p_->n) {
        pcieTxMBps = p_->tx / p_->n / 1024.0;
        pcieRxMBps = p_->rx / p_->n / 1024.0;
        encoderUtil = p_->encU / p_->n;
        gpuUtil = p_->gpuU / p_->n;
    }
    samples = p_->n;
}

} // namespace enc
