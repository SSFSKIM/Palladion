import palladion.shader;
import palladion.space;

// The tablet's face at one moment: what five thousand years made of it, what it was, and the strokes that are being pressed.
// x: how high the clay stands; y: how wet it is; z: how far it is whole again; w: how deep a new stroke goes there.
struct Tablet : IDataTexel {
    struct Params {
        Tex2D heights;     // whole, broken, when it is made whole, lumps
        float made;        // how far the years have run back, 0 to 1
        float4 head[4];    // of each stroke: where its head is, and the way to its tail
        float4 pressed[4]; // how deep the reed stands, how far its edge has come down
        float2 low, high;  // the first place and the last
    };
    typealias Texel = float4;
    static float4 eval(Params p, uint2 xy, uint2 extent, uint seed) {
        const float4 h = p.heights.Load(int3(int2(xy), 0));
        const float2 at = lerp(p.low, p.high, float2(xy) / float2(extent - 1));
        const float when = 0.06 + 0.86 * h.z;
        const float whole = smoothstep(when - 0.01, when + 0.10, p.made), wet = smoothstep(when - 0.045, when - 0.005, p.made);
        float clay = lerp(h.y, h.x, whole) + 0.03 * whole * (1.0 - whole) * 4.0 * h.w;
        float cut = -1.0, rim = 0.0;
        for (int k = 0; k < 4; ++k) {
            const float2 from = at - p.head[k].xy, way = p.head[k].zw;
            const float deep = p.pressed[k].x;
            const float s = dot(from, way);
            if (deep <= 0.0) continue;
            // No hand draws a straight line, and the reed's fibres leave theirs along it.
            const float across = from.y * way.x - from.x * way.y + 0.045 * (noise(31u, float3(1.1 * s, 7.0 * float(k), 0.0), 0.01, 3) - 0.5);
            const float t = sqrt(across * across + 6e-5) + 0.012 * (noise(32u, float3(1.3 * s, 34.0 * across, 5.0 * float(k)), 0.1, 3) - 0.5) + 0.022 * (noise(33u, float3(3.0 * from, float(k)), 0.02, 4) - 0.5);
            const float down = saturate(s / p.pressed[k].y);
            const float tail = 0.56 * deep * (1.0 - down * down) - (s > p.pressed[k].y ? length(float2(t, s - p.pressed[k].y)) : 0.85 * t), front = 1.12 * deep - 0.62 * s - 0.88 * t;
            const float d = min(max(tail, front), 1.12 * deep + 2.4 * s);
            cut = max(cut, d);
            const float out_ = min(d, 0.0);
            rim = max(rim, 0.055 * smoothstep(0.0, 0.2, deep) * (1.0 - smoothstep(0.45, 1.0, down)) * exp(-out_ * out_ / 0.014) * (0.55 + 0.9 * noise(34u, float3(2.4 * at, 3.0 * float(k)), 0.02, 3)));
        }
        const float round_ = 0.014;
        const float cutIn = cut < -0.2 ? 0.0 : round_ * log(1.0 + exp(min(cut / round_, 60.0)));
        clay += rim * exp(-max(cut, 0.0) / 0.03) - cutIn;
        return float4(clay, wet, whole, max(cut, 0.0));
    }
};

struct Clay : ISurfaceMaterial {
    struct Params {
        Field2<float4> clay;
        Tex2D looks;       // hollows whole, hollows broken, blotches, where it is broken
        Sampler smooth;
        [Color] float3 dry, pale, dust, inside, deep, wet, dark;
        float2 low, high, star, begin, end;
        float4 lamp, sun;  // where the light comes from, and whether it burns
        float4 bend;       // the grid is finer about the star: how far a step goes there, and further out
        float gloss;
    };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) {
        const float2 s = lerp(p.begin, p.end, at.uv), here = p.star + p.bend.xy * s + p.bend.zw * s * s * s;
        const float4 now = p.clay.at(here);
        const float2 place = (here - p.low) / (p.high - p.low);
        const float4 look = p.looks.SampleGrad(p.smooth, float2(place.x, 1.0 - place.y), at.ownX.xy / (p.high - p.low), at.ownY.xy / (p.high - p.low));
        const float wide = max(length(at.ownX), length(at.ownY));
        const float speck = noise(5u, at.own * 16.0, wide * 16.0, 4), grain = noise(6u, at.own * 55.0, wide * 55.0, 3);
        const float mottle = saturate(look.z);

        float3 old = lerp(p.dry, p.pale, smoothstep(0.25, 0.8, mottle + 0.35 * (speck - 0.5)));
        old = lerp(old, p.inside, look.w * 0.85);
        old = lerp(old, p.dust, 0.55 * smoothstep(0.1, 0.5, look.y) * (1.0 - look.w));
        old = lerp(old, p.deep, smoothstep(0.45, 1.0, look.y));
        old *= 0.78 + 0.44 * grain;

        float3 fresh = lerp(p.wet, p.dark, smoothstep(0.2, 0.85, mottle + 0.3 * (speck - 0.5)));
        fresh *= lerp(1.0, 0.55, smoothstep(0.2, 1.0, look.x)) * (0.9 + 0.2 * grain);

        const float wet = now.y;
        const float3 colour = lerp(old, fresh, wet);
        const float film = noise(8u, at.own * 0.9, wide * 0.9, 4);   // where water still stands on it, and where it has sunk in
        const float shine = lerp(0.75, 1.55, smoothstep(0.2, 0.8, film)) * p.gloss * (0.85 + 0.3 * speck);
        const float rough = lerp(0.95, lerp(shine, 0.7 * shine, smoothstep(0.0, 0.05, now.w)), wet);

        // What is finer than the grid: dust and grit while it is dry, the marks of a wet thumb after.
        const float e = max(0.012, wide);
        const float size = lerp(28.0, 15.0, wet);
        const float3 q = at.own * size;
        const float w = wide * size, n0 = noise(9u, q, w, 4);
        const float3 slope = float3(noise(9u, q + float3(e * size, 0, 0), w, 4) - n0, noise(9u, q + float3(0, e * size, 0), w, 4) - n0,
                                    noise(9u, q + float3(0, 0, e * size), w, 4) - n0) / e;
        // What faces away from the light has no grain that catches it.
        const float3 n = at.normal;
        const float turned = lerp(1.0, smoothstep(0.0, 0.3, dot(n, p.lamp.xyz)), p.lamp.w) * lerp(1.0, smoothstep(0.0, 0.3, dot(n, p.sun.xyz)), p.sun.w);
        const float3 bump = slope * lerp(0.022, 0.0045, wet) * (1.0 + 0.9 * look.w * (1.0 - now.z)) * turned;
        const float hollow = lerp(look.y, look.x, now.z);
        return metalRough(saturate(colour), 0.0, saturate(rough)).withNormal(normalize(n - (bump - dot(bump, n) * n))).occluded(1.0 - 0.5 * hollow);
    }
};

// A crumb of the broken clay, rough where it broke.
struct Crumb : ISurfaceMaterial {
    struct Params { [Color] float3 earth, dust; };
    static const uint reads = 0;
    static float rough(float3 at, float wide) { return noise(41u, at * 9.0, wide * 9.0, 5); }
    static Material eval(Params p, MaterialPoint at) {
        const float wide = max(length(at.ownX), length(at.ownY)), e = max(0.01, wide), here = rough(at.own, wide);
        const float3 slope = float3(rough(at.own + float3(e, 0, 0), wide) - here, rough(at.own + float3(0, e, 0), wide) - here, rough(at.own + float3(0, 0, e), wide) - here) / e;
        const float3 n = at.normal, bump = 0.04 * slope;
        const float3 c = lerp(p.earth, p.dust, smoothstep(0.45, 0.75, noise(42u, at.own * 2.5, wide * 2.5, 5))) * (0.75 + 0.5 * here);
        return metalRough(c, 0.0, 0.95).withNormal(normalize(n - (bump - dot(bump, n) * n)));
    }
};

// The reed: a split stalk, its corner the edge that writes. x runs from the point up the stalk.
struct Reed : ISurfaceMaterial {
    struct Params { [Color] float3 skin, sun, pith, mud; float2 wetTo; };
    static const uint reads = 0;
    static float fibres(float3 at, float wide) { return noise(3u, at * float3(0.9, 46.0, 46.0), wide * 46.0, 4); }
    static Material eval(Params p, MaterialPoint at) {
        const float wide = max(length(at.ownX), length(at.ownY)), e = max(0.004, wide);
        const float fibre = fibres(at.own, wide), broad = noise(5u, at.own * float3(0.35, 9.0, 9.0), wide * 9.0, 4);
        const float blot = noise(4u, at.own * float3(0.8, 2.0, 2.0), wide * 2.0, 4);
        const float high = at.own.z - 0.0035 * pow(max(at.own.x, 1e-4), 1.6);  // the stalk is a little bent
        const bool end = at.own.x < 0.004, cut = end || high < abs(at.own.y) + 0.02;
        const float ring = exp(-pow2((at.own.x - 5.6) / 0.07)) + 0.5 * exp(-pow2((at.own.x - 5.75) / 0.05));
        float3 c = cut ? p.pith * (0.72 + 0.5 * fibre) : lerp(p.skin, p.sun, smoothstep(0.25, 0.75, broad)) * (0.75 + 0.45 * fibre);
        c *= lerp(1.0, 0.62, smoothstep(0.55, 0.8, blot) * (cut ? 0.4 : 1.0)) * (1.0 - 0.45 * saturate(ring));
        if (end) {  // a reed is hollow
            const float from = length(at.own.yz - float2(0.0, 0.42)) + 0.03 * (blot - 0.5);
            c = p.pith * (0.65 + 0.7 * noise(12u, at.own * float3(1.0, 30.0, 30.0), wide * 30.0, 2)) * lerp(0.12, 1.0, smoothstep(0.125, 0.150, from));
        }
        const float mud = smoothstep(p.wetTo.y, p.wetTo.x, at.own.x + 0.6 * (blot - 0.5) + 0.35 * (broad - 0.5));
        c = lerp(c, p.mud, 0.85 * mud);
        const float3 slope = float3(0.0, fibres(at.own + float3(0, e, 0), wide) - fibre, fibres(at.own + float3(0, 0, e), wide) - fibre) / e;
        const float3 n = at.normal, bump = slope * (cut ? 0.0035 : 0.0022);
        return metalRough(c, 0.0, lerp(cut ? 0.62 : 0.27, 0.3, mud)).withNormal(end ? n : normalize(n - (bump - dot(bump, n) * n)));
    }
    static float pow2(float x) { return x * x; }
};

// What the tablet lies on: a dark table first, then the ground of a yard.
struct Ground : ISurfaceMaterial {
    struct Params { [Color] float3 cold, warm, shade; float day; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float wide = max(length(at.ownX), length(at.ownY));
        const float a = noise(21u, at.own * 0.35, wide * 0.35, 5), b = noise(22u, at.own * 3.0, wide * 3.0, 4);
        const float3 earth = lerp(p.shade, p.warm, smoothstep(0.2, 0.8, 0.35 * a + 0.65 * b));
        return metalRough(lerp(p.cold * (0.8 + 0.4 * b), earth, p.day), 0.0, 0.92);
    }
};

// A lens close to the thing: only what lies near the plane of the star is sharp. The tablet is a plane, so how far a place is
// from the lens follows from its height in the picture.
struct Lens : IFramePasses {
    struct Params {
        float soft;        // how much blur a unit of height away from the sharp line brings, in the frame's units
        float line, sharp; // the height at which it is sharp, and how far about it
        float most;
        Sampler smooth;
    };
    static int passes(Params p, int2 extent, float step) { return 2; }
    static float circle(Params p, float y) { return min(p.soft * max(abs(y - p.line) - p.sharp, 0.0), p.most); }
    static float4 eval(Params p, FramePoint at, Pass pass, Picture before, Picture frame, uint seed) {
        const float own = circle(p, at.position.y) * (pass.first ? 1.0 : 0.38);
        if (own < 0.5 * at.step) return before.load(at.pixel);
        const float2 unit = 1.0 / (float2(before.extent) * at.step);
        const float turn = pass.first ? 0.0 : 1.3;
        float4 sum = before.sample(p.smooth, at.uv);
        float much = 1.0;
        for (int k = 1; k < 56; ++k) {
            const float r = sqrt((float(k) + 0.5) / 56.0) * own, a = 2.399963 * float(k) + turn;
            const float2 off = r * float2(cos(a), sin(a));
            const float theirs = circle(p, at.position.y + off.y) * (pass.first ? 1.0 : 0.38);
            const float w = saturate((theirs - r) / at.step + 1.0);
            sum += w * before.sample(p.smooth, at.uv + off * float2(unit.x, -unit.y));
            much += w;
        }
        return sum / much;
    }
};
