//! targets spirv
// The light that lamps send through clear solids onto the opaque things that a view shows: the bright line in a glass's shadow, the net of
// light on the floor of a pool. To a lamp's own rays a clear solid is opaque (rays.h, Casters::Choice::veils), and this is laid into the shadow
// that they find.
//
// From each lamp the same rays in every frame, a square of cells over the disc that a solid fills as the lamp sees it, each from a few parts of the
// lamp. A ray goes on at every face one of the two ways, turn and turn about, to where it ends on a thing that isn't clear. There its light is
// a soft patch, whose size and lean the ray's differentials say: how far its cell and its part of the lamp have spread. So a line is sharp and
// a large lamp's light is soft, without noise. The patches lie on the view, large ones on coarser copies of it (cpp/render/clear/clear.h).
//
//   csBodies  (clear_solids.slang)
//   csPlaces  what the view's first surfaces are, and how far off
//   csThrow   the rays and their patches
//   csGather  a level takes what the coarser one holds; the finest one is the product
#define CLEAR_SCENE g.scene
#include "clear_solids.slang"

struct ThrownView {
    uint4* seenRest;
    DescriptorHandle<Texture2D<uint2>> k, s;
    DescriptorHandle<Texture2D<uint>> more;
    DescriptorHandle<WTexture2D<float4>> light;
    DescriptorHandle<WTexture2D<float>> near;
    uint2* rest;
};
struct At { float z; uint draw; };  // of a pixel's first surface; 0: there is none that is lit
struct Thrown {
    ClearFrame* frame;
    Shaded* shaded;
    ThrownView* table;
    Things scene;
    Body* bodies;
    At* at;
    uint* count;    // how many records of the surfaces' `rest` there are, and how many are held
    uint* levels;   // three words a cell, in kUnits of light: a view's pixels, then each level of half the size
    uint pass;      // csGather's level
    uint pad;
};
[[vk::push_constant]] ConstantBuffer<Thrown> g;

static const uint kLevels = 7u;
static const float kUnits = 4096.0;
uint2 levelSize(uint l) { return l == 0u ? size() : (size() >> l) + 1u; }
uint levelAt(uint l) { uint at = 0u; [loop] for (uint k = 0; k < l; ++k) { const uint2 n = levelSize(k); at += n.x * n.y; } return at; }
int2 pixelAt(uint l, int2 cell) { return int2(min(uint2((float2(cell) + 0.5) * float(1u << l)), size() - 1u)); }
Surfaces opaque() { Surfaces o = { g.table->seenRest, g.table->k, g.table->s, g.table->more }; return o; }

[shader("compute")]
[numthreads(8, 8, 1)]
void csPlaces(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= size())) return;
    At o = { 0.0, 0u };
    if (surfaceCount(opaque(), int2(t.xy)) != 0u) {
        const Surface f = surfaceAt(opaque(), int2(t.xy), 0u);
        if (f.lit) o.z = f.depth, o.draw = drawOf(SHADED, f.triangle);
        if (surfaceCount(opaque(), int2(t.xy)) > 1u) InterlockedMax(g.count[0], surfaceAt(opaque(), int2(t.xy), surfaceCount(opaque(), int2(t.xy)) - 1u).index + 1u);
    }
    if (all(t.xy == 0u)) g.count[1] = g.frame->room;
    g.at[pixelOf(int2(t.xy))] = o;
}

// Where a place is in the picture, in pixels, and how far along the camera's axis; and back.
float3 inPicture(float3 at) {
    const SurfaceCamera v = *camera();
    const float3 to = at - v.origin, n = cross(v.across, v.down);
    const float depth = dot(to, n) / dot(v.ahead, n);
    const float3 aside = v.perspective == 0.0 ? to - v.ahead * depth : to / depth - v.ahead;
    return float3(dot(aside, v.across) / dot(v.across, v.across), dot(aside, v.down) / dot(v.down, v.down), depth);
}
float3 placeAt(float2 p, float depth) {
    const SurfaceCamera v = *camera();
    const float3 aside = v.across * p.x + v.down * p.y;
    return v.perspective == 0.0 ? v.origin + aside + v.ahead * depth : v.origin + (v.ahead + aside) * depth;
}

// How a way changes with one of the four numbers that a ray is taken by: the place on it, and its direction (Igehy, "Tracing Ray Differentials", 1999).
struct Change { float3 p, d; };
Change arrived(Change c, float3 way, float far, float3 flat) { c.p += far * c.d, c.p -= way * (dot(c.p, flat) / min(dot(way, flat), -1e-4)); return c; }
Change mirroredOff(Change c, float3 way, float3 n, float3 dn) { const float dv = dot(way, n), ddv = dot(c.d, n) + dot(way, dn); c.d -= 2.0 * (dv * dn + ddv * n); return c; }
Change bentThrough(Change c, float3 way, float3 on, float3 n, float3 dn, float eta) {
    const float dv = dot(way, n), ddv = dot(c.d, n) + dot(way, dn), under = min(dot(on, n), -1e-3), mu = eta * dv - under;
    c.d = eta * c.d - mu * dn - (eta - eta * eta * dv / under) * ddv * n;
    return c;
}
struct Bend { float3 e1, e2, g, n1, n2; float a; };  // a triangle's edges, their product, how its normal changes along them
Bend bendAt(Body body, uint triangle, float3x4 placed, bool within) {
    Placed place;
    place.x = placed._m00_m10_m20, place.y = placed._m01_m11_m21, place.z = placed._m02_m12_m22, place.at = placed._m03_m13_m23;
    place.side = dot(cross(place.x, place.y), place.z) < 0.0 ? -1.0 : 1.0, place.mirrored = false;
    uint* i = body.indices + 3u * triangle;
    float3 at[3], n[3];
    [ForceUnroll] for (uint k = 0; k < 3u; ++k) {
        uint* v = body.vertices + 6u * i[k];
        at[k] = place.way(words3(v)), n[k] = normalize(place.normal(asfloat(uint3(v[3], v[4], v[5])))) * (within ? -1.0 : 1.0);
    }
    Bend b;
    b.e1 = at[1] - at[0], b.e2 = at[2] - at[0], b.g = cross(b.e1, b.e2), b.n1 = n[1] - n[0], b.n2 = n[2] - n[0], b.a = max(dot(b.g, b.g), 1e-30);
    return b;
}
float3 turnOf(Bend b, float3 n, float3 along) {
    const float3 d = (b.n1 * dot(cross(along, b.e2), b.g) + b.n2 * dot(cross(b.e1, along), b.g)) / b.a;
    return d - n * dot(d, n);
}

static const float kSpread = 0.6;   // of a cell's side, how far a patch goes to each side of its middle
static const uint kMostFaces = 12u;
[shader("compute")]
[numthreads(64, 1, 1)]
void csThrow(uint3 t : SV_DispatchThreadID) {
    const uint n = g.frame->cells, parts = g.frame->parts;
    if (t.y >= g.frame->paired || t.x >= n * n * parts * parts) return;
    const Pair pair = ((Pair*)(words() + g.frame->pairs))[t.y];
    const Lamp l = lamps()[pair.lamp];
    const uint cell = t.x / (parts * parts), part = t.x % (parts * parts), moment = g.frame->moment;
    const float2 at = ((float2(cell % n, cell / n) + 0.5) / float(n)) * 2.0 - 1.0, on = ((float2(part % parts, part / parts) + 0.5) / float(parts)) * 2.0 - 1.0;
    const float wide = 2.0 * pair.radius / float(n), share = pair.share / float(parts * parts);
    Change c[4];
    float3 from, way, flux;
    if (l.kind == kLampDirectional || l.kind == kLampSun) {
        const float3x3 b = axesAbout(-l.at);
        const float r = max(l.kind == kLampSun ? l.size : 0.0, 5e-4), back = 4.0 * pair.radius;
        way = normalize(-l.at + (b[0] * on.x + b[1] * on.y) * (0.886 * r));
        from = pair.middle + (b[0] * at.x + b[1] * at.y) * pair.radius - way * back;
        flux = l.light * (wide * wide * share);
        c[0].p = b[0] * wide, c[0].d = 0.0, c[1].p = b[1] * wide, c[1].d = 0.0;
        c[2].d = b[0] * (r / float(parts)), c[2].p = -c[2].d * back, c[3].d = b[1] * (r / float(parts)), c[3].p = -c[3].d * back;
    } else {
        const float3x3 b = axesAbout(normalize(pair.middle - l.at));
        const float3 target = pair.middle + (b[0] * at.x + b[1] * at.y) * pair.radius;
        const bool ball = l.kind == kLampSphere;
        const float3 x = ball ? b[0] * (0.886 * l.size) : l.x, y = ball ? b[1] * (0.886 * l.size) : l.y;
        from = l.at + x * on.x + y * on.y;
        const float far = length(target - from);
        way = (target - from) / far;
        const float cellOver = wide * wide * max(dot(way, b[2]), 0.0) / (far * far) * share;  // the cell, as the lamp sees it
        if (ball) flux = l.light * (cellOver * ((l.flags & kLampCone) != 0u ? coneLets(l, way, 1.0 / far, pointOn()) : 1.0));
        else {
            if (!shinesTo(l, -way)) return;
            flux = l.light * (4.0 * abs(dot(way, cross(l.x, l.y))) * cellOver);
        }
        const float3 a[4] = { b[0] * wide, b[1] * wide, x / float(parts), y / float(parts) };
        [ForceUnroll] for (uint d = 0; d < 4u; ++d) { const float3 side = a[d] - way * dot(a[d], way); c[d].p = d < 2u ? float3(0.0) : a[d], c[d].d = side * (d < 2u ? 1.0 : -1.0) / far; }
        if (far > 1e4) {  // a window far away (cpp/render/light, kFarOff), from where a single doesn't hold a place on the solid: it sets out near by, as a sun's
            const float back = 4.0 * pair.radius;
            from = target - way * back;
            [ForceUnroll] for (uint d = 0; d < 4u; ++d) c[d].p = d < 2u ? a[d] : -c[d].d * back;
        }
    }
    if (!any(flux > 0.0)) return;
    Held in = { kNone };
    float3 through = 1.0, landed = 0.0, flat = 0.0;
    uint draw = ~0u;
    const uint turns = mixed(cell + mixed(part));
    [loop] for (uint j = 0; j < kMostFaces; ++j) {
        Hit h = firstOn(from, way, 0.0, 1e6, moment);
        // A window through which a lamp shines by its author's word.
        if (j == 0u) [loop] for (uint k = 0; k < 4u && h.far < 1e9 && ((words() + g.frame->of)[h.draw] & kNoShadow) != 0u; ++k) h = firstOn(from, way, h.far * 1.000002 + 1e-6, 1e6, moment);
        if (h.far >= 1e9) return;
        const uint which = solidOf(h.draw);
        if (j == 0u && (which == ~0u || g.bodies[which].round != pair.which)) return;  // shaded by something else, or another pair's
        if (in.rules() != kNobody) through *= exp(-g.bodies[in.rules()].absorbs * h.far);
        if (which == ~0u) {
            const Triangle3 e = triangleOf(h);
            flat = e.flat * (dot(e.flat, way) > 0.0 ? -1.0 : 1.0), landed = e.at, draw = h.draw;
            [ForceUnroll] for (uint d = 0; d < 4u; ++d) c[d] = arrived(c[d], way, h.far, flat);
            break;
        }
        const Body r = g.bodies[which];
        const Face s = faceOf(r, h.triangle, h.corner, h.placed, -way);
        [ForceUnroll] for (uint d = 0; d < 4u; ++d) c[d] = arrived(c[d], way, h.far, s.flat);
        Held here = in, then = in;
        if (s.within) here = in.with(which, r.rank), then = here.without(which); else then = in.with(which, r.rank);
        const uint a = here.rules(), b = then.rules();
        if (a == b) { in = then, from = s.at + s.flat * (dot(way, s.flat) >= 0.0 ? 1.0 : -1.0) * slack(s.at); continue; }
        const float eta = (a == kNobody ? 1.0 : g.bodies[a].ior) / (b == kNobody ? 1.0 : g.bodies[b].ior);
        const Turns w = turnsAt(s.flat, -way, eta, s.n);
        const Bend bend = bendAt(r, h.triangle, h.placed, s.within);
        // By the turns of a low sequence, so that rays beside one another share the two ways out between them. What the first face mirrors is left out.
        const float u = frac(float(turns) * 0x1p-32 + 0.754877666 * float(j));
        const bool back = j > 0u && u < w.share;
        [ForceUnroll] for (uint d = 0; d < 4u; ++d) { const float3 dn = turnOf(bend, s.n, c[d].p); if (back) c[d] = mirroredOff(c[d], way, s.n, dn); else c[d] = bentThrough(c[d], way, w.on, s.n, dn, eta); }
        if (back) way = w.back; else { if (j == 0u) through *= 1.0 - w.share; way = w.on, in = then; }
        // A dull face spreads both ways by the slopes that it has.
        if (r.width > 0.0) {
            const float3x3 b = axesAbout(way);
            const float by = r.width * (back ? 2.0 : abs(1.0 - eta));
            c[2].d += b[0] * by, c[3].d += b[1] * by;
        }
        from = s.at + s.flat * (dot(way, s.flat) >= 0.0 ? 1.0 : -1.0) * slack(s.at);
    }
    if (draw == ~0u || !hasLamp(lampsFor(draw), pair.lamp)) return;
    const float3 q = inPicture(landed), eye = camera()->perspective != 0.0 ? normalize(landed - camera()->origin) : normalize(camera()->ahead);
    if (q.z <= g.frame->near || any(q.xy < -200.0) || any(q.xy > float2(size()) + 200.0)) return;
    // In a solid of index i the ways of light are i^2 times as dense, and as much thinner again for the eye outside: a view keeps light as that eye counts it.
    const float i = in.rules() == kNobody ? 1.0 : g.bodies[in.rules()].ior;
    const float3 power = flux * through / (kLampPi * i * i);
    const float pixel = camera()->perspective != 0.0 ? camera()->pixel * q.z : camera()->pixel;
    // The patch as a normal density over the ground: by the cell's two sides and the lamp's part's two halves, and never less than a pixel.
    const float3x3 b = axesAbout(flat);
    float xx = pixel * pixel * 0.4, xy = 0.0, yy = xx;
    [ForceUnroll] for (uint d = 0; d < 4u; ++d) { const float2 v = float2(dot(c[d].p, b[0]), dot(c[d].p, b[1])); const float by = d < 2u ? kSpread * kSpread : 1.0 / 3.0; xx += by * v.x * v.x, xy += by * v.x * v.y, yy += by * v.y * v.y; }
    const float det = xx * yy - xy * xy;
    if (!(det > 0.0) || !(det < 1e30)) return;
    const float major = sqrt(0.5 * (xx + yy) + sqrt(max(0.25 * (xx - yy) * (xx - yy) + xy * xy, 0.0))), reach = 2.6 * major / pixel;
    const uint level = min(uint(max(ceil(log2(reach / 6.0)), 0.0)), kLevels - 1u);
    const float step = float(1u << level), r = min(reach / step, 24.0);
    const int2 cells = int2(levelSize(level));
    const int2 low = max(int2(floor(q.xy / step - r)), int2(0)), high = min(int2(ceil(q.xy / step + r)), cells - 1);
    const float3 top = min(power / (2.0 * kLampPi * sqrt(det)), 6e4);
    const uint base = levelAt(level);
    [loop] for (int y = low.y; y <= high.y; ++y) [loop] for (int x = low.x; x <= high.x; ++x) {
        const int2 p = pixelAt(level, int2(x, y));
        const At w = g.at[pixelOf(p)];
        if (w.z == 0.0 || w.draw != draw) continue;
        const float3 off = placeAt(float2(p) + 0.5, w.z) - landed;
        if (abs(dot(off, flat)) > 0.5 * major + 0.01 * q.z) continue;
        const float2 s = float2(dot(off, b[0]), dot(off, b[1]));
        const float d2 = (yy * s.x * s.x - 2.0 * xy * s.x * s.y + xx * s.y * s.y) / det;
        if (d2 > 9.0) continue;
        const uint3 add = uint3(top * exp(-0.5 * d2) * kUnits + 0.5);
        const uint o = (base + uint(y * cells.x + x)) * 3u;
        if (add.x != 0u) InterlockedAdd(g.levels[o], add.x);
        if (add.y != 0u) InterlockedAdd(g.levels[o + 1u], add.y);
        if (add.z != 0u) InterlockedAdd(g.levels[o + 2u], add.z);
    }
}
struct Triangle3 { float3 at, flat; };
// Where a ray met a thing that isn't clear, and the triangle's plane.
Triangle3 triangleOf(Hit h) {
    uint* things = words() + g.frame->things;
    const uint id = things[kThing * h.draw];
    const Chunk chunk = id != 0u ? chunkOf(SHADED, id) : *(Chunk*)(things + things[kThing * h.draw + 1u]);
    const Mesh mesh = ((Mesh*)(SHADED + 1))[chunk.mesh];
    uint* i = mesh.indices + chunk.indices + 3u * h.triangle;
    const float3 a = words3(mesh.vertices + 6u * i[0]), b = words3(mesh.vertices + 6u * i[1]), c = words3(mesh.vertices + 6u * i[2]);
    const float3 pa = mul(h.placed, float4(a, 1.0)), pb = mul(h.placed, float4(b, 1.0)), pc = mul(h.placed, float4(c, 1.0));
    Triangle3 o;
    o.at = pa + (pb - pa) * h.corner.x + (pc - pa) * h.corner.y, o.flat = normalize(cross(pb - pa, pc - pa));
    return o;
}

float3 kept(uint cell) { return float3(g.levels[3u * cell], g.levels[3u * cell + 1u], g.levels[3u * cell + 2u]) / kUnits; }
[shader("compute")]
[numthreads(8, 8, 1)]
void csGather(uint3 t : SV_DispatchThreadID) {
    const uint2 n = levelSize(g.pass);
    if (any(t.xy >= n)) return;
    const int2 p = pixelAt(g.pass, int2(t.xy));
    const At w = g.at[pixelOf(p)];
    const uint o = levelAt(g.pass) + t.y * n.x + t.x;
    float3 sum = w.z != 0.0 ? kept(o) : float3(0.0);
    if (w.z != 0.0 && g.pass + 1u < kLevels) {
        const uint up = g.pass + 1u, base = levelAt(up);
        const int2 cells = int2(levelSize(up));
        const float2 c = (float2(t.xy) + 0.5) * 0.5 - 0.5, f = frac(c);
        float3 s = 0.0;
        float all = 0.0;
        [ForceUnroll] for (uint m = 0; m < 4u; ++m) {
            const int2 x = clamp(int2(floor(c)) + int2(int(m & 1u), int(m >> 1)), int2(0), cells - 1);
            if (g.at[pixelOf(pixelAt(up, x))].draw != w.draw) continue;
            const float by = ((m & 1u) != 0u ? f.x : 1.0 - f.x) * ((m >> 1) != 0u ? f.y : 1.0 - f.y) + 1e-4;
            s += kept(base + uint(x.y * cells.x + x.x)) * by, all += by;
        }
        sum += s / max(all, 1e-4);
    }
    const uint3 v = uint3(min(sum, 6e4) * kUnits + 0.5);
    g.levels[3u * o] = v.x, g.levels[3u * o + 1u] = v.y, g.levels[3u * o + 2u] = v.z;
    if (g.pass != 0u) return;
    g.table->light.Store(t.xy, float4(min(sum, 6e4), 0.0));
    g.table->near.Store(t.xy, 0.0);
}
// The other surfaces of a pixel have what lies on the same thing beside it.
[shader("compute")]
[numthreads(8, 8, 1)]
void csOthers(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= size())) return;
    const int2 p = int2(t.xy);
    const Surfaces all = opaque();
    const uint count = surfaceCount(all, p);
    [loop] for (uint k = 1u; k < count; ++k) {
        const Surface f = surfaceAt(all, p, k);
        if (f.index >= g.frame->room) return;
        const uint draw = drawOf(SHADED, f.triangle);
        float3 sum = 0.0;
        float n = 0.0;
        [ForceUnroll] for (int y = -1; y <= 1; ++y) [ForceUnroll] for (int x = -1; x <= 1; ++x) {
            const int2 q = p + int2(x, y);
            if (any(q < 0) || any(q >= int2(size()))) continue;
            const At w = g.at[pixelOf(q)];
            if (w.z == 0.0 || w.draw != draw || abs(w.z - f.depth) > 0.02 * f.depth) continue;
            sum += kept(uint(q.y) * size().x + uint(q.x)), n += 1.0;
        }
        g.table->rest[f.index] = packHalves(float4(sum / max(n, 1.0), 0.0));
    }
}
uint2 packHalves(float4 v) { v = min(v, 6e4); return uint2(packHalf2(v.x, v.y), packHalf2(v.z, v.w)); }
