// The light that lamps send through clear bodies onto what lies about them. Rays from each lamp through each clear body, a square of cells over the disc that the body fills as the
// lamp sees it; where a chain ends on something that isn't clear its light is laid on the view, over the patch that the ray's cell and its part of the lamp become there.
#include "lens.slang"
struct Throw { float3 centre; float radius; uint body, lamp, cells, parts; uint seed; uint most; float spread; uint pad; Atomic<float>* onto; Atomic<uint>* counts; };  // parts: the lamp in parts x parts; most: rays of a chain; seed: ~0 for the fixed cells, else by chance; onto: the levels, three a place
#define T_ (*(Throw*)p.c)
static const uint kLevels = 7u;
uint levelAt(uint l) { uint at = 0u; [loop] for (uint k = 0; k < l; ++k) at += ((S->width >> k) + 1u) * ((S->height >> k) + 1u); return at; }

[shader("compute")]
[numthreads(64, 1, 1)]
void csThrow(uint3 t : SV_DispatchThreadID) {
    const uint which = t.x + t.y * 4194240u;
    const bool chance = T_.seed != ~0u;
    const uint n = T_.cells, parts = T_.parts, all_ = n * n * parts * parts;
    if (which >= all_) return;
    const uint instant = p.frame * S->moments + p.moment;
    const Camera c = S->cameras[instant];
    const Lamp l = S->lamps[instant * S->nlamps + T_.lamp];
    Rng rng;
    rng.s = pcg(which + pcg(T_.seed + pcg(T_.lamp + pcg(T_.body))));
    const uint cell = which / (parts * parts), part = which % (parts * parts);
    const float2 at_ = ((float2(cell % n, cell / n) + (chance ? rng.two() : float2(0.5))) / float(n)) * 2.0 - 1.0, on = ((float2(part % parts, part / parts) + (chance ? rng.two() : float2(0.5))) / float(parts)) * 2.0 - 1.0;
    const float cellWide = 2.0 * T_.radius / float(n), share = 1.0 / float(parts * parts);
    Change k[4];
    float3 from, way, flux;
    if (l.kind == 0.0) {
        const Basis b = basisOf(-l.at);
        const float r = sin(max(l.size, 1e-3) * 0.5);
        const float2 d = float2(on.x, on.y) * r * 0.886;
        way = normalize(-l.at + b.x * d.x + b.y * d.y);
        const float3 target = T_.centre + (b.x * at_.x + b.y * at_.y) * T_.radius;
        from = target - way * T_.radius * 4.0, flux = l.light * cellWide * cellWide * share;
        k[0].p = b.x * cellWide, k[0].d = 0.0, k[1].p = b.y * cellWide, k[1].d = 0.0;
        k[2].d = b.x * r / float(parts), k[2].p = -k[2].d * T_.radius * 4.0, k[3].d = b.y * r / float(parts), k[3].p = -k[3].d * T_.radius * 4.0;
    } else {
        const Basis b = basisOf(normalize(T_.centre - l.at));
        const float3 target = T_.centre + (b.x * at_.x + b.y * at_.y) * T_.radius;
        from = l.at + l.x * on.x + l.y * on.y;
        const float far = length(target - from);
        way = (target - from) / far;
        const float leaves = dot(way, l.way);
        if (leaves <= 0.0 && (uint(l.flags) & 1u) == 0u) return;
        flux = l.light * (abs(leaves) * l.size * share * cellWide * cellWide * max(dot(way, b.z), 0.0) / (far * far));
        const float3 a[4] = { b.x * cellWide, b.y * cellWide, l.x / float(parts), l.y / float(parts) };
        [ForceUnroll] for (uint d = 0; d < 4u; ++d) { const float3 side = a[d] - way * dot(a[d], way); k[d].p = d < 2u ? float3(0.0) : a[d], k[d].d = side * (d < 2u ? 1.0 : -1.0) / far; }
    }
    Inside in = inNothing();
    float3 through = 1.0;
    Surface y;
    bool lands = false;
    uint turns = pcg(cell + pcg(part));
    [loop] for (uint j = 0; j < min(T_.most, 32u); ++j) {
        const Hit h = castMid(kAll, from, way, 0.0, 1e30);
        if (!h.any() || (j == 0u && h.body != T_.body)) return;
        through *= exp(-absorbedIn(in, instant) * h.t);
        y = surfaceOf(S, instant, h.body, h.prim, h.bary, -way);
        [ForceUnroll] for (uint d = 0; d < 4u; ++d) k[d] = arrived(k[d], way, h.t, y.g);
        if (!(y.clear > 0.0)) { lands = j > 0u; break; }
        const Face f = faceOf(in, y, instant);
        if (f.none) { in = f.next, from = leaving(y, way); continue; }
        const Ways w = waysAt(y, f, y.n);
        const Bend bend = bendAt(instant, y.body, h.prim, y.within);
        // Fixed cells take the turns of a low sequence, so neighbours share the two ways out between them; the first face's own mirroring is left to chance.
        const float u = chance ? rng.one() : frac(float(turns) * 0x1p-32 + 0.754877666 * float(j));
        const bool mirror = u < w.share && (j > 0u || chance);
        [ForceUnroll] for (uint d = 0; d < 4u; ++d) { const float3 dn = turnOf(bend, y.n, k[d].p); if (mirror) k[d] = mirroredOff(k[d], way, y.n, dn); else if (!f.thin) k[d] = bentThrough(k[d], way, w.on, y.n, dn, f.eta); }
        if (mirror) way = w.back; else { if (j == 0u && !chance) through *= 1.0 - w.share; way = w.on, in = f.next, through *= y.base; }
        from = leaving(y, way);
    }
    if (!lands) return;
    const float3 q = pixelAndDepth(c, y.at), e = normalize(y.at - c.origin);
    if (q.z <= c.near || any(q.xy < -200.0) || any(q.xy > float2(S->width, S->height) + 200.0) || dot(y.g, e) >= 0.0) return;
    if (T_.counts != nullptr) T_.counts[0].add(1u);
    // Inside a body of index n the ways of light are n^2 times as dense, and as much thinner again for the eye outside: the view keeps light as that eye counts it.
    const uint around = ruling(in, instant);
    const float n1 = around == ~0u ? 1.0 : materialOf(instant, around)->ior;
    const float3 power = flux * through * (c.exposure / (kPi * n1 * n1));
    const float unit = q.z * length(c.across) / float(S->width);        // of the world, for a pixel across the way
    if (chance) {
        // By many: a place's light goes to the four pixels about it, for the ground that a pixel covers.
        const float covers = unit * unit * dot(normalize(c.ahead), e) / max(-dot(y.g, e), 0.02);
        const float2 g = q.xy - 0.5, f = frac(g);
        [ForceUnroll] for (uint m = 0; m < 4u; ++m) {
            const int2 x = int2(floor(g)) + int2(int(m & 1u), int(m >> 1));
            if (any(x < 0) || any(x >= int2(S->width, S->height))) continue;
            const LeanView w = L_.view[pixelOf(uint2(x))];
            if (w.body != y.body || abs(w.z - q.z) > 0.02 * q.z) continue;
            const float3 add_ = power / covers * (((m & 1u) != 0u ? f.x : 1.0 - f.x) * ((m >> 1) != 0u ? f.y : 1.0 - f.y));
            const uint o = pixelOf(uint2(x)) * 3u;
            T_.onto[o].add(add_.x), T_.onto[o + 1u].add(add_.y), T_.onto[o + 2u].add(add_.z);
        }
        return;
    }
    // The patch as a normal density over the ground: the cell's two sides, the lamp's part's two halves, and never less than a pixel.
    const Basis b = basisOf(y.g);
    float xx = unit * unit * 0.4, xy = 0.0, yy = xx;
    [ForceUnroll] for (uint d = 0; d < 4u; ++d) { const float2 v = float2(dot(k[d].p, b.x), dot(k[d].p, b.y)); const float by = d < 2u ? T_.spread * T_.spread : 1.0 / 3.0; xx += by * v.x * v.x, xy += by * v.x * v.y, yy += by * v.y * v.y; }
    const float det = xx * yy - xy * xy;
    if (!(det > 0.0) || !(det < 1e30)) return;
    const float major = sqrt(0.5 * (xx + yy) + sqrt(max(0.25 * (xx - yy) * (xx - yy) + xy * xy, 0.0)));
    const float reach = 2.6 * major / unit;
    const uint level = min(uint(max(ceil(log2(reach / 6.0)), 0.0)), kLevels - 1u);
    const float step = float(1u << level);
    const int2 size = int2(int(S->width >> level), int(S->height >> level));
    const float r = min(reach / step, 24.0);
    const int2 low = max(int2(floor(q.xy / step - r)), int2(0)), high = min(int2(ceil(q.xy / step + r)), size - 1);
    const float3 top = power / (2.0 * kPi * sqrt(det));
    const uint base = levelAt(level);
    if (T_.counts != nullptr && all(high >= low)) T_.counts[1].add(uint((high.x - low.x + 1) * (high.y - low.y + 1)));
    [loop] for (int v = low.y; v <= high.y; ++v) [loop] for (int h = low.x; h <= high.x; ++h) {
        const uint2 px = min(uint2((float2(h, v) + 0.5) * step), uint2(S->width, S->height) - 1u);
        const LeanView w = L_.view[pixelOf(px)];
        if (w.body != y.body) continue;
        const float3 off = whereOf(c, float2(px) + 0.5, w.z) - y.at;
        if (abs(dot(off, y.g)) > 0.5 * major + 0.01 * q.z) continue;
        const float2 s = float2(dot(off, b.x), dot(off, b.y));
        const float d2 = (yy * s.x * s.x - 2.0 * xy * s.x * s.y + xx * s.y * s.y) / det;
        if (d2 > 9.0) continue;
        const float3 add_ = top * exp(-0.5 * d2);
        const uint o = (base + uint(v) * (S->width >> level) + uint(h)) * 3u;
        T_.onto[o].add(add_.x), T_.onto[o + 1u].add(add_.y), T_.onto[o + 2u].add(add_.z);
    }
}
// z: the level that takes what the one above it holds, from the coarsest on; at 0 into b, float3 a pixel. x: by chance (n: 16, y: 1): how many rounds
[shader("compute")]
[numthreads(8, 8, 1)]
void csThrown(uint3 t : SV_DispatchThreadID) {
    const uint wide = S->width >> p.z, tall = S->height >> p.z;
    if (t.x >= wide || t.y >= tall) return;
    const uint2 px = min(uint2((float2(t.xy) + 0.5) * float(1u << p.z)), uint2(S->width, S->height) - 1u);
    const uint body = L_.bodies[pixelOf(px)], o = (levelAt(p.z) + t.y * wide + t.x) * 3u;
    float* l = (float*)T_.onto;
    float3 sum = float3(l[o], l[o + 1u], l[o + 2u]);
    if (body != ~0u && p.z + 1u < p.y) {
        const uint up = p.z + 1u, base = levelAt(up), across = S->width >> up;
        const int2 size = int2(int(across), int(S->height >> up));
        const float2 g = (float2(t.xy) + 0.5) * 0.5 - 0.5, f = frac(g);
        float3 s = 0.0;
        float n = 0.0;
        [ForceUnroll] for (uint m = 0; m < 4u; ++m) {
            const int2 x = clamp(int2(floor(g)) + int2(int(m & 1u), int(m >> 1)), int2(0), size - 1);
            const uint2 at = min(uint2((float2(x) + 0.5) * float(1u << up)), uint2(S->width, S->height) - 1u);
            if (L_.bodies[pixelOf(at)] != body) continue;
            const float by = ((m & 1u) != 0u ? f.x : 1.0 - f.x) * ((m >> 1) != 0u ? f.y : 1.0 - f.y) + 1e-4;
            const uint i = (base + uint(x.y) * across + uint(x.x)) * 3u;
            s += float3(l[i], l[i + 1u], l[i + 2u]) * by, n += by;
        }
        sum += s / max(n, 1e-4);
    }
    if (p.z == 0u) ((float3*)p.b)[pixelOf(t.xy)] = sum / float(p.y == 1u ? max(p.x, 1u) : 1u);
    else l[o] = sum.x, l[o + 1u] = sum.y, l[o + 2u] = sum.z;
}
// b: out, added to: the lamps' light straight on through clear things, unbent. n points on each lamp
[shader("compute")]
[numthreads(8, 8, 1)]
void csStraight(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= uint2(S->width, S->height))) return;
    const uint at = pixelOf(t.xy), instant = p.frame * S->moments + p.moment;
    const Settled v = L_.settled[at];
    if (v.body == ~0u) return;
    const Camera c = S->cameras[instant];
    Rng rng = rngOf(t.xy, 0u, 0u);
    const float3 w = normalize(eyeOf(c, float2(t.xy) + 0.5, float2(0.0)).way);
    Hit h = castMid(kSolid, c.origin, w, 0.0, 1e30, true);
    if (h.body != v.body) return;
    Surface y = surfaceOf(S, instant, h.body, h.prim, h.bary, -w);
    y.s.matte = 1.0;
    Gives g;
    lampsGive(y, 1.0, instant, g);
    float3 sum = 0.0;
    [loop] for (uint k = 0; k < min(S->nlamps, kLamps); ++k) [loop] for (uint j = 0; j < p.n; ++j) {
        const Lamp l = S->lamps[instant * S->nlamps + k];
        const float2 u = evenly(j, pcg(at + k));
        const Towards w2 = towardsLamp(l, y.at, u);
        if (dot(w2.way, y.n) <= 0.0 || !castMid(kClear, leaving(y, y.g), w2.way, 0.0, w2.reach * 0.9999).any()) continue;
        sum += g.matte[k] * (c.exposure / float(p.n)) * lampThrough(l, y, u, instant);
    }
    ((float3*)p.b)[at] += sum;
}
// The view with that light: a: float3 a pixel; x: how many paths stand in the view's sums
[shader("compute")]
[numthreads(8, 8, 1)]
void csAdded(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= uint2(S->width, S->height))) return;
    const uint at = pixelOf(t.xy);
    L_.view[at].round = H3(min(float3(L_.view[at].round) + ((float3*)p.b)[at], 6e4));
    lay(at);
}
// b: out, encoded: the whole picture by the view and the form. a: float4 four a pixel, csJoin's
[shader("compute")]
[numthreads(8, 8, 1)]
void csWhole(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= uint2(S->width, S->height))) return;
    const uint at = pixelOf(t.xy), instant = p.frame * S->moments + p.moment;
    const Settled s = L_.settled[at];
    const LeanView v = L_.view[at];
    float3 sum = 0.0;
    const Material m = *materialOf(instant, v.body == ~0u ? 0u : v.body);
    const float3 solid = v.body == ~0u ? S->skies[instant].background.rgb : agxFilm((float3(v.lamps) + float3(v.round)) * float3(v.colour) + s.mirrored / max(s.n, 1.0) + m.emission * S->cameras[instant].exposure);
    [ForceUnroll] for (uint k = 0; k < 4u; ++k) sum += 0.25 * ((L_.shows[at] >> (k + 1u) & 1u) != 0u ? agxFilm(((float4*)p.a)[at * 4u + k].rgb) : solid);
    ((float3*)p.b)[at] = encoded(sum);
}
