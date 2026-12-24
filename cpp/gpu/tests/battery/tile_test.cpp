// Tile kernels in a Render pass (gpu.h, PassEncoder::tile) on a device that has them: two RGBA32Uint targets and a depth
// target of 4 samples that live in tile memory alone, a fragment that reads the sample it draws into, a kernel that
// reads every sample at the pass's end and what the fragments wrote to device memory, and sample 0 of the depth written to a texture (Attachment::resolve), at each
// tile size DeviceFacts::tile states. On a device without them the cases skip, naming why.
#include "battery.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace palladion::gpu::battery {
namespace {

namespace shaders = palladion::gpu::battery;  // the generated modules' namespace

struct TilePush {
    uint64_t dst = 0, notes = 0;
    uint32_t width = 0, height = 0, value = 0;
    float z = 0;
    uint64_t depth = 0;
};
static_assert(sizeof(TilePush) == push::tile::gTile::size && offsetof(TilePush, notes) == push::tile::gTile::offset::notes &&
              offsetof(TilePush, z) == push::tile::gTile::offset::z &&
              offsetof(TilePush, depth) == push::tile::gTile::offset::depth);

const std::vector<Format> kTargets = {Format::RGBA32Uint, Format::RGBA32Uint};

struct Kit {
    std::shared_ptr<Pipeline> cover, many, fold, depth;
};
std::optional<Kit> kit(Device& d) {
    Kernels k(d);
    const auto draw = [&](const char* vs) {
        RenderPipelineDesc r;
        r.module = shaders::tile(), r.vertex = vs, r.fragment = "fsTileAdd", r.samples = 4;
        r.colors = {{kTargets[0]}, {kTargets[1]}};
        r.depth = Format::Depth32Float, r.depthCompare = CompareOp::GreaterEqual, r.depthWrite = true;
        r.label = std::string("tile.") + vs;
        return d.renderPipeline(r);
    };
    Kit out{draw("vsTile"), draw("vsTileMany"), d.tilePipeline({shaders::tile(), "tkTileFold", kTargets, 4, "tile.fold"}),
            k.compute(shaders::tile(), "csTileDepth")};
    if (!out.cover || !out.many || !out.fold || !out.depth) {
        ADD_FAILURE() << "a pipeline was refused";
        return std::nullopt;
    }
    std::printf("[gpu-battery] %s: tile: the kernel takes up to %u threads a tile\n", testkit::executor().c_str(),
                out.fold->groupThreads());
    return out;
}

struct Draw {
    bool many = false;
    uint32_t triangles = 1, value = 0;
    float z = 0;
};
struct Folded {
    std::vector<uint32_t> pixels, depth;  // {fragments, mixes, values, whole samples} a pixel; sample 0's depth
    Outcome outcome = Outcome::Failed;
};

Folded fold(Device& d, const Kit& k, uint32_t w, uint32_t h, uint32_t tileWidth, const std::vector<Draw>& draws,
            bool probe = false) {
    Builder b;
    const auto tex = [&](uint32_t key, uint32_t usage, Format f, uint32_t samples) {
        SlotDecl s;
        s.kind = SlotKind::Texture, s.key = key;
        s.texture.format = f, s.texture.width = w, s.texture.height = h, s.texture.usage = usage, s.texture.samples = samples;
        return b.add(s);
    };
    const uint32_t A = tex(1, kTexColorTarget | kTexTransient, kTargets[0], 4);
    const uint32_t B = tex(2, kTexColorTarget | kTexTransient, kTargets[1], 4);
    const uint32_t Z = tex(3, kTexDepthTarget | kTexTransient, Format::Depth32Float, 4);
    const uint32_t D = tex(4, kTexDepthTarget | kTexSampled, Format::Depth32Float, 1);
    const uint64_t n = uint64_t(w) * h;
    const uint32_t sums = b.readback(n * 16, 5), depths = b.readback(n * 4, 6);
    const uint32_t notes = b.scratch(probe ? 4 : n * 4 * 16);
    const uint32_t p = b.render({{A, W, kStageColorTarget}, {B, W, kStageColorTarget}, {Z, W, kStageDepthTarget},
                                 {D, W, kStageDepthTarget}, {sums, W, kStageTile},
                                 {notes, W, kStageFragment | kStageTile}});
    b.g.passes[p].tileWidth = tileWidth, b.g.passes[p].tileHeight = 16;
    b.compute({{D, R, kStageCompute}, {depths, W, kStageCompute}});
    Folded out;
    Completion c;
    c.outcome = Outcome::Failed;
    RunOptions o;
    o.last = &c, o.mayBeLost = probe;
    auto got = runGraph(d, b.build(),
                        [&](List& l, uint32_t pass, Frame&) {
                            TilePush push;
                            push.width = w, push.height = h;
                            if (pass == 1) {
                                PassEncoder* e = l.compute(pass);
                                if (!e) return false;
                                push.dst = e->address(1), push.depth = e->handle(0);
                                e->dispatch(k.depth.get(), &push, sizeof push, (w + 7) / 8, (h + 7) / 8);
                                e->end();
                                return true;
                            }
                            const Attachment atts[] = {{.use = 0}, {.use = 1}, {.use = 2, .store = false, .resolve = 3}};
                            PassEncoder* e = l.render(pass, atts);
                            if (!e) return false;
                            if (!probe) push.notes = e->address(5);
                            for (const Draw& x : draws) {
                                push.value = x.value, push.z = x.z;
                                e->draw((x.many ? k.many : k.cover).get(), &push, sizeof push, x.triangles * 3);
                            }
                            push.dst = e->address(4);
                            e->tile(k.fold.get(), &push, sizeof push);
                            e->end();
                            return true;
                        },
                        {sums, depths}, o);
    out.outcome = c.outcome;
    if (got.size() == 2) out.pixels = words(got[0]), out.depth = words(got[1]);
    return out;
}

uint32_t bits(float f) {
    uint32_t u;
    std::memcpy(&u, &f, 4);
    return u;
}

TEST(Tile, AKernelReadsEverySampleOfItsPassInTheOrderDrawn) {
    PLD_GPU_OPEN(d, testkit::options());
    if (!d->facts().tile.pixelBytes16x16) GTEST_SKIP() << "the device has no tile kernels (DeviceFacts::tile)";
    const auto k = kit(*d);
    ASSERT_TRUE(k);
    constexpr uint32_t w = 101, h = 45;  // no multiple of a tile
    for (uint32_t tile : {16u, 32u}) {
        // Four samples at 0.25 (value 5); then behind it, so it changes nothing; then three samples nearer, twice.
        const Folded f = fold(*d, *k, w, h, tile,
                              {{false, 1, 5, 0.25f}, {false, 1, 10, 0.125f}, {true, 2 * w * h, 7, 0.5f}});
        ASSERT_EQ(f.pixels.size(), size_t(w) * h * 4) << tile;
        if (!testkit::runsKernels(*d)) continue;
        const uint32_t one = 5, three = (5 * 31 + 7) * 31 + 7;
        uint32_t wrong = 0;
        for (uint32_t i = 0; i < w * h && wrong < 5; ++i) {
            const std::vector<uint32_t> got(f.pixels.begin() + i * 4, f.pixels.begin() + i * 4 + 4);
            const std::vector<uint32_t> want = {4 + 3 * 2, one + 3 * three, 4 * 5 + 3 * 14, 4};
            // Sample 0 of the standard places, (0.375, 0.125), is under vsTileMany's triangle.
            if (got != want || f.depth[i] != bits(0.5f)) {
                ++wrong;
                ADD_FAILURE() << "tiles of " << tile << " x 16, pixel " << i % w << ", " << i / w << ": {" << got[0] << ", "
                              << got[1] << ", " << got[2] << ", " << got[3] << "}, depth " << f.depth[i];
            }
        }
    }
    EXPECT_TRUE(testkit::noErrors(*d));
}

// How many triangles a pass whose targets live in tile memory alone can hold: such a pass is lost when the GPU's memory
// for its geometry runs out before the end, for its tiles cannot be written out and read again. A run of its own
// (PALLADION_GPU_TILE_PROBE=1): at 1080p, twice as many each time, until one is lost or its pixels are wrong. Its line
// says the largest that held; the caller of such a pass bounds its triangles by it (cpp/render/view3d).
TEST(Tile, HowManyTrianglesHold) {
    const char* v = std::getenv("PALLADION_GPU_TILE_PROBE");
    if (!v || std::string(v) != "1") GTEST_SKIP() << "a run of its own: PALLADION_GPU_TILE_PROBE=1";
    PLD_GPU_OPEN(d, testkit::options());
    if (!d->facts().tile.pixelBytes16x16) GTEST_SKIP() << "the device has no tile kernels (DeviceFacts::tile)";
    const auto k = kit(*d);
    ASSERT_TRUE(k);
    constexpr uint32_t w = 1920, h = 1080;
    uint64_t held = 0;
    for (uint32_t n = 1u << 18; n <= 1u << 27; n *= 2) {
        const Folded f = fold(*d, *k, w, h, 32, {{true, n, 7, 0.5f}}, true);
        uint64_t wrong = 0;
        for (uint32_t i = 0; i < w * h && f.pixels.size() == size_t(w) * h * 4; ++i)
            wrong += f.pixels[size_t(i) * 4] != 3 * (n / (w * h) + (i < n % (w * h) ? 1 : 0));
        const bool ok = f.pixels.size() == size_t(w) * h * 4 && f.outcome == Outcome::Completed && !wrong;
        std::printf("[gpu-battery] %s: tile: %u triangles in one pass: %s, %llu pixels wrong\n",
                    testkit::executor().c_str(), n, f.outcome == Outcome::Completed ? "done" : "lost", (unsigned long long)wrong);
        std::fflush(stdout);
        if (!ok) break;
        held = n;
    }
    std::printf("[gpu-battery] %s: tile: %llu triangles held\n", testkit::executor().c_str(), (unsigned long long)held);
}

}  // namespace
}  // namespace palladion::gpu::battery
