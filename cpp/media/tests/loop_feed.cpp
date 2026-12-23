#include "loop_feed.h"

#include "builder.h"
#include "palladion/gpu/gpu.h"
#include "palladion/render/loop/outputs.h"

#include <chrono>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <vector>

namespace palladion::media::loopfeed {

namespace {
LoopEncoderOptions options(const VideoFormat& format, uint32_t ring, bool repeats) {
    LoopEncoderOptions e;
    e.format = format;
    e.ring = ring;
    e.repeats = repeats;
    return e;
}
}  // namespace

Feeder::Feeder(const VideoFormat& format, uint32_t ring, bool validation, bool repeats)
    : Feeder(options(format, ring, repeats), validation) {}
Feeder::Feeder(const LoopEncoderOptions& e, bool validation) : format_(e.format) {
    gpu::DeviceOptions o;
    o.validation = validation;
    device_ = gpu::Device::create(o, &why_);
    if (!device_) return;
    encoder_ = createLoopEncoder(*device_, e, &why_);
    if (encoder_) why_.clear();
}

Feeder::~Feeder() {
    encoder_.reset();
    if (device_) device_->wait(device_->mark());
}

uint32_t Feeder::errors() const { return uint32_t(device_->errorCount()); }

// The frame, its rows padded, copied into the surface by the GPU and given: into its one plane of bytes, or the luma and
// the chroma rows each into their texture.
bool Feeder::write(gpu::Device& d, uint32_t index, std::span<const uint8_t> frame) {
    using namespace gpu;
    const std::shared_ptr<Surface> surface = sink_->surface(index);
    const uint32_t w = format_.width, h = format_.height, pitch = render::loop::surface_pitch(w, format_.bits);
    const uint32_t line = w * (format_.bits > 8 ? 2 : 1);
    const uint64_t bytes = render::loop::linear_surface_bytes(w, h, format_.bits);
    testing::Builder b;
    constexpr uint32_t kKey = 1;
    const uint32_t from = b.stream(bytes, kKey);
    std::vector<uint32_t> to;
    for (uint32_t p = 0; p < surface->planes(); ++p) {
        SlotDecl s;
        s.own = Ownership::EncoderSurface, s.kind = surface->plane(p).kind;
        if (s.kind == SlotKind::Bytes) s.bytes = bytes;
        else s.texture = surface->plane(p).texture, s.texture.usage = kTexCopyDst;
        to.push_back(b.add(s));
        b.copy(from, to.back());
    }
    const uint32_t last = to.size() == 1 ? b.handOff({to[0]}) : b.handOff({to[0], to[1]});
    const PassGraph g = b.build();

    Reservation need = d.need(g);
    need.surfaces = {surface};
    const Admission a = d.admit(d.frameBudget(), need);
    if (!a.frame) return why_ = "a frame was not admitted: " + a.what, false;
    const std::span<std::byte> into = a.frame->stream(kKey, bytes).bytes;
    if (into.empty()) return why_ = "no stream memory", false;
    for (uint32_t row = 0; row < h * 3 / 2; ++row)
        std::memcpy(into.data() + size_t(row) * pitch, frame.data() + size_t(row) * line, line);
    Bindings bind;
    bind.slots.resize(g.slots.size());
    for (uint32_t p = 0; p < to.size(); ++p) bind.slots[to[p]].surface = surface, bind.slots[to[p]].plane = p;
    const auto r = d.record(a.frame, g, bind);
    List* l = r->list(0);
    bool ok = l != nullptr;
    for (uint32_t p = 0; ok && p < to.size(); ++p)
        ok = surface->plane(p).kind == SlotKind::Bytes ? l->copy(p, 0, 0, bytes)
                                                       : l->copy(p, p ? uint64_t(pitch) * h : 0, 0, 0, 0, pitch);
    if (!ok || !l->handOff(last) || !l->end()) return why_ = r->refusal(), false;
    const SegmentRef ref{r, 0};
    const Serial at = d.submit({&ref, 1});
    if (!at || d.wait(at).outcome != Outcome::Completed) return why_ = "a frame's submission failed", false;
    const bool given = surface->give();
    a.frame->release();
    if (!given) why_ = "the layer did not give a finished surface";
    return given;
}

uint32_t Feeder::run(std::span<const uint8_t> nv12, const std::string& output, Fault fault, std::string* failure,
                     std::span<const uint32_t> counts) {
    LoopEncoderSinkOptions o = this->sink;
    o.output = output;
    const auto sink = createLoopEncoderSink(encoder_, o, failure);
    if (!sink) return 0;
    sink_ = sink;
    // The ring as the loop keeps it: a surface is written again only once its release was announced.
    std::mutex m;
    std::condition_variable freed;
    std::vector<uint32_t> ready;
    for (uint32_t i = 0; i < sink->ring(); ++i) ready.push_back(i);
    wokenEarly_ = released_ = 0;
    sink->onRelease([&](uint32_t i) {
        std::lock_guard l(m);
        ++released_;
        wokenEarly_ += sink->surface(i)->state() != gpu::SurfaceState::Free;
        ready.push_back(i);
        freed.notify_one();
    });
    const size_t size = size_t(format_.width) * format_.height * 3 / 2 * (format_.bits > 8 ? 2 : 1);
    const uint32_t frames = uint32_t(nv12.size() / size);
    std::string broken;
    uint32_t position = 0;
    for (uint32_t f = 0; f < frames && broken.empty(); ++f) {
        // Where there is none, the encoder is made to let go of its oldest.
        int32_t free = -1;
        {
            std::unique_lock l(m);
            if (ready.empty()) {
                l.unlock();
                sink->drain();  // false also when the last surface came back just before, so only the wait below decides
                l.lock();
            }
            if (!freed.wait_for(l, std::chrono::seconds(10), [&] { return !ready.empty(); })) {
                broken = "the encoder let go of nothing";
                break;
            }
            free = int32_t(ready.front());
            ready.erase(ready.begin());
        }
        const auto frame = [&](uint32_t n) { return nv12.subspan(n * size, size); };
        if (fault != Fault::NeverWritten && !write(*device_, uint32_t(free), frame(f))) broken = why_;
        if (fault == Fault::TakenBackEarly && f + 1 < frames && broken.empty()) {
            sink->surface(uint32_t(free))->released();
            if (!write(*device_, uint32_t(free), frame(f + 1))) broken = why_;
        }
        render::loop::Output out;
        out.position = position;
        out.count = f < counts.size() ? counts[f] : 1;
        position += out.count;
        out.surface = free;
        if (f < rows.size()) out.rows = rows[f];
        if (broken.empty() && before) before(*sink, out.position);
        if (broken.empty()) sink->commit(out);
        if (std::string why = sink->failure(); !why.empty()) break;
    }
    const uint32_t written = sink->finish();
    *failure = broken.empty() ? sink->failure() : broken;
    stats_ = sink->stats();
    sink_.reset();
    return written;
}

}  // namespace palladion::media::loopfeed
