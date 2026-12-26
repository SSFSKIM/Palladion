// The hardware sink on Vulkan: NVENC through CUDA, fed zero-copy from exported Vulkan buffers (C1 FD12; S3 F5b). CUDA
// and NVENC are loaded at run time through FFmpeg's nv-codec-headers (the pinned n13.0.19.1: NVENC API 13.0, which a
// newer driver accepts). On Linux NVENC runs in synchronous mode: a bitstream is collected with a blocking lock, in
// encode order. The hand-off contract is in palladion/media/sink.h.
#include "convert.h"
#include "output.h"
#include "palladion/media/sink.h"
#include "quantizer.h"

#include <ffnvcodec/dynlink_loader.h>

#include <algorithm>
#include <chrono>
#include <cstring>

#include <unistd.h>

namespace palladion::media {

using namespace palladion::rhi;

namespace {

// What the GPU writes: the renderer's pictures have 8 bits whatever the video's samples have.
VideoFormat eightBits(VideoFormat f) {
    f.bits = 8;
    return f;
}

class NvencSink final : public FrameSink {
public:
    NvencSink(Device& dev, const HardwareSinkOptions& o)
        : dev_(dev), o_(o), pitch_((o.format.width + 255) / 256 * 256), convert_(dev, eightBits(o.format), pitch_, videoTags(o.format).chromaLocation == 0) {
        if (!convert_.ok()) {
            fail(convert_.error);
            return;
        }
        if (!open()) return;
        out_ = BitstreamOutput::open(o, &error_);
    }
    ~NvencSink() override {
        if (!finished_) finish();
        close();
    }

    bool ok() const { return error_.empty(); }
    const VideoFormat& format() const override { return o_.format; }

    bool record(CommandEncoder& enc, Texture& src) override {
        if (!ok() || finished_) return false;
        if (std::string why = checkFinalTarget(src, o_.format); !why.empty()) return fail(why);
        Slot& s = slots_[next_ % slots_.size()];
        // The encoder returns this buffer's previous frame and lets go of it before the renderer writes it again
        // (the control takes it back early, while its encode is still to come).
        if (s.encoding && o_.fault != SinkFault::TakeBackBeforeRelease && !receive(s)) return false;
        if (s.handedOff) {
            dev_.settle(s.handedOff);  // a take-back orders only; a returned bitstream means it has completed
            enc.takeBack(s.buffer);
            s.handedOff = 0;
        }
        if (!convert_.recordBuffer(enc, src, s.group)) return fail("the encoder refused the conversion pass");
        enc.handOff(s.buffer);
        open_ = {&s, next_++, 0};
        // NVENC reads the buffer, and the bitstream is collected, before this frame's writes are submitted.
        if (o_.fault == SinkFault::DropEncoderWait && !o_.controlKept && !(encode(open_, false) && receive(s)))
            return false;
        return true;
    }

    void submitted(SubmitSerial serial) override {
        if (!open_.slot) return;
        convert_.submitted();
        Pending f = open_;
        open_ = {};
        f.serial = serial;
        f.slot->handedOff = serial;
        if (o_.fault == SinkFault::DropEncoderWait && o_.controlKept) {
            // The control's structure with the rule kept: read and collected at once, but behind the timeline wait.
            if (encode(f, true)) receive(*f.slot);
            return;
        }
        switch (o_.fault) {
            case SinkFault::DropEncoderWait:
                break;  // encoded at record()
            case SinkFault::TakeBackBeforeRelease:  // its twin too: only where the next frame is written differs
                if (deferred_.slot) {
                    dev_.settle(serial);  // the encoder's read of the previous frame comes after this frame's writes
                    if (encode(deferred_, true)) receive(*deferred_.slot);
                }
                deferred_ = f;
                break;
            default:
                // CUDA waits on the exported timeline for this serial before NVENC reads: no CPU waits.
                encode(f, true);
        }
    }

    bool finish() override {
        if (finished_) return ok();
        finished_ = true;
        if (deferred_.slot && encode(deferred_, true)) receive(*deferred_.slot);
        deferred_ = {};
        for (size_t i = 0; i < slots_.size(); ++i) {  // oldest first
            Slot& s = slots_[(next_ + i) % slots_.size()];
            if (s.encoding) receive(s);
        }
        if (enc_) {
            push();
            NV_ENC_PIC_PARAMS eos{NV_ENC_PIC_PARAMS_VER};
            eos.encodePicFlags = NV_ENC_PIC_FLAG_EOS;
            nv("nvEncEncodePicture (end of stream)", fl_.nvEncEncodePicture(enc_, &eos));
            pop();
        }
        if (out_ && !out_->close()) fail(out_->diagnostics());
        const auto closed = std::chrono::steady_clock::now();
        if (ok() && stats_.frames != next_)
            fail("the encoder returned " + std::to_string(stats_.frames) + " of " + std::to_string(next_) + " frames");
        // NVENC and CUDA let go of every buffer (whatever is still queued after a failure completes or is abandoned
        // with them) before the buffers go back to the renderer.
        closeEncoder();
        CommandEncoder* enc = nullptr;
        for (Slot& s : slots_)
            if (s.handedOff) {
                dev_.settle(s.handedOff);
                if (!enc) enc = dev_.beginCommands();
                enc->takeBack(s.buffer);
                s.handedOff = 0;
            }
        if (enc) dev_.settle(dev_.submit(enc));
        stats_.afterFileNs = uint64_t(std::chrono::nanoseconds(std::chrono::steady_clock::now() - closed).count());
        return ok();
    }

    SinkStats stats() const override { return stats_; }
    std::string error() const override { return error_; }

private:
    struct Slot {
        Buffer* buffer = nullptr;  // kBufExport | kBufStorage: NV12 rows pitch_ bytes apart
        BindGroup* group = nullptr;
        CUexternalMemory memory = nullptr;
        CUdeviceptr ptr = 0;
        NV_ENC_REGISTERED_PTR registered = nullptr;
        NV_ENC_OUTPUT_PTR bitstream = nullptr;
        NV_ENC_INPUT_PTR mapped = nullptr;
        bool encoding = false;       // a frame queued in NVENC, its bitstream not yet collected
        SubmitSerial handedOff = 0;  // the submission that handed it off, until taken back
        SubmitSerial encodedFrom = 0;  // the submission that wrote the frame queued (0: read before its submit)
    };
    struct Pending {
        Slot* slot = nullptr;
        uint64_t frame = 0;
        SubmitSerial serial = 0;
    };

    bool fail(const std::string& why) {
        if (error_.empty()) error_ = why;
        return false;
    }
    bool cu(const char* what, CUresult r) {
        if (r == CUDA_SUCCESS) return true;
        const char* name = nullptr;
        if (cu_ && cu_->cuGetErrorName) cu_->cuGetErrorName(r, &name);
        return fail(std::string(what) + " failed: " + std::to_string(int(r)) + (name ? std::string(" ") + name : ""));
    }
    bool nv(const char* what, NVENCSTATUS r) {
        if (r == NV_ENC_SUCCESS) return true;
        const char* last = enc_ && fl_.nvEncGetLastErrorString ? fl_.nvEncGetLastErrorString(enc_) : nullptr;
        return fail(std::string(what) + " failed: " + std::to_string(int(r)) + (last ? std::string(" ") + last : ""));
    }
    void push() {
        if (cu_ && ctx_) cu_->cuCtxPushCurrent(ctx_);
    }
    void pop() {
        CUcontext c;
        if (cu_ && ctx_) cu_->cuCtxPopCurrent(&c);
    }

    bool open() {
        const Caps& caps = dev_.caps();
        if (!caps.externalMemory) return fail("this device exports no memory (Caps::externalMemory)");
        if (cuda_load_functions(&cu_, nullptr) < 0 || nvenc_load_functions(&nvf_, nullptr) < 0)
            return fail("cannot load libcuda.so.1 or libnvidia-encode.so.1 (the NVIDIA driver)");
        if (!cu("cuInit", cu_->cuInit(0))) return false;
        int n = 0;
        if (!cu("cuDeviceGetCount", cu_->cuDeviceGetCount(&n))) return false;
        bool found = false;
        CUdevice device = 0;
        for (int i = 0; i < n && !found; ++i) {
            CUuuid u;
            if (!cu("cuDeviceGet", cu_->cuDeviceGet(&device, i)) || !cu("cuDeviceGetUuid", cu_->cuDeviceGetUuid(&u, device)))
                return false;
            found = std::memcmp(u.bytes, caps.deviceUuid, 16) == 0;
        }
        if (!found) return fail("no CUDA device has the Vulkan device's UUID");
        if (!cu("cuCtxCreate", cu_->cuCtxCreate(&ctx_, CU_CTX_SCHED_BLOCKING_SYNC, device))) return false;
        bool ok = openSession();
        pop();  // cuCtxCreate made it current on this thread; every call pushes it
        return ok;
    }

    bool openSession() {
        if (!cu("cuStreamCreate", cu_->cuStreamCreate(&stream_, CU_STREAM_NON_BLOCKING))) return false;
        if (nvf_->NvEncodeAPICreateInstance(&fl_) != NV_ENC_SUCCESS) return fail("NvEncodeAPICreateInstance failed");
        NV_ENC_OPEN_ENCODE_SESSION_EX_PARAMS op{NV_ENC_OPEN_ENCODE_SESSION_EX_PARAMS_VER};
        op.device = ctx_;
        op.deviceType = NV_ENC_DEVICE_TYPE_CUDA;
        op.apiVersion = NVENCAPI_VERSION;
        if (!nv("nvEncOpenEncodeSessionEx", fl_.nvEncOpenEncodeSessionEx(&op, &enc_))) return false;
        const VideoFormat& f = o_.format;
        const GUID codec = NV_ENC_CODEC_HEVC_GUID, preset = NV_ENC_PRESET_P1_GUID;
        const NV_ENC_TUNING_INFO tuning = NV_ENC_TUNING_INFO_HIGH_QUALITY;
        NV_ENC_PRESET_CONFIG pc{};
        pc.version = NV_ENC_PRESET_CONFIG_VER;
        pc.presetCfg.version = NV_ENC_CONFIG_VER;
        if (!nv("nvEncGetEncodePresetConfigEx", fl_.nvEncGetEncodePresetConfigEx(enc_, codec, preset, tuning, &pc)))
            return false;
        const uint32_t gop = o_.keyframeInterval ? o_.keyframeInterval : std::max(1u, 2 * f.rate.num / f.rate.den);
        NV_ENC_CONFIG& c = pc.presetCfg;
        // A video of 10 bits: NVENC reads the NV12 and codes each sample as four times its value.
        const bool ten = f.bits == 10;
        c.profileGUID = ten ? NV_ENC_HEVC_PROFILE_MAIN10_GUID : NV_ENC_HEVC_PROFILE_MAIN_GUID;
        c.gopLength = gop;
        c.frameIntervalP = 1;  // I and P only: frames leave in presentation order
        c.rcParams.rateControlMode = NV_ENC_PARAMS_RC_CONSTQP;
        const Quantizer q = quantizer(o_.qp, f);
        c.rcParams.constQP = {q.qp, q.qp, q.qp};
        c.rcParams.cbQPIndexOffset = c.rcParams.crQPIndexOffset = q.chroma;
        c.rcParams.enableLookahead = 0;
        auto& h = c.encodeCodecConfig.hevcConfig;
        h.idrPeriod = gop;
        h.repeatSPSPPS = 1;  // parameter sets before every IDR: the elementary stream stands alone
        h.chromaFormatIDC = 1;
        h.inputBitDepth = NV_ENC_BIT_DEPTH_8;
        h.outputBitDepth = ten ? NV_ENC_BIT_DEPTH_10 : NV_ENC_BIT_DEPTH_8;
        const ColourTags tags = videoTags(f);
        auto& v = h.hevcVUIParameters;
        v.videoSignalTypePresentFlag = 1;
        v.videoFormat = NV_ENC_VUI_VIDEO_FORMAT_UNSPECIFIED;
        v.videoFullRangeFlag = tags.fullRange ? 1 : 0;
        v.colourDescriptionPresentFlag = 1;
        v.colourPrimaries = NV_ENC_VUI_COLOR_PRIMARIES(tags.primaries);
        v.transferCharacteristics = NV_ENC_VUI_TRANSFER_CHARACTERISTIC(tags.transfer);
        v.colourMatrix = NV_ENC_VUI_MATRIX_COEFFS(tags.matrix);
        v.chromaSampleLocationFlag = 1;
        v.chromaSampleLocationTop = v.chromaSampleLocationBot = tags.chromaLocation;
        NV_ENC_INITIALIZE_PARAMS ip{NV_ENC_INITIALIZE_PARAMS_VER};
        ip.encodeGUID = codec;
        ip.presetGUID = preset;
        ip.tuningInfo = tuning;
        ip.encodeWidth = ip.maxEncodeWidth = ip.darWidth = f.width;
        ip.encodeHeight = ip.maxEncodeHeight = ip.darHeight = f.height;
        ip.frameRateNum = f.rate.num;
        ip.frameRateDen = f.rate.den;
        ip.enablePTD = 1;
        ip.encodeConfig = &c;
        if (!nv("nvEncInitializeEncoder", fl_.nvEncInitializeEncoder(enc_, &ip))) return false;
        // NVENC's input and output are ordered on our stream, where each frame's timeline wait is queued.
        if (!nv("nvEncSetIOCudaStreams", fl_.nvEncSetIOCudaStreams(enc_, (NV_ENC_CUSTREAM_PTR)&stream_, (NV_ENC_CUSTREAM_PTR)&stream_)))
            return false;
        // The completion timeline, imported once.
        CUDA_EXTERNAL_SEMAPHORE_HANDLE_DESC sd{};
        sd.type = CU_EXTERNAL_SEMAPHORE_HANDLE_TYPE_TIMELINE_SEMAPHORE_FD;
        sd.handle.fd = dev_.exportTimeline();
        if (sd.handle.fd < 0) return fail("the device exported no completion timeline");
        if (!cu("cuImportExternalSemaphore", cu_->cuImportExternalSemaphore(&timeline_, &sd))) {
            ::close(sd.handle.fd);  // not imported, so still ours
            return false;
        }
        // The buffers, each exported and imported once into CUDA, and registered once with NVENC.
        // The take-back control writes every frame into one buffer; its twin into the other of two, so the frame
        // whose encode is deferred is never the one written.
        const uint32_t count = o_.fault == SinkFault::TakeBackBeforeRelease ? (o_.controlKept ? 2u : 1u)
                                                                            : std::max(o_.depth, 1u);
        const uint64_t size = f.nv12Bytes(pitch_);
        slots_.resize(count);
        for (Slot& s : slots_) {
            s.buffer = dev_.createBuffer({size, kBufExport | kBufStorage, "nvenc nv12"});
            if (!s.buffer) return fail("an exported NV12 buffer could not be created");
            s.group = convert_.buffer(s.buffer);
            const ExportedMemory m = dev_.exportMemory(s.buffer);
            if (m.fd < 0 || !s.group) {
                if (m.fd >= 0) ::close(m.fd);
                return fail("an NV12 buffer could not be exported");
            }
            CUDA_EXTERNAL_MEMORY_HANDLE_DESC md{};
            md.type = CU_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD;
            md.handle.fd = m.fd;  // CUDA owns it once imported
            md.size = m.size;
            md.flags = m.dedicated ? 0x1 /* CUDA_EXTERNAL_MEMORY_DEDICATED */ : 0;
            if (!cu("cuImportExternalMemory", cu_->cuImportExternalMemory(&s.memory, &md))) {
                ::close(m.fd);  // not imported, so still ours
                return false;
            }
            CUDA_EXTERNAL_MEMORY_BUFFER_DESC bd{};
            bd.size = size;
            if (!cu("cuExternalMemoryGetMappedBuffer", cu_->cuExternalMemoryGetMappedBuffer(&s.ptr, s.memory, &bd)))
                return false;
            NV_ENC_REGISTER_RESOURCE r{NV_ENC_REGISTER_RESOURCE_VER};
            r.resourceType = NV_ENC_INPUT_RESOURCE_TYPE_CUDADEVICEPTR;
            r.resourceToRegister = reinterpret_cast<void*>(s.ptr);
            r.width = f.width;
            r.height = f.height;
            r.pitch = pitch_;
            r.bufferFormat = NV_ENC_BUFFER_FORMAT_NV12;
            r.bufferUsage = NV_ENC_INPUT_IMAGE;
            if (!nv("nvEncRegisterResource", fl_.nvEncRegisterResource(enc_, &r))) return false;
            s.registered = r.registeredResource;
            NV_ENC_CREATE_BITSTREAM_BUFFER b{NV_ENC_CREATE_BITSTREAM_BUFFER_VER};
            if (!nv("nvEncCreateBitstreamBuffer", fl_.nvEncCreateBitstreamBuffer(enc_, &b))) return false;
            s.bitstream = b.bitstreamBuffer;
            ++stats_.surfaces;
        }
        return true;
    }

    // Queues frame f's encode: the stream waits on the timeline for its serial (unless the control drops the wait),
    // then NVENC maps and reads the buffer.
    bool encode(const Pending& f, bool wait) {
        push();
        bool ok = true;
        if (wait) {
            CUDA_EXTERNAL_SEMAPHORE_WAIT_PARAMS wp{};
            wp.params.fence.value = f.serial;
            ok = cu("cuWaitExternalSemaphoresAsync", cu_->cuWaitExternalSemaphoresAsync(&timeline_, &wp, 1, stream_));
        }
        NV_ENC_MAP_INPUT_RESOURCE m{NV_ENC_MAP_INPUT_RESOURCE_VER};
        m.registeredResource = f.slot->registered;
        ok = ok && nv("nvEncMapInputResource", fl_.nvEncMapInputResource(enc_, &m));
        if (ok) {
            f.slot->mapped = m.mappedResource;
            NV_ENC_PIC_PARAMS pp{NV_ENC_PIC_PARAMS_VER};
            pp.inputBuffer = m.mappedResource;
            pp.bufferFmt = NV_ENC_BUFFER_FORMAT_NV12;
            pp.inputWidth = o_.format.width;
            pp.inputHeight = o_.format.height;
            pp.inputPitch = pitch_;
            pp.outputBitstream = f.slot->bitstream;
            pp.pictureStruct = NV_ENC_PIC_STRUCT_FRAME;
            pp.inputTimeStamp = f.frame;
            if (out_->startsPart(f.frame)) pp.encodePicFlags = NV_ENC_PIC_FLAG_FORCEIDR | NV_ENC_PIC_FLAG_OUTPUT_SPSPPS;
            ok = nv("nvEncEncodePicture", fl_.nvEncEncodePicture(enc_, &pp));
            f.slot->encoding = ok;
            f.slot->encodedFrom = f.serial;
            if (!ok) {  // nothing queued reads it: unmapped now, so the slot is whole for teardown
                fl_.nvEncUnmapInputResource(enc_, f.slot->mapped);
                f.slot->mapped = nullptr;
            }
        }
        pop();
        return ok;
    }

    // Collects a slot's bitstream (blocking until NVENC has encoded it), passes it to the muxer, and unmaps the input:
    // the encoder has let go of the buffer.
    bool receive(Slot& s) {
        push();
        NV_ENC_LOCK_BITSTREAM lb{NV_ENC_LOCK_BITSTREAM_VER};
        lb.outputBitstream = s.bitstream;
        bool ok = nv("nvEncLockBitstream", fl_.nvEncLockBitstream(enc_, &lb));
        if (ok) {
            const auto* b = static_cast<const uint8_t*>(lb.bitstreamBufferPtr);
            std::vector<uint8_t> bytes(b, b + lb.bitstreamSizeInBytes);
            const bool key = lb.pictureType == NV_ENC_PIC_TYPE_IDR;
            ok = nv("nvEncUnlockBitstream", fl_.nvEncUnlockBitstream(enc_, s.bitstream));
            // NVENC read the buffer behind CUDA's wait on the timeline, which a failed submission passes too (C1
            // K2.g): its frame's bitstream is not written, and the stream fails (later frames may predict from it).
            // Completed by now (the encode waited for it), so this does not block.
            if (ok && s.encodedFrom) try {
                    dev_.wait(s.encodedFrom);
                } catch (const SubmissionFailed& e) {
                    ok = fail(std::string("a frame's submission failed, so it was not encoded: ") + e.what());
                }
            // Once the stream has failed nothing more is written or counted: the output is the frames before it
            // (the bitstream is still unlocked above, and the input unmapped below).
            if (ok && error_.empty()) {
                stats_.bitstreamBytes += bytes.size();
                ++stats_.frames;
                if (out_ && !out_->write(std::move(bytes), key)) ok = fail("the output failed: " + out_->diagnostics());
            }
        }
        if (s.mapped) {
            ok = nv("nvEncUnmapInputResource", fl_.nvEncUnmapInputResource(enc_, s.mapped)) && ok;
            s.mapped = nullptr;
        }
        s.encoding = false;
        pop();
        return ok;
    }

    // Teardown in dependency order: NVENC's resources, the session, the stream's queued work, the imported objects,
    // the context (CUDA's exit handlers hang with imported Vulkan memory still mapped, S3).
    void closeEncoder() {
        if (cu_ && ctx_) {
            push();
            if (enc_) {
                for (Slot& s : slots_) {
                    if (s.mapped) fl_.nvEncUnmapInputResource(enc_, s.mapped);
                    if (s.registered) fl_.nvEncUnregisterResource(enc_, s.registered);
                    if (s.bitstream) fl_.nvEncDestroyBitstreamBuffer(enc_, s.bitstream);
                }
                fl_.nvEncDestroyEncoder(enc_);
                enc_ = nullptr;
            }
            if (stream_) cu_->cuStreamSynchronize(stream_);
            if (timeline_) cu_->cuDestroyExternalSemaphore(timeline_);
            timeline_ = nullptr;
            for (Slot& s : slots_) {
                if (s.ptr) cu_->cuMemFree(s.ptr);  // a mapped buffer is freed before its memory is destroyed
                if (s.memory) cu_->cuDestroyExternalMemory(s.memory);
                s = {s.buffer, s.group, nullptr, 0, nullptr, nullptr, nullptr, false, s.handedOff};
            }
            if (stream_) cu_->cuStreamDestroy(stream_);
            stream_ = nullptr;
            pop();
            cu_->cuCtxDestroy(ctx_);
            ctx_ = nullptr;
        }
    }

    // Then the RHI's buffers, all taken back by finish() (one still handed off after a failed take-back leaks).
    void close() {
        closeEncoder();
        for (Slot& s : slots_) {
            if (s.group) dev_.destroy(s.group);
            if (s.buffer && !s.handedOff) dev_.destroy(s.buffer);
        }
        slots_.clear();
        if (nvf_) nvenc_free_functions(&nvf_);
        if (cu_) cuda_free_functions(&cu_);
    }

    Device& dev_;
    HardwareSinkOptions o_;
    uint32_t pitch_;
    Converter convert_;
    CudaFunctions* cu_ = nullptr;
    NvencFunctions* nvf_ = nullptr;
    NV_ENCODE_API_FUNCTION_LIST fl_{NV_ENCODE_API_FUNCTION_LIST_VER};
    CUcontext ctx_ = nullptr;
    CUstream stream_ = nullptr;
    CUexternalSemaphore timeline_ = nullptr;
    void* enc_ = nullptr;
    std::vector<Slot> slots_;
    std::unique_ptr<BitstreamOutput> out_;
    Pending open_, deferred_;
    uint64_t next_ = 0;
    bool finished_ = false;
    SinkStats stats_;
    std::string error_;
};

}  // namespace

std::unique_ptr<FrameSink> createNvencSink(Device& dev, const HardwareSinkOptions& o, std::string* error) {
    auto s = std::make_unique<NvencSink>(dev, o);
    if (s->ok()) return s;
    if (error) *error = s->error();
    return nullptr;
}

}  // namespace palladion::media
