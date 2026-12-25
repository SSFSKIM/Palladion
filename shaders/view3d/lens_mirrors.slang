// What the polished surfaces of a view mirror, apart from the light that is their own, and where it stands: engine.lens.mirrors
// (view3d/lens.h). A flat mirror shows a room that lies as far behind it as the room is before it, so the room is soft where the
// metal is sharp; a round one does so along its length and not across. And a wheel that turns doesn't take what it mirrors round.
//
// What a pixel q mirrors comes from Y = X + t r, over the way t behind the mirror. Y moves by A with q, in which the surface's
// own bend lies, and by B with the lens's point; so another point o of the lens sees it at q - M o, M = c I + A^-1 B, with c the
// surface's own disc. At another moment of the shutter Y seems to have moved by (X' - X) + t (r' - r) for the thing and the eye that
// moved, which is a step of A^-1 of that over the picture, beside the thing's own way. All is divided by t, so that a sky may
// stand at no distance (`near` = 1 / t = 0).
#define VIEW_AROUND
#include "scene_types.slang"
#include "half16.slang"
#define SHADED g.shaded
#include "shade.slang"
#include "lit.slang"
#include "view3d/poses.slang"
#include "common/palladion/disc.slang"

struct MirrorFrame {  // lens_mirrors.cpp's
    SurfaceCamera then[2];  // when the shutter opens and when it closes
    float2 depths[3];       // the raster's depth is x + y / distance: in the middle, then, then
    float kr, focus;        // a disc is kr (1 / distance - focus), px
    float radius;           // of the lens, in the world
    uint things;            // whether what is mirrored of things is looked up too: then the light, where it stands and whose it is are written
    uint pad[2];
    float4 points[4];       // two each: of the lens, right and down of a unit disc, about which every k-th place of lens.slang lies
};
struct Mirrors {
    Shaded* shaded;
    MirrorFrame* frame;
    Posed* posed;
    Ways* ways;             // of what bends
    uint2 size;
    DescriptorHandle<WTexture2D<float4>> light;  // and how far M or the shutter takes it from its surface, px
    DescriptorHandle<WTexture2D<uint4>> place;   // halves: M by columns; its way from here to where it is when the shutter opens, and when it closes
    DescriptorHandle<WTexture2D<float4>> tint, turn0, turn1;  // the light itself from the middle of the lens; and how much brighter, or less so, from each of the points
    DescriptorHandle<WTexture2D<uint>> whose;    // the draw, one more, 16 bits up, and the normal; 0: nothing is apart
};
[[vk::push_constant]] ConstantBuffer<Mirrors> g;

float brightness(float3 c) { return dot(c, float3(0.2126, 0.7152, 0.0722)); }
struct Mirrored { float3 light; float near; };
struct Arrives { float share[9]; float3 about; Opens opens; bool some; };  // of each lamp, and of the sky: what the surface has of them wherever it is seen from
Arrives arrivesAt(Lit* lit, Scattering s, Arriving arriving) {
    Arrives o = {};
    for (uint k = 0; k < min(lit->lamps, 9u); ++k) o.share[k] = arriving.share(k);
    if ((lit->kinds & 1u << kLampSky) != 0u) {
        const Round all = arriving.around(lit, s.normal.z);
        o.about = all.about; o.opens = all.opens; o.some = all.opens.a.x < .997 * kAllOpen;
    }
    return o;
}
// Of the sky and of the lamps, and one over how far off that stands, a mean by light. What comes from all sides alike stays with the surface.
Mirrored mirroredBy(Lit* lit, Scattering s, float open, Arrives arrives) {
    Lamp* lamps = (Lamp*)(lit->camera + 1);
    const bool round = (lit->kinds & 1u << kLampSky) != 0u;
    AroundLight* around = (AroundLight*)(lamps + lit->lamps);
    Lobe lobe = lobeOf(s);
    if (round || lampsNeedShape(lit->kinds & kLitLamps)) {
        const LobeTableAt table = { (uint4*)(around + (round ? 1 : 0)) };
        shapeLobe(lobe, s, table);
    }
    Mirrored o = {};
    if (round) {
        float3 comes = 1.0;
        if (arrives.some) {
            const float3 goes = s.normal * (2.0 * dot(s.normal, s.toEye)) - s.toEye, eye = arrives.about * (2.0 * dot(arrives.about, goes)) - goes;
            comes = mirroredOpen(s.f0, s.width, mul(openFrame(arrives.about), eye), arrives.opens.a, arrives.opens.b);
        }
        o.light = skyLight(s, lobe, around->overhead.rgb, around->horizon.rgb, around->ground.rgb).mirrored * comes * open;
    }
    float near = 0.0;
    for (uint k = 0; k < lit->lamps; ++k) {
        const LampLight one = lampLight<kLitLamps>(s, lobe, lamps[k]);
        if (one.cosine <= 0.0) continue;
        const float3 light = one.mirroredPart() * arrives.share[min(k, 8u)];
        o.light += light;
        if (lamps[k].kind == kLampRectangle) near += brightness(light) / max(length(lamps[k].at - s.position), 1e-6);
    }
    o.near = near / max(brightness(o.light), 1e-9);
    return o;
}

float3x3 across(float3 n) {
    const float s = n.z >= 0.0 ? 1.0 : -1.0, a = -1.0 / (s + n.z), b = n.x * n.y * a;
    return float3x3(float3(1.0 + s * n.x * n.x * a, s * b, -s * n.x), float3(b, s + n.y * n.y * a, -n.y), n);
}
// How a triangle's smooth normal turns with a move over it.
struct Bend {
    float3 e, f, c, turnsE, turnsF, normal;
    float all, scale;
    float3 turn(float3 by) {
        const float3 d = turnsE * (dot(cross(by, f), c) / all) + turnsF * (dot(cross(e, by), c) / all);
        return (d - normal * dot(normal, d)) * scale;
    }
};
float3 viewWay(SurfaceCamera c, float2 px) { return c.ahead + c.across * px.x + c.down * px.y; }
float3 inView(SurfaceCamera c, float3 at) {  // where a point is seen, px, and how far off
    const float3 n = cross(c.across, c.down), to = at - c.origin;
    const float depth = dot(to, n) / dot(c.ahead, n);
    const float3 aside = to / depth - c.ahead;
    return float3(dot(aside, c.across) / dot(c.across, c.across), dot(aside, c.down) / dot(c.down, c.down), depth);
}
float2 solve(float2 u, float2 v, float det, float2 y) { return float2(v.y * y.x - v.x * y.y, u.x * y.y - u.y * y.x) / det; }  // of u a + v b = y

[shader("compute")]
[numthreads(8, 8, 1)]
void csMirrors(uint3 i : SV_DispatchThreadID) {
    if (any(i.xy >= g.size)) return;
    const int2 p = int2(i.xy);
    g.tint.Store(p, float4(0));
    Lit* lit = litOf(g.shaded);
    MirrorFrame* at = g.frame;
    if (at->things != 0u) { g.light.Store(p, float4(0)); g.whose.Store(p, 0u); }
    if (surfaceCount(lit->surfaces, p) == 0u) return;
    const Surface f = surfaceAt(lit->surfaces, p, 0u);
    if (!f.lit) return;
    Look d;
    bool leans;
    float open;
    const Scattering s = scatteringOf(lit, f, p, d, leans, open);
    if (wearsShader(d)) return;
    const SurfaceCamera camera = *lit->camera;
    const float3 to = s.position - camera.origin;
    const float distance = length(to);
    const uint draw = drawOf(g.shaded, f.triangle), set = setsOf(g.posed)[draw];
    const bool bending = bends(set), moving = !bending && posesIn(set) > 1u;
    // Where the lobe is wider than the lens looks from the surface, what is mirrored stays with it; and so with what the shutter turns.
    const float wide = max(2.0 * s.width, 1e-5);
    float apart = smoothstep(0.25, 1.0, at->radius / distance / wide);
    const Arriving arriving = { lit->shares, f, p, leans };
    const float sees = at->radius / distance / wide;
    Arrives arrives;
    Mirrored shows;
    if (sees > 0.05) {
        arrives = arrivesAt(lit, s, arriving);
        shows = mirroredBy(lit, s, open, arrives);
        const float bright = brightness(shows.light);
        float turns[8];
        for (uint k = 0; k < 8u; ++k) {
            const float2 o = k % 2u == 0u ? at->points[k / 2u].xy : at->points[k / 2u].zw;
            const float3 eye = camera.origin + (normalize(camera.across) * o.x + normalize(camera.down) * o.y) * at->radius;
            Scattering then = s;
            then.toEye = normalize(eye - s.position);
            then.nv = viewCosine(then.normal, then.toEye);
            turns[k] = brightness(mirroredBy(lit, then, open, arrives).light) - bright;
        }
        const float much = saturate(d.base.a);  // of glass, what its layer has
        g.tint.Store(p, float4(roundHalf3(shows.light), 1.0));
        g.turn0.Store(p, float4(turns[0], turns[1], turns[2], turns[3]) * much);
        g.turn1.Store(p, float4(turns[4], turns[5], turns[6], turns[7]) * much);
    }
    if (at->things == 0u) return;
    if (apart <= 0.0 && !moving) return;

    const Chunk chunk = chunkOf(g.shaded, f.triangle);
    const Placed place = placeOf(chunk);
    const Corners t = cornersOf(f.triangle, chunk, place);
    const float2 px = float2(p) + f.place;
    const float3 w = max(t.shares(px, pictureSize()), 0.0);
    const float3 na = place.normal(words3(t.vertices + 6u * t.at.x + 3)), nb = place.normal(words3(t.vertices + 6u * t.at.y + 3)), nc = place.normal(words3(t.vertices + 6u * t.at.z + 3));
    Bend b;
    b.e = place.way(t.pb - t.pa); b.f = place.way(t.pc - t.pa); b.c = cross(b.e, b.f); b.all = max(dot(b.c, b.c), 1e-30);
    const float3 sum = (na * w.x + nb * w.y + nc * w.z) / max(w.x + w.y + w.z, 1e-6);
    const float side = t.front == place.mirrored ? -1.0 : 1.0;
    b.normal = normalize(sum); b.scale = side / max(length(sum), 1e-20); b.turnsE = nb - na; b.turnsF = nc - na;
    const float3 n = b.normal * side, v = to / distance, r = reflect(v, n), flat = b.c / sqrt(b.all);
    if (dot(v, n) > -1e-3) return;  // over its own rim

    if (sees <= 0.05) { arrives = arrivesAt(lit, s, arriving); shows = mirroredBy(lit, s, open, arrives); }
    if (brightness(shows.light) < 1e-5) return;
    // A, by the pixel to the right and the one below; B by the lens's point.
    const float3 way = viewWay(camera, px);
    const float along = dot(way, flat), grazes = 0.03 * length(way), over = abs(along) < grazes ? (along < 0.0 ? -grazes : grazes) : along;
    const float3x3 axes = across(r);
    float2 a[2], o[2];
    const float3 steps[2] = { camera.across, camera.down };
    for (uint k = 0; k < 2u; ++k) {
        const float3 dx = f.depth * (steps[k] - way * (dot(steps[k], flat) / over)), dv = (dx - v * dot(v, dx)) / distance, dn = b.turn(dx);
        a[k] = mul(axes, dx * shows.near + dv - 2.0 * ((dot(dv, n) + dot(v, dn)) * n + dot(v, n) * dn)).xy;
        const float3 lens = normalize(steps[k]) * (-at->radius / distance);
        o[k] = mul(axes, lens - 2.0 * dot(lens, n) * n).xy;
    }
    float det = a[0].x * a[1].y - a[1].x * a[0].y;
    const float least = 1e-4 * (dot(a[0], a[0]) + dot(a[1], a[1])) + 1e-20;  // where it gathers to a point it is as large as can be
    if (abs(det) < least) det = det < 0.0 ? -least : least;
    float2 x = solve(a[0], a[1], det, o[0]), y = solve(a[0], a[1], det, o[1]);
    const float big = sqrt(max(dot(x, x), dot(y, y)));
    if (big > 200.0) { x *= 200.0 / big; y *= 200.0 / big; }
    float reach = min(big, 200.0);

    float2 ways[2] = { float2(0), float2(0) };
    if (bending) {
        const uint3 its = g.ways[i.y * g.size.x + i.x].packed;
        ways[0] = unpackHalf2(its.x); ways[1] = unpackHalf2(its.y);
    } else if (moving) {
        const float depth = at->depths[0].x + at->depths[0].y / f.depth, size = 40.0 * f.depth * camera.pixel;
        const float3x3 about = across(n);
        float turns = 0.0;
        for (uint e = 0; e < 2u; ++e) {
            const PoseRows then = poseAt(rowsOf(g.posed), set, float(e));
            const SurfaceCamera eye = at->then[e];
            float3 stands[3];
            float2 goesTo = 0.0;
            for (uint k = 0; k < 3u; ++k) {  // the point and two beside it, for the normal
                float3 q = float3(px, depth);
                if (k > 0u) {
                    const float3 from = inView(camera, s.position + about[k - 1u] * size);
                    q = float3(from.xy, at->depths[0].x + at->depths[0].y / from.z);
                }
                const float3 on = goes(then, q.xy, q.z);
                if (k == 0u) goesTo = on.xy;
                stands[k] = eye.origin + viewWay(eye, on.xy) * (at->depths[1u + e].y / (on.z - at->depths[1u + e].x));
            }
            const float3 turned = normalize(cross(stands[1] - stands[0], stands[2] - stands[0]));
            const float2 by = mul(axes, (stands[0] - s.position) * shows.near + reflect(normalize(stands[0] - eye.origin), turned) - r).xy;
            turns = max(turns, length(by));
            float2 slides = solve(a[0], a[1], det, by);
            const float far = length(slides);
            if (far > 400.0) slides *= 400.0 / far;
            reach = max(reach, min(far, 400.0));
            ways[e] = goesTo - px - slides;
        }
        apart = max(apart, smoothstep(0.25, 1.0, turns / wide));
        if (apart <= 0.0) return;
    }
    if (reach < 0.05) return;
    const float c = discOf(float2(at->kr, at->focus), f.depth);
    x.x += c; y.y += c;
    g.light.Store(p, float4(roundHalf3(shows.light * apart), reach));
    g.place.Store(p, uint4(packHalf2(x.x, x.y), packHalf2(y.x, y.y), packHalf2(ways[0].x, ways[0].y), packHalf2(ways[1].x, ways[1].y)));
    g.whose.Store(p, (min(draw, 0xfffeu) + 1u) << 16 | octahedral(n, 8));
}
