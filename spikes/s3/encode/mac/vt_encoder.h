// Zero-copy encode spike (enc-mac): a VideoToolbox HEVC session on the hardware encoder, and the surfaces it reads.
// Plain C++ interface over CoreVideo/VideoToolbox so the harness can stay mostly platform-neutral.
#pragma once
#include <CoreVideo/CoreVideo.h>
#include <VideoToolbox/VideoToolbox.h>

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace enc {

enum class SurfaceKind { BGRA8, YUV420_8, YUV420_10, RGBA16F };   // CoreVideo 'BGRA', '420v', 'x420', 'RGhA'
// compressed: the lossless-compressed form of the same layout ('&BGA', '&8v0'), which the encoder lists as native and
// Metal renders into; the CPU cannot read or write it.
OSType pixelFormatOf(SurfaceKind k, bool compressed = false);
const char* surfaceName(SurfaceKind k, bool compressed = false);

struct EncoderConfig {
    uint32_t width = 1920, height = 1080;
    SurfaceKind input = SurfaceKind::BGRA8;
    bool compressed = false;     // lossless-compressed surfaces
    bool tenBit = false;         // HEVC Main10 instead of Main
    double quality = 0.0;        // kVTCompressionPropertyKey_Quality when > 0
    double bitrateMbps = 0.0;    // kVTCompressionPropertyKey_AverageBitRate when > 0
    bool keepStream = false;     // keep the Annex B elementary stream in memory (for --out / --verify)
    bool ownPool = false;        // a CVPixelBufferPool of our own (IOSurface + Metal compatible) instead of the session's
};

// Per-frame record written by the output callback.
struct FrameRecord {
    double handoffMs = 0;   // when EncodeFrame was called (ms since the run's origin)
    double outputMs = 0;    // when the encoded frame came out of the session
    uint32_t bytes = 0;
};

class Encoder {
public:
    explicit Encoder(const EncoderConfig& cfg);
    ~Encoder();
    bool ok() const { return session_ != nullptr; }
    const EncoderConfig& config() const { return cfg_; }

    // A surface to render into, from the session's pool (or ours). The caller owns the returned reference.
    CVPixelBufferRef acquire();
    // Hands a finished surface to the encoder (it retains it as long as it reads it). Frame numbers must increase.
    // Returns false on an encoder error.
    bool encode(CVPixelBufferRef pb, uint32_t frame, double nowMs);
    // Flushes the session: every frame handed off is encoded when this returns.
    void finish();

    // Facts for the report.
    bool usingHardware = false;
    std::string encoderId, encoderPixelAttrs, poolAttrs, allowReordering, profile;
    std::string describe() const;

    // Results.
    std::vector<FrameRecord> records;   // indexed by frame number (resized by the caller before the run)
    std::vector<uint8_t> stream;        // Annex B, decode order (keepStream)
    std::atomic<uint32_t> framesOut{0}, errors{0};
    std::atomic<uint64_t> bytesOut{0};
    double nowOrigin = 0;               // set by the caller; output times are relative to it

private:
    static void outputCallback(void* refcon, void* frameRefcon, OSStatus status, VTEncodeInfoFlags flags, CMSampleBufferRef sb);
    void onOutput(uint32_t frame, OSStatus status, CMSampleBufferRef sb);
    EncoderConfig cfg_;
    VTCompressionSessionRef session_ = nullptr;
    CVPixelBufferPoolRef ownPool_ = nullptr;
    std::mutex streamMutex_;
};

double nowMs();   // monotonic clock in milliseconds

} // namespace enc
