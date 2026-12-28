// P.Weathered (three_d/weathered.py): a surface that has been used. Its mesh says four numbers at each point: how far it stands out
// there as an edge, how far it lies in a hollow, how open it is to what is all round, and how thick what gathers there is. Noise
// finer than the mesh breaks them up, so that nothing ends where another thing of its kind does.
import palladion.shader;
// advice: off

struct Look {
    [Color] float3 tint;      // what the colour goes over into, in patches
    [Color] float3 under;     // what comes out where the skin is worn through
    [Color] float3 rim;       // the border round that: primer, rust that creeps under paint
    [Color] float3 grime;     // what gathers in the hollows and runs down
    [Color] float3 dust_color;      // what falls on what faces up
    [Color] float3 growth_color;    // what grows or eats in patches: rust, patina, lichen
    float patchy;             // how much of the tint
    float metal, rough;       // the skin's own
    float underMetal, underRough;
    float growthRough;
    float wear, dirt, dust, growth;  // how much of each, 0 to 1
    float size;               // metres: the largest of the patches
    float relief;             // metres: how uneven the skin is
    float thick;              // metres: how thick a skin the wear goes through
    float3 grain;             // how many times as often along each of its axes
    float scratched;          // 0 to 1: fine lines in the skin
    float polished;           // 1: hands and cloths make it darker and smoother where they pass, and nothing comes off
    float fibre, years;       // metres of wood: how far apart its fibres and its rings lie; 0: it is none
    float3 way, side;         // along the grain, and across it in the broad side: the patterns' own axes, x and y
    float3 pith;              // a place on the middle of the trunk it was cut from, in those
    uint draw;
}

struct Weathered : ISurfaceMaterial {
    typealias Params = Look;
    static const uint reads = kReadsColor;

    // Wood: rings about the pith, darker towards the end of each year, and fibres with their pores along it. x: how dark, y: how rough.
    static float2 cutOfWood(Look p, MaterialPoint at) {
        const float3 way = float3(1.0, 0.0, 0.0), across = float3(0.0, 1.0, 1.0);
        const float along = at.own.x - p.pith.x, wide = 1.0 / p.years;
        const float3 leans = float3(0.0, 0.021, 0.026) * along;  // a trunk is no cylinder, and a saw doesn't follow it: arches
        const float3 off = (at.own - p.pith) * across + leans;
        const float bends = 9.0 * (at.noise(wide * (across * 0.045 + way * 0.006), 3, 0.0, p.draw + 10u) - 0.5);
        const float r = length(off) * wide + bends, year = frac(r);
        const float own = 0.55 + 0.9 * at.noise(float3(0.0, 0.0, 0.0), 1, float3(floor(r) * 0.731, 0.5, 0.5), p.draw + 11u);
        const float late = smoothstep(0.25, 0.90, year) * (1.0 - smoothstep(0.93, 1.0, year)) * own;
        const float rings = lerp(late, 0.36, smoothstep(0.25, 0.8, at.pixel * wide));
        const float3 often = (across + way / 45.0) / p.fibre;
        const float fine = at.noise(often, 3, 0.0, p.draw + 12u) - 0.5, pores = smoothstep(0.16, 0.34, at.noise(often * 0.8, 2, 0.0, p.draw + 13u) - 0.5);
        return float2(0.42 * rings + 0.36 * fine + 0.30 * pores * (1.0 - rings), 0.16 * fine + 0.22 * pores - 0.08 * rings);
    }

    // How far the skin is worn through, about 0 where it begins to be.
    static float bared(Look p, MaterialPoint at, float3 shift) {
        const float3 often = p.grain / p.size;
        const float large = at.noise(often, 3, shift * often, p.draw + 1u) - 0.5, fine = at.noise(often * 9.0, 5, shift * often * 9.0, p.draw + 2u) - 0.5;
        const float edge = at.color.r;
        // An edge goes first, and where it is touched most; then patches of the flat.
        return 1.15 * edge + 0.9 * large * (0.5 + edge) + 0.75 * fine - lerp(1.55, 0.12, pow(p.wear, 0.65));
    }

    // As the point lies along the pattern's axes.
    static float3 laid(Look p, float3 v) { return float3(dot(v, p.way), dot(v, p.side), dot(v, cross(p.way, p.side))); }

    static Material eval(Look p, MaterialPoint seen) {
        MaterialPoint at = seen;
        at.own = laid(p, seen.own), at.ownX = laid(p, seen.ownX), at.ownY = laid(p, seen.ownY);
        const float3 often = p.grain / p.size;
        const float edge = at.color.r, hollow = at.color.g, open = at.color.b;
        const float a = at.noise(often, 4, 0.0, p.draw + 3u), b = at.noise(often * 3.3, 5, 0.0, p.draw + 4u), c = at.noise(often * 21.0, 4, 0.0, p.draw + 5u);

        // The skin: never one colour, nor one gloss.
        float3 color = lerp(at.base, p.tint, p.patchy * smoothstep(0.32, 0.72, 0.6 * a + 0.4 * b));
        color *= 1.0 + 0.16 * (b - 0.5) + 0.10 * (c - 0.5);
        float metal = p.metal, rough = p.rough + 0.22 * (b - 0.5) + 0.16 * (a - 0.5);
        const float2 wood = p.fibre > 0.0 ? cutOfWood(p, at) : float2(0.0);
        color *= exp(-1.3 * wood.x * float3(0.80, 1.0, 1.18)), rough += wood.y;  // what is dark in wood is redder too

        // Fine lines, all ways, where hands and tools go: they show in the gloss.
        if (p.scratched > 0.0) {
            const float one = at.noise(often * float3(2.0, 130.0, 60.0), 2, 0.0, p.draw + 6u), two = at.noise(often * float3(110.0, 3.0, 75.0), 2, 0.0, p.draw + 7u);
            const float line = smoothstep(0.70, 0.84, max(one, two)) * smoothstep(0.35, 0.7, a + 0.4 * edge);
            rough += 0.28 * p.scratched * line;
            color *= 1.0 + 0.25 * p.scratched * line;
        }

        // Patches that grow, away from where things rub, and more where it stays wet.
        const float far = 0.60 * a + 0.40 * b + 0.18 * (c - 0.5) + 0.22 * hollow + 0.14 * (1.0 - open) - 0.25 * edge;
        const float there = p.growth > 0.0 ? smoothstep(0.0, 0.13, far - lerp(0.92, 0.30, p.growth)) : 0.0;
        // It comes as a dull film, long before it is thick, and is not one colour then.
        const float film = p.growth > 0.0 ? 0.42 * smoothstep(-0.30, 0.05, far - lerp(0.92, 0.30, p.growth)) : 0.0;
        color = lerp(color, 0.5 * (color + p.growth_color), film), rough = lerp(rough, p.growthRough, film), metal *= 1.0 - 0.6 * film;
        color = lerp(color, p.growth_color * (0.60 + 0.45 * c + 0.35 * b), there);
        rough = lerp(rough, p.growthRough + 0.1 * (c - 0.5), there), metal *= 1.0 - there;

        // Worn through.
        SpreadNormal bent = at.uneven(often * 7.0, p.relief, 5, 0.0, p.draw + 8u);
        if (p.wear > 0.0 && p.polished > 0.0) {
            const float touched = saturate(1.6 * p.wear * smoothstep(0.35, 0.95, edge) * (0.35 + 1.3 * a) + 0.5 * p.wear * smoothstep(0.55, 0.8, a) * open);
            color = lerp(color, p.under * exp(-0.8 * wood.x), 0.8 * touched), rough = lerp(rough, p.underRough + 0.5 * wood.y, touched);
        } else if (p.wear > 0.0) {
            const float bare = bared(p, at, 0.0), soft = 0.045;
            const float gone = smoothstep(-soft, soft, bare), border = smoothstep(-0.16, -0.02, bare) * (1.0 - gone);
            color = lerp(color, p.rim * (0.75 + 0.5 * c), 0.75 * border);
            color = lerp(color, p.under * (0.86 + 0.28 * b) * exp(-1.1 * wood.x), gone);
            metal = lerp(metal, p.underMetal, gone), rough = lerp(rough + 0.15 * border, p.underRough + 0.25 * (c - 0.5), gone);
            if (p.thick > 0.0 && bare > -0.2 && bare < 0.2) {  // the step down from the skin to what is under it
                const float right = smoothstep(-soft, soft, bared(p, at, at.ownX)), down = smoothstep(-soft, soft, bared(p, at, at.ownY));
                const SpreadNormal step = at.raised(Amount(-p.thick * gone, -p.thick * float2(right - gone, down - gone)));
                bent.direction = normalize(normalize(bent.direction) + normalize(step.direction) - at.normal);
            }
        }

        // Dirt: in the hollows, where little comes by, and in streaks below what sticks out.
        if (p.dirt > 0.0) {
            const float3 along = float3(6.0, 6.0, 0.55) / p.size;
            const float streak = seen.noise(along, 4, 0.0, p.draw + 9u), upright = 1.0 - abs(at.normal.z);
            const float held = 1.1 * hollow + 0.9 * (1.0 - open) + 0.55 * upright * smoothstep(0.45, 0.8, streak) + 0.5 * (b - 0.5) - 0.8 * edge;
            const float much = saturate(1.25 * p.dirt * smoothstep(0.10, 0.95, held));
            color = lerp(color, p.grime * (0.8 + 0.4 * c), much);
            rough = lerp(rough, 0.92, much), metal *= 1.0 - 0.9 * much;
        }
        if (p.dust > 0.0) {
            const float lies = smoothstep(0.35, 0.95, at.normal.z * (at.front ? 1.0 : -1.0)) * open * (1.0 - 0.7 * edge);
            const float much = saturate(p.dust * lies * (0.45 + 1.1 * b));
            color = lerp(color, p.dust_color, 0.85 * much);
            rough = lerp(rough, 0.95, much), metal *= 1.0 - much;
        }
        return metalRough(color, saturate(metal), clamp(rough, 0.06, 1.0)).withNormal(bent).occluded(lerp(1.0, open, 0.8));
    }
};
