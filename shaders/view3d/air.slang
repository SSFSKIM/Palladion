// Light and mist in the air (scene::Density), asked by whatever is seen through it. A surface at depth s, seen through the
// air before it, sends D(s) times its light and its opacity times C(s), where C(s) is the light that the air sends from the
// eye up to s and D(s) what it lets through; its opacity stays as it is. Done to each surface of a pixel, the solid one
// included, that is exact for any stack of them in any order, since what lies between two of them cancels out. So nothing
// of the air has a place in the order of the surfaces, and none of their walks knows of it.
//
// The records come from air.cpp: a head, the layers, a row for each of them, and for each tile a bit for each of them. A
// layer may also be a body that a kernel has walked through (body.slang): what of it lies before s is read. Whoever
// includes this says where the view's table has them: `BodyAt* viewBodies(AirHead* air)`.
#pragma once
#include "palladion/light_colour.slang"
#include "air_meets.slang"
#include "body.slang"
#include "lines_halo.h.slang"
struct AirHead {
    uint layers, covering;  // those that cover come first
    uint across, down;      // tiles in a row, and rows
    float2 scale, first;    // a pixel's middle to -1..1 over the picture, y up, as an unmoved lens would show it
    float2 depth;           // the raster's depth at a distance d along the view: x + y / d, or x + y * d
    float2 half_;           // the picture's half sides at distance 1
    uint perspective;
    uint own;               // the number that stands for the air's own shown light among the draws
    uint look;              // developed.slang's, by which scene light is developed where it meets what is shown as it is; above bit 15 as a half
                            // the exposure that the finish gives all of the picture after that, by which the look sees the light, or 0 for 1
    uint bodies;            // the word of 8 bytes of the asker's table from which on it has its bodies' products, two words for each
    uint table;             // from here to its tiles' bits, in words
    uint bare;              // not 0: whoever draws the view leaves the air out, and says how near its things are (resolve_pixel.slang)
    float kr, focus;        // an open lens spreads a point at the distance s to a disc of kr (1 / s - focus) px; 0 of a closed one
    uint glows;             // whether light lies round its lines: 1 of those that are light, 2 of those that are shown as they are; and that light's
    uint halos;             // records (HaloAt) begin so many words of 8 bytes behind the bodies'
    uint pad0, pad1;
};
struct AirLayer {
    float3 colour;  // light, but of an AIR_SHOWN one
    uint kind;      // and AIR_* above it
    float gain;     // from the sum over its shape to what it adds, or to its optical depth
    float a, b;
    float start;    // of a Cone and a Shaft, the share of its length along which it begins, half of that before it: a pixel or two
};
// A line of sight in the layer's own space, as a function of the distance s along the view:
// (p + side) + (s - at) (d + side / at), side = q.x px + q.y py.
struct AirRow {
    float3 p; float at;
    float3 px; float inv;  // 1 / at; 0 where the lines of sight are parallel
    float3 py; float pad0;
    float3 d; float pad1;  // of a body, BodyWay's
};
// A line of sight that starts in the point `lens` of an open lens, right and down, of a unit disc: at the distance s along the view
// it passes the place `place + lens kr (1 / s - focus)` of the picture, in px. From the lens' middle, 0, it shows `place` all along.
struct AirLine {
    float2 place, lens;
};
// The same as the rows count it, q = place * scale + first. Sideways it is at s (q + e kr (1 / s - focus)), with e = lens * scale: that is
// s `to` + `beside`, so in any layer's own space it is a straight line too. A line that is not `open` is one from the eye.
struct AirRay<let open : bool> {
    float2 place;   // of AirLine: which tile and which texels
    float2 to;      // where it goes: the line of the eye with this q runs beside it
    float2 beside;  // and how far from that it lies, as q times a distance
    float2 way;     // sideways for one along the view
    __init(AirHead* air, AirLine line) {
        place = line.place, to = place * air->scale + air->first, beside = float2(0);
        if (open) beside = line.lens * air->scale * air->kr, to -= beside * air->focus;
        way = to * air->half_;
    }
    // In the space of a row: where it is at the row's own distance, and how it goes on for one along the view.
    void at(AirRow r, out float3 p, out float3 d) {
        const float3 side = r.px * to.x + r.py * to.y;
        p = r.p + side, d = r.d + side * r.inv;
        if (open) p += (r.px * beside.x + r.py * beside.y) * r.inv;
    }
};
static const uint AIR_TILE = 16u, AIR_KIND = 255u, AIR_COVERS = 1u << 8, AIR_SHOWN = 1u << 9;
// Whether the frame's air has bodies, or light round lines: false leaves all that reads them out of a pipeline (view.cpp, in_air).
[SpecializationConstant] const bool kAirBodies = true;
static const uint AIR_BALL = 0u, AIR_HALO = 1u, AIR_HAZE = 2u, AIR_CONE = 3u, AIR_SHAFT = 4u, AIR_BODY = 5u;  // a cone and a shaft: light alone
// Of a body the layer's numbers are others: `colour` the least distance, its range's step and where all of it ends, `gain` the
// texels a pixel, and as words `a` which of the view's bodies it is and from bit 12 on how many of its tiles were walked, `b` its tiles in a row and in all, `start` its last texel.
// The walk is as large as the picture: `kind` >> 16 is how many px more than that the view has on each side.
BodyTexels airBody(AirHead* air, AirLayer l) {
    const uint b = asuint(l.b), last = asuint(l.start);
    BodyTexels o;
    o.body = viewBodies(air)[asuint(l.a) & 0xfffu];
    o.scale = l.gain, o.across = b & 0xfffu, o.tiles = b >> 12, o.last = int2(last & 0xffffu, last >> 16);
    o.range.least = l.colour.x, o.range.per = l.colour.y, o.far = l.colour.z;
    return o;
}
// From where to where in the walk what is seen in a texel's tile lies.
float2 airBodyLies(AirLayer l, BodyTexels body, float2 texel) {
    const uint2 at = uint2(clamp(int2(floor(texel)), int2(0), body.last)) / BODY_SIDE;
    const uint word = body.body.places[bodyLies(body.tiles, asuint(l.a) >> 12) + at.y * body.across + at.x];
    return (word & 0xffffu) == BODY_NOWHERE ? float2(1e30, 0.0) : float2(body.range.at(word & 0xffffu), body.range.at(word >> 16));
}
// A step of the shutter may read the walk of another one (air.h, BodyArea::way): its places and distances to that one's.
struct BodyWay {
    float4 row[3];
    float middle;     // how far away its middle is; 0: the walk is this step's own
    float near, far;  // from where to where it may lie
    uint slabs;       // by how many slabs at the most it is read, between where what is seen there of it begins and ends, as thick as each other to the
                      // eye (in 1 / s). 1: all of it by one place; 0: by the place of its middle, as nothing says where it is
    uint turn;        // which step of a shutter of many this is, from 1 on; 0: of a few
    __init(AirRow r) {
        row[0] = float4(r.p, r.at), row[1] = float4(r.px, r.inv), row[2] = float4(r.py, r.pad0);
        middle = r.d.x, near = r.d.y, far = r.d.z, slabs = uint(r.pad1) & 15u, turn = uint(r.pad1) >> 4;
    }
};
// A line of sight of the view in such a walk: the place it reads, in px, and its distances there and back. Of a body that is thick
// for how the two views differ, the lines of the one cross many of the other: each slab is read at its own middle's place.
struct BodySeen {
    BodyTexels body;
    float2 place;
    float add, times;       // the walk's distance from the view's
    uint slabs;
    bool deep, one;         // one: a slab is read by one texel, `by` of the way between the four nearest, which the steps spread evenly
    float2 by;
    float2 ends;            // of the slabs: 1 / s, or s where the lines are parallel
    float3 per, rest;       // the way: rest + s per
    float2 first, inScale;  // to px
    float there(float s) { return add + times * s; }
    float back(float s) { return times > 0.0 ? (s - add) / times : s; }
    float4 back(float4 s) { return times > 0.0 ? (s - add) / times : s; }
    float edge(float k) { const float u = lerp(ends.x, ends.y, k / float(slabs)); return deep ? 1.0 / u : u; }
    float2 placeOf(float s) { const float3 h = rest + s * per; return ((deep ? h.xy / max(h.z, 1e-20) : h.xy) - first) * inScale; }
    // How it has grown at the end of slab k, or by the distance s in it, from what it was at its beginning. A walk of its own is one slab.
    float4 grows(uint k, float s, float4 grown, out float4 was, out float share) {
        const float from = k == 0u ? 0.0 : there(edge(float(k)));
        const float2 at = slabs < 2u ? place : placeOf(edge(float(k) + 0.5));
        const float to = there(k + 1u < slabs ? min(s, edge(float(k) + 1.0)) : s);
        const float2 u = at * body.scale - 0.5, f = frac(u);
        // What stands in it is seen by a walk of its own from between two of the places that this one kept, and the next pixel's kept others:
        // half of it is asked of the four beside it. The end, which all else sees, each has as it is.
        const bool inner = slabs < 2u && times == 1.0 && add == 0.0 && body.scale == 1.0 && to < body.far;
        float4 now = float4(0);
        was = float4(0);
        [loop] for (uint t = 0u; t < (one ? 1u : inner ? 5u : 4u); ++t) {
            const uint2 corner = uint2(t & 1u, t >> 1);
            const float2 of = lerp(1.0 - f, f, float2(corner));
            const int2 beside = t == 4u ? int2(0) : (int(t & 2u) - 1) * int2(1 - int(t & 1u), int(t & 1u));
            float4 first, second;
            body.met(clamp(one ? int2(floor(u + by)) : inner ? int2(floor(u + 0.5)) + beside : int2(floor(u)) + int2(corner), int2(0), body.last), from, to, first, second);
            const float weighs = one ? 1.0 : inner ? (t == 4u ? 0.5 : 0.125) : of.x * of.y;
            was += weighs * first, now += weighs * second;
        }
        share = (1.0 - grown.a) / max(1.0 - was.a, 1.0 / 32.0);  // what a walk had behind more than that it knows too roughly
        return grown + share * max(now - was, 0.0);
    }
    float4 before(float s) {
        float4 grown = float4(0), was;
        float share;
        [loop] for (uint k = 0u; k < slabs && (k == 0u || s > edge(float(k))) && grown.a < 0.999; ++k) grown = grows(k, s, grown, was, share);
        return grown;
    }
    float2 around(float2 much) {
        float2 at = float2(back(body.far));
        bool2 met = bool2(false);
        float4 grown = float4(0), was, now;
        float share;
        [loop] for (uint k = 0u; k < slabs && !all(met); ++k) {
            float2 there = place, want = much;
            bool2 here = bool2(true);
            if (slabs > 1u) {
                now = grows(k, 1e30, grown, was, share);
                here = bodySeen(now) > much && !met;
                there = placeOf(edge(float(k) + 0.5)), want = bodySeen(was) + (much - bodySeen(grown)) / max(share, 1e-6);
            }
            if (any(here)) {
                const float2 of = body.around(there, want);
                at = select(here, float2(back(of.x), back(of.y)), at), met = met || here;
            }
            if (slabs > 1u) grown = now;
        }
        return at;
    }
};
// Where a pixel stands between texels in one step of the shutter: evenly spread in both directions over the steps, and over any four or eight that begin together,
// and from pixel to pixel its beginning is as far from its neighbours' as it can be (Jimenez).
float2 airTurn(float2 place, uint turn) {
    const float2 at = floor(place);
    const float2 from = frac(52.9829189 * frac(float2(dot(at, float2(0.06711056, 0.00583715)), dot(at + 47.0, float2(0.00583715, 0.06711056)))));
    return frac(from + float(reversebits(turn - 1u) >> 8) * (1.0 / 16777216.0) * float2(1.0, 3.0));
}
static const float kSlabApart = 1.5;  // px of the picture between the places of a slab's two ends
static const uint kMostSlabs = 8u;
// A body was walked through from the eye, and a line of an open lens crosses many of those lines of sight. So each slab of it, or all of
// it where there are none, is read at the place that the line passes at its middle. `one`: it has been found that one place says all of it here, and that
// isn't asked again.
BodySeen bodySeenFrom<let open : bool>(AirHead* air, AirLayer l, AirRow r, AirRay<open> line, bool one) {
    BodySeen o;
    const float2 more = float2(float(l.kind >> 16));
    o.body = airBody(air, l), o.place = line.place - more, o.add = 0.0, o.times = 1.0, o.slabs = 1u;
    o.deep = o.one = false, o.by = 0.0, o.ends = 0.0, o.per = o.rest = 0.0, o.first = o.inScale = 0.0;
    const BodyWay way = BodyWay(r);
    const bool own = !(way.middle > 0.0);
    if (own && !open) return o;
    const bool deep = air->perspective != 0u;
    if (open && own && !deep) return o;  // where the lines are parallel no lens is open
    // h = (s q, s, 1), or (q, s, 1) where the lines are parallel.
    float3 per, rest;
    float middle = way.middle;
    if (open && own) per = float3(line.to, 1.0), rest = float3(line.beside, 0.0), middle = o.body.range.at(32767u);
    else [ForceUnroll] for (uint k = 0u; k < 3u; ++k) {
        const float side = dot(way.row[k].xy, line.to);
        per[k] = way.row[k].z + (deep ? side : 0.0), rest[k] = way.row[k].w + (deep ? 0.0 : side);
        if (open) rest[k] += dot(way.row[k].xy, line.beside);
    }
    o.add = rest.z, o.times = per.z;
    if (!own && way.slabs != 0u) {
        // The line of sight goes over so many of the walk's texels, from the nearest place where the body may be to the farthest. What is seen in their tiles
        // tells where along it there is something: most of a wide box is empty, and what lies at one distance goes one way.
        o.deep = deep, o.per = per, o.rest = rest, o.first = air->first + more * air->scale, o.inScale = 1.0 / air->scale;
        const float2 begins = o.placeOf(way.near) * o.body.scale, ends = o.placeOf(way.far) * o.body.scale, over = abs(ends - begins);
        const float tiles = max(over.x, over.y) * (2.0 / float(BODY_SIDE));
        float2 lies = float2(way.near, way.far);
        if (tiles < 16.0) {
            const uint last = uint(ceil(tiles));
            float2 walked = float2(1e30, 0.0);
            [loop] for (uint k = 0u; k <= last; ++k) {
                const float2 there = airBodyLies(l, o.body, lerp(begins, ends, float(k) / float(max(last, 1u))));
                walked = float2(min(walked.x, there.x), max(walked.y, there.y));
            }
            lies = walked.x <= walked.y ? clamp(float2(o.back(walked.x), o.back(walked.y)), way.near, way.far) : float2(way.near);  // where nothing is, any place says so
        }
        o.ends = deep ? 1.0 / lies : lies;
        o.slabs = one ? 1u : clamp(uint(ceil(length(o.placeOf(lies.y) - o.placeOf(lies.x)) / kSlabApart)), 1u, kMostSlabs);
        if (o.slabs > 1u) {
            if (way.turn != 0u) o.one = true, o.by = airTurn(line.place, way.turn);
            return o;
        }
        middle = 0.5 * (o.ends.x + o.ends.y), middle = deep ? 1.0 / middle : middle;
    }
    float s = middle;
    for (uint k = 0u; k < 2u; ++k) {  // where most of it is seen, once that is known
        const float3 h = rest + s * per;
        const float2 to = deep ? h.xy / max(h.z, 1e-20) : h.xy;
        o.place = (to - air->first) / air->scale - more;
        if (k == 0u && (own || way.slabs != 0u)) {
            const float2 all = o.body.around(o.place, float2(0.5 * o.body.seen(o.place)));
            if (all.x < o.body.far) s = max(o.back(all.x), 1e-3 * middle);
        }
    }
    return o;
}
float airDepthOf(float cover) { return min(-log(max(1.0 - cover, 1e-35)), 80.0); }

// What a lit surface is seen through.
struct Air {
    float3 light;      // C: scene light that it sends,
    float weight;      // and how much of the pixel that light has
    float3 shown;      // C: light as it is shown
    float leftWeight;  // D: of its part of the pixel,
    float3 left;       // and of scene light
};

// A see-through lit surface's straight colour seen through the air, where a fragment holds light of one kind: its own, and how
// much of its opacity is left to it; and the light that the air shows as it is, a fragment of its own right behind, with its
// opacity where the surface's is `opacity`.
struct AirFragment {
    float3 colour, other;
    float share, opacity;
};
AirFragment throughFragment(Air a, float3 colour, float opacity) {
    AirFragment o;
    const float mine = a.weight + a.leftWeight, theirs = 1.0 - mine;
    o.share = mine;
    o.colour = (a.left * colour + a.light) / max(mine, 1e-6);
    o.other = a.shown / max(theirs, 1e-6);
    o.opacity = theirs * 2047.0 < 0.5 ? 0.0 : opacity * theirs / max(1.0 - opacity * mine, 1e-6);
    return o;
}

float airDistance(AirHead* air, float z) {
    z = z > 0.0 ? min(z, 1.0) : 0.0;  // a sliver's edge can have a depth that is no number
    return air->perspective != 0u ? air->depth.y / (z - air->depth.x) : (z - air->depth.x) / air->depth.y;
}

// One layer on one line of sight: its sum from anywhere up to s is run(s), but for a constant.
struct AirRun {
    uint kind;
    float mid, k;  // a Ball's or a Halo's nearest point to its middle, and its own units in one of s; a Haze's height at s = 0, and its climb
    float h2, h;   // the half chord
    float p, w;    // of a Halo
    float gain;
    vector<float, N> run<let N : int>(vector<float, N> s) {
        if (kind == AIR_HAZE) {
            if (w == 0.0) return gain * s * p;
            const vector<float, N> z = mid + k * s;
            return gain * select(z < 0.0, z, 1.0 - exp(-z)) * p;
        }
        const vector<float, N> u = clamp(k * (s - mid), -h, h);
        // A Ball is (1 - r^2)^2, and a Halo 1 / (r^2 + a^2) times ((1 - r^2) / (1 + a^2))^3, which is what is left of the
        // first of these when three terms of its series about the rim are taken off: so it has no edge there to see.
        const vector<float, N> v = u * u, ball = u * (h2 * h2 + v * (v * 0.2 - h2 * (2.0 / 3.0)));
        if (kind == AIR_HALO) return gain * (atan(u / p) / p - w * (u + w * (u * (h2 - v * (1.0 / 3.0)) + w * ball)));
        return gain * ball;
    }
    // Where it has run to `amount` since s = 0, where its sum is `from`.
    float2 reach(float from, float2 amount) {
        if (kind == AIR_HAZE) {
            if (w == 0.0) return amount / max(gain * p, 1e-20);
            const float2 v = (from + amount) / (gain * p);
            return (select(v < 0.0, v, -log(max(1.0 - v, 1e-12))) - mid) / k;
        }
        // Along its chord every ball's sum is one curve, whose inverse this is within 0.0026. A halo borrows it.
        const float low = run(float1(mid - h / k)).x;
        const float2 y = saturate((from + amount - low) / max(-2.0 * low, 1e-20)), c = pow(max(min(y, 1.0 - y), 1e-9), 1.0 / 3.0);
        const float2 t = c * (0.48488733 + c * (c * 0.24898433 - 0.01885822));
        return mid + select(y < 0.5, 2.0 * t - 1.0, 1.0 - 2.0 * t) * h / k;
    }
};
// False where the line misses it. `far`: how far one looks.
bool airRun<let open : bool>(AirLayer l, AirRow r, AirRay<open> line, float far, out AirRun o) {
    float3 p, d;
    line.at(r, p, d);
    o.kind = l.kind & AIR_KIND, o.gain = l.gain;
    o.h2 = 0.0, o.h = 0.0, o.w = 0.0, o.p = 1.0;
    if (o.kind == AIR_HAZE) {
        // Depth is measured along the view, mist along the line.
        const float longer = r.inv != 0.0 ? sqrt(1.0 + dot(line.way, line.way)) : 1.0;
        o.mid = p.z - r.at * d.z, o.k = d.z;
        o.p = longer;
        if (l.a <= 0.0) return true;
        if (abs(o.k * far) < 1e-2) o.p = longer * exp(-max(o.mid + 0.5 * o.k * far, 0.0));
        else o.w = 1.0, o.p = longer / o.k;
        return true;
    }
    const float a = dot(d, d), t = -dot(p, d) / a;
    const float3 near = p + t * d;
    o.h2 = 1.0 - dot(near, near);
    if (o.h2 <= 0.0) return false;
    o.k = sqrt(a), o.mid = r.at + t, o.h = sqrt(o.h2);
    if (o.kind == AIR_HALO) {
        const float rim = 1.0 + l.a * l.a;
        o.p = sqrt(rim - o.h2), o.w = 1.0 / rim;
    }
    return true;
}

// Light that has an outline and goes one way, on its own axis from 0 to 1, and softly to nothing there: a lamp's cone and a
// window's shaft. No formula has where such a sum has got to; but over any stretch of a line of sight a few places give it
// (Gauss), and the same places say where its light lies: two, as far to each side of the middle as it is spread, stand for
// it where it asks how much mist lies before it.
struct AirLight {
    float amount;
    float2 at;  // along the view
};
static const float4 kAirPlaces = float4(0.0694318442, 0.3300094782, 0.6699905218, 0.9305681558), kAirShares = float4(0.1739274226, 0.3260725774, 0.3260725774, 0.1739274226);
void airWithin(float p, float d, float lo, float hi, inout float a, inout float b) {  // the part of a..b where p + d t is
    d = abs(d) < 1e-7 ? 1e-7 : d;
    const float x = (lo - p) / d, y = (hi - p) / d;
    a = max(a, min(x, y)), b = min(b, max(x, y));
}
float airFade(float z, float start) { const float v = saturate(1.0 - z * z), u = saturate(z / start + 0.5); return v * v * v * (u * u * (3.0 - 2.0 * u)); }
float airSide(float x, float soft) { return smoothstep(0.0, 1.0, saturate((1.0 - abs(x)) / soft)); }
bool airLight<let open : bool>(AirLayer l, AirRow r, AirRay<open> line, float s, out AirLight o) {
    float3 p, d;
    line.at(r, p, d);
    const bool cone = (l.kind & AIR_KIND) == AIR_CONE;
    float a = -r.at, b = s - r.at;  // from the eye to there, counted from the row's own distance
    o.amount = 0.0, o.at = float2(0);
    airWithin(p.z, d.z, -0.5 * l.start, 1.0, a, b);
    float4 at, much;  // of the light in up to three stretches: how much, times where, and times where squared
    float all = 0.0, where = 0.0, spread = 0.0;
    if (cone) {
        // Its radius is l.a at the lamp and 1 at its end, and its light falls as the square of that. Along one over the
        // radius that is a polynomial, so the places stand evenly in perspective.
        const float grows = 1.0 - l.a, rp = l.a + grows * p.z, rd = grows * d.z;
        float A = dot(d.xy, d.xy) - rd * rd;
        const float B = dot(p.xy, d.xy) - rp * rd, C = dot(p.xy, p.xy) - rp * rp, D = B * B - A * C;
        A = abs(A) < 1e-9 ? 1e-9 : A;
        if (D > 0.0) {
            const float u = -(B + (B < 0.0 ? -1.0 : 1.0) * sqrt(D)), x = u / A, y = C / (abs(u) < 1e-20 ? 1e-20 : u);
            const float lo = min(x, y), hi = max(x, y);
            if (A > 0.0) a = max(a, lo), b = min(b, hi);
            else if (rd > 0.0) a = max(a, hi);
            else b = min(b, lo);
        } else if (A > 0.0) return false;
        if (!(a < b)) return false;
        const float ra = max(rp + rd * a, 1e-6), rb = max(rp + rd * b, 1e-6);
        const float4 even = rb + (ra - rb) * kAirPlaces;
        at = a + (b - a) * kAirPlaces * ra / even;
        [ForceUnroll] for (uint i = 0; i < 4; ++i) {
            const float2 v = (p.xy + d.xy * at[i]) * even[i] / (ra * rb);
            const float open = saturate(1.0 - dot(v, v));
            much[i] = kAirShares[i] * open * open * airFade(p.z + d.z * at[i], l.start);
        }
        much *= (b - a) / (ra * rb);
        all = dot(much, float4(1)), where = dot(much, at), spread = dot(much, at * at);
    } else {
        airWithin(p.x, d.x, -1.0, 1.0, a, b), airWithin(p.y, d.y, -1.0, 1.0, a, b);
        if (!(a < b)) return false;
        // Up one side, level, and down the other. Where it is nowhere level, up and down meet where it is thickest, about.
        float from = a, to = b;
        airWithin(p.x, d.x, l.a - 1.0, 1.0 - l.a, from, to), airWithin(p.y, d.y, l.b - 1.0, 1.0 - l.b, from, to);
        if (!(from < to)) from = to = clamp(-dot(p.xy, d.xy) / max(dot(d.xy, d.xy), 1e-20), a, b);
        const float ends[4] = {a, from, to, b};
        [ForceUnroll] for (uint k = 0; k < 3; ++k) {
            const float long = ends[k + 1] - ends[k];
            at = ends[k] + long * kAirPlaces;
            [ForceUnroll] for (uint i = 0; i < 4; ++i) {
                const float3 v = p + d * at[i];
                much[i] = kAirShares[i] * long * airSide(v.x, l.a) * airSide(v.y, l.b) * airFade(v.z, l.start);
            }
            all += dot(much, float4(1)), where += dot(much, at), spread += dot(much, at * at);
        }
    }
    if (!(all > 0.0)) return false;
    const float middle = where / all, away = sqrt(max(spread / all - middle * middle, 0.0));
    o.amount = l.gain * length(d) * all, o.at = r.at + float2(middle - away, middle + away);
    return true;
}

// How what is seen of a layer's light or mist grows along a line of sight: the share of it that lies before a distance.
struct AirShare {
    AirRun run;
    float from, all, end;  // its sum where one looks from, and from there to the end
    bool covers;           // then what of it is seen, of what hides itself
    float middle, wide;    // of a light with an outline: evenly over so long a way; 0: no such light
    float dims;            // the mist that comes to lie before it from its first to its last, which leaves less of the last to be seen
    float4 of(float4 v, float depth) { return depth > 1e-3 ? (1.0 - exp(-depth * v)) / (1.0 - exp(-depth)) : v; }
    float4 before(float4 s) {
        const float4 v = wide > 0.0 ? saturate((s - middle) / wide + 0.5) : saturate((run.run(min(s, end)) - from) / all);
        return of(covers ? of(v, all) : v, dims);
    }
};
// What of a body lies there, by the four texels nearest: how much it covers in all, where it begins and ends in the walk's own
// distances, and the record of the one that is seen most. `apart`: one of them ends before another begins.
struct AirFront {
    float cover;
    float2 reach;
    bool apart;
    uint* record;
};
float airTexel(BodySeen seen, uint n, out int2 p) {  // its cover, times what it weighs there
    const float2 u = seen.place * seen.body.scale - 0.5, f = u - floor(u);
    const uint2 by = uint2(n & 1u, n >> 1);
    p = clamp(int2(floor(u)) + int2(by), int2(0), seen.body.last);
    const float weighs = (by.x != 0u ? f.x : 1.0 - f.x) * (by.y != 0u ? f.y : 1.0 - f.y);
    return weighs > 0.0 ? weighs * seen.body.whole(p).a : 0.0;
}
float2 airReach(BodyRange range, uint* record) { return float2(range.at(record[0] & 0xffffu), range.at(record[0] >> 16)); }
AirFront airFront(BodySeen seen) {
    AirFront o;
    o.cover = 0.0, o.reach = float2(0), o.record = seen.body.body.places;
    float most = 0.0, last = 0.0, first = 1e30;
    [ForceUnroll] for (uint n = 0u; n < 4u; ++n) {
        int2 p;
        const float mine = airTexel(seen, n, p);
        if (!(mine > 0.0)) continue;
        uint* r = seen.body.record(p);
        const float2 reach = airReach(seen.body.range, r);
        o.cover += mine, o.reach += mine * reach, last = max(last, reach.x), first = min(first, reach.y);
        if (mine > most) most = mine, o.record = r;
    }
    o.reach /= max(o.cover, 1e-20), o.apart = last > first;
    return o;
}
// How much of a layer that lies before, in and behind a body isn't seen for it. A cloud's surface is as steep as a wall's, so a
// few places of the layer would say each all or nothing, and one would see lines where the one or the other goes into the cloud.
// So all of the body's places are asked: as they lie in the texel that is seen most, or in each where there is one body behind another.
float airHides(BodySeen seen, AirFront front, AirShare of) {
    float sum = 0.0;
    [loop] for (uint n = 0u; n < (front.apart ? 4u : 1u); ++n) {
        float cover = front.cover;
        float2 reach = front.reach;
        uint* r = front.record;
        if (front.apart) {
            int2 p;
            cover = airTexel(seen, n, p);
            if (!(cover > 0.0)) continue;
            r = seen.body.record(p), reach = airReach(seen.body.range, r);
        }
        // Its eight places, from where it begins to its end: how far on they are, and how much of its cover has come.
        uint low[BODY_INNER], high[BODY_INNER];
        bodyBits(r, low, high);
        const uint4 a = uint4(0u, low[0], low[1], low[2]), b = uint4(low[3], low[4], low[5], 1023u | 127u << 10);
        const float4 near = of.before(seen.back(lerp(reach.x, reach.y, float4(a & 1023u) / 1023.0))), far = of.before(seen.back(lerp(reach.x, reach.y, float4(b & 1023u) / 1023.0)));
        const float4 come = float4(a >> 10 & 127u) / 127.0, whole = float4(b >> 10 & 127u) / 127.0;
        sum += cover * (0.5 * (dot(float4(near.yzw, far.x) - near, come + float4(come.yzw, whole.x)) + dot(far.yzw - far.xyz, whole.xyz + whole.yzw)) + 1.0 - far.w);
    }
    return sum;
}

uint airWords(AirHead* air) { return (air->layers + 31u) / 32u; }
// Behind all that the processor writes for a view (air.cpp, air_bytes).
uint* airEnd(AirHead* air) { return (uint*)air + ((air->table + airWords(air) * air->across * air->down + 3u) & ~3u); }
uint airTile(AirHead* air, float2 place) {
    const uint2 at = min(uint2(max(place, 0.0)) / AIR_TILE, uint2(air->across, air->down) - 1u);
    return at.y * air->across + at.x;
}
uint* airBits(AirHead* air) { return (uint*)air + air->table; }

// What lies there in all.
struct AirSum {
    float3 light; float weight;  // of what covers: the scene light that it sends, and how much of the pixel that has;
    float3 plain; float left;    // the light as it is shown, and what is left of what lies behind
    float3 adds; float open;     // of light alone: scene light; and how much what is shown before all of it lets through of it
    float3 hides;                // and, as it is shown, one less it
};
// Of what covers, 32 of them from 32 v on, those that lie in a tile, but for layer k.
uint airOthers(uint* bits, uint covering, uint v, uint k) {
    uint o = bits[v];
    if (32u * (v + 1u) > covering) o &= (1u << (covering & 31u)) - 1u;
    if (v == k / 32u) o &= ~(1u << (k & 31u));
    return o;
}
// What body j hides of layer k, which is none: its part of what comes through those that begin before it; and of what is shown as it
// is, through those of its kind.
float2 airBehind<let open : bool>(AirHead* air, uint* bits, uint covering, uint k, uint j, AirRay<open> line, AirShare grows) {
    AirLayer* layer = (AirLayer*)(air + 1);
    AirRow* row = (AirRow*)(layer + air->layers);
    float2 comes = float2(0);
    float begins = 0.0;
    bool itself = true;
    uint word = 0u, nearer = airOthers(bits, covering, 0u, k);
    // Of each it asks once, whatever the count of slabs comes to: that is rounded, and where it is worked out twice the two may differ. So the turns
    // are counted as well: a loop that a rounding can keep going loses the card.
    [loop] for (uint turn = 0u; turn < 2u * covering + 2u; ++turn) {
        uint i = j;
        if (!itself) {
            if (nearer == 0u) {
                if (32u * ++word >= covering) break;
                nearer = airOthers(bits, covering, word, k);
                continue;
            }
            i = 32u * word + firstbitlow(nearer), nearer &= nearer - 1u;
            if (i == j) continue;
        }
        const AirLayer l = layer[i];
        if ((l.kind & AIR_KIND) != AIR_BODY) break;
        const BodySeen body = bodySeenFrom(air, l, row[i], line, itself);  // the one that is asked about: whoever asks has found it so
        if (body.slabs > 1u) continue;
        const AirFront front = airFront(body);
        const float there = body.back(front.reach.x);
        if (itself) {
            itself = false;
            if (!(front.cover > 0.0)) break;
            comes = airHides(body, front, grows), begins = there;
        } else if (front.cover > 0.0 && (there < begins || (there == begins && i < j)))
            comes *= float2(1.0 - front.cover, (l.kind & AIR_SHOWN) != 0u ? 1.0 - front.cover : 1.0);
    }
    return comes;
}
bool airGlows(AirHead* air) { return kAirBodies && air->glows != 0u; }
// How much of itself nearer a surface is, whose raster's depth is z there, for each px to the right and down, by the slopes of that depth.
float2 airLean(AirHead* air, float z, float2 slope) {
    const float over = z - air->depth.x;
    return abs(over) > 1e-20 ? (air->perspective != 0u ? 1.0 : -1.0) / over * slope : float2(0.0);
}
// The air at a place of the picture, in px, up to the distance s along the view. Each layer there asks, at two places of
// what is seen of it, how much of what covers lies before it; together those that cover take exactly what all of them
// take. Nothing is kept from one to the next, so any number may lie in a tile. `glows`: with the light round the frame's lines, which has no place in space but
// its lines': of that what ends there leaves as much as it stands behind them, where its plane, which leans so (haloLean, airLean), is beside them.
AirSum airSumOf<let open : bool>(AirHead* air, AirLine from, float s, bool glows = false, float4 lean = float4(0.0)) {
    AirSum o;
    const uint layers = air->layers, covering = air->covering, words = airWords(air);
    AirLayer* layer = (AirLayer*)(air + 1);
    AirRow* row = (AirRow*)(layer + layers);
    uint* bits = airBits(air) + words * airTile(air, from.place);
    const AirRay<open> line = AirRay<open>(air, from);
    const uint coverWords = (covering + 31u) / 32u;
    float all = 0.0, sum = 0.0, lit = 0.0;  // of what covers: its optical depth, and its shares, of which `lit` are scene light's
    float mistOpen = 0.0, addsOpen = 0.0;   // the luminance of scene light, each times what shown mist before it lets through
    o.light = float3(0), o.plain = float3(0), o.adds = float3(0), o.hides = float3(1);
    for (uint w = 0; w < words; ++w)
        for (uint left = bits[w]; left != 0u; left &= left - 1u) {
            const uint k = 32u * w + firstbitlow(left);
            const AirLayer l = layer[k];
            const bool covers = (l.kind & AIR_COVERS) != 0u, shown = (l.kind & AIR_SHOWN) != 0u;
            const AirRow mine = row[k];
            bool asks = false;
            for (uint v = 0; v < coverWords; ++v) asks = asks || airOthers(bits, covering, v, k) != 0u;
            float amount = 0.0, gone = 0.0;
            float2 at = float2(0);
            AirShare grows;
            grows.covers = covers, grows.wide = 0.0, grows.end = s, grows.all = 0.0;
            const bool walked = kAirBodies && (l.kind & AIR_KIND) == AIR_BODY;
            float3 sent = float3(0);  // its light, and of what covers as much as that
            if (walked) {  // it asks itself first, below
            } else if ((l.kind & AIR_KIND) >= AIR_CONE) {
                AirLight r;
                if (!airLight(l, mine, line, s, r)) continue;
                amount = r.amount, at = r.at, sent = amount * l.colour;
                grows.middle = 0.5 * (at.x + at.y), grows.wide = max(1.7320508 * (at.y - at.x), 1e-6);
            } else {
                AirRun r;
                if (!airRun(l, mine, line, s, r)) continue;
                const float2 ends = r.run(float2(0.0, s));
                grows.run = r, grows.from = ends.x;
                amount = min(ends.y - ends.x, covers ? 80.0 : 1e30), grows.all = amount;
                if (!(amount > 0.0)) continue;
                gone = 1.0 - exp(-amount), sent = (covers ? gone : amount) * l.colour;
                const float2 two = float2(0.2113249, 0.7886751);
                if (asks) at = r.reach(ends.x, covers ? -log(1.0 - two * gone) : two * amount);
            }
            // What covers, from the last to the first: mists, and after them the bodies, which come first of all that covers. How a body
            // is asked is long, so each question of one is written once, whoever has it.
            float2 before = float2(0), plain = float2(0);  // how much mist, and of that what is shown as it is
            float hidden = 0.0, plainly = 0.0;             // by bodies
            bool itself = walked, dimmed = false;
            uint word = asks || walked ? coverWords : 0u, others = 0u;
            [loop] while (itself || others != 0u || word != 0u) {
                if (!itself && others == 0u) {
                    --word, others = airOthers(bits, covering, word, k);
                    continue;
                }
                const uint bit = itself ? 0u : firstbithigh(others), j = itself ? k : 32u * word + bit;
                if (!itself) others &= ~(1u << bit);
                const AirLayer other = layer[j];
                const bool plains = (other.kind & AIR_SHOWN) != 0u;
                float2 more;
                if (kAirBodies && (other.kind & AIR_KIND) == AIR_BODY) {
                    const BodySeen body = bodySeenFrom(air, other, row[j], line, false);
                    if (!dimmed) dimmed = true, grows.dims = max(before.y - before.x, 0.0) * 1.7320508;
                    if (!walked && body.slabs < 2u) {
                        // Those that are walked apart lie one behind another, or nearly: each hides its part of what comes through
                        // those that begin before it.
                        const float2 comes = airBehind(air, bits, covering, k, j, line, grows);
                        hidden += comes.x, plainly += plains ? comes.y : 0.0;
                        continue;
                    }
                    // Else, and where the shutter's steps go past it, two places do: together those are many.
                    float4 grown;
                    [loop] for (uint t = itself ? 1u : 0u; t < 2u; ++t) {
                        grown = body.before(itself ? s : min(t == 0u ? at.x : at.y, s));
                        if (t == 0u) more.x = airDepthOf(grown.a);
                        else more.y = airDepthOf(grown.a);
                    }
                    if (itself) {
                        itself = false;
                        if (!any(grown > 0.0)) { amount = -1.0; break; }
                        gone = grown.a, sent = grown.rgb, amount = covers ? more.y : 1.0;
                        if (!asks) break;
                        at = body.around(float2(0.2113249, 0.7886751) * bodySeen(grown));
                        continue;
                    }
                } else {
                    AirRun c;
                    if (!airRun(other, row[j], line, s, c)) continue;
                    const float4 sum = c.run(float4(0.0, at, s));
                    more = clamp(sum.yz - sum.x, 0.0, sum.w - sum.x);
                }
                before += more;
                if (plains) plain += more;
            }
            if (amount < 0.0) continue;
            const float seen = 0.5 * (exp(-before.x) + exp(-before.y)) * (1.0 - hidden);
            const float open = (any(plain > 0.0) ? 0.5 * (exp(-plain.x) + exp(-plain.y)) : 1.0) * (1.0 - plainly);
            if (covers) {
                const float share = gone * seen;
                all += amount, sum += share;
                if (shown) o.plain += seen * sent;
                else o.light += seen * sent, lit += share, mistOpen += seen * open * lightLuminance(sent);
            } else if (shown) o.hides *= 1.0 - saturate(seen * sent);
            else o.adds += seen * sent, addsOpen += seen * open * lightLuminance(sent);
        }
    if (airGlows(air) && glows)
        [loop] for (uint which = 0u, k = 0u; which < 2u; ++which) {
            if ((air->glows >> which & 1u) == 0u) continue;
            const HaloAt halo = ((HaloAt*)((uint64_t*)viewBodies(air) + air->halos))[k++];
            const float3 light = max(haloLight(halo, from.place), 0.0);
            if (max(max(light.r, light.g), light.b) < 1e-5) continue;
            const float4 where = haloWhere(halo, from.place);
            float seen = haloSeen(where, s > 0.0 ? 1.0 / s : 0.0, lean), open = 1.0;
            const float away = min(s, 1.0 / max(where.x, 1e-20));
            [loop] for (uint w = 0u; w < coverWords; ++w)
                [loop] for (uint others = airOthers(bits, covering, w, ~0u); others != 0u; others &= others - 1u) {
                    const uint j = 32u * w + firstbitlow(others);
                    const AirLayer other = layer[j];
                    float left = 1.0;
                    if ((other.kind & AIR_KIND) == AIR_BODY) left = 1.0 - bodySeenFrom(air, other, row[j], line, false).before(away).a;
                    else {
                        AirRun c;
                        if (!airRun(other, row[j], line, s, c)) continue;
                        const float2 sum = c.run(float2(0.0, away));
                        left = exp(-max(sum.y - sum.x, 0.0));
                    }
                    seen *= left;
                    if ((other.kind & AIR_SHOWN) != 0u) open *= left;
                }
            if (which == 1u) o.hides *= 1.0 - saturate(seen * light);
            else o.adds += seen * light, addsOpen += seen * open * lightLuminance(light);
        }
    const float through = exp(-all), right = all > 1e-4 ? (1.0 - through) / max(sum, 1e-20) : 1.0;  // a body may shine and cover nothing
    o.light *= right, o.plain *= right, o.weight = right * lit, o.left = through;
    o.open = saturate((right * mistOpen + addsOpen) / max(lightLuminance(o.light + o.adds), 1e-20));
    return o;
}
// From the eye, and through an open lens: a kernel that only has the first holds nothing of the second.
AirSum airSum(AirHead* air, float2 place, float s, bool glows = false, float4 lean = float4(0.0)) { return airSumOf<false>(air, { place, float2(0) }, s, glows, lean); }
AirSum airSum(AirHead* air, AirLine line, float s) { return airSumOf<true>(air, line, s); }
// What a lit surface there is seen through.
Air airOver(AirSum a) {
    Air o;
    o.light = a.light, o.weight = a.weight, o.shown = a.plain, o.left = a.left, o.leftWeight = a.left;
    // Light adds to scene light and dims none of it. Over what is shown as it is, it takes as much of the pixel as it is
    // bright; light that is itself shown lies over it as `screen` does.
    if (any(a.adds > 0.0)) {
        const float rest = exp(-max(a.adds.x, max(a.adds.y, a.adds.z)));
        o.light += a.adds;
        o.weight = 1.0 - (1.0 - o.weight) * rest;
        o.shown *= rest, o.leftWeight *= rest;
    }
    if (any(a.hides < 1.0)) {
        const float rest = dot(a.hides, float3(0.2126, 0.7152, 0.0722));  // a pixel's share is one number, by how bright shown light is
        o.shown = 1.0 - (1.0 - o.shown) * a.hides;
        o.light *= a.hides, o.weight *= rest, o.left *= a.hides, o.leftWeight *= rest;
    }
    return o;
}
Air airTo(AirHead* air, float2 place, float s) { return airOver(airSum(air, place, s)); }

// What is shown as it is, a bare background, a card, a thing without light, seen through the air. A density's light counts in
// full, but for what shown mist before it takes.
struct AirOnShown {
    AirMeets light;
    float3 plain, hides;
    float left;
    float3 over(float3 c) { return 1.0 - (1.0 - light.over(left * c + plain)) * hides; }
    // Of light that has its opacity in it, and may be more than that.
    float3 over(float3 c, float opacity) {
        if (!(opacity > 0.0)) return left * c * hides;
        return opacity - (opacity - opacity * light.over(left * (c / opacity) + plain)) * hides;
    }
};
AirOnShown airOnShown(AirHead* air, AirSum a) {
    AirOnShown o;
    o.light = airMeets(air->look, a.light + a.adds, a.weight, a.open), o.plain = a.plain, o.hides = a.hides, o.left = a.left;
    return o;
}
// Whether shown light lies over light of the other kind that the air sends before a lit solid, or takes more of one colour than of another:
// neither can be said by one share of the pixel, and the solid is then a colour as it is shown. Shown mist alone leaves light what it is: its C says how it meets that.
bool airMixes(AirSum a) {
    if (all(a.hides == 1.0)) return false;
    return 1.0 - a.left - a.weight > 1e-3 && any(a.light + a.adds > 0.0) || max(a.hides.x, max(a.hides.y, a.hides.z)) - min(a.hides.x, min(a.hides.y, a.hides.z)) > 1e-3;
}
// How the air's light meets what is shown before a solid of so much light; or, not `lit`, before what is shown as it is.
AirMeets airMeetsOver(AirHead* air, AirSum a, float3 light, bool lit) {
    const float3 sent = a.light + a.adds, own = a.left * light;
    const float W = a.left + a.weight, y = lightLuminance(sent), mine = lightLuminance(own);
    return airMeets(air->look, lit ? own + sent : sent, lit ? W : a.weight, lit ? (a.open * y + W * mine) / max(y + mine, 1e-20) : a.open);
}

// A pixel's four samples seen through the air. One answer serves those at about one distance `s`, though a mist's own light
// before the farther of them is a little more. `line`, above 0: how far off a line is that lies over the pixel; the answer for it comes
// first, as sample 4's. What the air is asked is long, and a compiler writes it out at each place that asks: a kernel has few.
interface AirSamples { [mutating] void seen(uint those, AirSum a); }
void samplesInAir<S : AirSamples>(AirHead* air, float2 place, float4 s, inout S samples, float line = 0.0, float4 lean = float4(0.0)) {
    bool4 todo = true;
    bool lined = line > 0.0;
    [loop] for (uint turn = 0; turn < 5 && any(todo); ++turn) {  // each has one at least; no more, should a distance be no number
        const float first = todo.x ? s.x : todo.y ? s.y : todo.z ? s.z : s.w;
        const bool4 those = todo && abs(s - first) <= 0.02 * abs(first) && !lined;
        const float4 one = select(those, float4(1), float4(0));
        samples.seen(lined ? 16u : uint(those.x) | uint(those.y) << 1 | uint(those.z) << 2 | uint(those.w) << 3, airSum(air, place, lined ? line : dot(s, one) / dot(one, float4(1)), !lined, lean));
        todo = todo && !those, lined = false;
    }
}

// The air while a shutter is open (air.h's AirShutter): `moments` heads, each with its layers and rows, `stride` words from one to the next, the k-th at
// (k + 1/2) / moments of the shutter. All have one table of tiles, with what any of them has there, and `needs` words from here on is what each layer
// asks of whoever sums over the shutter.
struct AirShutter { uint moments, stride, layers, needs, overlays, pad0, pad1, pad2; };  // `overlays`: how many different ones lie over the picture meanwhile
struct AirNeed {
    float way;   // how far it goes in the picture while the shutter is open, px, at the most
    float soft;  // and within how many px it changes there, at the least
};
AirHead* airMoment(AirShutter* air, uint k) { return (AirHead*)((uint*)(air + 1) + k * air->stride); }
AirHead* airMomentAt(AirShutter* air, float t) { return airMoment(air, min(uint(max(t, 0.0) * float(air->moments)), air->moments - 1u)); }
AirNeed* airNeeds(AirShutter* air) { return (AirNeed*)((uint*)air + air->needs); }
