import palladion.shader;

// A hair of a coat until the engine has a light for hair: lit half by its own round and half by the skin it stands on, so that the coat has
// the body's light and shade; darker at its root, where others stand before it. Colours are linear.
struct Hair : ISurfaceMaterial {
    struct Params { float3 root, tip, skin; float rough, own; };
    static const uint reads = 0u;
    static Material eval(Params p, MaterialPoint at) {
        const float t = saturate(at.own.z);
        const float3 c = lerp(p.root * lerp(0.45, 1.0, smoothstep(0.0, 0.55, t)), p.tip, smoothstep(0.5, 1.0, t));
        return metalRough(c, 0.0, p.rough).withNormal(normalize(lerp(p.skin, at.normal, p.own)));
    }
};

// The same hair in the light of lamps that the scene names: what goes round among the hairs falls as on the body, and each hair by itself has a pale line
// of the lamp where it leans rightly, a second one in its own colour, wider and nearer to its root, and lets light through that comes from behind.
// The mesh's u runs along the hair.
struct Fur : IPaintedSurface {
    struct Params { float3 root, tip, skin; float gloss, through; };
    static const uint reads = kReadsUv;
    static const uint lamps = 3;
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        const float t = saturate(at.own.z);
        const float3 c = lerp(p.root * lerp(0.45, 1.0, smoothstep(0.0, 0.55, t)), p.tip, smoothstep(0.5, 1.0, t)), clear = sqrt(max(c, 0.0));
        const float3 T = at.tangent.xyz / max(length(at.tangent.xyz), 1e-6);
        float3 sum = c * (light.around + light.rest);
        [ForceUnroll] for (int k = 0; k < 3; ++k) {
            const ArrivingLamp l = light.lamps[k];
            const float3 both = l.toLamp + at.toEye, h = both / max(length(both), 1e-6);
            const float th = dot(T, h), tl = dot(T, l.toLamp), tv = dot(T, at.toEye);
            const float side = sqrt(saturate(1.0 - tl * tl)), body = dot(p.skin, l.toLamp);
            const float3 over = l.toLamp - T * tl, back = at.toEye - T * tv;
            const float behind = saturate(-dot(over, back) / max(length(over) * length(back), 1e-3));
            const float u = (th - 0.10) / 0.10, v = (th + 0.13) / 0.22, first = exp(-u * u), second = exp(-v * v), b2 = behind * behind;
            const float3 round = c * saturate((body + 0.35) / 1.35) * lerp(1.0, side, 0.5);
            const float open = saturate((body + 0.5) / 0.7);
            sum += l.light * l.arrives.value * (round + open * p.gloss * side * (0.10 * first + 0.45 * clear * second) + p.through * side * clear * b2 * b2 * b2);
        }
        return asLight(sum);
    }
};

// A stand-in for C5's light inside things, for the eye to judge by: by colour, the further light goes in the further round a lamp's light
// reaches, and the less a shadow's edge and a small pit show; and a clear wet skin over it.
struct Juicy : IPaintedSurface {
    struct Params {
        [Color] Tex2D colour; Sampler s;
        float3 far; float rough, shine;
    };
    static const uint reads = kReadsUv;
    static const uint lamps = 3;
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        const float3 c = at.sample(p.colour, p.s).xyz;
        const float rough = p.rough;
        float3 sum = light.around + light.rest, glint = 0.0;
        [ForceUnroll] for (int k = 0; k < 3; ++k) {
            const ArrivingLamp l = light.lamps[k];
            const float open = l.arrives.value, facing = dot(at.normal, l.toLamp);
            const float3 round = saturate((facing + p.far) / (1.0 + p.far));
            sum += l.light * round * lerp(float3(open), float3(1.0), 0.5 * p.far * saturate(0.5 + facing));
            const float3 h = normalize(l.toLamp + at.toEye);
            const float a = max(rough * rough, 0.02), nh = saturate(dot(at.normal, h)), d = nh * nh * (a * a - 1.0) + 1.0;
            const float f = 0.04 + 0.96 * pow(1.0 - saturate(dot(h, at.toEye)), 5.0);
            glint += p.shine * l.light * open * saturate(facing) * (a * a / (3.14159 * d * d)) * f * 0.25 / max(saturate(dot(at.normal, at.toEye)) * 0.6 + 0.4, 0.1) * 3.14159;
        }
        return asLight(c * sum + glint);
    }
};

// A feather or a scale that wears the piece of the skin's picture it lies on, so the pattern stays; its own are the shaft, the barbs and the rim.
struct Leaf : ISurfaceMaterial {
    struct Params {
        [Color] Tex2D colour; Sampler s;
        float2 at0, along, across; float3 skin; float rough, deep, own;
    };
    static const uint reads = 0u;
    static Material eval(Params p, MaterialPoint at) {
        const float t = at.own.z, y = at.own.y;
        MaterialPoint q = at;
        q.uv = p.at0 + p.along * t - p.across * y;
        q.uvX = p.along * at.ownX.z - p.across * at.ownX.y;
        q.uvY = p.along * at.ownY.z - p.across * at.ownY.y;
        float3 c = pow(max(q.sample(p.colour, p.s).xyz, 0.0), p.deep);
        const float seen = resolved(0.05, max(length(at.ownX), length(at.ownY)));
        const float barb = sin(125.0 * (t - 0.8 * abs(y)));
        c *= lerp(1.0, 0.88 + 0.12 * barb, seen) * lerp(0.6, 1.0, smoothstep(0.0, 0.45, t)) * (1.0 - 0.25 * seen * (1.0 - smoothstep(0.0, 0.03, abs(y))));
        return metalRough(c, 0.0, p.rough).withNormal(normalize(lerp(p.skin, at.normal, p.own)));
    }
};

// An eye: a clear wet front, and behind it, where the light through the front bends to, a flat iris of fine rays round an open pupil. Beyond the iris it is dark, as
// under an animal's lids, and the upper lid shades it. `ahead`: which way it looks, in its own space.
struct Eye : ISurfaceMaterial {
    struct Params { float3 iris, ahead; float pupil, broad, slit; };
    static const uint reads = 0u;
    static Material eval(Params p, MaterialPoint at) {
        const float3 n = at.own / max(length(at.own), 1e-6);
        // The way to the eye that looks, in the ball's own space: told by how a step over the pixel is the same step in both.
        const float3 X = at.positionX, Y = at.positionY, N = at.normal;
        const float xx = dot(X, X), xy = dot(X, Y), yy = dot(Y, Y), vx = dot(at.toEye, X), vy = dot(at.toEye, Y), whole = max(xx * yy - xy * xy, 1e-30);
        const float big = sqrt(xx / max(dot(at.ownX, at.ownX), 1e-30));
        const float3 flat = big * (((vx * yy - vy * xy) / whole) * at.ownX + ((vy * xx - vx * xy) / whole) * at.ownY);
        float3 face = cross(at.ownX, at.ownY), Face = cross(X, Y);  // the triangle's own plane, in both spaces: with the smooth normal the pupil's rim would step from triangle to triangle
        face *= sign(dot(face, n)) / max(length(face), 1e-30), Face *= sign(dot(Face, at.toEye)) / max(length(Face), 1e-30);
        const float3 to = normalize(flat + face * max(dot(at.toEye, Face), 0.02));
        const float3 in = refract(-to, n, 1.0 / 1.336);
        const float broad = p.broad, deep = sqrt(1.0 - broad * broad);
        const float3 hit = n + in * min((dot(n, p.ahead) - deep) / max(-dot(in, p.ahead), 0.05), 3.0);
        const float3 off = hit - p.ahead * deep;
        const float3 side = normalize(cross(p.ahead, abs(p.ahead.z) < 0.9 ? float3(0, 0, 1) : float3(1, 0, 0))), up = cross(p.ahead, side);
        const float2 q = float2(dot(off, side), dot(off, up)) / broad;
        const float hole = length(q * float2(1.0 / p.slit, 1.0)), r = length(q), turn = atan2(q.y, q.x + 1e-5), wide = 0.01 + max(length(at.ownX), length(at.ownY)) / max(length(at.own), 1e-6);
        const float rays = 1.0 + (0.35 * sin(43.0 * turn + 2.0 * sin(5.0 * turn)) * sin(29.0 * turn + 3.0 * r) + 0.15 * sin(90.0 * turn)) * resolved(0.07, wide);
        float3 c = p.iris * rays * lerp(1.7, 0.5, smoothstep(p.pupil, 0.95, r)) * lerp(1.0, 1.35, smoothstep(0.0, -0.9, q.y));
        const float web = abs(hills(q * float2(7.0, 5.0) + 3.0).x) + 0.6 * abs(hills(q * 13.0 + 9.0).x);  // fine dark veins, a net in a gecko's iris, hardly seen in a round one
        c *= 1.0 - (1.0 - p.slit) * 0.7 * (1.0 - smoothstep(0.02, 0.22, web)) * resolved(0.05, wide);
        c = lerp(float3(0.0012), c, smoothstep(p.pupil - wide / p.slit, p.pupil + wide / p.slit, hole));
        c = lerp(c, 0.10 * p.iris, smoothstep(0.88, 1.02, r));
        c *= 1.0 - 0.7 * smoothstep(0.25, 0.75, N.z);
        return metalRough(max(c, 0.0), 0.0, 0.05);
    }
};

/// Smooth hills and hollows about 1 wide: how high, -1 to 1, and the slope both ways.
float3 hills(float2 p) {
    const float2 c = floor(p), f = p - c, t = f * f * f * (f * (f * 6.0 - 15.0) + 10.0), d = 30.0 * f * f * (f * (f - 2.0) + 1.0);
    float4 h;
    [ForceUnroll] for (int k = 0; k < 4; ++k) {
        uint2 q = uint2(int2(c) + int2(k & 1, k >> 1));
        q = q * 1664525u + 1013904223u, q.x += q.y * 1664525u, q.y += q.x * 1664525u, q ^= q >> 16u, q.x += q.y * 1664525u;
        h[k] = float((q.x ^ q.x >> 16u) & 0xffffu) / 32767.5 - 1.0;
    }
    const float a = lerp(h.x, h.y, t.x), b = lerp(h.z, h.w, t.x);
    return float3(lerp(a, b, t.y), d.x * lerp(h.y - h.x, h.w - h.z, t.y), d.y * (b - a));
}

// The ground of a close shot, as a lens draws it: fine felt or stone, out of focus before and behind the thing. From this high no horizon is in the picture: the ground fills
// it and grows dim towards its top. `focus`: how far from the eye it is sharp; `tall`: the eye's distance over the height that the picture covers there;
// `soft`: the lens's opening; `keeps`: how far before and behind that all is sharp; `open`: a picture `across` wide of how much of the room each place sees past the thing; `grain`: how wide its finest grain is; `room`: the light that the room throws on it everywhere.
struct Ground : IPaintedSurface {
    struct Params {
        [Color] Tex2D blots; Tex2D open; Sampler s;
        float3 colour, room; float2 way; float focus, tall, soft, keeps, across, grain;
    };
    static const uint reads = 0u;
    static const uint lamps = 3;
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        const float2x2 turn = float2x2(p.way.x, p.way.y, -p.way.y, p.way.x);  // it stands square to the camera
        const float2 q = mul(turn, at.position.xy), qx = mul(turn, at.positionX.xy), qy = mul(turn, at.positionY.xy);
        const float blur = p.soft * max(abs(at.frame * p.tall - p.focus) - p.keeps, 0.0) / max(p.focus, 1e-3);  // sharp as far as the thing reaches
        const float lx = max(length(qx), 1e-6), ly = max(length(qy), 1e-6);
        MaterialPoint w = at;
        w.uv = 1.0 - abs(1.0 - 2.0 * frac(q / 5.0));  // blots and wear, from any picture, laid mirrored beside itself
        w.uvX = qx * (0.4 * sqrt(1.0 + (0.05 + blur) * (0.05 + blur) / (lx * lx)));
        w.uvY = qy * (0.4 * sqrt(1.0 + (0.05 + blur) * (0.05 + blur) / (ly * ly)));
        const float blot = dot(w.sample(p.blots, p.s).xyz, float3(0.21, 0.72, 0.07));
        // Its own grain, hills and hollows of three sizes, each only while a pixel and the lens still tell them apart; they take the lamps' light from the side.
        const float wide = max(max(lx, ly), blur);
        float2 slope = 0.0;
        float spots = 0.0;
        [ForceUnroll] for (int g = 0; g < 3; ++g) {
            const float size = p.grain * (g == 0 ? 1.0 : g == 1 ? 3.1 : 11.0);
            const float3 hill = hills(at.position.xy / size + 17.0 * g);
            const float told = resolved(1.5 * size, wide);
            slope += hill.yz * told * (g == 0 ? 0.08 : g == 1 ? 0.05 : 0.03), spots += hill.x * told * (g == 0 ? 0.09 : 0.05);
        }
        const float3 rough = normalize(at.normal - float3(slope, 0.0));
        w.uv = 0.5 + at.position.xy / p.across, w.uvX = at.positionX.xy / p.across, w.uvY = at.positionY.xy / p.across;
        const float2 off = abs(w.uv - 0.5);
        const float sky = lerp(1.0, w.sample(p.open, p.s).x, 1.0 - smoothstep(0.42, 0.49, max(off.x, off.y)));  // how much of the room's light the thing lets by
        const float3 c = p.colour * (0.8 + 2.5 * blot) * (1.0 + spots);
        float3 sum = c * (light.around + light.rest) * sky;
        [ForceUnroll] for (int k = 0; k < 3; ++k) {
            const ArrivingLamp l = light.lamps[k];
            sum += l.light * l.arrives.value * saturate(dot(rough, l.toLamp)) * c;
        }
        const float far = saturate(p.focus / max(at.frame * p.tall, 1e-3));  // 1 at the thing, less towards the picture's top
        return asLight(sum * smoothstep(0.0, 0.7, far) + c * p.room * sky * (0.35 + 0.8 * far * far));
    }
};
