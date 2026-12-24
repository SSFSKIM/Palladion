// The encoder's own memory as a surface (import.h; NX5): what a frame writes into an IOSurface's planes is what the CPU
// reads from the IOSurface, and no frame writes it again while its consumer holds it. The CPU stands where VideoToolbox
// does, and the IOSurfaces are a pixel-buffer pool's, as the encoder's session makes them. Who holds a surface when runs
// on every executor, over two planes the device allocates.
#include "flow.h"

#include "palladion/gpu/import.h"

#include "../../src/core.h"

#if defined(__APPLE__)
#include <CoreFoundation/CoreFoundation.h>
#include <CoreVideo/CoreVideo.h>
#include <IOSurface/IOSurfaceRef.h>
#endif

namespace palladion::gpu::battery {
namespace {

namespace shaders = palladion::gpu::battery;

// shaders/gpu/battery/planes.slang's block.
struct PlanesPush {
    uint32_t width = 0, height = 0, salt = 0, bits = 8;
    uint64_t luma = 0, chroma = 0;
};
static_assert(sizeof(PlanesPush) == push::planes::gPlanes::size && alignof(PlanesPush) == push::planes::gPlanes::alignment);
static_assert(offsetof(PlanesPush, bits) == push::planes::gPlanes::offset::bits &&
              offsetof(PlanesPush, luma) == push::planes::gPlanes::offset::luma &&
              offsetof(PlanesPush, chroma) == push::planes::gPlanes::offset::chroma);

// The frames of one surface of two planes, of 8 or 10 bits a sample: one compute pass writes both whole, and a hand-off
// names them.
struct Frames {
    Device& d;
    uint32_t w, h, bits;
    std::shared_ptr<Pipeline> write;
    PassGraph g;
    uint32_t luma = 0, chroma = 0;
    Frames(Device& d, Kernels& k, uint32_t w, uint32_t h, uint32_t bits = 8)
        : d(d), w(w), h(h), bits(bits), write(k.compute(shaders::planes(), "csPlanes")) {
        Builder b;
        luma = b.surface(bits == 10 ? Format::R16Unorm : Format::R8Unorm, w, h);
        chroma = b.surface(bits == 10 ? Format::RG16Unorm : Format::RG8Unorm, w / 2, h / 2);
        for (uint32_t s : {luma, chroma}) b.slot(s).texture.usage = kTexStorage;
        b.compute({{luma, W, kStageCompute}, {chroma, W, kStageCompute}});
        b.handOff({luma, chroma});
        g = b.build();
        EXPECT_EQ(validate(g), "");
    }
    Admission admit(const std::shared_ptr<Surface>& s) {
        Reservation need = d.need(g);
        need.surfaces = {s};
        return d.admit(d.frameBudget(), need);
    }
    // The frame of `salt` into `s`, submitted (0: refused); `frame` is its frame, held.
    Serial submit(const std::shared_ptr<Surface>& s, uint32_t salt, std::shared_ptr<Frame>& frame) {
        Admission a = admit(s);
        EXPECT_TRUE(a.frame) << a.what;
        if (!a.frame) return 0;
        frame = a.frame;
        Bindings bind;
        bind.slots.resize(g.slots.size());
        bind.slots[luma].surface = bind.slots[chroma].surface = s;
        bind.slots[luma].plane = 0, bind.slots[chroma].plane = 1;
        auto r = d.record(frame, g, bind);
        EXPECT_EQ(r->state(), RecordingState::Recording) << r->refusal();
        if (r->state() != RecordingState::Recording) return 0;
        const Serial at = recordAndSubmit(d, r, g, 0, *frame, [&](List& l, uint32_t p, Frame&) {
            if (p == 1) return l.handOff(p);
            PassEncoder* e = l.compute(p);
            if (!e) return false;
            PlanesPush x;
            x.width = w, x.height = h, x.salt = salt, x.bits = bits, x.luma = e->handle(0), x.chroma = e->handle(1);
            e->dispatch(write.get(), &x, sizeof x, (w + 7) / 8, (h + 7) / 8);
            e->end();
            return true;
        });
        EXPECT_NE(at, 0u) << r->refusal();
        return at;
    }
    // The same, waited for and given to its consumer.
    void give(const std::shared_ptr<Surface>& s, uint32_t salt) {
        std::shared_ptr<Frame> frame;
        const Serial at = submit(s, salt, frame);
        ASSERT_NE(at, 0u);
        ASSERT_EQ(outcomeOf(d, at), Outcome::Completed);
        EXPECT_TRUE(s->give());
        frame->release();
    }
};

TEST(Import, ASurfaceIsWrittenGivenAndWrittenAgainOnlyOnceReleased) {
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    constexpr uint32_t kW = 64, kH = 32;
    Frames f(*d, k, kW, kH);
    std::vector<PlaneDesc> planes(2);
    planes[0].texture = f.g.slots[f.luma].texture, planes[1].texture = f.g.slots[f.chroma].texture;
    const std::shared_ptr<Surface> s = detail::coreOf(*d).makeSurface(planes, "two planes").surface;
    ASSERT_TRUE(s);
    auto write = k.compute(shaders::basics(), "csWrite");
    for (uint32_t round = 0; round < 3; ++round) {
        const Busy busy = submitBusy(*d, *write);  // the frame waits behind it on the queue
        std::shared_ptr<Frame> frame;
        const Serial at = f.submit(s, round, frame);
        ASSERT_NE(at, 0u);
        const bool given = s->give();
        if (d->finished() < at) EXPECT_FALSE(given) << "given before its frame was written";
        ASSERT_EQ(outcomeOf(*d, at), Outcome::Completed);
        if (!given) EXPECT_TRUE(s->give());
        frame->release();
        EXPECT_EQ(s->state(), SurfaceState::ConsumerHeld);
        const Admission a = f.admit(s);
        EXPECT_FALSE(a.frame) << "admitted on a surface its consumer holds";
        EXPECT_EQ(a.refused.obstacle(), RoomObstacle::Surface);
        EXPECT_TRUE(s->released());
    }
    EXPECT_EQ(d->errorCount(), 0u);
}

#if defined(__APPLE__)
// A Core Foundation reference, released with it.
template <class T>
struct Cf {
    T ref = nullptr;
    Cf(T r = nullptr) : ref(r) {}
    Cf(Cf&& o) noexcept : ref(std::exchange(o.ref, nullptr)) {}
    Cf& operator=(Cf&&) = delete;
    ~Cf() {
        if (ref) CFRelease(ref);
    }
};
Cf<CFNumberRef> number(int32_t v) { return CFNumberCreate(nullptr, kCFNumberSInt32Type, &v); }
Cf<CFDictionaryRef> dictionary(const std::vector<std::pair<const void*, const void*>>& kv) {
    std::vector<const void*> k, v;
    for (const auto& [a, b] : kv) k.push_back(a), v.push_back(b);
    return CFDictionaryCreate(nullptr, k.data(), v.data(), CFIndex(kv.size()), &kCFTypeDictionaryKeyCallBacks,
                              &kCFTypeDictionaryValueCallBacks);
}

// The pixel format of the encoder's own memory for samples of this many bits: '420v' or 'x420'.
int32_t formatOf(uint32_t bits) {
    return int32_t(bits == 10 ? kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange
                              : kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange);
}

// `count` buffers of a pixel-buffer pool of such IOSurfaces, as VideoToolbox's session makes its own.
std::vector<Cf<CVPixelBufferRef>> pooled(uint32_t w, uint32_t h, uint32_t count, uint32_t bits) {
    const auto format = number(formatOf(bits)), width = number(int32_t(w)), height = number(int32_t(h));
    const auto empty = dictionary({});
    const auto attributes = dictionary({{kCVPixelBufferPixelFormatTypeKey, format.ref},
                                        {kCVPixelBufferWidthKey, width.ref},
                                        {kCVPixelBufferHeightKey, height.ref},
                                        {kCVPixelBufferIOSurfacePropertiesKey, empty.ref},
                                        {kCVPixelBufferMetalCompatibilityKey, kCFBooleanTrue}});
    std::vector<Cf<CVPixelBufferRef>> out;
    CVPixelBufferPoolRef pool = nullptr;
    EXPECT_EQ(CVPixelBufferPoolCreate(nullptr, nullptr, attributes.ref, &pool), kCVReturnSuccess);
    const Cf<CVPixelBufferPoolRef> owned(pool);
    for (uint32_t i = 0; pool && i < count; ++i) {
        CVPixelBufferRef pb = nullptr;
        EXPECT_EQ(CVPixelBufferPoolCreatePixelBuffer(nullptr, pool, &pb), kCVReturnSuccess);
        if (pb) out.emplace_back(pb);
    }
    return out;
}

// The consumer's read: the planes as the CPU sees them, rows packed, luma then chroma.
std::vector<uint8_t> read(IOSurfaceRef io, uint32_t w, uint32_t h, uint32_t bits) {
    const size_t line = size_t(w) * (bits == 10 ? 2 : 1);
    std::vector<uint8_t> v(line * h * 3 / 2);
    EXPECT_EQ(IOSurfaceLock(io, kIOSurfaceLockReadOnly, nullptr), 0);
    for (size_t p = 0; p < 2; ++p) {
        const auto* base = static_cast<const uint8_t*>(IOSurfaceGetBaseAddressOfPlane(io, p));
        const size_t row = IOSurfaceGetBytesPerRowOfPlane(io, p);
        for (size_t y = 0; y < (p ? h / 2 : h); ++y)
            std::memcpy(v.data() + (p ? line * h : 0) + y * line, base + y * row, line);
    }
    EXPECT_EQ(IOSurfaceUnlock(io, kIOSurfaceLockReadOnly, nullptr), 0);
    return v;
}
// What csPlanes writes for `salt`, in the same order.
std::vector<uint8_t> planesOf(uint32_t w, uint32_t h, uint32_t salt, uint32_t bits) {
    std::vector<uint8_t> v;
    v.reserve(size_t(w) * h * 3 / 2 * (bits == 10 ? 2 : 1));
    const auto sample = [&](uint32_t c) {
        if (bits == 10) v.push_back(uint8_t(c << 6)), v.push_back(uint8_t((c & 1023) >> 2));
        else v.push_back(uint8_t(c));
    };
    for (uint32_t y = 0; y < h; ++y)
        for (uint32_t x = 0; x < w; ++x) sample(mix(x, y, salt, 0));
    for (uint32_t y = 0; y < h; y += 2)
        for (uint32_t x = 0; x < w; x += 2) {
            const uint32_t c = mix(x, y, salt, 1);
            sample(c), sample(c >> bits);
        }
    return v;
}

void theConsumerReadsTheFramesBytes(uint32_t bits) {
    PLD_GPU_OPEN(d, testkit::options());
    if (!(d->facts().encoderInterop & kInteropVideoToolbox)) GTEST_SKIP() << "this device imports no IOSurface";
    PLD_GPU_COMPARES_KERNEL_BYTES(*d);
    Kernels k(*d);
    constexpr uint32_t kW = 1920, kH = 1080;  // a frame's whole extent, so a page or a tail left behind would show
    Frames f(*d, k, kW, kH, bits);
    const auto buffers = pooled(kW, kH, 2, bits);
    ASSERT_EQ(buffers.size(), 2u);
    const uint64_t before = d->surfaceBudget().used();
    std::vector<IOSurfaceRef> io;
    std::vector<std::shared_ptr<Surface>> ring;
    uint64_t held = 0;
    for (const auto& pb : buffers) {
        io.push_back(CVPixelBufferGetIOSurface(pb.ref));
        ASSERT_TRUE(io.back());
        ImportedSurface x = importSurface(*d, io.back(), "ring " + std::to_string(ring.size()));
        ASSERT_TRUE(x.surface) << x.what;
        held += (IOSurfaceGetAllocSize(io.back()) + 255) / 256 * 256;
        EXPECT_EQ(importSurface(*d, io.back(), "again").surface, x.surface);
        ring.push_back(std::move(x.surface));
    }
    EXPECT_NE(ring[0], ring[1]);
    EXPECT_EQ(d->surfaceBudget().used() - before, held);
    for (uint32_t round = 0; round < 6; ++round) {
        const size_t i = round % 2;
        ASSERT_NO_FATAL_FAILURE(f.give(ring[i], 100 + round));
        // Held by its consumer: no frame can be admitted to write it, and the other surface's frames leave it alone.
        EXPECT_FALSE(f.admit(ring[i]).frame);
        ASSERT_NO_FATAL_FAILURE(f.give(ring[1 - i], 200 + round));
        EXPECT_TRUE(read(io[i], kW, kH, bits) == planesOf(kW, kH, 100 + round, bits)) << "round " << round;
        EXPECT_TRUE(read(io[1 - i], kW, kH, bits) == planesOf(kW, kH, 200 + round, bits)) << "round " << round;
        for (auto& s : ring) EXPECT_TRUE(s->released());
    }
    // The control: a consumer that says "released" before it has read finds the next frame's bytes.
    ASSERT_NO_FATAL_FAILURE(f.give(ring[0], 300));
    EXPECT_TRUE(ring[0]->released());
    ASSERT_NO_FATAL_FAILURE(f.give(ring[0], 301));
    EXPECT_FALSE(read(io[0], kW, kH, bits) == planesOf(kW, kH, 300, bits));
    EXPECT_TRUE(read(io[0], kW, kH, bits) == planesOf(kW, kH, 301, bits));
    EXPECT_TRUE(ring[0]->released());
    // The surfaces go: the budget has its room again, and the memory is its owner's still, and imported anew.
    ring.clear();
    EXPECT_EQ(d->surfaceBudget().used(), before);
    EXPECT_TRUE(d->reclaim());
    EXPECT_TRUE(read(io[0], kW, kH, bits) == planesOf(kW, kH, 301, bits)) << "its memory went with the surface";
    ImportedSurface again = importSurface(*d, io[0], "anew");
    ASSERT_TRUE(again.surface) << again.what;
    ASSERT_NO_FATAL_FAILURE(f.give(again.surface, 302));
    EXPECT_TRUE(read(io[0], kW, kH, bits) == planesOf(kW, kH, 302, bits));
    EXPECT_TRUE(again.surface->released());
    EXPECT_EQ(d->errorCount(), 0u);
}

TEST(Import, TheConsumerReadsTheFramesBytesAndNoFrameWritesASurfaceItHolds) { theConsumerReadsTheFramesBytes(8); }
// Each sample's two low bits among them: the pattern's ten bits all vary.
TEST(Import, TheConsumerReadsTheFramesTenBitSamples) { theConsumerReadsTheFramesBytes(10); }

// A 64 x 32 IOSurface of this pixel format, its planes of these elements and the second of this extent.
Cf<IOSurfaceRef> biplanar(int32_t chromaWidth, int32_t chromaHeight, int32_t chromaElement, int32_t lumaElement = 1,
                          int32_t pixels = formatOf(8)) {
    const auto format = number(pixels), w = number(64), h = number(32);
    const auto cw = number(chromaWidth), ch = number(chromaHeight), ce = number(chromaElement), le = number(lumaElement);
    const auto luma = dictionary({{kIOSurfacePlaneWidth, w.ref},
                                  {kIOSurfacePlaneHeight, h.ref},
                                  {kIOSurfacePlaneBytesPerElement, le.ref}});
    const auto chroma = dictionary({{kIOSurfacePlaneWidth, cw.ref},
                                    {kIOSurfacePlaneHeight, ch.ref},
                                    {kIOSurfacePlaneBytesPerElement, ce.ref}});
    const void* both[] = {luma.ref, chroma.ref};
    const Cf<CFArrayRef> planes(CFArrayCreate(nullptr, both, 2, &kCFTypeArrayCallBacks));
    const auto properties = dictionary({{kIOSurfaceWidth, w.ref},
                                        {kIOSurfaceHeight, h.ref},
                                        {kIOSurfacePixelFormat, format.ref},
                                        {kIOSurfacePlaneInfo, planes.ref}});
    return IOSurfaceCreate(properties.ref);
}

TEST(Import, AnIOSurfaceTheLayerDoesNotTakeIsRefusedByName) {
    PLD_GPU_OPEN(d, testkit::options());
    const auto format = number(int32_t(kCVPixelFormatType_32BGRA)), side = number(16), element = number(4);
    const auto properties = dictionary({{kIOSurfaceWidth, side.ref},
                                        {kIOSurfaceHeight, side.ref},
                                        {kIOSurfaceBytesPerElement, element.ref},
                                        {kIOSurfacePixelFormat, format.ref}});
    const Cf<IOSurfaceRef> bgra(IOSurfaceCreate(properties.ref));
    ASSERT_TRUE(bgra.ref);
    const bool can = d->facts().encoderInterop & kInteropVideoToolbox;
    // A format's name alone does not make its planes: a texture of the format's would reach past these ones' memory, or
    // read it as another's.
    const auto wide = biplanar(64, 16, 2), tall = biplanar(32, 32, 2), thin = biplanar(32, 16, 1), good = biplanar(32, 16, 2);
    ASSERT_TRUE(wide.ref && tall.ref && thin.ref && good.ref);
    // At 10 bits: elements of 8, and the format of full range, which no encoder here is given.
    const auto eight = biplanar(32, 16, 2, 1, formatOf(10)), goodTen = biplanar(32, 16, 4, 2, formatOf(10)),
               full = biplanar(32, 16, 4, 2, int32_t(kCVPixelFormatType_420YpCbCr10BiPlanarFullRange));
    ASSERT_TRUE(eight.ref && goodTen.ref && full.ref);
    if (can)
        for (IOSurfaceRef own : {good.ref, goodTen.ref})
            EXPECT_TRUE(importSurface(*d, own, "good").surface) << "the case's own form is refused";
    for (const auto& [memory, why] : {std::pair<IOSurfaceRef, const char*>{bgra.ref, "an IOSurface of pixel format 'BGRA'"},
                                      std::pair<IOSurfaceRef, const char*>{nullptr, "no IOSurface"},
                                      std::pair<IOSurfaceRef, const char*>{wide.ref, "plane 1 is 64x16 of 2-byte elements"},
                                      std::pair<IOSurfaceRef, const char*>{tall.ref, "plane 1 is 32x32 of 2-byte elements"},
                                      std::pair<IOSurfaceRef, const char*>{thin.ref, "plane 1 is 32x16 of 1-byte elements"},
                                      std::pair<IOSurfaceRef, const char*>{eight.ref, "plane 0 is 64x32 of 1-byte elements"},
                                      std::pair<IOSurfaceRef, const char*>{full.ref, "an IOSurface of pixel format 'xf20'"}}) {
        const ImportedSurface x = importSurface(*d, memory, "bad");
        EXPECT_FALSE(x.surface);
        EXPECT_TRUE(x.refused.never());
        EXPECT_EQ(x.what.find(std::string("surface 'bad': ") + (can ? why : "this device imports no IOSurface")), 0u) << x.what;
    }
    EXPECT_EQ(d->errorCount(), 0u);
}
#endif

}  // namespace
}  // namespace palladion::gpu::battery
