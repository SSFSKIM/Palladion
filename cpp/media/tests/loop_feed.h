// encode-check's frames into the frame loop's encoder sink, without the loop: each is written into a surface of the
// encoder's ring by a frame of the GPU layer, given, and committed, which is all the sink sees of a job (sink.h).
#pragma once

#include "palladion/media/loop_encoder.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace palladion::gpu {
class Device;
}

namespace palladion::media::loopfeed {

// A rule of the hand-over broken by the feeder, in program order, so that nothing depends on winning a race.
enum class Fault : uint8_t {
    None,
    // A surface goes to the encoder before any frame wrote it.
    NeverWritten,
    // A surface is taken back before the encoder has read it, and the next frame overwrites it: with one surface, each
    // picture shows the frame after its own, and the last one itself.
    TakenBackEarly,
};

class Feeder {
public:
    // `why()` says what failed: no device, or no encoder on it.
    Feeder(const VideoFormat&, uint32_t ring, bool validation, bool repeats = true);
    Feeder(const LoopEncoderOptions&, bool validation);
    ~Feeder();
    const std::string& why() const { return why_; }

    // Packed NV12 frames, one after another, through one sink into `output`; frame i stands for counts[i] equal ones, or
    // for one where there is none. The number of pictures the sink says it wrote, and in *failure what it reports.
    uint32_t run(std::span<const uint8_t> nv12, const std::string& output, Fault, std::string* failure,
                 std::span<const uint32_t> counts = {});
    LoopEncoderSinkOptions sink;  // each run's, beside `output`
    std::function<void(LoopEncoderSink&, uint32_t frame)> before;  // each commit, by the first of its frames; null: nothing
    std::vector<std::shared_ptr<const render::loop::RowHashes>> rows;  // each run's: of its frames, where there are any
    // Of the last run's releases, those that came before the surface was free again. The rule says none.
    uint32_t wokenEarly() const { return wokenEarly_; }
    uint32_t released() const { return released_; }  // how many the last run's sink made
    const LoopEncoderStats& stats() const { return stats_; }  // the last run's
    uint32_t errors() const;  // the layer's, validation's included
    const std::shared_ptr<LoopEncoder>& encoder() const { return encoder_; }

private:
    bool write(gpu::Device&, uint32_t surface, std::span<const uint8_t> frame);

    const VideoFormat format_;
    std::unique_ptr<gpu::Device> device_;
    std::shared_ptr<LoopEncoder> encoder_;
    std::shared_ptr<render::loop::Sink> sink_;
    std::string why_;
    uint32_t wokenEarly_ = 0, released_ = 0;
    LoopEncoderStats stats_;
};

}  // namespace palladion::media::loopfeed
