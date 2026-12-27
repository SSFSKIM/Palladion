import palladion.shader;
import palladion.space;

// What a cat's eye is, seen from close by: a wet ball that mirrors the place it lives in, and behind it an iris of fibres
// round a pupil that may be a slit or a circle.
struct Eye : ISurfaceMaterial {
    struct Params {
        float3 camera;                        // where it is seen from
        float3 gaze;                          // where it looks
        float2 pupil;                         // half its width and half its height, in the iris's plane
        [Color] float3 inner, middle, outer;  // the iris from the pupil outwards
        [Color] float3 skyLow, skyHigh, wood, ground;  // what it mirrors
        float mirror;                         // how bright that is
        float window;                         // 1 where it looks at a window
        float trees;                          // how high the trees stand on its horizon
        float3 sun;                           // where a sun or a moon stands there (aside, up), and how wide
        float glare;                          // how bright
        [Color] float3 sunColor;
        float cat;                            // 1 where a small cat sits before it
        float3 sits;                          // where (aside, up), and how large
        float2 tail;                          // how far on its tail is in its swing, and how its head leans
        float shine;                          // the light that comes back out of the pupil
        [Color] float3 shineColor;
        float3 lamp;                          // where the main light comes from
        float4 lids;                          // where the upper and the lower lid stand in the middle, and the line they shut on
        float seed;                           // another number, another iris
    };
    static const uint reads = 0;

    static float box(float2 p, float2 half, float soft) {
        const float2 d = abs(p) - half;
        return saturate(0.5 - max(d.x, d.y) / soft);
    }
    static float oval(float2 p, float2 middle, float2 half) {
        const float2 q = (p - middle) / half;
        return (length(q) - 1.0) * min(half.x, half.y);
    }
    static float join(float a, float b, float k) {
        const float h = saturate(0.5 + 0.5 * (b - a) / k);
        return lerp(b, a, h) - k * h * (1.0 - h);
    }
    static float ear(float2 p, float2 a, float2 b, float2 c) {      // a triangle, its corners left round
        const float2 e0 = b - a, e1 = c - b, e2 = a - c, v0 = p - a, v1 = p - b, v2 = p - c;
        const float2 q0 = v0 - e0 * saturate(dot(v0, e0) / dot(e0, e0)), q1 = v1 - e1 * saturate(dot(v1, e1) / dot(e1, e1)), q2 = v2 - e2 * saturate(dot(v2, e2) / dot(e2, e2));
        const float s = sign(e0.x * e2.y - e0.y * e2.x);
        const float2 d = min(min(float2(dot(q0, q0), s * (v0.x * e0.y - v0.y * e0.x)), float2(dot(q1, q1), s * (v1.x * e1.y - v1.y * e1.x))), float2(dot(q2, q2), s * (v2.x * e2.y - v2.y * e2.x)));
        return -sqrt(d.x) * sign(d.y);
    }

    // A small cat that sits upright, one high from its feet to its ears: how far a place is from its outline.
    static float kitten(float2 p, float2 tail) {
        float body = join(oval(p, float2(0.0, 0.22), float2(0.235, 0.24)), oval(p, float2(0.0, 0.46), float2(0.155, 0.25)), 0.10);
        const float c = cos(tail.y), s = sin(tail.y), y = p.y - 0.66;
        const float2 h = float2(c * p.x + s * y, -s * p.x + c * y);
        const float head = join(oval(h, float2(0.0, 0.115), float2(0.172, 0.135)),
                                ear(float2(abs(h.x), h.y), float2(0.035, 0.20), float2(0.155, 0.14), float2(0.140, 0.300)) - 0.008, 0.03);
        body = join(body, head, 0.09);
        float2 at = float2(0.16, 0.035);                             // the tail, in short pieces, each bent a little more
        float turn = 0.05, end = 1e3;
        for (int k = 0; k < 14; ++k) {
            const float2 next = at + 0.060 * float2(cos(turn), sin(turn)), pa = p - at, ba = next - at;
            end = min(end, length(pa - ba * saturate(dot(pa, ba) / dot(ba, ba))) - lerp(0.045, 0.026, float(k) / 13.0));
            at = next;
            const float q = float(k) / 13.0;                         // the swing runs out along it
            turn += 0.20 * max(0.0, 1.0 - 1.45 * q) + (0.10 + 0.36 * sin(tail.x - 2.2 * q)) * pow(q, 1.3);
        }
        return join(body, end, 0.03);
    }

    // The world before the eye, by direction: x to its left, z up, -y ahead.
    static float3 world(Params p, float3 way, float w) {
        const float up = asin(clamp(way.z, -1.0, 1.0)), round = atan2(way.x, -way.y);
        const float crowns = p.trees * (-0.10 + 0.55 * noise(11u, float3(round * 2.5, 0.0, 0.5), 2.5 * w, 3) + 0.42 * noise(12u, float3(round * 15.0, 0.0, 0.5), 15.0 * w, 4));
        const float land = saturate(0.5 + (up - crowns) / max(w, 0.012));
        const float cloud = noise(13u, float3(round * 1.6, up * 7.0, 2.0), 4.0 * w, 5);
        float3 sky = lerp(p.skyLow, p.skyHigh, smoothstep(0.0, 0.8, up)) * (0.55 + 0.9 * cloud);
        const float off = length(float2(round, up) - p.sun.xy);
        sky += p.sunColor * p.glare * (saturate(0.5 + (p.sun.z - off) / max(w, 0.01)) + 0.35 * exp(-off / (2.2 * p.sun.z + 0.02)));
        const float3 field = lerp(p.ground * (0.5 + 0.5 * smoothstep(-1.0, 0.0, up)) * (0.7 + 0.6 * cloud), p.wood, saturate(0.5 + up / max(w, 0.012)));
        float3 seen = lerp(field, sky, land);
        // a window of six panes in a dark room
        const float2 at = float2(round + 0.40, up - 0.40);
        const float pane = box(at, float2(0.36, 0.47), 2.0 * w + 0.01) * (1.0 - box(at, float2(0.017, 1.0), 2.0 * w + 0.01))
                         * (1.0 - box(at - float2(0, 0.155), float2(1.0, 0.017), 2.0 * w + 0.01)) * (1.0 - box(at + float2(0, 0.155), float2(1.0, 0.017), 2.0 * w + 0.01));
        seen = lerp(seen, p.ground * 0.35 + 2.2 * pane * lerp(p.skyLow, p.skyHigh, smoothstep(-0.4, 0.5, at.y)) * (0.75 + 0.5 * cloud), p.window);
        const float2 k = (float2(round, up) - p.sits.xy) / p.sits.z;
        const float there = saturate(0.5 - kitten(k, p.tail) * p.sits.z / max(w, 0.006));
        return lerp(seen, 0.02 * p.ground, there * p.cat);
    }

    static float margin(float x, float open, float power, float lean) {
        const float q = x / 0.95;
        return open * pow(max(1.0 - q * q, 1e-4), power) * (1.0 + lean * q);
    }

    static Material eval(Params p, MaterialPoint at) {
        const float3 n = normalize(at.position), v = normalize(p.camera - at.position);
        const float3 g = normalize(p.gaze);
        const float3 side = normalize(cross(g, float3(0, 0, 1))), up = cross(side, g);
        const float px = max(length(at.ownX), 1e-5);

        // Through the cornea to the iris's plane.
        const float eta = 1.0 / 1.336, cosi = saturate(dot(n, v));
        const float3 r = normalize(-eta * v + (eta * cosi - sqrt(max(1.0 - eta * eta * (1.0 - cosi * cosi), 0.0))) * n);
        const float t = (0.60 - dot(n, g)) / min(dot(r, g), -0.05);
        const float3 hit = n + r * t;
        const float2 u = float2(dot(hit, side), dot(hit, up));
        const float far = length(u);

        // The pupil: a lens of two arcs where it is narrow, a circle where it is wide. Round it lines run as they do round a slit:
        // `ray` says on which of them a place lies.
        const float narrow = saturate(1.0 - p.pupil.x / p.pupil.y);
        const float along = clamp(u.y / p.pupil.y, -1.0, 1.0);
        const float half = p.pupil.x * pow(max(1.0 - along * along, 0.0), lerp(0.5, 0.95, smoothstep(0.0, 0.6, narrow)));
        const float slit = abs(u.y) < p.pupil.y ? (abs(u.x) - half) * lerp(1.0, 0.85, narrow) : length(float2(u.x, abs(u.y) - p.pupil.y));
        const float d = lerp(length(u) - p.pupil.x, slit, smoothstep(0.02, 0.2, narrow));
        const float f = max(p.pupil.y * sqrt(max(1.0 - p.pupil.x * p.pupil.x / (p.pupil.y * p.pupil.y), 0.0)) * 0.97, 0.02);
        const float r1 = length(u + float2(0, f)), r2 = length(u - float2(0, f));
        const float cosv = clamp((r1 - r2) / (2.0 * f), -1.0, 1.0);
        const float2 ray = float2((u.x < 0.0 ? -1.0 : 1.0) * sqrt(1.0 - cosv * cosv), cosv);

        // The iris: two depths of fibres, the finer over the thicker.
        const float out = saturate(d / max(d + 0.84 - far, 1e-3));      // 0 at the pupil, 1 at the rim
        const float w = 2.0 * px;
        const float3 own = float3(0, 0, 7.0 * p.seed);
        const float bend = 0.10 * (noise(3u, float3(4.0 * ray, 1.8 * out) + own, 4.0 * w, 2) - 0.5);
        const float2 across = float2(-ray.y, ray.x), turned = ray + bend * across, aside = turned + 0.006 * across;
        const float fine = noise(1u, float3(58.0 * turned, 0.9 * out) + own, 58.0 * w, 3), fineBy = noise(1u, float3(58.0 * aside, 0.9 * out) + own, 58.0 * w, 3);
        const float thick = noise(2u, float3(17.0 * turned, 1.5 * out + 5.0) + own, 17.0 * w, 3), thickBy = noise(2u, float3(17.0 * aside, 1.5 * out + 5.0) + own, 17.0 * w, 3);
        const float slope = fineBy - fine + 1.1 * (thickBy - thick);
        const float patch = noise(5u, float3(5.0 * ray, 3.0 * out) + own, 5.0 * w, 3);  // where they lie close and where they part
        const float fibre = saturate(0.5 + 2.3 * (fine - 0.5) + 1.9 * (thick - 0.5) + 0.9 * (patch - 0.5));
        float3 iris = lerp(p.inner, p.middle, smoothstep(0.03, 0.45, out + 0.5 * (thick - 0.5)));
        iris = lerp(iris, p.outer, smoothstep(0.42, 1.0, out + 0.35 * (fine - 0.5)));
        iris *= 0.34 + 1.25 * fibre;
        iris *= 1.0 - 0.30 * smoothstep(0.50, 0.85, noise(4u, float3(13.0 * u, 3.0) + own, 13.0 * w, 4)) * smoothstep(0.1, 0.4, out);  // flecks
        iris *= lerp(1.0, 0.10, smoothstep(0.62, 0.85, far));           // the dark rim
        iris *= lerp(0.40, 1.0, smoothstep(0.0, 0.06, d));              // the pupil's own dark border
        const float3 l = normalize(p.lamp);
        const float2 l2 = float2(dot(l, side), dot(l, up));
        iris *= 0.50 + 1.25 * smoothstep(-0.65, 0.75, dot(u, -normalize(l2 + 1e-4)));  // light gathers across the iris from the lamp
        const float open = saturate(0.5 + d / (1.5 * px));
        iris = lerp(iris, float3(0.05, 0.022, 0.018) * (0.5 + noise(22u, 9.0 * hit, 9.0 * w, 4)), smoothstep(0.83, 0.90, far));

        // The lids' shade, and the wet line on the lower one.
        const float3 b = at.position;
        const float here = atan2(b.z, -b.y), shutAt = p.lids.z + p.lids.w * b.x;
        const float below = shutAt + margin(b.x, p.lids.x, 0.72, 0.12) - here, above = here - (shutAt - margin(b.x, p.lids.y, 0.80, -0.22));
        const float shade = lerp(0.12, 1.0, smoothstep(0.02, 0.42, below)) * lerp(0.45, 1.0, smoothstep(0.02, 0.18, above));
        const float ridge = (above - 0.040) / 0.009, wet = exp(-ridge * ridge) * smoothstep(0.95, 0.55, abs(b.x));

        const float3 rise = side * across.x + up * across.y;
        const float3 normal = normalize(g + 0.5 * n - 5.0 * open * slope * rise);

        // What it mirrors.
        const float3 way = reflect(-v, n);
        const float fresnel = 0.6 + 6.0 * pow(1.0 - cosi, 4.0);
        const float3 seen = world(p, way, 2.0 * px) * smoothstep(0.03, 0.16, below) * lerp(1.0, 0.55, open);  // it is seen best where it is dark behind
        const float3 back = p.shine * p.shineColor * (1.0 - open) * exp(-14.0 * dot(u + float2(0.05, 0.08), u + float2(0.05, 0.08))) * (0.6 + 0.8 * noise(23u, 14.0 * hit, 14.0 * w, 3));
        const float3 line = wet * smoothstep(0.35, 0.75, noise(21u, float3(b.x * 6.0, 0, p.seed), 6.0 * w, 3)) * p.skyLow * 1.5;
        const float ends = smoothstep(0.955, 0.925, abs(b.x));           // nothing shines out between the lids' corners
        return metalRough(ends * iris * open * shade, 0.0, 0.85).withNormal(normal).emitting(ends * (p.mirror * (fresnel * seen + line) + back));
    }
};

// The skin under the fur, bare and nearly black at the lid's edge.
struct Skin : ISurfaceMaterial {
    struct Params { [Color] float3 color; };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) {
        return metalRough(lerp(float3(0.006, 0.004, 0.0035), p.color, smoothstep(0.03, 0.085, at.uv.y)), 0.0, 1.0);
    }
};

// A hair: dark at its root, its own colour along it, a paler band, and light or dark where it ends. Its colour for each of the
// cats lies in a table, a place there for each hair; the next cat's comes to it `late` after the lids have met.
struct Hair : ISurfaceMaterial {
    struct Params {
        Tex2D coats;           // `across` hairs to a line, `lines` lines to a cat
        float number, late;    // the hair's own
        float across, lines;
        float cat, since;      // which cat it is by now, and how long since the lids met
        float tip, root, band, rough;
        float length;          // short ones are duller, or they would glitter
    };
    static const uint reads = 0;
    static float3 coat(Params p, float cat) {
        const int n = int(p.number + 0.5), wide = int(p.across);
        return p.coats.Load(int3(n % wide, n / wide + int(p.lines) * int(cat + 0.5), 0)).rgb;
    }
    static Material eval(Params p, MaterialPoint at) {
        const float along = saturate(at.own.z);
        const float come = smoothstep(0.0, 0.09, p.since - p.late - 0.05 * along);
        const float3 own = lerp(coat(p, max(p.cat - 1.0, 0.0)), coat(p, p.cat), come);
        float3 c = own * lerp(p.root, 1.0, smoothstep(0.0, 0.62, along));
        c = lerp(c, pow(max(c, 1e-5), 0.62), p.band * smoothstep(0.35, 0.5, along) * smoothstep(0.85, 0.7, along));
        c = lerp(c, sqrt(max(c, 1e-5)), p.tip * smoothstep(0.6, 1.0, along));
        return metalRough(c, 0.0, lerp(0.85, p.rough, smoothstep(0.08, 0.26, p.length)));
    }
};

// The lens is close: what lies away from the eye goes out of focus.
struct Lens : IFrameFilter {
    struct Params { float2 middle; [Range(0, 0.3)] float soft; float near, far; };
    static float4 eval(Params p, FramePoint at, FrameIn frame, uint seed) {
        const float2 off = (at.position - p.middle) * float2(0.86, 1.0);
        const float wide = p.soft * smoothstep(p.near, p.far, length(off)) / at.step;
        if (wide < 0.5) return frame.load(int2(0));
        float4 sum = 0.0;
        float weight = 0.0;
        for (int k = 0; k < 40; ++k) {
            const float r = sqrt((float(k) + 0.5) / 40.0) * wide, a = 2.399963 * float(k);
            const float4 c = frame.load(int2(round(r * float2(cos(a), sin(a)))));
            const float much = 1.0 + 2.0 * saturate(dot(c.rgb, 0.33));
            sum += much * c;
            weight += much;
        }
        return sum / weight;
    }
};
