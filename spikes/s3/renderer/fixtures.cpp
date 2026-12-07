// Fixtures with closed-form expected results, replayed through the same renderer as W-3d.
// All run at 1920x1080 with an identity view-projection: vertices are given in pixels and converted to clip space,
// depth is the reversed-Z clip depth itself (greater = nearer), every draw is unlit.
//
//  f12           the 12-layer fixture: 12 translucent quads whose depth order is scrambled against draw order,
//                three of them coplanar (one mesh, bit-identical vertices, three distinct draws), nested rectangles
//                so the layer count varies over the image, the nearest layer DisplayReferred, an opaque backdrop and
//                an opaque quad in the middle of the stack. Checked against a CPU reference that sorts by
//                (depth, draw id) and composites front to back.
//  tm-mean       two shutter steps with radiance 0.2 and 3.8: the view transform must see their mean (TM(2) = 0.75),
//                not be averaged itself (0.574).
//  swap-steps-a  root I4's two-sample counterexample across shutter steps: white backdrop behind an opaque white
//                overlay in one step, uncovered black in the other -> 0.50.
//  swap-steps-b  the backdrops swapped -> 1.00. (An uncorrelated resolve returns 0.875 for both.)
//  swap-pixel-a  the same counterexample inside one pixel: a white backdrop covers the left half of pixel column 960
//                (3D samples 0 and 2 at 4x; 1, 3, 4 and 5 at 8x), an opaque white overlay covers the same half -> 0.50.
//  swap-pixel-b  the overlay covers the other half -> 1.00.
#include "renderer.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>

namespace s3 {
namespace {

constexpr uint32_t W = 1920, H = 1080;

struct Quad { float x0, y0, x1, y1, z; };

struct Builder {
    w3d::DisplayList L;
    std::vector<Quad> quads;   // mesh index -> quad
    uint32_t addMesh(Quad q) {
        uint32_t base = uint32_t(L.vertices.size());
        auto v = [&](float x, float y) {
            w3d::Vertex vx{};
            vx.pos[0] = x / float(W) * 2.0f - 1.0f;
            vx.pos[1] = 1.0f - y / float(H) * 2.0f;
            vx.pos[2] = q.z;
            vx.nrm[2] = 1.0f;
            L.vertices.push_back(vx);
        };
        v(q.x0, q.y1); v(q.x1, q.y1); v(q.x1, q.y0); v(q.x0, q.y0);   // counter-clockwise with y up
        uint32_t first = uint32_t(L.indices.size());
        for (uint32_t i : {0u, 1u, 2u, 0u, 2u, 3u}) L.indices.push_back(i);
        L.meshes.push_back({first, 6, int32_t(base), 4});
        quads.push_back(q);
        return uint32_t(L.meshes.size() - 1);
    }
    uint32_t addDraw(uint32_t mesh, uint32_t flags, float r, float g, float b, float a) {
        w3d::Draw d{};
        d.mesh = mesh;
        d.kind = w3d::kLitSurface;
        d.flags = flags | w3d::kUnlit;
        d.entityId = uint32_t(L.draws.size()) + 1;
        d.baseColor[0] = r; d.baseColor[1] = g; d.baseColor[2] = b; d.baseColor[3] = a;
        d.roughness = 1.0f;
        L.draws.push_back(d);
        return uint32_t(L.draws.size() - 1);
    }
    // visible[step][draw]; overlays[step] (all steps carry the same number of items).
    void finish(const std::vector<std::vector<bool>>& visible, const std::vector<std::vector<w3d::Overlay>>& overlays) {
        const uint32_t steps = uint32_t(visible.size());
        L.header = {};
        L.header.fps = 60;
        L.header.frameCount = 1;
        L.header.stepsPerFrame = steps;
        L.header.drawCount = uint32_t(L.draws.size());
        L.header.overlayCount = overlays.empty() ? 0 : uint32_t(overlays[0].size());
        L.header.shutterFraction = 0.5f;
        for (uint32_t k = 0; k < steps; ++k) {
            w3d::StepHeader sh{};
            for (int i = 0; i < 4; ++i) sh.viewProj[i * 5] = 1.0f;
            sh.lightDir[2] = 1.0f;
            sh.exposure = 1.0f;
            const uint8_t* p = reinterpret_cast<const uint8_t*>(&sh);
            L.frames.insert(L.frames.end(), p, p + sizeof sh);
            for (uint32_t d = 0; d < L.draws.size(); ++d) {
                float m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
                if (!visible[k][d]) m[12] = 8.0f;   // moved out of the clip volume for this step
                p = reinterpret_cast<const uint8_t*>(m);
                L.frames.insert(L.frames.end(), p, p + sizeof m);
            }
            if (L.header.overlayCount) {
                p = reinterpret_cast<const uint8_t*>(overlays[k].data());
                L.frames.insert(L.frames.end(), p, p + overlays[k].size() * sizeof(w3d::Overlay));
            }
        }
    }
};

w3d::Overlay overlayRect(float x0, float y0, float x1, float y1, float opacity) {
    w3d::Overlay o{};
    o.x0 = x0; o.y0 = y0; o.x1 = x1; o.y1 = y1;
    o.color[0] = o.color[1] = o.color[2] = 1.0f;
    o.color[3] = opacity;
    o.glyph = 0xFFFFFFFFu;
    o.entityId = 1000;
    return o;
}

float toneMap(float x) { return std::min(1.0f, std::max(0.0f, x * (1.0f + x / 16.0f) / (1.0f + x))); }
float srgbEncode(float c) { return c > 0.0031308f ? 1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f : c * 12.92f; }
int code(float linear) { return int(std::lround(srgbEncode(std::min(1.0f, std::max(0.0f, linear))) * 255.0f)); }

std::string fmt(const char* f, ...) {
    char b[1024];
    va_list ap;
    va_start(ap, f);
    vsnprintf(b, sizeof b, f, ap);
    va_end(ap);
    return b;
}

TranspVariant gVariant;   // the variant runFixture was called with

struct Rendered { bool ok = false; FrameOutput out; FrameStats stats; double gpuBest = 0, gpuMean = 0, peelMs = 0; };
uint32_t gSamples = 4;   // MSAA count of the fixture run (runFixture's argument)

Rendered render(rhi::Device* dev, app::ShaderLib* lib, const w3d::DisplayList& L, Technique t) {
    RenderOptions opt;
    opt.samples = gSamples;
    opt.width = W; opt.height = H;
    opt.technique = t;
    opt.variant = gVariant;
    opt.steps = L.header.stepsPerFrame;
    opt.background[0] = opt.background[1] = opt.background[2] = 0.0f;
    opt.keepFloat = true;
    opt.abufNodeBytes = 128ull << 20;   // the core-WebGPU binding limit, so every backend runs the same banding
    if (gVariant.slots) opt.abufNodeBytes = uint64_t(W) * H * gVariant.slots * 32 + (64ull << 20);   // native: the slots plus 64 MiB of pool
    // Timing runs: S3_FIX_ABUF_MIB / S3_FIX_BANDS set the A-buffer node budget and the initial band count (so no
    // retry is timed), S3_FIX_REPEAT renders the frame several times and keeps the fastest GPU time.
    if (const char* v = getenv("S3_FIX_ABUF_MIB")) opt.abufNodeBytes = uint64_t(atof(v) * 1048576.0);
    if (const char* v = getenv("S3_FIX_BANDS")) opt.abufBands = uint32_t(atoi(v));
    opt.halfShading = getenv("S3_FIX_HALF") != nullptr;   // A-buffer build shading in half precision
    // Tile techniques: S3_FIX_TILE_K forces overflow (K = 1 sends all but one fragment of a sample to the overflow
    // list), S3_FIX_TILE_NEAREST selects the other eviction policy, S3_FIX_TILE_STORED the stored form in tilec.
    if (const char* v = getenv("S3_FIX_TILE_K")) opt.tileK = uint32_t(atoi(v));
    if (const char* v = getenv("S3_FIX_TILE_BLOCK")) opt.tileBlock = uint32_t(atoi(v));
    if (const char* v = getenv("S3_FIX_TILE_STRIPES")) opt.tileStripes = uint32_t(atoi(v));
    opt.tileNearest = getenv("S3_FIX_TILE_NEAREST") != nullptr;
    opt.tileStored = getenv("S3_FIX_TILE_STORED") != nullptr;
    const int repeat = getenv("S3_FIX_REPEAT") ? atoi(getenv("S3_FIX_REPEAT")) : 1;
    Rendered r;
    Renderer ren(dev, lib, &L, opt);
    if (!ren.ok()) return r;
    double best = 1e300, sum = 0;
    for (int k = 0; k < repeat; ++k) {
        r.ok = ren.renderFrame(0, r.out, r.stats) && ren.ok();
        if (!r.ok) return r;
        if (k > 0 || repeat == 1) { best = std::min(best, r.stats.gpuMsTotal); sum += r.stats.gpuMsTotal; }
    }
    r.gpuBest = best;
    r.gpuMean = sum / std::max(1, repeat - 1);
    r.peelMs = r.stats.gpuMs.count("peel") ? r.stats.gpuMs["peel"] : 0.0;
    return r;
}

// ---- f12 -------------------------------------------------------------------------------------------------
struct F12Layer { Quad q; float rgba[4]; bool display; };

FixtureResult runF12(rhi::Device* dev, app::ShaderLib* lib, Technique t, const std::function<void(const std::string&, uint32_t, uint32_t, const std::vector<uint8_t>&)>& dump) {
    Builder b;
    const Quad backdrop{200, 100, 1720, 980, 0.05f}, wall{960, 0, 1920, 1080, 0.5f};
    const float backRGB[3] = {0.30f, 0.25f, 0.20f}, wallRGB[3] = {0.05f, 0.60f, 0.90f};
    b.addDraw(b.addMesh(backdrop), 0, backRGB[0], backRGB[1], backRGB[2], 1.0f);                // draw 0
    b.addDraw(b.addMesh(wall), 0, wallRGB[0], wallRGB[1], wallRGB[2], 1.0f);                    // draw 1
    // Draw order (index) against depth order (z): scrambled. Layers 4, 5 and 6 are coplanar and share one mesh.
    const F12Layer layers[12] = {
        {{120, 80, 1800, 1000, 0.30f}, {0.90f, 0.20f, 0.10f, 0.40f}, false},
        {{240, 160, 1680, 920, 0.80f}, {0.10f, 0.80f, 0.20f, 0.35f}, false},
        {{360, 40, 1560, 1040, 0.55f}, {0.20f, 0.30f, 0.95f, 0.50f}, false},
        {{40, 240, 1880, 840, 0.20f}, {0.95f, 0.85f, 0.10f, 0.45f}, false},
        {{480, 200, 1440, 880, 0.70f}, {1.00f, 0.05f, 0.05f, 0.50f}, false},
        {{480, 200, 1440, 880, 0.70f}, {0.05f, 1.00f, 0.05f, 0.50f}, false},
        {{480, 200, 1440, 880, 0.70f}, {0.05f, 0.05f, 1.00f, 0.50f}, false},
        {{600, 120, 1320, 960, 0.40f}, {0.80f, 0.10f, 0.80f, 0.30f}, false},
        {{720, 320, 1200, 760, 0.90f}, {0.90f, 0.90f, 0.90f, 0.40f}, true},      // nearest, DisplayReferred
        {{160, 360, 1760, 720, 0.10f}, {0.10f, 0.70f, 0.70f, 0.60f}, false},
        {{680, 280, 1240, 800, 0.60f}, {2.50f, 1.20f, 0.30f, 0.25f}, false},     // radiance above 1
        {{760, 400, 1160, 680, 0.45f}, {0.40f, 0.40f, 0.40f, 0.70f}, false},
    };
    uint32_t shared = 0;
    for (int i = 0; i < 12; ++i) {
        uint32_t mesh = (i == 5 || i == 6) ? shared : b.addMesh(layers[i].q);
        if (i == 4) shared = mesh;
        b.addDraw(mesh, w3d::kTranslucent | (layers[i].display ? w3d::kDisplayReferred : 0), layers[i].rgba[0], layers[i].rgba[1], layers[i].rgba[2], layers[i].rgba[3]);
    }
    b.finish({std::vector<bool>(14, true)}, {});
    Rendered r = render(dev, lib, b.L, t);
    FixtureResult res;
    if (!r.ok) { res.pass = false; res.report = "render failed"; return res; }
    dump("f12", W, H, r.out.rgba8);

    // CPU reference at pixel centres (every edge lies on a pixel boundary, so all samples of a pixel agree, at 4x and 8x).
    auto inside = [](const Quad& q, float x, float y) { return x > q.x0 && x < q.x1 && y > q.y0 && y < q.y1; };
    uint64_t bad8 = 0, badEntity = 0, badFloat = 0;
    int max8 = 0;
    double maxFloat = 0;
    uint32_t maxLayers = 0;
    for (uint32_t y = 0; y < H; ++y)
        for (uint32_t x = 0; x < W; ++x) {
            const float px = float(x) + 0.5f, py = float(y) + 0.5f;
            float op[3] = {0, 0, 0}, oz = 0.0f;
            uint32_t entity = 0;
            if (inside(backdrop, px, py)) { memcpy(op, backRGB, 12); oz = backdrop.z; entity = 1; }
            if (inside(wall, px, py)) { memcpy(op, wallRGB, 12); oz = wall.z; entity = 2; }
            int order[12], n = 0;
            for (int i = 0; i < 12; ++i)
                if (inside(layers[i].q, px, py) && layers[i].q.z >= oz) order[n++] = i;
            std::sort(order, order + n, [&](int a, int c) { return layers[a].q.z != layers[c].q.z ? layers[a].q.z > layers[c].q.z : a > c; });
            maxLayers = std::max(maxLayers, uint32_t(n));
            float accL[4] = {0, 0, 0, 0}, accD[4] = {0, 0, 0, 0};
            for (int k = 0; k < n; ++k) {
                const F12Layer& l = layers[order[k]];
                float* acc = l.display ? accD : accL;
                const float tr = 1.0f - acc[3];
                for (int c = 0; c < 3; ++c) acc[c] += tr * l.rgba[c] * l.rgba[3];
                acc[3] += tr * l.rgba[3];
            }
            if (n) entity = uint32_t(order[0]) + 3;
            const float w3 = 1.0f - accD[3];
            const size_t i = size_t(y) * W + x;
            for (int c = 0; c < 3; ++c) {
                const float Ls = accL[c] + (1.0f - accL[3]) * op[c];
                const float s3 = w3 * Ls;
                const float lin = accD[c] + w3 * toneMap(w3 > 0.0f ? s3 / w3 : 0.0f);
                const int d = std::abs(code(lin) - int(r.out.rgba8[i * 4 + c]));
                max8 = std::max(max8, d);
                if (d > 1) bad8++;
                const double eo = std::fabs(double(r.out.ow[i * 4 + c]) - double(accD[c])), es = std::fabs(double(r.out.s[i * 4 + c]) - double(s3)) / std::max(1.0, double(s3));
                maxFloat = std::max({maxFloat, eo, es});
                if (eo > 0.01 || es > 0.01) badFloat++;
            }
            const double ew = std::fabs(double(r.out.ow[i * 4 + 3]) - double(w3));
            maxFloat = std::max(maxFloat, ew);
            if (ew > 0.01) badFloat++;
            if (r.out.entity[i] != entity) badEntity++;
        }
    const bool entityChecked = t != Technique::Dual;   // dual depth peeling keeps no frontmost key
    res.pass = bad8 == 0 && badFloat == 0 && (!entityChecked || badEntity == 0) && r.stats.edgePixels == 0 && r.stats.maxDepthComplexity == maxLayers;
    res.report = fmt("pixels off by >1 code: %llu (max %d) | float values off by >1%%: %llu (max %.5f) | entity mismatches: %llu%s | depth complexity GPU %u, reference %u | "
                     "layers/passes %u | unresolved pixels %u | bands %u nodes %llu retries %u | gpu best %.2f mean %.2f ms (transparency phase, last run: %.2f; build %.2f resolve %.2f resolve3d %.2f)",
                     (unsigned long long)bad8, max8, (unsigned long long)badFloat, maxFloat, (unsigned long long)badEntity, entityChecked ? "" : " (not tracked)",
                     r.stats.maxDepthComplexity, maxLayers, r.stats.layersRendered, r.stats.edgePixels, r.stats.abufBands, (unsigned long long)r.stats.abufNodes, r.stats.abufRetries, r.gpuBest, r.gpuMean, r.peelMs,
                     r.stats.gpuMs.count("peel.build") ? r.stats.gpuMs.at("peel.build") : 0.0, r.stats.gpuMs.count("peel.resolve") ? r.stats.gpuMs.at("peel.resolve") : 0.0,
                     r.stats.gpuMs.count("resolve3d") ? r.stats.gpuMs.at("resolve3d") : 0.0);
    return res;
}

// ---- constant-colour fixtures ----------------------------------------------------------------------------
struct Probe { uint32_t x, y; float expected; };

FixtureResult checkProbes(const std::string& name, const Rendered& r, std::initializer_list<Probe> probes, int expectUnresolved, float uncorrelated) {
    FixtureResult res;
    if (!r.ok) { res.pass = false; res.report = "render failed"; return res; }
    for (const Probe& p : probes) {
        // Every pixel of the probe's column must hold the same value.
        int lo = 255, hi = 0;
        for (uint32_t y = 0; y < H; ++y) {
            const uint8_t* px = &r.out.rgba8[(size_t(y) * W + p.x) * 4];
            for (int c = 0; c < 3; ++c) { lo = std::min(lo, int(px[c])); hi = std::max(hi, int(px[c])); }
        }
        const int want = code(p.expected);
        const bool good = std::abs(lo - want) <= 1 && std::abs(hi - want) <= 1;
        res.pass = res.pass && good;
        res.report += fmt("x=%u: expected %.3f (code %d), got code %d..%d%s | ", p.x, p.expected, want, lo, hi, good ? "" : " MISMATCH");
    }
    if (expectUnresolved >= 0) {
        res.pass = res.pass && int(r.stats.edgePixels) == expectUnresolved;
        res.report += fmt("unresolved pixels %u (expected %d) | ", r.stats.edgePixels, expectUnresolved);
    }
    if (uncorrelated >= 0.0f) res.report += fmt("an uncorrelated resolve would give %.3f (code %d)", uncorrelated, code(uncorrelated));
    return res;
}

} // namespace

std::vector<std::string> fixtureNames() { return {"f12", "tm-mean", "swap-steps-a", "swap-steps-b", "swap-pixel-a", "swap-pixel-b"}; }

FixtureResult runFixture(const std::string& name, rhi::Device* dev, app::ShaderLib* lib, Technique t,
                         const std::function<void(const std::string&, uint32_t, uint32_t, const std::vector<uint8_t>&)>& dump, uint32_t samples) {
    gSamples = samples;
    if (name == "f12") return runF12(dev, lib, t, dump);
    const Quad full{0, 0, float(W), float(H), 0.5f};
    Builder b;
    Rendered r;
    FixtureResult res;
    if (name == "tm-mean") {
        b.addDraw(b.addMesh(full), 0, 0.2f, 0.2f, 0.2f, 1.0f);
        b.addDraw(b.addMesh(full), 0, 3.8f, 3.8f, 3.8f, 1.0f);
        b.finish({{true, false}, {false, true}}, {});
        r = render(dev, lib, b.L, t);
        res = checkProbes(name, r, {{100, 0, toneMap(2.0f)}, {1800, 0, toneMap(2.0f)}}, 0, -1.0f);
        res.report += fmt("the mean of the tone-mapped steps would be %.3f (code %d)", 0.5f * (toneMap(0.2f) + toneMap(3.8f)), code(0.5f * (toneMap(0.2f) + toneMap(3.8f))));
    } else if (name == "swap-steps-a" || name == "swap-steps-b") {
        // Step 0 shows the white backdrop (radiance 4, TM = 1), step 1 the black background.
        const bool a = name == "swap-steps-a";
        b.addDraw(b.addMesh(full), 0, 4.0f, 4.0f, 4.0f, 1.0f);
        b.finish({{true}, {false}}, {{overlayRect(0, 0, float(W), float(H), a ? 1.0f : 0.0f)}, {overlayRect(0, 0, float(W), float(H), a ? 0.0f : 1.0f)}});
        r = render(dev, lib, b.L, t);
        res = checkProbes(name, r, {{100, 0, a ? 0.5f : 1.0f}, {1800, 0, a ? 0.5f : 1.0f}}, 0, 0.5f + 0.5f * toneMap(2.0f));
    } else if (name == "swap-pixel-a" || name == "swap-pixel-b") {
        const bool a = name == "swap-pixel-a";
        const float edge = 960.5f;
        b.addDraw(b.addMesh({0, 0, edge, float(H), 0.5f}), 0, 4.0f, 4.0f, 4.0f, 1.0f);
        b.finish({{true}}, {{a ? overlayRect(0, 0, edge, float(H), 1.0f) : overlayRect(edge, 0, float(W), float(H), 1.0f)}});
        r = render(dev, lib, b.L, t);
        res = checkProbes(name, r, {{959, 0, 1.0f}, {960, 0, a ? 0.5f : 1.0f}, {961, 0, a ? 0.0f : 1.0f}}, int(H), 0.5f + 0.5f * toneMap(2.0f));
    } else {
        res.pass = false;
        res.report = "unknown fixture";
        return res;
    }
    if (r.ok) dump(name, W, H, r.out.rgba8);
    return res;
}

FixtureResult runFixture(const std::string& name, rhi::Device* dev, app::ShaderLib* lib, Technique t, const TranspVariant& v,
                         const std::function<void(const std::string&, uint32_t, uint32_t, const std::vector<uint8_t>&)>& dump, uint32_t samples) {
    gVariant = v;
    FixtureResult r = runFixture(name, dev, lib, t, dump, samples);
    gVariant = TranspVariant{};
    return r;
}

} // namespace s3
