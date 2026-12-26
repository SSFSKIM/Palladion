// What each cell sends by direction, past its own body and past what lies against it: by rays from pieces that are picked by
// how much they send that way. And what a ray of the picture needs to find a place in any cell quickly: by direction, the
// running sum over all cells in the tree's order, and a few places whose light got out.
#include "cell.slang"
#include "../cells/cells.slang"

struct Body {
    float place[12];
    float perHalf, side;
    uint bits, mask;
};
struct Row { float light[3], back, far; };  // of a direction: what gets out, what the body hides from afar as one number, and that times how far off it is
struct Maps {
    Head* head;
    Leaf* leaves;
    Cell* cells;
    Pair* pairs;
    Lit* lit;
    Piece* pieces;     // in order
    Body* bodies;
    uint* args;
    Row* rows;         // by cell, then direction
    Row* parts;        // of kRun cells each
    Row* sums;         // of all cells before one, and after the last of all
    // What is kept:
    uint* kept;        // by cell, direction: kKept places in the cell's box, ten bits an axis; the upper two of the first two words say how many
    float* running;    // by direction, room + 1 each
    uint* texels;      // of each map, kTexels directions with a border of one: four halves, light and what is hidden over the cell's weight; then a half each for how far off that is, over the same
    uint* owners;      // by cell: its body's side, and its bit
    uint room;
};
struct Push {
    Maps* maps;
    uint asks, pad;  // whether there is a scene
    DescriptorHandle<RaytracingAccelerationStructure> scene;
};
[[vk::push_constant]] ConstantBuffer<Push> p;

static const uint kKept = 8, kMapRays = 16, kMostPicked = 512, kRun = 128;
static const uint kAcross = kWays + 2, kTexels = kAcross * kAcross, kMapWords = kTexels * 2 + kTexels / 2;

[shader("compute")]
[numthreads(1, 1, 1)]
void csMapArgs() {
    Maps* m = p.maps;
    const Head h = *m->head;
    setArgs(m->args, 0, h.cells), setArgs(m->args, 1, h.cells + h.pairs), setArgs(m->args, 2, upTo(h.cells, kRun));
}

float meets(float3 from, float3 way, uint mask, float near, float far) {
    if (p.asks == 0) return 1e30;
    RayDesc r;
    r.Origin = from, r.Direction = way, r.TMin = near, r.TMax = far;
    RayQuery<RAY_FLAG_FORCE_OPAQUE> q;
    q.TraceRayInline(p.scene, RAY_FLAG_NONE, mask, r);
    q.Proceed();
    return q.CommittedStatus() == COMMITTED_TRIANGLE_HIT ? q.CommittedRayT() : 1e30;
}
uint packed(float3 at, float3 low, float3 size) {
    const uint3 q = uint3(clamp(floor((at - low) / size * 1024), 0.0, 1023.0));
    return q.x | q.y << 10 | q.z << 20;
}

// A group a cell, a lane a direction.
[shader("compute")]
[numthreads(64, 1, 1)]
void csMaps(uint3 group: SV_GroupID, uint d: SV_GroupIndex) {
    Maps* m = p.maps;
    const Cell c = m->cells[group.x];
    const Leaf last = m->leaves[c.first + c.count - 1];
    const uint first = m->leaves[c.first].first, count = last.first + last.count - first, looked = min(count, kMostPicked);
    const float times = float(count) / float(looked);
    const Body body = m->bodies[c.body];
    const Lit cell = m->lit[m->room + group.x];
    const float2 z = wholes(cell.box[1]), xy = wholes(cell.box[0]), yz = wholes(cell.box[2]);
    const float3 half_ = float3(xy, z.x) * cell.size, low = float3(cell.mid[0], cell.mid[1], cell.mid[2]) + float3(z.y, yz) * cell.size - half_, size = max(2 * half_, 1e-6);
    const uint2 square = uint2(d % kWays, d / kWays);
    const float3 mid = octa((float2(square) + .5) / kWays);
    float3 sum = 0;
    for (uint k = 0; k < looked; ++k) {
        const Piece x = m->pieces[first + (looked == count ? k : uint(uint64_t(k) * count / looked))];
        sum += light(x) * (max(dot(facing(x), mid), 0.0) / 2 * times);
    }
    const float all = grey(sum);
    float open = 0, back = 0, far = 0;
    uint out_[kMapRays], behind[kMapRays], outs = 0, behinds = 0;
    if (all > 0) {
        // The rays' pieces in one walk: they are asked for in rising order.
        const float turn = radical(hashOf(d) ^ 0x55u), lift = body.side / 400;
        uint k = 0;
        Piece x = m->pieces[first];
        float3 n = facing(x);
        float upTo_ = grey(light(x) * (max(dot(n, mid), 0.0) / 2 * times));
        for (uint r = 0; r < kMapRays; ++r) {
            const float want = (float(r) + turn) / kMapRays * all;
            while (upTo_ <= want && k + 1 < looked) {
                ++k;
                x = m->pieces[first + (looked == count ? k : uint(uint64_t(k) * count / looked))], n = facing(x);
                upTo_ += grey(light(x) * (max(dot(n, mid), 0.0) / 2 * times));
            }
            const float3 up = normalize(n);
            float3 to = octa((float2(square) + frac(float2(float(r) * .7548777 + radical(d), float(r) * .5698403 + radical(hashOf(d))))) / kWays);
            if (dot(up, to) < .02) to = mid;
            const float3 at = (corner(x, 0) + corner(x, 1) + corner(x, 2)) * (1.0 / 3.0), from = at + up * (lift + 4e-7 * max(max(abs(at.x), abs(at.y)), abs(at.z)));
            if (meets(from, to, 255 & ~body.mask, lift, body.side / 2) < 1e29) continue;
            const float hit = meets(from, to, body.mask, lift, 1e6);
            if (hit < 1e29) back += 1, far += hit, behind[behinds++] = packed(at, low, size);
            else open += 1, out_[outs++] = packed(at, low, size);
        }
    }
    const float each = all / kMapRays;
    Row o;
    o.light[0] = sum.x * open / kMapRays, o.light[1] = sum.y * open / kMapRays, o.light[2] = sum.z * open / kMapRays, o.back = back * each, o.far = far * each;
    m->rows[group.x * kDirections + d] = o;
    // Some of the places whose light gets out; where there are none, of those that the body hides from afar.
    const uint from = outs != 0 ? outs : behinds, keep = min(from, kKept);
    for (uint k = 0; k < kKept; ++k) {
        uint word = 0;
        if (k < keep) word = outs != 0 ? out_[k * from / keep] : behind[k * from / keep];
        m->kept[(group.x * kDirections + d) * kKept + k] = word | (k == 0 ? keep & 3 : k == 1 ? keep >> 2 : 0) << 30;
    }
    if (d == 0) m->owners[2 * group.x] = asuint(body.side), m->owners[2 * group.x + 1] = body.mask;
}

Row add(Row a, Row b) {
    for (uint k = 0; k < 3; ++k) a.light[k] += b.light[k];
    a.back += b.back, a.far += b.far;
    return a;
}
float asOne(Row r) { return grey(float3(r.light[0], r.light[1], r.light[2])) + 1e-3 * r.back; }

[shader("compute")]
[numthreads(64, 1, 1)]
void csRunParts(uint3 group: SV_GroupID, uint d: SV_GroupIndex) {
    Maps* m = p.maps;
    Row o = {};
    for (uint c = group.x * kRun; c < min((group.x + 1) * kRun, m->head->cells); ++c) o = add(o, m->rows[c * kDirections + d]);
    m->parts[group.x * kDirections + d] = o;
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csRun(uint3 group: SV_GroupID, uint d: SV_GroupIndex) {
    Maps* m = p.maps;
    Row o = {};
    for (uint k = 0; k < group.x; ++k) o = add(o, m->parts[k * kDirections + d]);
    const uint first = group.x * kRun;
    if (first == 0) m->sums[d] = o, m->running[d * (m->room + 1)] = 0;
    for (uint c = first; c < min(first + kRun, m->head->cells); ++c) {
        o = add(o, m->rows[c * kDirections + d]);
        m->sums[(c + 1) * kDirections + d] = o, m->running[d * (m->room + 1) + c + 1] = asOne(o);
    }
}

// A group a map, a lane a texel: a cell's own, or of a pair what its cells send together.
[shader("compute")]
[numthreads(100, 1, 1)]
void csTexels(uint3 group: SV_GroupID, uint lane: SV_GroupIndex) {
    Maps* m = p.maps;
    const Head h = *m->head;
    if (group.x >= h.cells + h.pairs) return;
    int2 q = int2(lane % kAcross, lane / kAcross) - 1;
    const int w = int(kWays);
    if (q.x < 0 || q.x >= w) q = int2(clamp(q.x, 0, w - 1), w - 1 - q.y);  // over an edge the octahedron folds
    if (q.y < 0 || q.y >= w) q = int2(w - 1 - q.x, clamp(q.y, 0, w - 1));
    const uint d = uint(q.y * w + q.x);
    Row o;
    uint number, map;
    if (group.x < h.cells) {
        number = m->room + group.x, map = group.x, o = m->rows[group.x * kDirections + d];
    } else {
        number = group.x - h.cells, map = m->room + number;
        const Row a = m->sums[m->pairs[number].first * kDirections + d], b = m->sums[(m->pairs[number].last + 1) * kDirections + d];
        for (uint k = 0; k < 3; ++k) o.light[k] = max(b.light[k] - a.light[k], 0.0);
        o.back = max(b.back - a.back, 0.0), o.far = max(b.far - a.far, 0.0);
    }
    const Lit l = m->lit[number];
    const float by = 1 / max(grey(float3(l.light[0], l.light[1], l.light[2])), 1e-30);
    uint* to = m->texels + map * kMapWords;
    to[2 * lane] = halves(o.light[0] * by, o.light[1] * by), to[2 * lane + 1] = halves(o.light[2] * by, o.back * by);
    // Two lanes share a word of the last part.
    const uint far = f32tof16(min(o.far * by, 6e4));
    InterlockedAnd(to[2 * kTexels + lane / 2], (lane & 1) != 0 ? 0xffffu : 0xffff0000u);
    InterlockedOr(to[2 * kTexels + lane / 2], (lane & 1) != 0 ? far << 16 : far);
}
