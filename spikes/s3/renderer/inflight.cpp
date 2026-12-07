// Palladion S3 spike — several frames in flight on one queue (rhi-caps workstream).
//
// renderFrame (renderer.cpp) waits for every submission when GPU timing is on and for the frame's last submission
// always, so its numbers are "one frame in flight". Here a frame is recorded into one of RenderOptions::framesInFlight
// slots, each with its own step uniforms, readback buffers and range of timestamp indices, and submitted without a
// wait; finishFrame waits for the oldest one, reads its timestamps and results, and hands it out. Render targets and
// accumulators stay shared: the queue orders frames, and the backend's synchronisation orders their passes.
//
// Two options move work to a second queue (DeviceOptions::copyQueue / computeQueue, derived synchronisation):
//   * copyQueue: each slot has its own final colour and entity targets, and the frame's readback copies run on the
//     copy queue, waiting for the frame's last main-queue submission;
//   * asyncCompute: every step's Screen composite runs on the compute queue, waiting for the step's resolve; the
//     next step's (or frame's) geometry and transparency go ahead on the main queue meanwhile, and only its resolve
//     (which overwrites what the composite reads) waits for the composite. The accumulators are cleared in the first
//     step's resolve submission for that reason.
//
// The only waits left inside a frame are the ones the technique needs: exact plain peeling reads the layer count
// before it records the layer passes. The A-buffer's node budget is checked when the frame finishes instead of after
// every step; a frame whose pool overflowed is rendered again by renderFrame with twice the bands, so the output is
// the exact technique's either way.
#include "renderer.h"

#include "app/common.h"

#include <algorithm>
#include <chrono>
#include <cstring>

using namespace rhi;

namespace s3 {

namespace {
constexpr uint32_t kSmallWords = 64;          // as kSmallReadWords in renderer.cpp
constexpr uint32_t kTimestampsPerSlot = 256;
double nowMs() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
}

bool Renderer::submitFrame(uint32_t frame) {
    const Technique t = opt_.technique;
    const bool abuf = t == Technique::ABufSample || t == Technique::ABufPixel;
    if (!(t == Technique::Peel || abuf) || opt_.keepFloat || s1_) {
        fprintf(stderr, "[renderer] frames in flight: plain peeling and the A-buffers only, without --keep-float or an S1 overlay\n");
        return false;
    }
    const uint32_t F = std::max(1u, opt_.framesInFlight);
    if (opt_.encodeHook && (opt_.copyQueue || opt_.asyncCompute)) {
        // With the hook nothing is read back, so a copy queue has nothing to move (and its per-slot final targets are not sampleable).
        fprintf(stderr, "[renderer] frames in flight with an encode hook: without --copy-queue / --async-compute\n");
        return false;
    }
    if ((opt_.copyQueue || opt_.asyncCompute) && opt_.gpuTiming && dev_->caps().timestamps) {
        fprintf(stderr, "[renderer] --copy-queue / --async-compute need --no-gpu-timing (phases would span queues)\n");
        return false;
    }
    if ((opt_.copyQueue && !dev_->caps().copyQueue) || (opt_.asyncCompute && !dev_->caps().computeQueue)) {
        fprintf(stderr, "[renderer] the device was not created with the queue this option needs\n");
        return false;
    }
    const uint32_t W = opt_.width, H = opt_.height, N = list_->header.stepsPerFrame;
    if (flight_.empty()) {
        flight_.resize(F);
        for (FlightSlot& fs : flight_) {
            fs.finalRead = newBuffer({uint64_t(finalRowBytes_) * H, kBufReadback | kBufCopyDst, "final readback (slot)"});
            fs.entityRead = newBuffer({uint64_t(entityRowBytes_) * H, kBufReadback | kBufCopyDst, "entity readback (slot)"});
            for (uint32_t j = 0; j < opt_.steps; ++j) fs.stepRead.push_back(newBuffer({kSmallWords * 4, kBufReadback | kBufCopyDst, "step readback (slot)"}));
            if (opt_.copyQueue) {
                fs.final = newTexture({Format::RGBA8Unorm, W, H, 1, kTexRenderAttachment | kTexCopySrc, "final (slot)"});
                // +cs writes the entity target as a storage texture through a bind group, so the slot needs its own group.
                const uint32_t st = opt_.variant.compute ? uint32_t(kTexStorage) : 0u;
                fs.entity = newTexture({Format::R32Uint, W, H, 1, kTexRenderAttachment | kTexSampled | kTexCopySrc | st, "entity (slot)"});
                if (opt_.variant.compute) fs.cs = csTargetsGroup(fs.entity);
            }
        }
    }
    if (pending_.size() >= F) { fprintf(stderr, "[renderer] submitFrame: all %u slots in flight\n", F); return false; }
    const uint32_t k = nextSlot_;
    nextSlot_ = (nextSlot_ + 1) % F;
    FlightSlot& fs = flight_[k];

    Pending pf{frame, k, std::max(1u, opt_.abufBands), 0, FrameStats{}, nowMs()};
    FrameStats& stats = pf.stats;
    stats.abufBands = pf.bands;
    tsBase_ = k * kTimestampsPerSlot;
    tsNext_ = 0;
    phases_.clear();
    openPhase_.clear();
    for (uint32_t j = 0; j < opt_.steps; ++j) writeStep(frame, k * opt_.steps + j, std::min(N - 1, (2 * j + 1) * N / (2 * opt_.steps)));

    Buffer* const smallSaved = smallRead_;
    Texture *const finalSaved = final_, *const entitySaved = resEntity_;
    BindGroup* const csSaved = gCs_;
    if (opt_.copyQueue) { final_ = fs.final; resEntity_ = fs.entity; }
    if (fs.cs) gCs_ = fs.cs;
    auto submit = [&](CommandEncoder* e, bool mustWait, std::initializer_list<SubmitSerial> after = {}) {
        mark(e, nullptr);
        std::vector<SubmitSerial> waits;
        static const bool dropWaits = getenv("S3_DROP_QUEUE_WAITS") != nullptr;   // negative control for validation
        for (SubmitSerial w : after) if (w && !dropWaits) waits.push_back(w);
        SubmitSerial serial = dev_->submit(e, waits);
        stats.submits++;
        if (mustWait) dev_->wait(serial);
        return serial;
    };
    const bool async = opt_.asyncCompute;
    skipComposite_ = async;
    for (uint32_t j = 0; j < opt_.steps; ++j) {
        StepSlot& s = slots_[k * opt_.steps + j];
        smallRead_ = fs.stepRead[j];   // the encode functions copy their counters here
        CommandEncoder* e = dev_->beginCommands();
        if (j == 0 && !async) {
            e->clearBuffer(accumOW_, 0, uint64_t(W) * H * 16);
            e->clearBuffer(accumS_, 0, uint64_t(W) * H * 16);
        }
        encodeOpaqueAndCount(e, s);
        if (t == Technique::Peel) {
            uint32_t layers = opt_.layerCap;
            if (layers == 0) {
                submit(e, true);
                layers = readU32(smallRead_, 0);
                stats.maxDepthComplexity = std::max(stats.maxDepthComplexity, layers);
                e = dev_->beginCommands();
            }
            encodePeel(e, s, layers, false);
            stats.layersRendered += layers;
        } else {
            encodeABuffer(e, s, pf.bands, t == Technique::ABufPixel);
        }
        if (!async) {
            encodeResolveAndComposite(e, s);
            submit(e, false);
            continue;
        }
        // asyncCompute: geometry and transparency go now; the resolve waits for the previous composite (it overwrites
        // the resolved targets, the unresolved store and the overlay targets the composite reads).
        submit(e, false);
        e = dev_->beginCommands();
        if (j == 0) {
            e->clearBuffer(accumOW_, 0, uint64_t(W) * H * 16);
            e->clearBuffer(accumS_, 0, uint64_t(W) * H * 16);
        }
        encodeResolveAndComposite(e, s);   // resolve3d and overlay only (skipComposite_)
        SubmitSerial resolved = submit(e, false, {lastComposite_});
        CommandEncoder* c = dev_->beginCommands(QueueKind::Compute);
        {
            BindGroup* used[] = {s.scene, gScreen_};
            ComputePass* cp = c->beginComputePass(ComputePassDesc{"screen composite", used});
            cp->setPipeline(pScreen_);
            cp->setBindGroup(0, s.scene);
            cp->setBindGroup(1, gScreen_);
            cp->dispatch((W + 7) / 8, (H + 7) / 8, 1);
            cp->end();
        }
        lastComposite_ = submit(c, false, {resolved});
    }
    smallRead_ = smallSaved;
    skipComposite_ = false;

    CommandEncoder* e = dev_->beginCommands();
    mark(e, "final");
    {
        ColorAttachment ca[1];
        ca[0].texture = final_;
        ca[0].load = LoadOp::DontCare;
        RenderPassDesc rp;
        rp.color = ca;
        rp.label = "final";
        BindGroup* used[] = {slots_[k * opt_.steps].scene, gFinal_};
        rp.bindGroups = used;
        RenderPass* p = e->beginRenderPass(rp);
        p->setPipeline(pFinal_);
        p->setBindGroup(0, slots_[k * opt_.steps].scene);
        p->setBindGroup(1, gFinal_);
        p->draw(3);
        p->end();
    }
    if (opt_.encodeHook) {   // integ: the caller's conversion pass and hand-off, in place of the readback
        mark(e, "encode");
        opt_.encodeHook(e, final_);
        pf.serial = submit(e, false);
    } else if (!opt_.copyQueue) {
        mark(e, "readback");
        e->copyTextureToBuffer(final_, fs.finalRead, 0, finalRowBytes_);
        e->copyTextureToBuffer(resEntity_, fs.entityRead, 0, entityRowBytes_);
        pf.serial = submit(e, false, {async ? lastComposite_ : 0});
    } else {
        SubmitSerial rendered = submit(e, false, {async ? lastComposite_ : 0});
        CommandEncoder* c = dev_->beginCommands(QueueKind::Copy);
        c->copyTextureToBuffer(final_, fs.finalRead, 0, finalRowBytes_);
        c->copyTextureToBuffer(resEntity_, fs.entityRead, 0, entityRowBytes_);
        pf.serial = submit(c, false, {rendered});
        final_ = finalSaved;
        resEntity_ = entitySaved;
    }
    gCs_ = csSaved;
    fs.phases = phases_;
    fs.timestamps = tsNext_;
    phases_.clear();
    tsNext_ = 0;
    tsBase_ = 0;
    pending_.push_back(pf);
    return dev_->errorCount() == 0;
}

bool Renderer::finishFrame(FrameOutput& out, FrameStats& stats) {
    if (pending_.empty()) return false;
    Pending pf = pending_.front();
    pending_.erase(pending_.begin());
    FlightSlot& fs = flight_[pf.slot];
    const uint32_t W = opt_.width, H = opt_.height;
    dev_->wait(pf.serial);
    stats = pf.stats;

    bool overflow = false;
    uint64_t nodes = 0;
    for (uint32_t j = 0; j < opt_.steps; ++j) {
        const uint32_t* r = static_cast<const uint32_t*>(dev_->mapRead(fs.stepRead[j]));
        stats.maxDepthComplexity = std::max(stats.maxDepthComplexity, r[0]);
        stats.edgePixels = std::max(stats.edgePixels, r[2]);
        uint64_t stepNodes = 0;
        if (opt_.technique == Technique::ABufSample || opt_.technique == Technique::ABufPixel)
            for (uint32_t b = 0; b < pf.bands; ++b) {
                stepNodes += r[4 + b];
                overflow |= r[4 + b] + 1 >= abufCapacity_;
            }
        nodes = std::max(nodes, stepNodes);
        dev_->unmap(fs.stepRead[j]);
    }
    if (overflow && opt_.encodeHook) {   // the frame was already handed to the encoder: no second rendering
        fprintf(stderr, "[renderer] A-buffer overflow in frame %u with an encode hook in flight; raise --abuf-mib or --bands\n", pf.frame);
        return false;
    }
    if (overflow) {
        // The pool was too small for this frame (and maybe for the frames behind it, which will say so in turn).
        // Everything in flight completes first: renderFrame reuses slot 0's step uniforms and timestamp range.
        if (!pending_.empty()) dev_->wait(pending_.back().serial);
        opt_.abufBands = std::max(opt_.abufBands, pf.bands * 2);
        bool ok = renderFrame(pf.frame, out, stats);
        stats.abufRetries++;
        return ok;
    }
    stats.abufNodes = nodes;
    stats.edgeOverflow = stats.edgePixels > edgeCapacity_;
    if (opt_.layerCap != 0) stats.peelCapExceeded = stats.maxDepthComplexity > opt_.layerCap;

    if (dev_->caps().timestamps && opt_.gpuTiming && fs.timestamps) {
        std::vector<uint64_t> ts(fs.timestamps);
        if (dev_->readTimestamps(pf.slot * kTimestampsPerSlot, ts))
            for (const Phase& ph : fs.phases) {
                if (!ts[ph.begin] || !ts[ph.end] || ts[ph.end] < ts[ph.begin]) continue;
                double ms = double(ts[ph.end] - ts[ph.begin]) * 1e-6;
                stats.gpuMs[ph.name] += ms;
                stats.gpuMsTotal += ms;
            }
    }

    stats.wallMs = nowMs() - pf.t0;
    if (opt_.encodeHook) return dev_->errorCount() == 0;
    out.rgba8.resize(size_t(W) * H * 4);
    const uint8_t* fp = static_cast<const uint8_t*>(dev_->mapRead(fs.finalRead));
    for (uint32_t y = 0; y < H; ++y) memcpy(&out.rgba8[size_t(y) * W * 4], fp + size_t(y) * finalRowBytes_, size_t(W) * 4);
    dev_->unmap(fs.finalRead);
    out.entity.resize(size_t(W) * H);
    const uint8_t* ep = static_cast<const uint8_t*>(dev_->mapRead(fs.entityRead));
    for (uint32_t y = 0; y < H; ++y) memcpy(&out.entity[size_t(y) * W], ep + size_t(y) * entityRowBytes_, size_t(W) * 4);
    dev_->unmap(fs.entityRead);
    stats.wallMs = nowMs() - pf.t0;   // submit to hand-out: latency, not the frame interval
    return dev_->errorCount() == 0;
}

} // namespace s3
