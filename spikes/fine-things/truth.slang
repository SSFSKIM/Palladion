// All the light, by paths: every bounce from strand to strand and on the solids. A strand's piece is a round thread so thin that
// light comes out where it went in.
#include "base.slang"
RWStructuredBuffer<float4> gSum;

struct Met { float t; int strand; float along, h; float3 way, normal; float3 place; uint piece; };
bool pieceMet(uint piece, float3 o, float3 d, float least, float most, out float t, out float share, out float h) {
    const uint k = g.points - 1u, s = piece / k, i = piece % k;
    const float4 a = gP[s * g.points + i], b = gP[s * g.points + i + 1u];
    const float3 u = b.xyz - a.xyz, w = o - a.xyz;
    const float uu = dot(u, u), ud = dot(u, d), wu = dot(w, u), wd = dot(w, d), det = uu - ud * ud;
    if (det <= 1e-7 * uu) return false;
    share = (wu - ud * wd) / det;
    t = share * ud - wd;
    if (share < 0.0 || share >= 1.0 || t <= least || t >= most) return false;
    const float3 off = w + d * t - u * share;
    const float3 side = cross(u, d) * rsqrt(det);  // unit, across both
    h = dot(off, side) / lerp(a.w, b.w, share);
    return abs(h) < 1.0;
}
Met follow(float3 o, float3 d, float least, float most, int not_) {
    RayQuery<RAY_FLAG_NONE> q;
    RayDesc ray = { o, least, d, most };
    q.TraceRayInline(gScene, RAY_FLAG_NONE, 255, ray);
    Met m = (Met)0;
    m.strand = -2;
    while (q.Proceed()) {
        if (q.CandidateType() == CANDIDATE_PROCEDURAL_PRIMITIVE) {
            const int p = int(q.CandidatePrimitiveIndex());
            if (abs(p - not_) <= 1 && not_ >= 0) continue;
            float t, share, h;
            if (pieceMet(uint(p), o, d, least, q.CommittedRayT(), t, share, h)) {
                q.CommitProceduralPrimitiveHit(t);
                m.piece = uint(p), m.along = share, m.h = h;
            }
        } else q.CommitNonOpaqueTriangleHit();
    }
    m.t = q.CommittedRayT();
    if (q.CommittedStatus() == COMMITTED_NOTHING) return m;
    m.place = o + d * m.t;
    if (q.CommittedStatus() == COMMITTED_TRIANGLE_HIT) {
        const uint3 f = gF[q.CommittedPrimitiveIndex()];
        m.strand = -1;
        m.normal = normalize(cross(gV[f.y] - gV[f.x], gV[f.z] - gV[f.x]));
        if (dot(m.normal, d) > 0.0) m.normal = -m.normal;
        return m;
    }
    const uint k = g.points - 1u;
    m.strand = int(m.piece / k);
    const uint i = m.piece % k, at = m.piece / k * g.points + i;
    m.way = normalize(gP[at + 1u].xyz - gP[at].xyz);
    m.along = (float(i) + m.along) / float(k);
    return m;
}
bool reaches(float3 o, float3 d, float least, float most, int not_) {
    RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH> q;
    RayDesc ray = { o, least, d, most };
    q.TraceRayInline(gScene, RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH, 255, ray);
    while (q.Proceed()) {
        if (q.CandidateType() == CANDIDATE_PROCEDURAL_PRIMITIVE) {
            const int p = int(q.CandidatePrimitiveIndex());
            if (abs(p - not_) <= 1 && not_ >= 0) continue;
            float t, share, h;
            if (pieceMet(uint(p), o, d, least, most, t, share, h)) q.CommitProceduralPrimitiveHit(t);
        } else q.CommitNonOpaqueTriangleHit();
    }
    return q.CommittedStatus() == COMMITTED_NOTHING;
}
static bool sStrand;  // whether the path met a strand first
// Light along the way back to `o`, of a path that begins there. parts: 0 all, 1 the first arrival of lamps alone, 2 of lamps and sky alone
float3 light1(float3 o, float3 d, inout Random r, float least, int last, out bool met) {
    const Strand look = strandOf(g.roughness, g.tilt, g.specular);
    float3 sum = 0.0, weight = 1.0;
    met = false, sStrand = false;
    for (uint bounce = 0; bounce <= g.most; ++bounce) {
        const Met m = follow(o, d, least, 1e6, last);
        if (m.strand == -2) { if ((bounce > 0u || last >= 0) && (g.part & 1u) == 0u) sum += weight * skyAt(d); break; }
        met = true;
        if (bounce == 0u) sStrand = m.strand >= 0;
        const float3 v = -d;
        const uint k = g.lamps == 0u ? 0u : min(uint(r.one() * float(g.lamps)), g.lamps - 1u);
        const Lamp l = gLamps[k];
        float3 to = 0.0, brought = 0.0;
        float far = 1e6;
        if (g.lamps > 0u) {
            const float2 of = r.two();
            if (l.kind == 2u) {
                const float3 at = l.at + l.x * (2.0 * of.x - 1.0) + l.y * (2.0 * of.y - 1.0) - m.place, n = cross(l.x, l.y);
                far = length(at), to = at / far;
                const float c = -dot(to, n);  // times the quarter of its area
                if (c > 0.0) brought = l.light * (4.0 * c / (far * far));
                far *= .9999;
            } else {
                const float down = of.x * .5 * l.size * l.size, side = sqrt(max(down * (2.0 - down), 0.0)), turn = 2.0 * PI * of.y;
                to = normalize(mul(float3(side * cos(turn), side * sin(turn), 1.0 - down), axesOf(l.at))), brought = l.light;
            }
            brought *= float(g.lamps);
        }
        if (m.strand == -1) {
            const float c = dot(m.normal, to);
            if (any(brought > 0.0) && c > 0.0 && (l.casts == 0u || reaches(m.place + m.normal * 1e-5 * g.scale, to, 0.0, far, -1))) sum += weight * g.skin * brought * c / PI;
            weight *= g.skin;
            const float2 of = r.two();
            const float turn = 2.0 * PI * of.x, side = sqrt(of.y);
            d = normalize(mul(float3(side * cos(turn), side * sin(turn), sqrt(1.0 - of.y)), axesOf(m.normal)));
            o = m.place + m.normal * 1e-5 * g.scale, last = -1, least = 0.0;
        } else {
            float3 e, b;
            across(m.way, v, e, b);
            const StrandSeen seen = strandSeen(look, dot(v, m.way));
            // h by the page is n . (e x t); the thread's surface there has n = e sqrt(1 - h^2) + side h. The sign of `h` across: side = u x d = v x u
            const StrandAcross a = strandAcross(look, seen.cosine, m.h);
            const StrandParts parts = strandParts(a, strandLoss(look, colourAt(uint(m.strand), m.along)));
            if (any(brought > 0.0) && (l.casts == 0u || reaches(m.place, to, 0.0, far, int(m.piece)))) {
                const StrandSends s = strandSends(look, seen, a, parts, dot(to, m.way), atan2(dot(to, b), dot(to, e)));
                sum += weight * (s.outside + s.inside) * brought;
            }
            float4 chance;
            [ForceUnroll] for (uint p = 0; p < 4; ++p) chance[p] = dot(parts.of[p], 1.0 / 3.0);
            const float whole = dot(chance, 1.0);
            float u = r.one() * whole;
            uint p = 0u;
            for (; p < 3u && u >= chance[p]; ++p) u -= chance[p];
            weight *= parts.of[p] * whole / max(chance[p], 1e-20);
            float sine, turned;
            strandTaken(look, seen, a, p, r.three(), sine, turned);
            const float side = sqrt(max(1.0 - sine * sine, 0.0));
            d = normalize(m.way * sine + (e * cos(turned) + b * sin(turned)) * side);
            o = m.place, last = int(m.piece), least = 0.0;
        }
        const float left = max(weight.x, max(weight.y, weight.z));
        if (bounce >= 4u) {
            const float stay = min(left, .98);
            if (r.one() >= stay) break;
            weight /= stay;
        }
        if (!(left > 0.0)) break;
    }
    return any(isnan(sum)) ? 0.0 : sum;
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csTruth(uint3 t : SV_DispatchThreadID) {
    if (t.x >= g.width || t.y + g.row >= g.height || t.y >= g.rows) return;
    const uint2 p = uint2(t.x, t.y + g.row);
    Random r = randomOf(p.x, p.y, g.seed);
    float4 sum = 0.0;
    for (uint k = 0; k < g.samples; ++k) {
        const float2 at = (float2(p) + r.two()) / float2(g.width, g.height) * 2.0 - 1.0;
        const float3 d = normalize(g.ahead + g.right * (at.x * g.tan_ * float(g.width) / float(g.height)) - g.up * (at.y * g.tan_));
        bool met;
        const float3 c = light1(g.eye, d, r, 0.0, -1, met);
        if ((g.part & 4u) != 0u && !sStrand) continue;  // of what shows strands alone
        sum += float4(c, met ? 1.0 : 0.0);
    }
    gSum[p.y * g.width + p.x] += sum;
}
