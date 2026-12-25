// Acceleration structures and ray queries (gpu.h, "Rays") on a device that has them: what rays meet against the same
// rays asked of the same triangles on the CPU; a refitted structure against a rebuilt one; compacted and kept ones over
// frames in flight; memory refused in the middle of a build and a device lost under one. On a device without them the
// cases skip, naming why, and the refusals are checked by name. The timed row (RaysCost) runs where
// PALLADION_GPU_RAYS_COST=1 asks. On a device that runs no kernels the flows run and nothing asked is compared.
#include "flow.h"

#include "../../src/core.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <random>

namespace palladion::gpu::battery {
namespace {

namespace shaders = palladion::gpu::battery;

struct AskPush {
    uint64_t rays = 0, hits = 0;
    uint32_t n = 0, mask = 0xFF;
    uint64_t scene = 0;
};
struct BendPush {
    uint64_t from = 0, to = 0;
    uint32_t vertices = 0;
    float amount = 0;
};
struct EyePush {
    uint64_t depth = 0, lit = 0;
    uint32_t size[2] = {}, seed = 0, pad = 0;
    uint64_t scene = 0;
};
struct ListPush {
    uint64_t names = 0, lists = 0, rest = 0, now = 0, indices = 0;
    uint32_t triangles = 0, clusters = 0, points = 0, opaque = 0, eachTemplate = 0, eachCluster = 0;
};
static_assert(sizeof(ListPush) == push::rays::gList::size && offsetof(ListPush, eachCluster) == push::rays::gList::offset::eachCluster);
static_assert(sizeof(AskPush) == push::rays::gAsk::size && offsetof(AskPush, scene) == push::rays::gAsk::offset::scene);
static_assert(sizeof(BendPush) == push::rays::gBend::size && offsetof(BendPush, amount) == push::rays::gBend::offset::amount);
static_assert(sizeof(EyePush) == push::rays::gEye::size && offsetof(EyePush, scene) == push::rays::gEye::offset::scene);

struct Ray {
    float from[3], tmin, way[3], tmax;
};
struct Hit {
    uint32_t met = 0;
    float t = 0;
    uint32_t instance = 0, geometry = 0, primitive = 0;
    uint32_t glass = 0, glassSum = 0;  // triangles that are not opaque before the nearest opaque one
    uint32_t mark = 0;
};
static_assert(sizeof(Hit) == 32 && sizeof(Ray) == 32);

DeviceOptions withRays() {
    DeviceOptions o = testkit::options();
    o.rays = true;
    return o;
}
#define PLD_NEEDS_RAYS(d) \
    if (!(d)->facts().rays.enabled) GTEST_SKIP() << rayRefusal((d)->facts())

// ---- Meshes, packed as the 3D view packs one: six floats a vertex, then uint32 indices ------------------------------

struct Mesh {
    std::vector<float> vertices;
    std::vector<uint32_t> indices;
    uint64_t indexOffset() const { return vertices.size() * 4; }
    uint64_t bytes() const { return indexOffset() + indices.size() * 4; }
    TriangleDesc desc(bool opaque = true) const {
        return {.vertices = uint32_t(vertices.size() / 6), .triangles = uint32_t(indices.size() / 3), .stride = 24, .opaque = opaque};
    }
    void vertex(float x, float y, float z) { vertices.insert(vertices.end(), {x, y, z, 0, 0, 1}); }
};
Mesh triangle() {  // in the plane z = 0
    Mesh m;
    m.vertex(-1, -1, 0), m.vertex(1, -1, 0), m.vertex(0, 1, 0);
    m.indices = {0, 1, 2};
    return m;
}
// n sheets of two triangles across z = 0, 1, 2, ..., each from -1 to 1 in x and y.
Mesh sheets(uint32_t n) {
    Mesh m;
    for (uint32_t i = 0; i < n; ++i) {
        for (int k = 0; k < 4; ++k) m.vertex(k & 1 ? 1.f : -1.f, k & 2 ? 1.f : -1.f, float(i));
        for (uint32_t v : {0u, 1u, 2u, 1u, 3u, 2u}) m.indices.push_back(4 * i + v);
    }
    return m;
}
// A bumpy strip around the x axis, `across` by `around` quads.
Mesh limb(uint32_t across, uint32_t around) {
    Mesh m;
    for (uint32_t i = 0; i <= across; ++i)
        for (uint32_t k = 0; k <= around; ++k) {
            const float x = -1.5f + 3.f * float(i) / float(across), a = 6.2831853f * float(k % around) / float(around);
            const float r = 1.f + 0.1f * std::sin(9.f * x) * std::cos(5.f * a);
            m.vertex(x, r * std::cos(a), r * std::sin(a));
        }
    for (uint32_t i = 0; i < across; ++i)
        for (uint32_t k = 0; k < around; ++k) {
            const uint32_t a = i * (around + 1) + k, b = a + around + 1;
            m.indices.insert(m.indices.end(), {a, b, a + 1, b, b + 1, a + 1});
        }
    return m;
}

std::shared_ptr<ResidentRange> upload(Device& d, const void* data, uint64_t bytes, const char* label,
                                      ResidentUsage usage = ResidentUsage::Bytes) {
    auto range = d.allocate(d.residentBudget(), bytes, label, {}, usage);
    auto st = d.stage(range);
    if (st->bytes().size() != bytes) {
        ADD_FAILURE() << "not staged: " << range->refusal();
        return range;
    }
    std::memcpy(st->bytes().data(), data, bytes);
    EXPECT_TRUE(st->commit());
    return range;
}
std::shared_ptr<ResidentRange> upload(Device& d, const Mesh& m) {
    std::vector<uint8_t> b(m.bytes());
    std::memcpy(b.data(), m.vertices.data(), m.indexOffset());
    std::memcpy(b.data() + m.indexOffset(), m.indices.data(), m.indices.size() * 4);
    return upload(d, b.data(), b.size(), "mesh", ResidentUsage::Index);
}
TriangleData pinned(const Pin& p, const Mesh& m) {
    return {BuildSource::pinned(p), BuildSource::pinned(p, m.indexOffset()), {}};
}

// ---- The CPU's own answer --------------------------------------------------------------------------------------------

struct Placed {
    const Mesh* mesh;
    Instance at;
    bool opaque = true;
    uint32_t geometry = 0;
};
// What `r` meets of `scene`, by asking every triangle; `clear` false where it passes so near an edge, or meets two
// triangles so near each other, that the answer is a matter of rounding.
Hit asked(const std::vector<Placed>& scene, const Ray& r, uint32_t mask, bool& clear) {
    struct Met {
        double t;
        uint32_t instance, geometry, primitive;
        bool opaque;
    };
    std::vector<Met> all;
    clear = true;
    for (const Placed& p : scene) {
        if (!(p.at.mask & mask)) continue;
        for (uint32_t k = 0; k < p.mesh->indices.size() / 3; ++k) {
            double v[3][3];
            for (int c = 0; c < 3; ++c) {
                const float* s = &p.mesh->vertices[6 * p.mesh->indices[3 * k + c]];
                for (int a = 0; a < 3; ++a) {
                    const float* m = p.at.transform + 4 * a;
                    v[c][a] = double(m[0]) * s[0] + double(m[1]) * s[1] + double(m[2]) * s[2] + m[3] - r.from[a];
                }
            }
            // The signed volumes the ray makes with the three edges.
            const auto volume = [&](const double* a, const double* b) {
                return r.way[0] * (a[1] * b[2] - a[2] * b[1]) + r.way[1] * (a[2] * b[0] - a[0] * b[2]) +
                       r.way[2] * (a[0] * b[1] - a[1] * b[0]);
            };
            const double w0 = volume(v[1], v[2]), w1 = volume(v[2], v[0]), w2 = volume(v[0], v[1]), sum = w0 + w1 + w2;
            if (std::abs(sum) < 1e-9) continue;
            const double b[3] = {w0 / sum, w1 / sum, w2 / sum};
            const double least = std::min({b[0], b[1], b[2]});
            if (std::abs(least) < 1e-4) clear = false;
            if (least < 0) continue;
            const int axis = std::abs(r.way[0]) > 0.6 ? 0 : std::abs(r.way[1]) > 0.6 ? 1 : 2;
            const double t = (b[0] * v[0][axis] + b[1] * v[1][axis] + b[2] * v[2][axis]) / r.way[axis];
            if (std::abs(t - r.tmin) < 1e-3 || std::abs(t - r.tmax) < 1e-3) clear = false;
            if (t > r.tmin && t < r.tmax) all.push_back({t, p.at.index, p.geometry, k, p.opaque});
        }
    }
    std::sort(all.begin(), all.end(), [](const Met& a, const Met& b) { return a.t < b.t; });
    for (size_t i = 1; i < all.size(); ++i) clear &= all[i].t - all[i - 1].t > 1e-3;
    Hit h;
    h.mark = 0x600D;
    if (!all.empty())
        h.met = 1, h.t = float(all[0].t), h.instance = all[0].instance, h.geometry = all[0].geometry, h.primitive = all[0].primitive;
    for (const Met& m : all) {
        if (m.opaque) break;
        ++h.glass, h.glassSum += m.primitive + 1;
    }
    return h;
}
// `n` rays from a sphere of radius `far` about the origin toward points within `near` of it.
std::vector<Ray> aimed(uint32_t n, float far, float near, uint32_t seed) {
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> u(-1, 1);
    const auto ball = [&](float* out) {
        for (;;) {
            for (int k = 0; k < 3; ++k) out[k] = u(rng);
            const float l = std::hypot(out[0], out[1], out[2]);
            if (l > 0.1f && l < 1.f) return l;
        }
    };
    std::vector<Ray> rays(n);
    for (Ray& r : rays) {
        float a[3], b[3];
        const float l = ball(a);
        ball(b);
        for (int k = 0; k < 3; ++k) r.from[k] = a[k] / l * far, r.way[k] = b[k] * near - r.from[k];
        const float w = std::hypot(r.way[0], r.way[1], r.way[2]);
        for (float& k : r.way) k /= w;
        r.tmin = 0, r.tmax = 100;
    }
    return rays;
}
// Compares rays' hits with the CPU's, those it is sure of; how many it was, and how many of them met something.
std::pair<uint32_t, uint32_t> compare(const std::vector<uint8_t>& got, const std::vector<Ray>& rays,
                                      const std::vector<Placed>& scene, uint32_t mask = 0xFF) {
    uint32_t sure = 0, met = 0, wrong = 0;
    for (size_t i = 0; i < rays.size(); ++i) {
        bool clear;
        const Hit want = asked(scene, rays[i], mask, clear);
        if (!clear) continue;
        Hit h;
        std::memcpy(&h, got.data() + i * sizeof h, sizeof h);
        ++sure, met += want.met;
        const bool same = h.met == want.met && std::abs(h.t - want.t) <= 2e-4f * std::max(1.f, want.t) &&
                          h.instance == want.instance && h.geometry == want.geometry && h.primitive == want.primitive &&
                          h.glass == want.glass && h.glassSum == want.glassSum && h.mark == want.mark;
        if (!same && ++wrong <= 5)
            ADD_FAILURE() << "ray " << i << ": met " << h.met << " t " << h.t << " instance " << h.instance << " geometry "
                          << h.geometry << " primitive " << h.primitive << " glass " << h.glass << "/" << h.glassSum << ", want "
                          << want.met << " " << want.t << " " << want.instance << " " << want.geometry << " " << want.primitive
                          << " " << want.glass << "/" << want.glassSum;
    }
    EXPECT_EQ(wrong, 0u);
    return {sure, met};
}

Instance placed(uint32_t index, uint8_t mask, float scale, float turn, float x, float y, float z) {
    const float c = scale * std::cos(turn), s = scale * std::sin(turn);
    Instance i;
    const float m[12] = {c, -s, 0, x, s, c, 0, y, 0, 0, scale, z};
    std::copy(m, m + 12, i.transform);
    i.index = index, i.mask = mask;
    return i;
}

uint64_t up(uint64_t n, uint64_t a = 256) { return (n + a - 1) / a * a; }

// ---- One scene, built and asked in one graph -------------------------------------------------------------------------

struct Built {
    StructureDesc desc;
    StructureSizes size;
};
Built describe(Device& d, StructureDesc s) {
    Built b{std::move(s), {}};
    b.size = d.structureSizes(b.desc);
    EXPECT_EQ(b.size.refusal, "");
    return b;
}
Built describeTop(Device& d, uint32_t instances) { return describe(d, {.instances = instances, .top = true}); }

// What a ray meets in a scene of a triangle placed twice, five sheets of glass over one opaque sheet, and a structure
// of two sets of triangles, one of them glass and with a transform of its own: the triangles, the rays and the masks.
struct Scene {
    Mesh tri = triangle(), stack = sheets(6), both = limb(8, 9);
    std::vector<Ray> rays = aimed(4096, 12, 5, 7);
    Mesh glass = sheets(5), floor;
    Scene() {
        floor = sheets(6);
        floor.vertices.erase(floor.vertices.begin(), floor.vertices.begin() + 5 * 4 * 6);  // the sixth sheet alone
        floor.indices.resize(6);
        // Hand-made rays first, whose answers a reader knows: down the z axis from 2.5 onto the triangle at z = 0, and
        // up through the glass, whose sheets stand from z = -10 to -6 with the opaque one at -5.
        rays[0] = {{0, 0, 2.5f}, 0, {0, 0, -1}, 100};
        rays[1] = {{4.1f, 0.2f, -20}, 0, {0, 0, 1}, 100};
        rays[2] = {{4.1f, 0.2f, -20}, 0, {0, 0, 1}, 12.5f};
    }
    std::vector<Instance> instances() const {
        return {placed(100, 0x01, 1, 0, 0, 0, 0), placed(7, 0x02, 2.5f, 0.7f, 0.5f, -1, 3), placed((1u << 24) - 1, 0x81, 1, 0, 4, 0, -10),
                placed(3, 0x04, 1.3f, 2.1f, -4, 1, 0)};
    }
    float own[12] = {1, 0, 0, 0, 0, 0, -1, 0, 0, 1, 0, 2.5f};  // the last structure's glass: turned, and beside it
};

Captures askScene(Device& d, const Scene& s, uint32_t mask) {
    Kernels k(d);
    auto ask = k.compute(shaders::rays(), "csAsk");
    auto tri = upload(d, s.tri), glass = upload(d, s.glass), floor = upload(d, s.floor), both = upload(d, s.both);
    auto rays = upload(d, s.rays.data(), s.rays.size() * sizeof(Ray), "rays");
    auto own = upload(d, s.own, sizeof s.own, "a set's transform");
    // The last structure's glass, moved by its build, or before it for a device that takes no transform of a set.
    const bool moves = d.facts().rays.setTransforms;
    Mesh moved = s.glass;
    for (size_t v = 0; v < moved.vertices.size() && !moves; v += 6)
        for (int k = 0; k < 3; ++k) {
            const float *m = s.own + 4 * k, *p = s.glass.vertices.data() + v;
            moved.vertices[v + size_t(k)] = m[0] * p[0] + m[1] * p[1] + m[2] * p[2] + m[3];
        }
    auto beside = upload(d, moved);
    TriangleDesc turned = moved.desc(false);
    turned.transformed = moves;
    const Built b[3] = {describe(d, {.triangles = {s.tri.desc()}}),
                        describe(d, {.triangles = {s.glass.desc(false), s.floor.desc()}, .fastBuild = true}),
                        describe(d, {.triangles = {s.both.desc(), turned}})};
    const Built t = describeTop(d, 4);
    const uint64_t align = std::max<uint64_t>(256, d.facts().rays.scratchAlign);
    // The three structures share a slot, built by one call, each with scratch of its own.
    uint64_t at[4] = {}, scratch[4] = {};
    for (int i = 0; i < 3; ++i) at[i + 1] = at[i] + b[i].size.structure, scratch[i + 1] = scratch[i] + up(b[i].size.build, align);
    Builder g;
    const uint32_t bottoms = g.structure(at[3]), top = g.structure(t.size.structure);
    const uint32_t sb = g.scratch(scratch[3]), st = g.scratch(t.size.build), records = g.recorded(4 * d.facts().rays.instanceBytes);
    const uint32_t hits = g.scratch(s.rays.size() * sizeof(Hit)), read = g.readback(s.rays.size() * sizeof(Hit));
    g.build({{bottoms, W, kStageStructure}, {sb, W, kStageStructure}}, kPassBuildPinned);
    g.build({{top, W, kStageStructure}, {bottoms, R, kStageStructure}, {st, W, kStageStructure}, {records, R, kStageStructure}});
    g.compute({{top, R, kStageCompute}, {bottoms, R, kStageCompute}, {hits, W, kStageCompute}});
    g.copy(hits, read);
    const PassGraph graph = g.build();
    Pin pt, pg, pf, pb, pr, po, pm;
    RunOptions o;
    o.prepare = [&](Recording& r) -> std::string {
        pt = r.pin(tri), pg = r.pin(glass), pf = r.pin(floor), pb = r.pin(both), pr = r.pin(rays), po = r.pin(own), pm = r.pin(beside);
        return r.refusal();
    };
    return runGraph(d, graph, [&](List& l, uint32_t p, Frame& f) {
        if (p == 3) return l.copy(p, 0, 0, s.rays.size() * sizeof(Hit));
        PassEncoder* e = p < 2 ? l.build(p) : l.compute(p);
        if (!e) return false;
        if (p == 0) {
            TriangleData turnedFrom = pinned(pm, moved);
            if (moves) turnedFrom.transform = BuildSource::pinned(po);
            const TriangleData d0[1] = {pinned(pt, s.tri)}, d1[2] = {pinned(pg, s.glass), pinned(pf, s.floor)},
                               d2[2] = {pinned(pb, s.both), turnedFrom};
            const std::span<const TriangleData> from[3] = {d0, d1, d2};
            BottomBuild builds[3];
            for (int i = 0; i < 3; ++i)
                builds[i] = {&b[i].desc, from[i], {0, at[i], b[i].size.structure}, {}, 1, scratch[i]};
            e->buildBottom(builds);
        } else if (p == 1) {
            std::vector<Instance> in = s.instances();
            const int which[4] = {0, 0, 1, 2};
            for (int i = 0; i < 4; ++i) in[i].structure = {1, at[which[i]], b[which[i]].size.structure};
            e->buildTop({&t.desc, 0, 2, 0, 3, 0, in});
        } else {
            AskPush q;
            q.rays = pr.address, q.hits = e->address(2), q.n = uint32_t(s.rays.size()), q.mask = mask, q.scene = e->handle(0);
            EXPECT_NE(q.scene, 0u);
            e->dispatch(ask.get(), &q, sizeof q, (q.n + 63) / 64);
        }
        e->end();
        return true;
    }, {read}, o);
}

TEST(Rays, MeetWhatTheTrianglesThemselvesSay) {
    PLD_GPU_OPEN(d, withRays());
    PLD_NEEDS_RAYS(d);
    const Scene s;
    const std::vector<Instance> in = s.instances();
    // The set with a transform of its own, on the CPU: its vertices moved first.
    Mesh turned = s.glass;
    for (size_t v = 0; v < turned.vertices.size(); v += 6) {
        const float* m = s.own;
        const float p[3] = {turned.vertices[v], turned.vertices[v + 1], turned.vertices[v + 2]};
        for (int a = 0; a < 3; ++a, m += 4) turned.vertices[v + a] = m[0] * p[0] + m[1] * p[1] + m[2] * p[2] + m[3];
    }
    const std::vector<Placed> scene = {{&s.tri, in[0]}, {&s.tri, in[1]}, {&s.glass, in[2], false}, {&s.floor, in[2], true, 1},
                                       {&s.both, in[3]}, {&turned, in[3], false, 1}};
    for (uint32_t mask : {0xFFu, 0x01u, 0x02u, 0x84u, 0x10u}) {
        const Captures got = askScene(*d, s, mask);
        ASSERT_EQ(got.size(), 1u);
        if (!testkit::runsKernels(*d)) continue;
        const auto [sure, met] = compare(got[0], s.rays, scene, mask);
        std::printf("[rays] %s, %s, mask 0x%02x: %u of %zu rays compared, %u met something\n", testkit::executor().c_str(),
                    testkit::validationTag(*d).c_str(), mask, sure, s.rays.size(), met);
        EXPECT_GT(sure, s.rays.size() * 9 / 10);
        if (mask != 0x10u) EXPECT_GT(met, 100u);
        if (mask != 0xFFu) continue;
        Hit h[3];
        std::memcpy(h, got[0].data(), sizeof h);
        EXPECT_FLOAT_EQ(h[0].t, 2.5f);
        EXPECT_EQ(h[0].instance, 100u);
        EXPECT_EQ(h[1].glass, 5u) << "the five sheets of glass before the opaque one";
        EXPECT_EQ(h[2].glass, 3u) << "those the ray reaches";
    }
    EXPECT_TRUE(testkit::noErrors(*d));
    if (!testkit::runsKernels(*d)) GTEST_SKIP() << testkit::kRunsNoKernels;
}

TEST(Rays, TheDerivedBarriersGiveTheOraclesBytesAndNothingReadsWhatNothingWrote) {
    PLD_GPU_OPEN(d, withRays());
    PLD_NEEDS_RAYS(d);
    PLD_GPU_COMPARES_KERNEL_BYTES(*d);
    // The words of a hit alone: how a structure is laid out is the driver's.
    const testkit::Case scene = [](Device& x) { return askScene(x, Scene(), 0xFF); };
    EXPECT_TRUE(testkit::derivedEqualsOracle(scene, withRays()));
    bool equal = false;
    EXPECT_TRUE(testkit::poisonRuns(scene, equal, withRays()));
    EXPECT_TRUE(equal) << "a build or a ray read memory nothing had written";
}

// ---- A limb that bends -------------------------------------------------------------------------------------------------

// A frame's work over a limb: its vertices bent by a kernel, then two structures over them, one refitted from the
// product at rest (and, the second time, once more in place) and one rebuilt, and the same rays asked of each.
TEST(Rays, ARefitMeetsWhatARebuildMeets) {
    PLD_GPU_OPEN(d, withRays());
    PLD_NEEDS_RAYS(d);
    Kernels k(*d);
    auto ask = k.compute(shaders::rays(), "csAsk"), bend = k.compute(shaders::rays(), "csBend");
    ASSERT_TRUE(ask && bend);
    const Mesh m = limb(60, 48);
    const std::vector<Ray> rays = aimed(20000, 8, 1.2f, 11);
    auto range = upload(*d, m);
    auto rayRange = upload(*d, rays.data(), rays.size() * sizeof(Ray), "rays");
    const Built rest = describe(*d, {.triangles = {m.desc()}, .refit = true}), top = describeTop(*d, 1);
    const uint64_t vertexBytes = m.indexOffset(), hitBytes = rays.size() * sizeof(Hit);
    EXPECT_GT(rest.size.refit, 0u);

    // The structure at rest: a product, built once.
    auto product = d->product(d->derivedBudget(), {{SlotKind::Structure, rest.size.structure, {}, "at rest"}}, "limb");
    ASSERT_EQ(product->state(), ProductState::Empty) << product->refusal();
    {
        Builder g;
        const uint32_t s = g.structureProduct(true, rest.size.structure), scratch = g.scratch(rest.size.build);
        g.build({{s, W, kStageStructure}, {scratch, W, kStageStructure}}, kPassBuildPinned);
        const PassGraph graph = g.build();
        auto f = testkit::admit(*d, graph);
        auto r = d->record(f, graph, {.slots = {{product, 0, nullptr, 0}, {}}});
        const Pin p = r->pin(range);
        PassEncoder* e = r->list(0)->build(0);
        ASSERT_TRUE(e) << r->refusal();
        const TriangleData from[1] = {pinned(p, m)};
        const BottomBuild b[1] = {{&rest.desc, from, {0, 0, rest.size.structure}, {}, 1, 0}};
        e->buildBottom(b), e->end();
        ASSERT_TRUE(r->list(0)->end()) << r->refusal();
        const SegmentRef ref{r, 0};
        ASSERT_NE(d->submit({&ref, 1}), 0u) << r->refusal();
        f->release();  // the frame below is recorded with this one in flight
    }
    for (float amount : {0.3f, 0.9f}) {
        Builder g;
        const uint32_t vertices = g.scratch(vertexBytes), held = g.structureProduct(false, rest.size.structure);
        const uint32_t refitted = g.structure(rest.size.structure), rebuilt = g.structure(rest.size.structure);
        const uint32_t scratch = g.scratch(up(rest.size.refit) + rest.size.build), topScratch = g.scratch(2 * up(top.size.build));
        const uint32_t tops[2] = {g.structure(top.size.structure), g.structure(top.size.structure)};
        const uint64_t each = up(d->facts().rays.instanceBytes, 16);  // where a build's records may begin
        const uint32_t records = g.recorded(2 * each);
        const uint32_t hits[2] = {g.readback(hitBytes), g.readback(hitBytes)};
        const bool twice = amount > 0.5f;  // the refit made again in place, from itself
        g.compute({{vertices, W, kStageCompute}});
        g.build({{held, R, kStageStructure}, {refitted, W, kStageStructure}, {rebuilt, W, kStageStructure}, {scratch, W, kStageStructure},
                 {vertices, R, kStageStructure}}, kPassBuildPinned);
        if (twice) g.build({{refitted, RW, kStageStructure}, {scratch, W, kStageStructure}, {vertices, R, kStageStructure}}, kPassBuildPinned);
        const uint32_t t = g.build({{tops[0], W, kStageStructure}, {tops[1], W, kStageStructure}, {refitted, R, kStageStructure},
                                    {rebuilt, R, kStageStructure}, {topScratch, W, kStageStructure}, {records, R, kStageStructure}});
        for (int a = 0; a < 2; ++a)
            g.compute({{tops[a], R, kStageCompute}, {a ? rebuilt : refitted, R, kStageCompute}, {hits[a], W, kStageCompute}});
        const PassGraph graph = g.build();
        auto f = testkit::admit(*d, graph);
        ASSERT_TRUE(f);
        Bindings bind;
        bind.slots.resize(graph.slots.size());
        bind.slots[held].product = product;
        auto r = d->record(f, graph, bind);
        ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
        const Pin p = r->pin(range), pr = r->pin(rayRange);
        auto captured = Captured::on(r, {hits[0], hits[1]});
        const Serial s = recordAndSubmit(*d, r, graph, 0, *f, [&](List& l, uint32_t pass, Frame&) {
            PassEncoder* e = graph.passes[pass].kind == PassKind::BuildStructures ? l.build(pass) : l.compute(pass);
            if (!e) return false;
            const auto use = [&](uint32_t slot) { return useOf(graph, pass, slot); };
            if (pass == 0) {
                const BendPush b{p.address, e->address(0), uint32_t(m.vertices.size() / 6), amount};
                e->dispatch(bend.get(), &b, sizeof b, (b.vertices + 63) / 64);
            } else if (pass < t) {
                const TriangleData from[1] = {{BuildSource::slot(use(vertices)), BuildSource::pinned(p, m.indexOffset()), {}}};
                const StructurePlace into{use(refitted), 0, rest.size.structure};
                if (pass == 1) {
                    const BottomBuild b[2] = {{&rest.desc, from, into, StructurePlace{use(held), 0, rest.size.structure}, use(scratch), 0},
                                              {&rest.desc, from, {use(rebuilt), 0, rest.size.structure}, {}, use(scratch), up(rest.size.refit)}};
                    e->buildBottom(b);
                } else {
                    const BottomBuild b[1] = {{&rest.desc, from, into, into, use(scratch), 0}};
                    e->buildBottom(b);
                }
            } else if (pass == t) {
                for (int a = 0; a < 2; ++a) {
                    Instance in[1];
                    in[0].structure = {use(a ? rebuilt : refitted), 0, rest.size.structure};
                    e->buildTop({&top.desc, use(tops[a]), use(topScratch), a * up(top.size.build), use(records),
                                 a * each, in});
                }
            } else {
                AskPush q;
                q.rays = pr.address, q.hits = e->address(2), q.n = uint32_t(rays.size()), q.scene = e->handle(0);
                e->dispatch(ask.get(), &q, sizeof q, (q.n + 63) / 64);
            }
            e->end();
            return true;
        });
        ASSERT_NE(s, 0u) << r->refusal();
        ASSERT_EQ(outcomeSaying(*d, s, "a refit beside a rebuild"), Outcome::Completed);
        f->release();
        if (!testkit::runsKernels(*d)) continue;
        const Captures got = captured->get();
        std::vector<Hit> a(rays.size()), b(rays.size());
        ASSERT_EQ(got[0].size(), hitBytes);
        std::memcpy(a.data(), got[0].data(), hitBytes), std::memcpy(b.data(), got[1].data(), hitBytes);
        uint32_t met = 0, other = 0, differ = 0;
        for (size_t i = 0; i < rays.size(); ++i) {
            met += b[i].met;
            // The nearest hit is the same distance away. Two triangles meet along an edge: which is named is the tie.
            differ += a[i].met != b[i].met || a[i].t != b[i].t;
            other += a[i].primitive != b[i].primitive;
        }
        std::printf("[rays] %s: bent by %.1f%s: %zu rays, %u met; refitted against rebuilt: %u distances differ, %u triangles\n",
                    testkit::executor().c_str(), amount, twice ? " (refitted again in place)" : "", rays.size(), met, differ, other);
        EXPECT_GT(met, rays.size() / 2);
        EXPECT_EQ(differ, 0u);
        EXPECT_LE(other, rays.size() / 1000);
    }
    EXPECT_TRUE(testkit::noErrors(*d));
    if (!testkit::runsKernels(*d)) GTEST_SKIP() << testkit::kRunsNoKernels;
}

// ---- Clusters -------------------------------------------------------------------------------------------------------

#define PLD_NEEDS_CLUSTERS(d) \
    if (!(d)->facts().rays.clusters.enabled) GTEST_SKIP() << clusterRefusal((d)->facts())

// A limb bent anew, as clusters of 64 triangles: the odd ones filled from templates of the limb at rest, the even ones built
// without any, one structure over all of them, beside the same triangles in a structure of the usual kind. A kernel writes
// what tells how. Then the same rays asked of each, of opaque triangles and of others.
TEST(Clusters, RaysMeetWhatTheyMeetInAStructureOfTriangles) {
    PLD_GPU_OPEN(d, withRays());
    PLD_NEEDS_RAYS(d);
    PLD_NEEDS_CLUSTERS(d);
    Kernels k(*d);
    auto ask = k.compute(shaders::rays(), "csAsk"), bend = k.compute(shaders::rays(), "csBend"), lists = k.compute(shaders::rays(), "csLists");
    ASSERT_TRUE(ask && bend && lists);
    constexpr uint32_t kRows = 61, kPoints = 2 * 33;  // a row of 32 quads is one cluster
    const Mesh m = limb(kRows, 32);
    const std::vector<Ray> rays = aimed(20000, 8, 1.2f, 11);
    auto range = upload(*d, m);
    auto rayRange = upload(*d, rays.data(), rays.size() * sizeof(Ray), "rays");
    const uint64_t hitBytes = rays.size() * sizeof(Hit);
    const Built top = describeTop(*d, 1);
    for (const bool opaque : {true, false}) {
        const Built plain = describe(*d, {.triangles = {m.desc(opaque)}});
        const auto desc = [&](ClusterWork w, uint32_t count, bool fast) {
            return ClusterDesc{.work = w, .count = count, .triangles = 64, .vertices = kPoints, .fastBuild = fast};
        };
        const ClusterDesc templates = desc(ClusterWork::Templates, kRows, false), filled = desc(ClusterWork::Fill, kRows, true),
                          built = desc(ClusterWork::Build, kRows, true), under{.work = ClusterWork::Bottom, .count = 1, .clusters = kRows, .fastBuild = true};
        const ClusterSizes t = d->clusterSizes(templates), f = d->clusterSizes(filled), b = d->clusterSizes(built), u = d->clusterSizes(under);
        for (const ClusterSizes* z : {&t, &f, &b, &u}) ASSERT_EQ(z->refusal, "");
        const uint64_t each = std::max(f.each, b.each), align = d->facts().rays.clusters.scratchAlign, instance = up(d->facts().rays.instanceBytes, 16);
        // The parts of the lists, as csLists lays them.
        uint64_t end = 0;
        const auto part = [&](uint64_t bytes) { return std::exchange(end, end + bytes); };
        const uint64_t tRecords = part(72 * kRows), tPlaces = part(8 * kRows), fRecords = part(32 * kRows), fPlaces = part(8 * kRows),
                       bRecords = part(64 * kRows), bPlaces = part(8 * kRows);
        part(8 * kRows);  // every cluster's address
        const uint64_t uRecord = part(16), uPlace = part(8), counts = part(8);

        Builder g;
        const uint32_t names = g.recorded(24), told = g.scratch(end), now = g.scratch(m.indexOffset());
        const uint32_t sTemplates = g.structure(kRows * t.each), sClusters = g.structure(kRows * each), sUnder = g.structure(u.each), sPlain = g.structure(plain.size.structure);
        const uint32_t sTops[2] = {g.structure(top.size.structure), g.structure(top.size.structure)};
        const uint64_t fScratch = up(f.scratch, align);
        const uint32_t scratch = g.scratch(std::max({up(t.scratch, align) + plain.size.build, fScratch + b.scratch, u.scratch, 2 * up(top.size.build), f.measure}));
        const uint32_t records = g.recorded(2 * instance), sizes = g.readback(4 * kRows), hits[2] = {g.readback(hitBytes), g.readback(hitBytes)};
        constexpr uint32_t kTold = kStageStructure | kStageIndirect;
        g.build({{names, R, kStageStructure}, {sTemplates, W, kStageStructure}, {sClusters, W, kStageStructure}, {sUnder, W, kStageStructure}});
        g.compute({{names, R, kStageCompute}, {told, W, kStageCompute}, {now, W, kStageCompute}});
        g.build({{told, R, kTold}, {sTemplates, W, kStageStructure}, {scratch, W, kStageStructure}, {sPlain, W, kStageStructure}, {now, R, kStageStructure}}, kPassBuildPinned);
        g.build({{told, R, kTold}, {sClusters, W, kStageStructure}, {scratch, W, kStageStructure}, {sTemplates, R, kStageStructure}, {now, R, kStageStructure}}, kPassBuildPinned);
        g.build({{told, R, kTold}, {sUnder, W, kStageStructure}, {scratch, W, kStageStructure}, {sClusters, R, kStageStructure}});
        g.build({{sTops[0], W, kStageStructure}, {sTops[1], W, kStageStructure}, {sUnder, R, kStageStructure}, {sPlain, R, kStageStructure}, {scratch, W, kStageStructure}, {records, R, kStageStructure}});
        g.compute({{sTops[0], R, kStageCompute}, {sUnder, R, kStageCompute}, {sClusters, R, kStageCompute}, {hits[0], W, kStageCompute}});
        g.compute({{sTops[1], R, kStageCompute}, {sPlain, R, kStageCompute}, {hits[1], W, kStageCompute}});
        g.build({{told, R, kTold}, {sizes, W, kStageStructure}, {scratch, W, kStageStructure}, {sTemplates, R, kStageStructure}});
        const PassGraph graph = g.build();
        auto frame = testkit::admit(*d, graph);
        ASSERT_TRUE(frame);
        auto r = d->record(frame, graph);
        ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
        const Pin p = r->pin(range), pr = r->pin(rayRange);
        auto captured = Captured::on(r, {hits[0], hits[1], sizes});
        const Serial s = recordAndSubmit(*d, r, graph, 0, *frame, [&](List& l, uint32_t pass, Frame&) {
            PassEncoder* e = graph.passes[pass].kind == PassKind::BuildStructures ? l.build(pass) : l.compute(pass);
            if (!e) return false;
            const auto told = [&](uint64_t at) { return BuildSource::slot(0, at); };
            const StructurePlace ofTemplates{pass == 2 ? 1u : 3u, 0, kRows * t.each, true}, ofClusters{pass == 3 ? 1u : 3u, 0, kRows * each, true}, ofUnder{1, 0, u.each, true};
            if (pass == 0) {
                const StructurePlace all[3] = {ofTemplates.use == 3 ? StructurePlace{1, 0, kRows * t.each, true} : ofTemplates, {2, 0, kRows * each, true}, {3, 0, u.each, true}};
                e->references(all, 0, 0);
            } else if (pass == 1) {
                const BendPush bent{p.address, e->address(2), uint32_t(m.vertices.size() / 6), 0.6f};
                e->dispatch(bend.get(), &bent, sizeof bent, (bent.vertices + 63) / 64);
                ListPush q;
                q.names = e->address(0), q.lists = e->address(1), q.rest = p.address, q.now = e->address(2), q.indices = p.address + m.indexOffset();
                q.triangles = uint32_t(m.indices.size() / 3), q.clusters = kRows, q.points = kPoints, q.opaque = opaque;
                q.eachTemplate = uint32_t(t.each), q.eachCluster = uint32_t(each);
                e->dispatch(lists.get(), &q, sizeof q, (kRows + 63) / 64);
            } else if (pass == 2) {
                const ClusterBuild one[1] = {{.desc = &templates, .records = told(tRecords), .count = {}, .places = told(tPlaces), .sizes = {}, .into = {&ofTemplates, 1}, .from = {}, .scratch = 2}};
                e->buildClusters(one);
                const TriangleData from[1] = {{BuildSource::slot(4), BuildSource::pinned(p, m.indexOffset()), {}}};
                const BottomBuild other[1] = {{&plain.desc, from, {3, 0, plain.size.structure}, {}, 2, up(t.scratch, align)}};
                e->buildBottom(other);
            } else if (pass == 3) {
                // Both into one slot, an address of its own each: said as the two halves only where they do not mix.
                const ClusterBuild a[1] = {{.desc = &filled, .records = told(fRecords), .count = told(counts), .places = told(fPlaces), .sizes = {}, .into = {&ofClusters, 1}, .from = {&ofTemplates, 1}, .scratch = 2}};
                e->buildClusters(a);
                const ClusterBuild c[1] = {{.desc = &built, .records = told(bRecords), .count = told(counts + 4), .places = told(bPlaces), .sizes = {}, .into = {&ofClusters, 1}, .from = {}, .scratch = 2, .scratchOffset = fScratch}};
                e->buildClusters(c);
            } else if (pass == 4) {
                const ClusterBuild one[1] = {{.desc = &under, .records = told(uRecord), .count = {}, .places = told(uPlace), .sizes = {}, .into = {&ofUnder, 1}, .from = {&ofClusters, 1}, .scratch = 2}};
                e->buildClusters(one);
            } else if (pass == 5) {
                for (uint32_t a = 0; a < 2; ++a) {
                    Instance in[1];
                    in[0].structure = {2 + a, 0, a ? plain.size.structure : u.each, a == 0};
                    e->buildTop({&top.desc, a, 4, a * up(top.size.build), 5, a * instance, in, 0, {}});
                }
            } else if (pass < 8) {
                AskPush q;
                q.rays = pr.address, q.hits = e->address(pass == 6 ? 3 : 2), q.n = uint32_t(rays.size()), q.scene = e->handle(0);
                e->dispatch(ask.get(), &q, sizeof q, (q.n + 63) / 64);
            } else {
                const ClusterBuild one[1] = {{.desc = &filled, .records = told(fRecords), .count = told(counts), .places = {}, .sizes = ClusterBuild::Sizes{1, 0}, .into = {}, .from = {&ofTemplates, 1}, .scratch = 2}};
                e->buildClusters(one);
            }
            e->end();
            return true;
        });
        ASSERT_NE(s, 0u) << r->refusal();
        ASSERT_EQ(outcomeSaying(*d, s, "clusters beside triangles"), Outcome::Completed);
        frame->release();
        if (!testkit::runsKernels(*d)) continue;
        const Captures got = captured->get();
        std::vector<Hit> a(rays.size()), b2(rays.size());
        std::memcpy(a.data(), got[0].data(), hitBytes), std::memcpy(b2.data(), got[1].data(), hitBytes);
        uint32_t met = 0, glass = 0, differ = 0, sizesWrong = 0, most = 0;
        for (size_t i = 0; i < rays.size(); ++i) {
            met += b2[i].met, glass += b2[i].glass;
            // The nearest hit to the bit, and how many triangles that are not opaque lie before it. A triangle's index is counted in its cluster.
            differ += a[i].met != b2[i].met || a[i].t != b2[i].t || a[i].instance != b2[i].instance || a[i].geometry != b2[i].geometry || a[i].glass != b2[i].glass;
        }
        for (uint32_t i = 0; i < kRows / 2; ++i) {
            uint32_t bytes;
            std::memcpy(&bytes, got[2].data() + 4 * i, 4);
            sizesWrong += bytes == 0 || bytes > f.each, most = std::max(most, bytes);
        }
        std::printf("[clusters] %s: %s: %zu rays, %u met, %u triangles let through; %u answers differ from those of a structure of triangles. A filled cluster "
                    "takes at most %u bytes, by the driver's bound %llu\n",
                    testkit::executor().c_str(), opaque ? "opaque" : "not opaque", rays.size(), met, glass, differ, most, (unsigned long long)f.each);
        EXPECT_GT(met, rays.size() / 2);
        EXPECT_EQ(glass > 0, !opaque);
        EXPECT_EQ(differ, 0u);
        EXPECT_EQ(sizesWrong, 0u);
    }
    EXPECT_TRUE(testkit::noErrors(*d));
    if (!testkit::runsKernels(*d)) GTEST_SKIP() << testkit::kRunsNoKernels;
}

// ---- Kept, compacted, over frames in flight -------------------------------------------------------------------------

// A mesh's structure as a product, compacted: built into the frame's own memory and measured, then copied into a product
// of the size read back. What a caller does once a mesh.
std::shared_ptr<Product> compacted(Device& d, const Mesh& m, const std::shared_ptr<ResidentRange>& range, const Built& b) {
    const PassGraph graph = [&] {
        Builder g;
        const uint32_t s = g.structure(b.size.structure, 77), scratch = g.scratch(b.size.build), size = g.readback(8);
        g.slot(s).kept = true;
        g.build({{s, W, kStageStructure}, {scratch, W, kStageStructure}}, kPassBuildPinned);
        g.build({{s, R, kStageStructure}, {size, W, kStageCopy}});
        return g.build();
    }();
    auto f = testkit::admit(d, graph);
    auto r = d.record(f, graph);
    const Pin p = r->pin(range);
    auto captured = Captured::on(r, {2});
    const Serial s = recordAndSubmit(d, r, graph, 0, *f, [&](List& l, uint32_t pass, Frame&) {
        PassEncoder* e = l.build(pass);
        if (!e) return false;
        if (pass == 0) {
            const TriangleData from[1] = {pinned(p, m)};
            const BottomBuild one[1] = {{&b.desc, from, {0, 0, b.size.structure}, {}, 1, 0}};
            e->buildBottom(one);
        } else {
            const StructurePlace of[1] = {{0, 0, b.size.structure}};
            e->compactedSizes(of, 1, 0);
        }
        e->end();
        return true;
    });
    EXPECT_NE(s, 0u) << r->refusal();
    if (!s || outcomeSaying(d, s, "a build and its measure") != Outcome::Completed) return nullptr;
    uint64_t bytes = b.size.structure / 2;  // where no kernel runs, nor does the measure
    const auto got = captured->get();
    if (testkit::runsKernels(d) && got[0].size() == 8) std::memcpy(&bytes, got[0].data(), 8);
    EXPECT_GT(bytes, 0u);
    EXPECT_LE(bytes, b.size.structure);
    std::printf("[rays] %s: %u triangles: %llu bytes built, %llu compacted\n", testkit::executor().c_str(), b.desc.triangles[0].triangles,
                (unsigned long long)b.size.structure, (unsigned long long)bytes);
    auto product = d.product(d.derivedBudget(), {{SlotKind::Structure, up(bytes), {}, "compacted"}}, "a mesh's structure");
    EXPECT_EQ(product->state(), ProductState::Empty) << product->refusal();
    Builder g;
    const uint32_t from = g.structure(b.size.structure, 77), into = g.structureProduct(true, up(bytes));
    g.slot(from).carried = true;
    g.build({{from, R, kStageStructure}, {into, W, kStageStructure}});
    const PassGraph copy = g.build();
    auto rc = d.record(f, copy, {.slots = {{}, {product, 0, nullptr, 0}}});
    EXPECT_EQ(rc->state(), RecordingState::Recording) << rc->refusal();
    const Serial sc = recordAndSubmit(d, rc, copy, 0, *f, [&](List& l, uint32_t pass, Frame&) {
        PassEncoder* e = l.build(pass);
        if (!e) return false;
        e->compact({0, 0, b.size.structure}, {1, 0, up(bytes)});
        e->end();
        return true;
    });
    EXPECT_NE(sc, 0u) << rc->refusal();
    f->release();
    return product;
}

// A frame that places `mesh`'s kept structure at `at` and asks `rays` of it.
struct Asking {
    std::shared_ptr<Frame> frame;
    std::shared_ptr<Recording> rec;
    std::shared_ptr<Captured> hits;
    Serial serial = 0;
};
Asking submitAsking(Device& d, Pipeline& ask, const std::shared_ptr<Product>& mesh, uint64_t bytes, const Built& top, Instance at,
                    const std::shared_ptr<ResidentRange>& rays, uint32_t n) {
    Builder g;
    const uint32_t bottom = g.structureProduct(false, bytes), t = g.structure(top.size.structure), scratch = g.scratch(top.size.build);
    const uint32_t records = g.recorded(d.facts().rays.instanceBytes), hits = g.readback(n * sizeof(Hit));
    g.build({{t, W, kStageStructure}, {bottom, R, kStageStructure}, {scratch, W, kStageStructure}, {records, R, kStageStructure}});
    g.compute({{t, R, kStageCompute}, {bottom, R, kStageCompute}, {hits, W, kStageCompute}});
    const PassGraph graph = g.build();
    Asking a;
    a.frame = testkit::admit(d, graph);
    if (!a.frame) return a;
    Bindings bind;
    bind.slots.resize(graph.slots.size());
    bind.slots[bottom].product = mesh;
    a.rec = d.record(a.frame, graph, bind);
    const Pin p = a.rec->pin(rays);
    a.hits = Captured::on(a.rec, {hits});
    a.serial = recordAndSubmit(d, a.rec, graph, 0, *a.frame, [&](List& l, uint32_t pass, Frame&) {
        PassEncoder* e = pass ? l.compute(pass) : l.build(pass);
        if (!e) return false;
        if (pass == 0) {
            at.structure = {1, 0, bytes};
            e->buildTop({&top.desc, 0, 2, 0, 3, 0, {&at, 1}});
        } else {
            AskPush q;
            q.rays = p.address, q.hits = e->address(2), q.n = n, q.scene = e->handle(0);
            e->dispatch(&ask, &q, sizeof q, (n + 63) / 64);
        }
        e->end();
        return true;
    });
    EXPECT_NE(a.serial, 0u) << a.rec->refusal();
    a.frame->release();
    return a;
}

TEST(Rays, ACompactedStructureIsKeptOverFramesInFlight) {
    PLD_GPU_OPEN(d, withRays());
    PLD_NEEDS_RAYS(d);
    Kernels k(*d);
    auto ask = k.compute(shaders::rays(), "csAsk");
    ASSERT_TRUE(ask);
    const Mesh m = limb(20, 16);
    const std::vector<Ray> rays = aimed(1000, 9, 2, 3);
    auto range = upload(*d, m);
    auto rayRange = upload(*d, rays.data(), rays.size() * sizeof(Ray), "rays");
    const Built b = describe(*d, {.triangles = {m.desc()}, .compact = true}), top = describeTop(*d, 1);
    auto product = compacted(*d, m, range, b);
    ASSERT_TRUE(product);
    range->retire(), range.reset();  // a structure keeps nothing of what it was built from
    const uint64_t bytes = product->component(0).bytes;
    // Frames submitted one behind another without a wait, each with its own placing of the one structure.
    std::vector<Asking> frames;
    std::vector<Instance> at;
    for (uint32_t i = 0; i < 24; ++i) {
        at.push_back(placed(i, 0xFF, 1 + 0.05f * float(i % 7), 0.4f * float(i), 0.1f * float(i % 5), 0, 0.2f));
        frames.push_back(submitAsking(*d, *ask, product, bytes, top, at.back(), rayRange, uint32_t(rays.size())));
        ASSERT_NE(frames.back().serial, 0u);
        if (i >= 3) ASSERT_EQ(outcomeSaying(*d, frames[i - 3].serial, "a frame of the loop"), Outcome::Completed);
    }
    d->wait(d->mark());
    if (testkit::runsKernels(*d))
        for (size_t i = 0; i < frames.size(); ++i) {
            const auto [sure, met] = compare(frames[i].hits->get()[0], rays, {{&m, at[i]}});
            EXPECT_GT(sure, 800u);
            EXPECT_GT(met, 300u);
        }
    frames.clear();
    // Steady: another turn of the same loop makes no driver object, a structure's included.
    const auto made = [] {
        const testkit::DriverCounts c = testkit::driverCounts();
        uint64_t n = 0;
        for (size_t r = 0; r < testkit::kRoles; ++r) n += c.madeOf[size_t(testkit::DriverClass::Structure)][r];
        return n;
    };
    auto open = holdOpen(*d);
    const auto turn = [&] {
        std::vector<Asking> loop;
        for (uint32_t i = 0; i < 12; ++i) {
            loop.push_back(submitAsking(*d, *ask, product, bytes, top, at[i], rayRange, uint32_t(rays.size())));
            if (i >= 2) EXPECT_EQ(outcomeOf(*d, loop[i - 2].serial), Outcome::Completed);
        }
        d->wait(d->mark());
    };
    turn(), turn();
    const uint64_t before = made();
    turn();
    if (!testkit::guards(*d))
        EXPECT_EQ(made(), before) << "a steady loop makes structures' driver objects";
    if (testkit::runsKernels(*d)) EXPECT_GT(before, 0u);
    open->release();
    EXPECT_TRUE(testkit::noErrors(*d));
}

// ---- Refusals and faults --------------------------------------------------------------------------------------------

// A Build pass is timed as any other: every timestamp beside one is given, and none is before the one ahead of it, also
// where nothing at all lies between two of them.
TEST(Rays, TimestampsBesideBuildsAreGivenInTheirOrder) {
    PLD_GPU_OPEN(d, withRays());
    PLD_NEEDS_RAYS(d);
    if (!d->facts().timestamps) GTEST_SKIP() << "no timestamps";
    const Mesh m = limb(40, 30);
    auto range = upload(*d, m);
    const Built b = describe(*d, {.triangles = {m.desc()}}), top = describeTop(*d, 1);
    for (int run = 0; run < 8; ++run) {
        Builder g;
        const uint32_t own = g.structure(b.size.structure), t = g.structure(top.size.structure);
        const uint32_t scratch = g.scratch(std::max(b.size.build, top.size.build)), records = g.recorded(d->facts().rays.instanceBytes);
        std::vector<uint32_t> stamps{g.timestamp()};
        const uint32_t pBuild = g.build({{own, W, kStageStructure}, {scratch, W, kStageStructure}}, kPassBuildPinned);
        stamps.push_back(g.timestamp()), stamps.push_back(g.timestamp());
        g.build({{t, W, kStageStructure}, {own, R, kStageStructure}, {scratch, W, kStageStructure}, {records, R, kStageStructure}});
        stamps.push_back(g.timestamp());
        const PassGraph graph = g.build();
        auto f = testkit::admit(*d, graph);
        ASSERT_TRUE(f);
        Bindings bind;
        bind.slots.resize(graph.slots.size());
        auto r = d->record(f, graph, bind);
        ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
        const Pin p = r->pin(range);
        const Serial s = recordAndSubmit(*d, r, graph, 0, *f, [&](List& l, uint32_t pass, Frame&) {
            if (graph.passes[pass].kind == PassKind::Timestamp) return l.timestamp(pass);
            PassEncoder* e = l.build(pass);
            if (!e) return false;
            if (pass == pBuild) {
                const TriangleData from[1] = {pinned(p, m)};
                const BottomBuild one[1] = {{&b.desc, from, {0, 0, b.size.structure}, {}, 1, 0}};
                e->buildBottom(one);
            } else {
                Instance in[1] = {placed(0, 0xFF, 1, 0, 0, 0, 0)};
                in[0].structure = {1, 0, b.size.structure};
                e->buildTop({&top.desc, 0, 2, 0, 3, 0, in});
            }
            e->end();
            return true;
        });
        ASSERT_NE(s, 0u) << r->refusal();
        ASSERT_EQ(outcomeSaying(*d, s, "a timed frame of builds"), Outcome::Completed);
        f->release();
        uint64_t last = 1;
        for (uint32_t k : stamps) {
            const uint64_t at = r->timestamp(k).value_or(0);
            EXPECT_NE(at, kTimestampNotYet);
            EXPECT_GE(at, last) << "run " << run << ", pass " << k;
            last = at;
        }
    }
    EXPECT_TRUE(testkit::noErrors(*d));
}

TEST(Rays, ADeviceNotOpenedForThemRefusesByName) {
    PLD_GPU_OPEN(d, testkit::options());
    const DeviceFacts f = d->facts();
    EXPECT_FALSE(f.rays.enabled);
    EXPECT_EQ(f.rays.instanceBytes, 0u);
    const std::string why = rayRefusal(f);
    ASSERT_NE(why, "");
    EXPECT_EQ(d->structureSizes({.triangles = {triangle().desc()}}).refusal, why);
    Builder g;
    g.build({{g.structure(), W, kStageStructure}});
    auto frame = testkit::admit(*d, g.build());
    ASSERT_TRUE(frame);
    const uint64_t errors = d->errorCount();
    auto r = d->record(frame, g.build());
    EXPECT_EQ(r->state(), RecordingState::Refused);
    EXPECT_NE(r->refusal().find(why), std::string::npos) << r->refusal();
    auto p = d->product(d->derivedBudget(), {{SlotKind::Structure, 256, {}, "s"}}, "a structure");
    EXPECT_EQ(p->state(), ProductState::Refused);
    EXPECT_NE(p->refusal().find(why), std::string::npos) << p->refusal();
    EXPECT_FALSE(d->computePipeline({shaders::rays(), "csAsk", "csAsk"}));
    const std::string pipeline = d->errors(errors).incidents.empty() ? "" : d->errors(errors).incidents.back().text;
    EXPECT_NE(pipeline.find(why), std::string::npos) << pipeline;
    EXPECT_GT(d->errorCount(), errors) << "a refusal of the caller's mistake is counted";
    frame->release();
    std::printf("[rays] %s: %s\n", testkit::executor().c_str(), why.c_str());
}

// Memory the driver refuses in the middle of a build, for the object of the structure being built: the recording is
// refused by name for memory, nothing of it is submitted, and the next frame's build works.
TEST(Rays, MemoryRefusedInTheMiddleOfABuildRefusesTheRecordingAlone) {
    PLD_GPU_OPEN(d, withRays());
    PLD_NEEDS_RAYS(d);
    const Mesh m = triangle();
    auto range = upload(*d, m);
    const Built b = describe(*d, {.triangles = {m.desc()}});
    const auto once = [&](bool refused) {
        Builder g;
        const uint32_t s = g.structure(2 * b.size.structure), scratch = g.scratch(2 * up(b.size.build));
        g.build({{s, W, kStageStructure}, {scratch, W, kStageStructure}}, kPassBuildPinned);
        const PassGraph graph = g.build();
        auto f = testkit::admit(*d, graph);
        ASSERT_TRUE(f);
        auto r = d->record(f, graph);
        const Pin p = r->pin(range);
        PassEncoder* e = r->list(0)->build(0);
        ASSERT_TRUE(e) << r->refusal();
        const TriangleData from[1] = {pinned(p, m)};
        const auto build = [&](uint64_t i) {
            const BottomBuild one[1] = {{&b.desc, from, {0, i * b.size.structure, b.size.structure}, {}, 1, i * up(b.size.build)}};
            e->buildBottom(one);
        };
        build(0);  // recorded, and then the next one's memory is refused
        EXPECT_EQ(r->state(), RecordingState::Recording) << r->refusal();
        if (refused) ASSERT_TRUE(detail::backendOf(*d).armNext(detail::BackendImpl::Hook::FailStructure));
        build(1);
        e->end();
        if (refused) {
            EXPECT_EQ(r->state(), RecordingState::Refused);
            EXPECT_EQ(r->refusalKind(), RefusalKind::Physical);
            EXPECT_NE(r->refusal().find("buildBottom"), std::string::npos) << r->refusal();
            std::printf("[rays] %s: %s\n", testkit::executor().c_str(), r->refusal().c_str());
        } else {
            ASSERT_TRUE(r->list(0)->end()) << r->refusal();
            const SegmentRef ref{r, 0};
            EXPECT_EQ(outcomeSaying(*d, d->submit({&ref, 1}), "a build after a refused one"), Outcome::Completed);
        }
        f->release();
    };
    once(true);
    EXPECT_TRUE(testkit::noErrors(*d)) << "a refusal for memory is no error";
    once(false);
    EXPECT_TRUE(testkit::noErrors(*d));
}

// A device lost under a build ends the process by name, as under any work.
void buildAndLose() {
    std::string why;
    auto d = testkit::open(withRays(), &why);
    if (!d || !testkit::armNext(*d, testkit::Hook::LoseDevice)) std::exit(1);
    const Mesh m = triangle();
    auto range = upload(*d, m);
    const Built b = describe(*d, {.triangles = {m.desc()}});
    Builder g;
    g.build({{g.structure(b.size.structure), W, kStageStructure}, {g.scratch(b.size.build), W, kStageStructure}}, kPassBuildPinned);
    const PassGraph graph = g.build();
    auto f = testkit::admit(*d, graph);
    auto r = d->record(f, graph);
    const Pin p = r->pin(range);
    PassEncoder* e = r->list(0)->build(0);
    const TriangleData from[1] = {pinned(p, m)};
    const BottomBuild one[1] = {{&b.desc, from, {0, 0, b.size.structure}, {}, 1, 0}};
    e->buildBottom(one), e->end(), r->list(0)->end();
    const SegmentRef ref{r, 0};
    d->wait(d->submit({&ref, 1}));
    std::exit(2);
}
TEST(RaysDeathTest, ADeviceLostUnderABuildEndsTheProcessByName) {
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    {
        PLD_GPU_OPEN(d, withRays());
        PLD_NEEDS_RAYS(d);
        if (!testkit::armNext(*d, testkit::Hook::LoseDevice)) GTEST_SKIP() << "this executor loses no device";
        // Unarmed by the process this one ends in: the device here submits nothing but its closing mark.
    }
    EXPECT_EXIT(buildAndLose(), ::testing::ExitedWithCode(kDeviceLostExit), "device lost");
}

// ---- Timed ------------------------------------------------------------------------------------------------------------

// What a mesh of about 100 thousand triangles costs: its build by each setting, its size compacted, its refit, the
// top-level structure over it, and one shadow ray a pixel at 1920x1080 from a picture of it. GPU time between Timestamp
// passes, medians of 20 after 4 unrecorded; without validation.
TEST(RaysCost, AMeshOfAHundredThousandTriangles) {
    const char* ask = std::getenv("PALLADION_GPU_RAYS_COST");
    if (!ask || std::string(ask) != "1") GTEST_SKIP() << "PALLADION_GPU_RAYS_COST=1 runs the timed row";
    DeviceOptions o = withRays();
    o.validation = false;
    PLD_GPU_OPEN(d, o);
    PLD_NEEDS_RAYS(d);
    ASSERT_TRUE(testkit::unvalidated(*d));
    PLD_GPU_COMPARES_KERNEL_BYTES(*d);
    if (!d->facts().timestamps) GTEST_SKIP() << "no timestamps";
    Kernels k(*d);
    auto depth = k.compute(shaders::rays(), "csDepth"), lit = k.compute(shaders::rays(), "csLit"), bend = k.compute(shaders::rays(), "csBend");
    const Mesh m = limb(250, 200);
    const uint32_t vertices = uint32_t(m.vertices.size() / 6);
    auto range = upload(*d, m);
    const Built top = describeTop(*d, 1);
    constexpr uint32_t kW = 1920, kH = 1080;
    struct Arm {
        const char* name;
        StructureDesc desc;
    };
    const Arm arms[] = {{"fast rays, compacted", {.triangles = {m.desc()}, .compact = true}},
                        {"fast rays, may be refitted", {.triangles = {m.desc()}, .refit = true}},
                        {"fast build", {.triangles = {m.desc()}, .fastBuild = true}}};
    std::printf("[rays] %u triangles, %u vertices, %s\n", m.desc().triangles, vertices, testkit::validationTag(*d).c_str());
    for (const Arm& arm : arms) {
        const Built b = describe(*d, arm.desc);
        std::shared_ptr<Product> small = arm.desc.compact ? compacted(*d, m, range, b) : nullptr;
        const uint64_t smallBytes = small ? small->component(0).bytes : 0;
        // Per frame: bend, build over the bent vertices, refit in place, top over what is asked, picture, shadow rays.
        Builder g;
        const uint32_t bent = g.scratch(m.indexOffset()), own = g.structure(b.size.structure);
        const uint32_t scratch = g.scratch(std::max(b.size.build, b.size.refit)), t = g.structure(top.size.structure);
        const uint32_t topScratch = g.scratch(top.size.build), records = g.recorded(d->facts().rays.instanceBytes);
        const uint32_t z = g.scratch(uint64_t(kW) * kH * 4), out = g.scratch(uint64_t(kW) * kH * 4), read = g.readback(uint64_t(kW) * kH * 4);
        const uint32_t kept = small ? g.structureProduct(false, smallBytes) : own;
        const uint32_t pBend = g.compute({{bent, W, kStageCompute}});
        g.timestamp();
        const uint32_t pBuild = g.build({{own, W, kStageStructure}, {scratch, W, kStageStructure}, {bent, R, kStageStructure}}, kPassBuildPinned);
        g.timestamp();
        const uint32_t pRefit = arm.desc.refit ? g.build({{own, RW, kStageStructure}, {scratch, W, kStageStructure}, {bent, R, kStageStructure}}, kPassBuildPinned) : ~0u;
        g.timestamp();
        const uint32_t pTop = g.build({{t, W, kStageStructure}, {kept, R, kStageStructure}, {topScratch, W, kStageStructure}, {records, R, kStageStructure}});
        g.timestamp();
        const uint32_t pDepth = g.compute({{z, W, kStageCompute}, {t, R, kStageCompute}, {kept, R, kStageCompute}});
        g.timestamp();
        const uint32_t pLit = g.compute({{z, R, kStageCompute}, {out, W, kStageCompute}, {t, R, kStageCompute}, {kept, R, kStageCompute}});
        g.timestamp();
        g.copy(out, read);
        const PassGraph graph = g.build();
        std::vector<std::array<double, 5>> rows;
        uint32_t counts[3] = {};
        for (int run = 0; run < 24; ++run) {
            auto f = testkit::admit(*d, graph);
            ASSERT_TRUE(f);
            Bindings bind;
            bind.slots.resize(graph.slots.size());
            if (small) bind.slots[kept].product = small;
            auto r = d->record(f, graph, bind);
            ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
            const Pin p = r->pin(range);
            auto captured = Captured::on(r, {read});
            const Serial s = recordAndSubmit(*d, r, graph, 0, *f, [&](List& l, uint32_t pass, Frame&) {
                const PassKind kind = graph.passes[pass].kind;
                if (kind == PassKind::Timestamp) return l.timestamp(pass);
                if (kind == PassKind::Copy) return l.copy(pass, 0, 0, uint64_t(kW) * kH * 4);
                PassEncoder* e = kind == PassKind::BuildStructures ? l.build(pass) : l.compute(pass);
                if (!e) return false;
                const auto use = [&](uint32_t slot) { return useOf(graph, pass, slot); };
                const StructurePlace mine{0, 0, b.size.structure};
                const TriangleData from[1] = {{BuildSource::slot(2), BuildSource::pinned(p, m.indexOffset()), {}}};
                if (pass == pBend) {
                    const BendPush q{p.address, e->address(0), vertices, 0.2f};
                    e->dispatch(bend.get(), &q, sizeof q, (vertices + 63) / 64);
                } else if (pass == pBuild || pass == pRefit) {
                    BottomBuild one[1] = {{&b.desc, from, mine, {}, 1, 0}};
                    if (pass == pRefit) one[0].from = mine;
                    e->buildBottom(one);
                } else if (pass == pTop) {
                    Instance in[1] = {placed(0, 0xFF, 2.3f, 0, 0, 0, 0)};  // over most of the picture
                    in[0].structure = {1, 0, small ? smallBytes : b.size.structure};
                    e->buildTop({&top.desc, 0, 2, 0, 3, 0, in});
                } else {
                    EyePush q;
                    q.depth = e->address(use(z)), q.scene = e->handle(use(t)), q.size[0] = kW, q.size[1] = kH, q.seed = uint32_t(run);
                    if (pass == pLit) q.lit = e->address(use(out));
                    e->dispatch(pass == pDepth ? depth.get() : lit.get(), &q, sizeof q, (kW + 7) / 8, (kH + 7) / 8);
                }
                e->end();
                return true;
            });
            ASSERT_NE(s, 0u) << r->refusal();
            ASSERT_EQ(outcomeSaying(*d, s, "a timed frame"), Outcome::Completed);
            f->release();
            std::vector<uint64_t> at;
            for (uint32_t pass = 0; pass < graph.passes.size(); ++pass)
                if (graph.passes[pass].kind == PassKind::Timestamp) at.push_back(r->timestamp(pass).value_or(0));
            ASSERT_EQ(at.size(), 6u);
            if (run >= 4) {
                auto& row = rows.emplace_back();
                for (int i = 0; i < 5; ++i) row[size_t(i)] = double(at[size_t(i) + 1] - at[size_t(i)]) / 1e6;
            }
            if (run == 0)
                for (uint32_t w : words(captured->get()[0])) ++counts[std::min(w, 2u)];
        }
        double median[5];
        for (size_t i = 0; i < 5; ++i) {
            std::vector<double> v;
            for (const auto& row : rows) v.push_back(row[i]);
            std::sort(v.begin(), v.end());
            median[i] = v[v.size() / 2];
        }
        std::printf("[rays] %s: %.2f MiB%s; build %.3f ms, refit %.3f ms, top %.3f ms, a primary ray a pixel %.3f ms, a shadow ray a "
                    "pixel %.3f ms (%u in shadow, %u lit, %u meet nothing)\n",
                    arm.name, double(b.size.structure) / (1 << 20), small ? (", compacted " + std::to_string(double(smallBytes) / (1 << 20)) + " MiB").c_str() : "",
                    median[0], arm.desc.refit ? median[1] : 0.0, median[2], median[3], median[4], counts[0], counts[1], counts[2]);
        std::fflush(stdout);
        EXPECT_GT(counts[0], 0u);
        EXPECT_GT(counts[1], 0u);
    }
    EXPECT_TRUE(testkit::noErrors(*d));
}

// What a scene of many things costs a frame: 4096 instances of 64 meshes, the top-level structure over them built each
// frame: the CPU's time in buildTop, and the GPU's.
TEST(RaysCost, AFramesTopLevelStructureOfManyInstances) {
    const char* ask = std::getenv("PALLADION_GPU_RAYS_COST");
    if (!ask || std::string(ask) != "1") GTEST_SKIP() << "PALLADION_GPU_RAYS_COST=1 runs the timed row";
    DeviceOptions o = withRays();
    o.validation = false;
    PLD_GPU_OPEN(d, o);
    PLD_NEEDS_RAYS(d);
    ASSERT_TRUE(testkit::unvalidated(*d));
    if (!d->facts().timestamps) GTEST_SKIP() << "no timestamps";
    constexpr uint32_t kMeshes = 64, kInstances = 4096;
    const Mesh m = limb(10, 8);
    auto range = upload(*d, m);
    const Built b = describe(*d, {.triangles = {m.desc()}}), top = describeTop(*d, kInstances);
    const uint64_t each = up(b.size.build, 256), records = uint64_t(kInstances) * d->facts().rays.instanceBytes;
    auto meshes = d->product(d->derivedBudget(), {{SlotKind::Structure, kMeshes * b.size.structure, {}, "structures"}}, "meshes");
    std::vector<double> cpu, gpu;
    for (int run = -1; run < 24; ++run) {
        Builder g;
        const uint32_t bottoms = g.structureProduct(run < 0, kMeshes * b.size.structure);
        const uint32_t scratch = g.scratch(run < 0 ? kMeshes * each : top.size.build);
        if (run < 0) {
            g.build({{bottoms, W, kStageStructure}, {scratch, W, kStageStructure}}, kPassBuildPinned);
        } else {
            g.timestamp();
            g.build({{g.structure(top.size.structure), W, kStageStructure}, {bottoms, R, kStageStructure}, {scratch, W, kStageStructure},
                     {g.recorded(records), R, kStageStructure}});
            g.timestamp();
        }
        const PassGraph graph = g.build();
        auto f = testkit::admit(*d, graph);
        ASSERT_TRUE(f);
        Bindings bind;
        bind.slots.resize(graph.slots.size());
        bind.slots[bottoms].product = meshes;
        auto r = d->record(f, graph, bind);
        ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
        const Pin p = r->pin(range);
        double ms = 0;
        const Serial s = recordAndSubmit(*d, r, graph, 0, *f, [&](List& l, uint32_t pass, Frame&) {
            if (graph.passes[pass].kind == PassKind::Timestamp) return l.timestamp(pass);
            PassEncoder* e = l.build(pass);
            if (!e) return false;
            if (run < 0) {
                const TriangleData from[1] = {pinned(p, m)};
                std::vector<BottomBuild> all(kMeshes);
                for (uint32_t i = 0; i < kMeshes; ++i)
                    all[i] = {&b.desc, from, {0, i * b.size.structure, b.size.structure}, {}, 1, i * each};
                e->buildBottom(all);
            } else {
                std::vector<Instance> in(kInstances);
                for (uint32_t i = 0; i < kInstances; ++i) {
                    in[i] = placed(i, 0xFF, 1, float(i), float(i % 64) * 3, float(i / 64) * 3, 0);
                    in[i].structure = {1, i * 7 % kMeshes * b.size.structure, b.size.structure};
                }
                const auto t0 = std::chrono::steady_clock::now();
                e->buildTop({&top.desc, 0, 2, 0, 3, 0, in});
                ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            }
            e->end();
            return true;
        });
        ASSERT_NE(s, 0u) << r->refusal();
        ASSERT_EQ(outcomeSaying(*d, s, "a frame of many instances"), Outcome::Completed);
        f->release();
        if (run >= 4) cpu.push_back(ms), gpu.push_back(double(r->timestamp(2).value_or(0) - r->timestamp(0).value_or(0)) / 1e6);
    }
    std::sort(cpu.begin(), cpu.end()), std::sort(gpu.begin(), gpu.end());
    std::printf("[rays] %u instances of %u meshes, no two in a row of one: buildTop %.3f ms of the CPU, the build %.3f ms of the GPU, "
                "%.2f MiB\n",
                kInstances, kMeshes, cpu[cpu.size() / 2], gpu[gpu.size() / 2], double(top.size.structure) / (1 << 20));
    EXPECT_TRUE(testkit::noErrors(*d));
}

}  // namespace
}  // namespace palladion::gpu::battery
