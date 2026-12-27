import palladion.shader;

// ---------------------------------------------------------------- noise in space, -1 to 1, that fades out below a pixel
float lattice(uint seed, float3 at) {
    const float3 cell = floor(at);
    float3 t = at - cell;
    t = t * t * t * (t * (t * 6.0 - 15.0) + 10.0);
    float sum = 0.0;
    [ForceUnroll] for (uint k = 0u; k < 8u; ++k) {
        const int3 c = int3(int(k & 1u), int(k >> 1 & 1u), int(k >> 2));
        const float3 share = select(c == int3(1), t, 1.0 - t);
        sum += (random(seed, 0u, int3(cell) + c) * 2.0 - 1.0) * share.x * share.y * share.z;
    }
    return sum;
}
float wide(MaterialPoint at) { return max(length(at.positionX), length(at.positionY)); }
float clouds(uint seed, float3 at, float w, int octaves) {
    float sum = 0.0, much = 0.55;
    for (int i = 0; i < octaves && i < 7; ++i) {
        const float seen = saturate(1.6 - 2.2 * w);
        if (seen > 0.0) sum += much * seen * lattice(seed + uint(i), at);
        at = at * 2.03 + 7.1;
        w *= 2.03;
        much *= 0.55;
    }
    return sum;
}
// Small round spots, one in some of the cells of a grid: how far inside the nearest one a place is, 0 to 1.
float spots(uint seed, float3 at, float w, float share, float least, float most) {
    const float3 cell = floor(at);
    float got = 0.0;
    for (int k = 0; k < 27; ++k) {
        const int3 c = int3(cell) + int3(k % 3, (k / 3) % 3, k / 9) - 1;
        if (random(seed, 1u, c) > share) continue;
        const float3 middle = float3(c) + 0.2 + 0.6 * float3(random(seed, 2u, c), random(seed, 3u, c), random(seed, 4u, c));
        const float r = lerp(least, most, random(seed, 5u, c) * random(seed, 6u, c));
        const float soft = max(0.35 * r, w);
        got = max(got, saturate((r - length(at - middle)) / soft + 0.5) * saturate(r / max(w, 1e-5)));
    }
    return got;
}
float3 bent(float3 n, float3 slope, float much) { return normalize(n - much * (slope - dot(slope, n) * n)); }
float3 slopes(uint seed, float3 at, float w, int octaves) {
    const float e = max(0.02, w), here = clouds(seed, at, w, octaves);
    return float3(clouds(seed, at + float3(e, 0, 0), w, octaves) - here, clouds(seed, at + float3(0, e, 0), w, octaves) - here,
                  clouds(seed, at + float3(0, 0, e), w, octaves) - here) / e;
}
float3 between(float3 a, float3 b, float t) { return linear(lerp(encoded(a), encoded(b), saturate(t))); }
float3 ramp4(float3 a, float3 b, float3 c, float3 d, float t) {
    t = saturate(t) * 3.0;
    return t < 1.0 ? between(a, b, t) : t < 2.0 ? between(b, c, t - 1.0) : between(c, d, t - 2.0);
}

// How much of the window the sun is seen through from a place.
float through(float3 at, float3 toSun, float3 way, float3 side, float3 up, float3 middle, float2 pane) {
    const float3 on = at + dot(middle - at, way) / dot(toSun, way) * toSun - middle;
    const float2 in_ = smoothstep(0.35, -0.35, abs(float2(dot(on, side), dot(on, up))) - pane);
    return in_.x * in_.y;
}

// Where the sun does not come through the window its shadow has hairline gaps at the edges of the smaller shadows in it. There a
// surface that the sun would graze is turned a little, until it does not see the sun.
float3 calm(float3 n, float3 toSun, float seen) {
    const float facing = dot(n, toSun);
    if (facing <= 0.0) return n;
    return normalize(n - (1.0 - smoothstep(0.0, 0.25, seen)) * (1.0 - smoothstep(0.12, 0.55, facing)) * facing * 1.02 * toSun);
}

// ---------------------------------------------------------------- the strawberry. color: x seed, y how deep in a pit, z along it
struct Berry : ISurfaceMaterial {
    struct Params { [Color] float3 pale, green, blush, seed, seedOld, under; float old, light; float3 sun, way, side, up, middle; float2 pane; };
    static const uint reads = kReadsColor;
    static Material eval(Params p, MaterialPoint at) {
        const float w = wide(at);
        const float seedness = at.color.x, pit = at.color.y, along = at.color.z;
        const float mottled = clouds(3u, at.own * 7.0, 7.0 * w, 5), streak = clouds(4u, at.own * 26.0, 26.0 * w, 3);
        const float red = smoothstep(0.04, 0.9, along + 0.3 * mottled + 0.05 * streak + 0.2 * dot(normalize(float3(-0.75, -0.6, 0.25)), at.normal));
        float3 c = between(p.green, p.pale, smoothstep(-0.02, 0.33, along + 0.12 * mottled));
        c = between(c, p.blush, 0.86 * red);
        c = between(c, p.blush, (0.16 + 0.3 * red) * pit);
        c *= 1.0 + 0.035 * streak;
        // Light goes into its flesh and comes out a little further on, where the sun no longer reaches.
        const float3 toSun = normalize(p.sun);
        const float seen = through(at.position, toSun, p.way, p.side, p.up, p.middle, p.pane);
        if (seedness > 0.5) return metalRough(between(p.seed, p.seedOld, p.old + 0.8 * mottled), 0.0, 0.38).withNormal(calm(at.normal, toSun, seen));
        const float3 n = calm(bent(at.normal, slopes(11u, at.own * 48.0, 48.0 * w, 3), 0.035), toSun, seen);
        const float facing = dot(at.normal, toSun);
        const float past = saturate((facing + 0.75) / 1.75) - saturate(facing);
        return metalRough(c, 0.0, 0.17 + 0.1 * mottled).withNormal(n).emitting(p.light * seen * past * c * p.under);
    }
};

// ---------------------------------------------------------------- leaves of a calyx and stalks. uv: x across (0..1), or 2 and more on a stalk; y along
struct LeafLook { float3 color, normal; float dried; };
LeafLook leafLook(MaterialPoint at, float3 fresh, float3 light, float3 dry, float old) {
    const float w = wide(at);
    const bool stalk = at.uv.x > 1.5;
    const float across = stalk ? 0.0 : abs(at.uv.x - 0.5) * 2.0;
    const float cloud = clouds(21u, at.own * 7.0, 7.0 * w, 4);
    const float middle = stalk ? 0.0 : 1.0 - smoothstep(0.03, 0.14, across);
    const float veins = stalk ? 0.0 : smoothstep(0.72, 1.0, sin(34.0 * (at.uv.y - 0.3 * across))) * (1.0 - across);
    float3 c = between(fresh, light, 0.25 + 0.5 * cloud + 0.5 * middle + 0.22 * veins);
    LeafLook got;
    got.dried = smoothstep(0.25, 1.05, old * (0.35 + 1.25 * (stalk ? smoothstep(0.2, 1.0, at.uv.y) : at.uv.y) + 0.45 * across * across) + 0.22 * cloud * old);
    c = between(c, between(dry, light, 0.3 * middle), got.dried);
    got.color = c * (1.0 - 0.25 * old * smoothstep(0.8, 1.0, across));
    got.normal = bent(at.normal, slopes(5u, at.own * 26.0, 26.0 * w, 2), stalk ? 0.05 : 0.08 + 0.12 * old);
    return got;
}
struct Leaf : ISurfaceMaterial {
    struct Params { [Color] float3 fresh, light, dry; float old; };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) {
        const LeafLook l = leafLook(at, p.fresh, p.light, p.dry, p.old);
        return metalRough(l.color, 0.0, lerp(0.42, 0.72, l.dried)).withNormal(l.normal);
    }
};
// The strawberry's own, which the sun shines through where the fruit does not stand in its way.
struct Crown : ISurfaceMaterial {
    struct Params { [Color] float3 fresh, dry; [Color] float3 bright; float old, shine; float3 sun, way, side, up, middle; float2 pane; float4 shade[6]; };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) {
        const LeafLook l = leafLook(at, p.fresh, p.bright, p.dry, p.old);
        const float3 toSun = normalize(p.sun);
        const float seen = through(at.position, toSun, p.way, p.side, p.up, p.middle, p.pane);
        float open = at.uv.x > 1.5 ? 0.0 : 1.0;
        for (int i = 0; i < 6; ++i) {
            const float3 m = p.shade[i].xyz - at.position;
            const float b = dot(m, toSun), off = length(m - b * toSun);
            if (b > 0.0) open = min(open, smoothstep(0.92, 1.08, off / p.shade[i].w));
        }
        const float past = saturate(-dot(at.normal, toSun)) * open * seen;
        return metalRough(l.color, 0.0, lerp(0.42, 0.72, l.dried)).withNormal(calm(l.normal, toSun, seen)).emitting(p.shine * past * l.color * float3(1.25, 1.15, 0.35));
    }
};

// ---------------------------------------------------------------- a tomato. color: z how high on it
struct Tomato : ISurfaceMaterial {
    struct Params { [Color] float3 green, turning, orange, red; float ripe; };
    static const uint reads = kReadsColor;
    static Material eval(Params p, MaterialPoint at) {
        const float w = wide(at), high = at.color.z;
        const float cloud = clouds(31u, at.own * 3.0, 3.0 * w, 5);
        const float r = p.ripe * 1.75 - 0.75 * smoothstep(0.1, 1.0, high) + 0.28 * cloud * (1.0 - p.ripe);
        float3 c = ramp4(p.green, p.turning, p.orange, p.red, r);
        c *= 1.0 - 0.25 * smoothstep(0.75, 1.0, high) * (1.0 - p.ripe);
        const float freckle = spots(41u, at.own * 26.0, 26.0 * w, 0.5, 0.05, 0.16);
        c = between(c, between(c, float3(0.9, 0.75, 0.45), 0.5), 0.35 * freckle);
        const float3 n = bent(at.normal, slopes(8u, at.own * 5.0, 5.0 * w, 2), 0.012);
        return metalRough(c, 0.0, 0.17).withNormal(n);
    }
};

// ---------------------------------------------------------------- a banana. color: x along it, y on a ridge, z which
struct Banana : ISurfaceMaterial {
    struct Params { [Color] float3 green, lime, yellow, deep, brown, tip; float ripe, old; };
    static const uint reads = kReadsColor;
    static Material eval(Params p, MaterialPoint at) {
        const float w = wide(at), along = at.color.x, ridge = at.color.y, which = at.color.z;
        const float cloud = clouds(51u, at.own * 2.2, 2.2 * w, 5);
        const float ends = max(1.0 - smoothstep(0.02, 0.34, along), smoothstep(0.78, 0.97, along));
        const float r = saturate(1.7 * p.ripe - 0.62 * ends - 0.25 * which + 0.22 * cloud * (1.0 - p.ripe));
        float3 c = ramp4(p.green, p.lime, p.yellow, p.deep, r);
        c = between(c, c * float3(0.72, 0.66, 0.5), 0.5 * ridge * (0.4 + 0.6 * p.ripe));
        // fibres that run along it
        c *= 1.0 + 0.05 * cloud;
        const float3 off = float3(cloud, clouds(52u, at.own * 6.0, 6.0 * w, 3), clouds(53u, at.own * 6.0, 6.0 * w, 3));
        const float few = saturate(0.5 + 1.6 * clouds(54u, at.own * 1.7, 1.7 * w, 2));
        const float freck = max(spots(61u, at.own * 15.0 + 0.9 * off, 15.0 * w, 0.6 * few + 0.14, 0.05, 0.55), 0.8 * spots(62u, at.own * 37.0 + off, 37.0 * w, 0.55 * few, 0.05, 0.4));
        const float worn = saturate(clouds(66u, at.own * 8.0 + 1.5 * off, 8.0 * w, 5) * 2.4 - 1.5 + 1.15 * ridge);
        c = between(c, p.brown, saturate(p.old * (0.85 * freck + 0.6 * worn)));
        const float dark = max(smoothstep(0.955, 0.985, along + 0.01 * cloud), 1.0 - smoothstep(0.0, 0.05, along + 0.02 * cloud));
        c = between(c, p.tip, dark);
        const float3 n = bent(at.normal, slopes(9u, at.own * 7.0, 7.0 * w, 4), 0.02);
        return metalRough(c, 0.0, lerp(0.36, 0.5, p.ripe)).withNormal(n);
    }
};

// ---------------------------------------------------------------- a pear. color: z how high on it
struct Pear : ISurfaceMaterial {
    struct Params { [Color] float3 green, lime, gold, blush, russet; float ripe; float3 warm; };
    static const uint reads = kReadsColor;
    static Material eval(Params p, MaterialPoint at) {
        const float w = wide(at), high = at.color.z;
        const float cloud = clouds(71u, at.own * 3.0, 3.0 * w, 5);
        const float r = saturate(p.ripe * 1.25 + 0.2 * cloud);
        float3 c = r < 0.5 ? between(p.green, p.lime, 2.0 * r) : between(p.lime, p.gold, 2.0 * r - 1.0);
        c = between(c, p.blush, smoothstep(0.1, 0.95, dot(at.normal, normalize(p.warm)) + 0.35 * cloud) * (0.08 + 0.42 * p.ripe));
        const float dot_ = spots(81u, at.own * 23.0, 23.0 * w, 0.8, 0.06, 0.2);
        c = between(c, p.russet, 0.55 * dot_);
        const float rust = saturate(clouds(77u, at.own * 6.0, 6.0 * w, 5) * 1.6 - 1.05 + 2.3 * smoothstep(0.86, 1.0, high) + 1.6 * (1.0 - smoothstep(0.0, 0.07, high)));
        c = between(c, p.russet, 0.8 * rust);
        const float3 n = bent(at.normal, slopes(9u, at.own * 16.0, 16.0 * w, 4), 0.03);
        return metalRough(c, 0.0, 0.42 + 0.3 * rust).withNormal(n);
    }
};

// ---------------------------------------------------------------- an avocado, pebbled
struct Avocado : ISurfaceMaterial {
    struct Params { [Color] float3 green, light, purple, black; float ripe; float3 sun, way, side, up, middle; float2 pane; };
    static const uint reads = kReadsColor;
    static float bumps(float3 at, float w) {
        const float3 cell = floor(at);
        float near = 9.0;
        for (int k = 0; k < 27; ++k) {
            const int3 c = int3(cell) + int3(k % 3, (k / 3) % 3, k / 9) - 1;
            const float3 m = float3(c) + 0.15 + 0.7 * float3(random(91u, 2u, c), random(91u, 3u, c), random(91u, 4u, c));
            near = min(near, dot(at - m, at - m));
        }
        return saturate(1.0 - 1.4 * near) * saturate(1.5 - 1.5 * w);
    }
    static Material eval(Params p, MaterialPoint at) {
        const float w = wide(at), f = 46.0, e = max(0.05, f * w);
        const float3 q = at.own * f;
        const float here = bumps(q, f * w);
        const float3 slope = float3(bumps(q + float3(e, 0, 0), f * w) - here, bumps(q + float3(0, e, 0), f * w) - here, bumps(q + float3(0, 0, e), f * w) - here) / e;
        const float cloud = clouds(93u, at.own * 3.5, 3.5 * w, 5);
        const float r = saturate(1.3 * p.ripe + 0.4 * cloud * sin(3.14159 * p.ripe));
        float3 c = between(between(p.green, p.light, 0.5 * here * (1.0 - r)), between(p.purple, p.black, 1.6 * r - 0.6), smoothstep(0.0, 0.75, r));
        const float3 toSun = normalize(p.sun);
        return metalRough(c, 0.0, lerp(0.34, 0.45, here)).withNormal(calm(bent(at.normal, slope, 0.22), toSun, through(at.position, toSun, p.way, p.side, p.up, p.middle, p.pane)));
    }
};

// ---------------------------------------------------------------- glazed tiles, each a little out of true
struct Tiles : ISurfaceMaterial {
    struct Params { [Color] float3 glaze, deep, light, grout; float size, gap, soft; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float w = wide(at);
        const float2 q = at.position.xz / float2(p.size, p.size) + float2(0.31, 0.0);
        const float2 cell = floor(q), in_ = q - cell;
        const int3 c = int3(int(cell.x), int(cell.y), 0);
        const float2 edge = min(in_, 1.0 - in_) * p.size;
        const float wob = 0.012 * clouds(17u, at.position * 5.0, 5.0 * w, 3);
        const float d = min(edge.x, edge.y) + wob - p.gap;
        const float tile = saturate(d / max(p.soft, w) + 0.5);
        const float3 slope = slopes(uint(random(5u, 1u, c) * 4096.0), at.position * 1.9, 1.9 * w, 3);
        const float cloud = clouds(uint(random(5u, 2u, c) * 4096.0), at.position * 2.6, 2.6 * w, 4);
        float3 glaze = between(p.deep, p.light, 0.42 + 0.45 * (random(5u, 7u, c) - 0.5) + 0.5 * cloud);
        glaze = between(glaze, p.glaze, 0.45);
        glaze = between(glaze, p.light, 0.5 * (1.0 - smoothstep(0.0, 0.05, d)));      // thin at the rims
        float3 n = at.normal;
        n = normalize(n + 0.07 * float3(random(5u, 3u, c) - 0.5, 0.0, random(5u, 4u, c) - 0.5));
        n = bent(n, slope, 0.035);
        n = normalize(lerp(at.normal, n, tile));
        return metalRough(lerp(p.grout, glaze, tile), 0.0, lerp(0.85, 0.16, tile)).withNormal(n);
    }
};

// ---------------------------------------------------------------- a worktop of oiled boards that run along x
struct Boards : ISurfaceMaterial {
    struct Params { [Color] float3 light, dark, line; float board; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float w = wide(at);
        const float row = floor(at.position.y / p.board);
        const float shift = 5.0 * random(7u, 1u, int3(int(row), 0, 0));
        const float col = floor((at.position.x + shift) / 7.0);
        const int3 c = int3(int(row), int(col), 1);
        const float3 off = 40.0 * float3(random(7u, 2u, c), random(7u, 3u, c), random(7u, 4u, c));
        const float3 q = at.position * float3(0.16, 1.0, 1.0) + off;
        const float bend = clouds(13u, q * 1.1, 1.1 * w, 3);
        const float ring = 6.5 * (q.y + 1.1 * bend);
        const float grain = 0.5 + 0.5 * sin(6.283 * (ring + 0.35 * clouds(14u, q * 5.0, 5.0 * w, 3)));
        const float fibre = clouds(15u, at.position * float3(2.2, 46.0, 46.0) + off, 46.0 * w, 3);
        const float pores = smoothstep(0.25, 0.6, clouds(16u, at.position * float3(5.0, 90.0, 90.0) + off, 90.0 * w, 2));
        float t = 0.35 + 0.22 * grain * saturate(0.6 + 1.2 * clouds(18u, q * 2.0, 2.0 * w, 2)) + 0.2 * fibre + 0.45 * (random(7u, 5u, c) - 0.5);
        float3 col3 = between(p.light, p.dark, t);
        col3 = between(col3, p.line, 0.55 * pores);
        const float2 in_ = float2(frac((at.position.x + shift) / 7.0) * 7.0, frac(at.position.y / p.board) * p.board);
        const float d = min(min(in_.x, 7.0 - in_.x), min(in_.y, p.board - in_.y));
        const float seam = saturate((0.008 - d) / max(w, 0.004) + 0.5) * saturate(0.016 / max(w, 1e-4));
        col3 = between(col3, p.line, 0.85 * seam);
        const float3 n = bent(at.normal, float3(0.0, 1.0, 0.0) * (fibre + 0.8 * pores), 0.05);
        return metalRough(col3, 0.0, 0.34 + 0.18 * t + 0.1 * fibre).withNormal(n);
    }
};

// ---------------------------------------------------------------- the lens: what stands before or behind the strawberry is out of focus.
// A frame's shader is told no depths, so it works them out: the counter and the wall are planes, the fruit are balls in rows, and the
// strawberry's outline in the picture is worked out before, for each moment.
static const uint kBalls = 260u;
struct Lens : IFramePasses {
    struct Params {
        Tex2D eye;        // by moment: place, right, up, forward
        Tex2D outline;    // by moment and angle: how far the strawberry reaches from its middle in the picture
        Tex2D leaves;     // by moment: the corners of its leaves' triangles, in the picture
        float4 balls[kBalls];
        int count, corners, moments;
        float moment;     // which, as a number of rows
        float2 middle;
        float aperture, focus, half, wall, most;
        Sampler smooth;
    };
    static int passes(Params p, int2 extent, float step) { return 3; }

    static float4 row(Tex2D t, int column, float moment, int moments) {
        const int r = clamp(int(floor(moment)), 0, moments - 2);
        return lerp(t.Load(int3(column, r, 0)), t.Load(int3(column, r + 1, 0)), saturate(moment - float(r)));
    }
    static float berry(Params p, float2 at, float step) {
        const float2 d = at - p.middle;
        const float far = length(d);
        if (far > 6.0) return 0.0;
        const float a = (atan2(d.y, d.x) / 6.2831853 + 1.0) * 256.0;
        const int k = int(floor(a));
        const float reach = lerp(row(p.outline, k % 256, p.moment, p.moments).x, row(p.outline, (k + 1) % 256, p.moment, p.moments).x, a - float(k));
        float cover = saturate((reach - far) / step + 0.1);
        if (cover >= 1.0) return 1.0;
        const float4 box = row(p.eye, 4, p.moment, p.moments);
        if (any(at < box.xy) || any(at > box.zw)) return cover;
        float sum = 0.0;
        for (int i = 0; i < 2048 && i + 2 < p.corners; i += 3) {
            const float2 A = row(p.leaves, i, p.moment, p.moments).xy - at, B = row(p.leaves, i + 1, p.moment, p.moments).xy - at, C = row(p.leaves, i + 2, p.moment, p.moments).xy - at;
            if (min(A.x, min(B.x, C.x)) > step || max(A.x, max(B.x, C.x)) < -step || min(A.y, min(B.y, C.y)) > step || max(A.y, max(B.y, C.y)) < -step) continue;
            const float2 e = B - A, f = C - B, g = A - C;
            const float turn = e.x * f.y - e.y * f.x >= 0.0 ? 1.0 : -1.0;
            const float x = turn * (A.x * e.y - A.y * e.x) / max(length(e), 1e-6), y = turn * (B.x * f.y - B.y * f.x) / max(length(f), 1e-6), z = turn * (C.x * g.y - C.y * g.x) / max(length(g), 1e-6);
            sum += saturate(0.8 + min(x, min(y, z)) / step);
        }
        return max(cover, saturate(sum));
    }
    static float depth(Params p, float2 at) {
        const float3 eye = row(p.eye, 0, p.moment, p.moments).xyz, right = row(p.eye, 1, p.moment, p.moments).xyz, up = row(p.eye, 2, p.moment, p.moments).xyz,
                     ahead = row(p.eye, 3, p.moment, p.moments).xyz;
        const float3 way = ahead + (at.x * right + at.y * up) * p.half / 4.0;       // one unit of it is one of depth
        float t = way.y > 1e-4 ? (p.wall - eye.y) / way.y : 60.0;
        if (way.z < -1e-5) t = min(t, -eye.z / way.z);
        const float n = dot(way, way);
        for (uint i = 0u; i < kBalls && int(i) < p.count; ++i) {
            const float3 m = p.balls[i].xyz - eye;
            const float b = dot(m, way), r = p.balls[i].w;
            const float q = b * b - n * (dot(m, m) - r * r);
            if (q > 0.0) t = min(t, (b - sqrt(q)) / n);
        }
        return max(t, 0.2);
    }
    static float blur(Params p, float d) { return clamp(0.5 * p.aperture * (d - p.focus) / d * 4.0 / (p.focus * p.half), -0.45, 0.45); }

    static float4 eval(Params p, FramePoint at, Pass pass, Picture before, Picture frame, uint seed) {
        const int2 here = int2(at.pixel);
        if (pass.first) {
            const float c = berry(p, at.position, at.step);
            return float4(frame.load(here).rgb, c > 0.004 ? -c : 2.0 + blur(p, depth(p, at.position)));
        }
        const float4 own = before.load(here), sharp = frame.load(here);
        const float cover = saturate(-own.a);
        if (cover >= 0.996) return pass.last ? sharp : own;
        const float mine = own.a > 0.5 ? own.a - 2.0 : blur(p, p.focus + 1.5);
        const bool second = pass.last;
        const float most = second ? 0.22 * abs(mine) + 0.6 * at.step : 0.45;
        const int count = second ? 24 : 220;
        const float reach = second ? most : p.most;
        float3 sum = 0.0;
        float weight = 0.0;
        if (own.a > 0.5) { sum = own.rgb; weight = 1.0; }
        const float spin = second ? 0.0 : 6.2831853 * random(3u, 0u, int3(here, 0));
        for (int i = 0; i < 220 && i < count; ++i) {
            const float a = 2.39996 * float(i) + spin, r = reach * sqrt((float(i) + 0.5) / float(count));
            const float4 s = before.load(clamp(here + int2(round(float2(cos(a), sin(a)) * r / at.step)), int2(0), int2(before.extent) - 1));
            if (s.a < 0.5) continue;                                                // the strawberry lends its colour to nobody
            float size = abs(s.a - 2.0);
            if (s.a - 2.0 > mine) size = min(size, 2.0 * abs(mine) + at.step);
            const float bright = dot(s.rgb, float3(0.2126, 0.7152, 0.0722));
            const float w = second ? 1.0 : smoothstep(r - 1.5 * at.step, r + 1.5 * at.step, size) * (1.0 + 5.0 * bright * bright * bright);
            sum += w * s.rgb;
            weight += w;
        }
        const float3 soft = weight > 0.0 ? sum / weight : sharp.rgb;
        if (!second) return float4(soft, own.a);
        return float4(lerp(abs(mine) < 0.6 * at.step && cover == 0.0 ? sharp.rgb : soft, sharp.rgb, cover), sharp.a);
    }
};
