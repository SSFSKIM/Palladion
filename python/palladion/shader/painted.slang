// P.PaintedMaterial (effects.py): how light a place is, from the lamps, from what is all round and from a little grain, laid out in
// up to eight colours, or in four that follow from one.
import palladion.shader;
// advice: off

static const uint kMost = 8u;

struct Look {
    [Color] float3 colors[kMost];  // the deepest shade first
    uint count;                    // 1: the others follow from it. 0: likewise from the surface's own colour
    float edges[kMost];            // where each goes over into the next
    [Color] float3 shade;          // the colour of the shade, where the others follow from one
    float softness, fill, grain;
}

float smoothNoise(float3 at) {
    const float3 cell = floor(at);
    float3 t = at - cell;
    t = t * t * (3.0 - 2.0 * t);
    float sum = 0.0;
    [ForceUnroll] for (uint k = 0u; k < 8u; ++k) {
        const int3 corner = int3(int(k & 1u), int(k >> 1 & 1u), int(k >> 2));
        const float3 share = select(corner == int3(1), t, 1.0 - t);
        sum += (random(7u, 0u, int3(cell) + corner) * 2.0 - 1.0) * share.x * share.y * share.z;
    }
    return sum;
}
// Fixed to the thing, and about `share` of the picture's height wide however near it is: between two sizes, each twice the other,
// one goes over into the next.
float grainOf(MaterialPoint at, float share) {
    const float own = (length(at.ownX) + length(at.ownY)) / max(length(at.positionX) + length(at.positionY), 1e-30);
    const float size = log2(max(share * at.frame * own, 1e-12)), whole = floor(size);
    return lerp(smoothNoise(at.own * exp2(-whole)), smoothNoise(at.own * exp2(-whole - 1.0)), size - whole);
}

float3 mixed(float3 a, float3 b, float t) { return linear(lerp(encoded(max(a, 0.0)), encoded(max(b, 0.0)), t)); }

// What a lamp makes of a colour, as a drawing under a lamp has it (python/palladion/light/form.py, colours): its shade, the seam
// where light turns, light and hot light.
void follow(float3 base, float3 lamp, float3 shade, out float3 c[4]) {
    const float sheen = pow(saturate(dot(base, float3(0.2126, 0.7152, 0.0722)) / 0.05), 1.8);
    c[0] = shade * (base + 0.16 * sheen);
    c[1] = 0.42 * pow(lamp, float3(2.06)) * (base + 0.08 * sheen);
    c[2] = 0.9 * lamp * (base + 0.08 * sheen);
    c[3] = 2.4 * pow(lamp, float3(1.7)) * (0.88 * base + 0.12 * sheen);
}

Answer painted(Look p, MaterialPoint at, Arriving light, Amount lit, float3 lamp) {
    Amount s = p.fill + (1.0 - p.fill) * lit - 1.4 * p.fill * (1.0 - light.open);
    if (p.grain > 0.0) s = s + p.grain * (0.9 * grainOf(at, 0.035) + 0.35 * grainOf(at, 0.012));
    float edges[3] = { p.edges[0], p.edges[1], p.edges[2] };
    uint count = p.count;
    if (at.insideGiven) {  // of a cut face: in place of its own colours what follows from the one that is stated
        if (count > 1u) edges = { 0.22, 0.36, 0.84 };
        count = 0u;
    }
    if (count > 1u) {
        float3 c = p.colors[0];
        for (uint k = 1u; k < kMost; ++k)
            if (k < p.count) c = mixed(c, p.colors[k], step(s, p.edges[k - 1u], p.softness));
        return shown(c);
    }
    float3 of[4];
    const float top = max(lamp.r, max(lamp.g, lamp.b));
    follow(count == 1u ? p.colors[0] : at.base, top > 0.0 ? max(lamp / top, 0.0) : float3(1.0), p.shade, of);
    float3 c = of[0] * lerp(0.66, 1.0, smoothstep(0.15, 0.9, light.open.value));  // the shade deepens where things close it in
    for (uint k = 1u; k < 4u; ++k) c = mixed(c, of[k], step(s, edges[k - 1u], p.softness));
    return shown(c);
}

struct Painted : IPaintedSurface {
    typealias Params = Look;
    static const uint reads = 0u;
    static const uint lamps = 0u;
    static Answer eval(Look p, MaterialPoint at, Arriving light) { return painted(p, at, light, light.together.held(0.0, 1.0), light.rest + 0.15 * light.unshaded); }
}
struct PaintedByLamp : IPaintedSurface {
    typealias Params = Look;
    static const uint reads = 0u;
    static const uint lamps = 1u;
    static Answer eval(Look p, MaterialPoint at, Arriving light) { return painted(p, at, light, light.lamps[0].lit, light.lamps[0].light); }
}
