// A mesh whose points are data over time, at a moment (cpp/render/shapes): where each vertex is between two samples, which
// are read as they lie in their files (cpp/ir shape_block.h), or among a skin's points by its shares of them, or where a skin's
// keys and joints carry its point, and the normals of its triangles there. Both passes are a line
// of units of 64 vertices that goes through the records one after another.
static const uint kFold = 32768;  // workgroups along x
static const uint kNone = 0xFFFFFFFFu;
static const uint kCarried = 1, kPoints = 2, kBent = 3, kSlides = 4;  // Posed.way
static const uint kOne = 1u << 31;  // SkinPull.of: one of the bends

// A mesh at one step.
struct Posed {
    uint* from;    // the samples round the moment: the same at one of them. Of kPoints: x, y and z of each point,
    uint* to;      // and what shares each of the mesh's points has of those; null where they are its own. Of kBent: what the
                   // rig says at the moment, each joint and then each number of a key, and the skin (bentAt)
    uint* faces;   // what holds at every moment (faces.h)
    uint* out;     // six words a vertex: its place and its normal; then a number a vertex
    float share, seconds;  // of the way between them, and how long that is; of kSlides, how long after the one sample it is
    uint vertices, first;  // how many; and its first unit
    uint ofPoint, ofShare, starts, corners;  // words in `faces`, 0 for none
    uint value;    // which of the samples' numbers follows, kNone for none; of kPoints, how many points have shares
    uint way;      // between samples: straight, or along the curve of both samples' speeds; or kPoints, kBent; or from one, along its speeds
};
struct Pass {
    Posed* records;
    uint base, end;     // the units of this dispatch
    uint first, count;  // the records they lie in
};
[[vk::push_constant]] ConstantBuffer<Pass> gPass;

bool findVertex(uint3 group, uint3 thread, out uint record, out uint vertex) {
    record = gPass.first, vertex = 0;
    const uint unit = gPass.base + group.y * kFold + group.x;
    if (unit >= gPass.end) return false;
    for (uint n = gPass.count; n > 1;) {
        const uint half = n / 2;
        if (gPass.records[record + half].first <= unit) { record += half; n -= half; }
        else n = half;
    }
    vertex = (unit - gPass.records[record].first) * 64 + thread.x;
    return vertex < gPass.records[record].vertices;
}

// ---- A block (shape_block.h): its head in words ----------------------------------------------------------------------

static const uint kValues = 7, kPlaces = 8, kSpeeds = 9, kNormals = 10, kValueForm = 11, kValueLow = 18, kValueHigh = 22,
                  kGroupsAt = 26, kPlacesAt = 28, kSpeedsAt = 30, kNormalsAt = 32, kValuesAt = 34;
static const uint kFloats = 2;  // PlaceForm, SpeedForm

uint* streamOf(uint* block, uint at) { return block + block[at] / 4; }  // a block has fewer than 2^32 bytes (faces.cpp)
float3 floats(uint* from) { return float3(asfloat(from[0]), asfloat(from[1]), asfloat(from[2])); }
// Where a point is counted from, and how far: two numbers, so that the way between two samples of one group is exact.
struct Place { float3 low, off; };
Place placeIn(uint* block, uint point) {
    Place o;
    uint* at = streamOf(block, kPlacesAt);
    if (block[kPlaces] == kFloats) {
        o.low = floats(at + 3 * point), o.off = 0;
        return o;
    }
    uint* group = streamOf(block, kGroupsAt) + 8 * (point / 64);
    const uint half = 3 * point, a = at[half / 2], b = at[half / 2 + 1];
    const uint3 n = (half & 1) != 0 ? uint3(a >> 16, b & 0xFFFFu, b >> 16) : uint3(a & 0xFFFFu, a >> 16, b & 0xFFFFu);
    o.low = floats(group), o.off = float3(n) * asfloat(group[3]);
    return o;
}
float3 speedIn(uint* block, uint point) {
    const uint form = block[kSpeeds];
    if (form == 0) return 0;
    uint* at = streamOf(block, kSpeedsAt);
    if (form == kFloats) return floats(at + 3 * point);
    uint* group = streamOf(block, kGroupsAt) + 8 * (point / 64);
    const uint n = at[point];
    return floats(group + 4) + float3(int3(int(n & 2047u) - 1024, int(n >> 11 & 2047u) - 1024, 2 * (int(n >> 22) - 512))) * asfloat(group[7]);
}
float3 normalIn(uint* block, uint point) {
    const uint n = streamOf(block, kNormalsAt)[point];
    const float2 e = max(float2(int2(int(n << 16) >> 16, int(n) >> 16)) / 32767.0, -1.0);
    float3 v = float3(e, 1.0 - abs(e.x) - abs(e.y));
    if (v.z < 0) v.xy = (1.0 - abs(v.yx)) * float2(v.x < 0 ? -1.0 : 1.0, v.y < 0 ? -1.0 : 1.0);
    return normalize(v);
}
float valueIn(uint* block, uint point, uint which) {
    const uint at = point * block[kValues] + which;
    uint* values = streamOf(block, kValuesAt);
    const float share = block[kValueForm] == 1 ? float(values[at / 4] >> 8 * (at % 4) & 255u) / 255.0 : float(values[at / 2] >> 16 * (at % 2) & 0xFFFFu) / 65535.0;
    const float low = asfloat(block[kValueLow + which]);
    return low + share * (asfloat(block[kValueHigh + which]) - low);
}

// Where a point is that has its shares of others: where they begin, for each point and at the end; then a point and its share.
float3 sharedAt(Posed m, uint count, uint point) {
    float3 sum = 0;
    for (uint k = m.to[point], end = m.to[point + 1]; k < end; ++k) sum += floats(m.from + 3 * m.to[count + 1 + 2 * k]) * asfloat(m.to[count + 2 + 2 * k]);
    return sum;
}

// Where a point is that a skin's keys carry and its joints bend, as eval::pose_skin has it on the processor. `skin` begins with
// eight words (SkinLoader, node.cpp): of a joint in `told`, how many words; then where in `skin` the points at rest lie, where each
// point's keys begin (0: it has none) and they, where its pulls begin (0) and they, the bones that bend; and how many words of `told`
// the joints take.
float3 turned(uint* m, float3 v) { return floats(m) * v.x + floats(m + 3) * v.y + floats(m + 6) * v.z; }
struct Pulled {
    float3 to;    // what the matrices make of it; of turns, what they stretch it to
    float4 q, d;  // and the turns' sum
    float4 first;
};
void pull(inout Pulled o, uint* skin, uint* told, uint joint, float share, float3 p) {
    uint* m = told + joint * skin[0];
    if (skin[0] == 12) {
        o.to += (turned(m, p) + floats(m + 9)) * share;
        return;
    }
    const float4 q = float4(floats(m + 9), asfloat(m[12])), d = float4(floats(m + 13), asfloat(m[16]));
    if (all(o.first == 0)) o.first = q;
    const float by = dot(q, o.first) < 0 ? -share : share;
    o.q += q * by, o.d += d * by, o.to += turned(m, p) * share;
}
float3 bentAt(uint* skin, uint* told, uint point) {
    float3 p = floats(skin + skin[1] + 3 * point);
    if (skin[2] != 0) {
        uint* begins = skin + skin[2] + point;
        for (uint k = begins[0], end = begins[1]; k < end; ++k) {
            uint* key = skin + skin[3] + 4 * k;
            const float by = asfloat(told[skin[7] + key[0]]);
            if (by != 0) p += floats(key + 1) * by;
        }
    }
    if (skin[4] == 0) return p;
    uint* begins = skin + skin[4] + point;
    if (begins[0] == begins[1]) return p;
    Pulled o = {};
    for (uint k = begins[0], end = begins[1]; k < end; ++k) {
        const uint of = skin[skin[5] + 2 * k];
        const float share = asfloat(skin[skin[5] + 2 * k + 1]);
        if ((of & kOne) == 0) {
            pull(o, skin, told, of, share, p);
            continue;
        }
        uint* bone = skin + skin[6] + 6 * (of & ~kOne);  // SkinBend: its first joint, how many pieces, and how far along it a point is
        const float at = saturate(dot(floats(bone + 2), p) + asfloat(bone[5])) * float(bone[1]);
        const uint piece = min(uint(at), bone[1] - 1);
        const float next = at - float(piece);
        pull(o, skin, told, bone[0] + piece, share * (1 - next), p);
        if (next > 0) pull(o, skin, told, bone[0] + piece + 1, share * next, p);
    }
    if (skin[0] == 12) return o.to;
    const float size = length(o.q), back = size > 0 ? 1 / size : 1;
    const float4 q = o.q * back, d = o.d * back;  // w first
    return o.to + cross(q.yzw, cross(q.yzw, o.to) + o.to * q.x) * 2 + (d.yzw * q.x - q.yzw * d.x + cross(q.yzw, d.yzw)) * 2;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void shapesPlaces(uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID) {
    uint record, vertex;
    if (!findVertex(group, thread, record, vertex)) return;
    const Posed m = gPass.records[record];
    const uint point = m.ofPoint != 0 ? m.faces[m.ofPoint + vertex] : vertex;
    if (m.way == kPoints || m.way == kBent) {
        const float3 at = m.way == kBent ? bentAt(m.to, m.from, point) : m.to == nullptr ? floats(m.from + 3 * point) : sharedAt(m, m.value, point);
        uint* to = m.out + 6 * vertex;
        to[0] = asuint(at.x), to[1] = asuint(at.y), to[2] = asuint(at.z);
        return;
    }
    const float w = m.share;
    const Place a = placeIn(m.from, point);
    precise float3 at = a.low + a.off;
    if (m.way == kSlides) at = a.low + (a.off + speedIn(m.from, point) * w);
    else if (w != 0) {
        const Place b = placeIn(m.to, point);
        const float3 way = (b.low - a.low) + (b.off - a.off);
        float3 gone = way * w;
        if (m.way == kCarried)
            gone = way * (w * w * (3 - 2 * w)) + (speedIn(m.from, point) * (1 - w) - speedIn(m.to, point) * w) * (w * (1 - w) * m.seconds);
        at = a.low + (a.off + gone);
    }
    uint* to = m.out + 6 * vertex;
    to[0] = asuint(at.x), to[1] = asuint(at.y), to[2] = asuint(at.z);
    if (m.from[kNormals] != 0) {
        const float3 from = normalIn(m.from, point);
        float3 n = w != 0 && m.way != kSlides ? lerp(from, normalIn(m.to, point), w) : from;
        const float size = length(n);
        n = size > 1e-6 ? n / size : from;
        to[3] = asuint(n.x), to[4] = asuint(n.y), to[5] = asuint(n.z);
    }
    if (m.value != kNone) {
        float v = valueIn(m.from, point, m.value);
        if (w != 0 && m.way != kSlides) v += (valueIn(m.to, point, m.value) - v) * w;
        m.out[6 * m.vertices + vertex] = asuint(v);
    }
}

// ---- Normals from places --------------------------------------------------------------------------------------------

[shader("compute")]
[numthreads(64, 1, 1)]
void shapesNormals(uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID) {
    uint record, vertex;
    if (!findVertex(group, thread, record, vertex)) return;
    const Posed m = gPass.records[record];
    if (m.way != kPoints && m.way != kBent && m.from[kNormals] != 0) return;  // the samples brought them
    const uint share = m.ofShare != 0 ? m.faces[m.ofShare + vertex] : vertex;
    float3 sum = 0, one = float3(0, 0, 1);
    float largest = 0, all = 0;
    for (uint k = m.faces[m.starts + share], end = m.faces[m.starts + share + 1]; k < end; ++k) {
        const uint corner = m.faces[m.corners + k], first = corner / 3 * 3, i = corner - first;
        const float3 here = floats(m.out + 6 * m.faces[corner]);
        float3 a = floats(m.out + 6 * m.faces[first + (i + 1) % 3]) - here, b = floats(m.out + 6 * m.faces[first + (i + 2) % 3]) - here;
        // Of about 1, so that no product of a small thing's leaves a float's range.
        const float size = max(max(max(abs(a.x), abs(a.y)), abs(a.z)), max(max(abs(b.x), abs(b.y)), abs(b.z)));
        if (!(size > 0)) continue;
        a /= size, b /= size;
        const float3 across = cross(a, b);
        const float area = length(across);
        if (!(area > 0)) continue;  // a line has no side
        const float3 face = across / area;
        const float angle = atan2(area, dot(a, b));
        sum += face * angle, all += angle;
        if (area * size * size > largest) largest = area * size * size, one = face;
    }
    const float size = length(sum);
    const float3 n = size > 1e-5 * all ? sum / size : one;  // sides that cancel out: the largest triangle's
    uint* to = m.out + 6 * vertex;
    to[3] = asuint(n.x), to[4] = asuint(n.y), to[5] = asuint(n.z);
}
