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
struct Row { float light[3], back, far, from[3]; };  // of a direction: what gets out, what the body hides from afar as one number, and that times how far off it
                                                     // is; and where what gets out comes from, less the root's middle, times how much it is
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
    Row* sums;         // of the cells of a run up to one, itself among them
    // What is kept:
    uint* kept;        // by cell, direction: kKept places in the cell's box, ten bits an axis; the upper two of the first two words say how many
    float* running;    // by direction, room + 1 each
    uint* texels;      // of each map, kTexels directions with a border of one: four halves, light and what is hidden over the cell's weight; then a half each for how
                       // far off that is, over the same; then ten bits an axis each for where in the cell's box the light comes from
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
static const uint kAcross = kWays + 2, kTexels = kAcross * kAcross, kPlaces = kTexels * 2 + kTexels / 2, kMapWords = kPlaces + kTexels;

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
    float3 places = 0;
    const float3 root = float3(m->lit[m->head->root].mid[0], m->lit[m->head->root].mid[1], m->lit[m->head->root].mid[2]);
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
            const float hit = meets(from, to, body.mask, lift, kClose * body.side);
            if (hit < 1e29) back += 1, far += hit, behind[behinds++] = packed(at, low, size);
            else open += 1, places += at - root, out_[outs++] = packed(at, low, size);
        }
    }
    const float each = all / kMapRays;
    Row o;
    o.light[0] = sum.x * open / kMapRays, o.light[1] = sum.y * open / kMapRays, o.light[2] = sum.z * open / kMapRays, o.back = back * each, o.far = far * each;
    o.from[0] = places.x * each, o.from[1] = places.y * each, o.from[2] = places.z * each;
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
    for (uint k = 0; k < 3; ++k) a.light[k] += b.light[k], a.from[k] += b.from[k];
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
    if (first == 0) m->running[d * (m->room + 1)] = 0;
    float before = asOne(o);
    o = {};
    for (uint c = first; c < min(first + kRun, m->head->cells); ++c) {
        o = add(o, m->rows[c * kDirections + d]);
        m->sums[c * kDirections + d] = o, m->running[d * (m->room + 1) + c + 1] = before + asOne(o);
    }
}

// What a cell sends one way, or a pair's cells together.
Row sentBy(uint group, uint cells, int2 q) {
    Maps* m = p.maps;
    const int w = int(kWays);
    if (q.x < 0 || q.x >= w) q = int2(q.x < 0 ? -1 - q.x : 2 * w - 1 - q.x, w - 1 - q.y);  // over an edge the octahedron folds
    if (q.y < 0 || q.y >= w) q = int2(w - 1 - q.x, q.y < 0 ? -1 - q.y : 2 * w - 1 - q.y);
    const uint d = uint(q.y * w + q.x);
    if (group < cells) return m->rows[group * kDirections + d];
    // Of whole runs and of what of a run lies in it, so that a faint glow's isn't lost in the sum of all others.
    const Pair pair = m->pairs[group - cells];
    const uint from = pair.first / kRun, to = pair.last / kRun;
    Row o = m->sums[pair.last * kDirections + d];
    for (uint r = from; r < to; ++r) o = add(o, m->parts[r * kDirections + d]);
    if (pair.first % kRun != 0) {
        const Row a = m->sums[(pair.first - 1) * kDirections + d];
        for (uint k = 0; k < 3; ++k) o.light[k] = max(o.light[k] - a.light[k], 0.0), o.from[k] -= a.from[k];
        o.back = max(o.back - a.back, 0.0), o.far = max(o.far - a.far, 0.0);
    }
    return o;
}
float greyOf(Row r) { return grey(float3(r.light[0], r.light[1], r.light[2])); }

// A group a map, a lane a texel.
//
// A flat piece's light goes to nothing in a straight line and stays there. A mean between a direction before that and one after it
// would put the end at the latter, up to 25 degrees too far, and the floor before a flat glow would be lit where it lies in its
// plane. So a direction that gets nothing holds less than nothing, by the line through the two before it, and a reader cuts at 0.
[shader("compute")]
[numthreads(100, 1, 1)]
void csTexels(uint3 group: SV_GroupID, uint lane: SV_GroupIndex) {
    Maps* m = p.maps;
    const Head h = *m->head;
    if (group.x >= h.cells + h.pairs) return;
    const int2 q = int2(lane % kAcross, lane / kAcross) - 1;
    const uint number = group.x < h.cells ? m->room + group.x : group.x - h.cells, map = group.x < h.cells ? group.x : m->room + number;
    Row o = sentBy(group.x, h.cells, q);
    const Lit l = m->lit[number];
    const float by = 1 / max(grey(float3(l.light[0], l.light[1], l.light[2])), 1e-30);
    if (greyOf(o) * by < 1e-4) {
        float most = 1e-4;
        for (uint k = 0; k < 4; ++k) {
            const int2 e = k == 0 ? int2(1, 0) : k == 1 ? int2(-1, 0) : k == 2 ? int2(0, 1) : int2(0, -1);
            const Row a = sentBy(group.x, h.cells, q + e);
            const float first = greyOf(a) * by;
            if (first <= most) continue;
            most = first;
            const float less = clamp(greyOf(sentBy(group.x, h.cells, q + 2 * e)) * by / first - 2, 0.0, 1.0);
            for (uint c = 0; c < 3; ++c) o.light[c] = -less * a.light[c], o.from[c] = -less * a.from[c];
        }
    }
    uint* to = m->texels + map * kMapWords;
    to[2 * lane] = halves(o.light[0] * by, o.light[1] * by), to[2 * lane + 1] = halves(o.light[2] * by, o.back * by);
    // Two lanes share a word of the last part.
    const uint far = f2h(min(o.far * by, 6e4));
    InterlockedAnd(to[2 * kTexels + lane / 2], (lane & 1) != 0 ? 0xffffu : 0xffff0000u);
    InterlockedOr(to[2 * kTexels + lane / 2], (lane & 1) != 0 ? far << 16 : far);
    const float all = greyOf(o);
    const float2 x = wholes(l.box[0]), y = wholes(l.box[1]), z = wholes(l.box[2]);
    const float3 half_ = float3(x, y.x) * l.size, off = float3(y.y, z) * l.size;
    const Lit root = m->lit[h.root];
    float3 at = all != 0 ? float3(o.from[0], o.from[1], o.from[2]) / all + float3(root.mid[0] - l.mid[0], root.mid[1] - l.mid[1], root.mid[2] - l.mid[2]) : 0;
    const uint3 in_ = uint3(clamp((at - off) / max(half_, 1e-9) * 511.5 + 512, 0.0, 1023.0));
    to[kPlaces + lane] = in_.x | in_.y << 10 | in_.z << 20;
}
