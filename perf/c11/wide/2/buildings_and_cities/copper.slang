import palladion.shader;
import palladion.space;

// The statue's copper: green outside, brown within, bright where it is cut. The vertices say which (red: 0 outside, 1 inside,
// one half the rim) and how deep a place lies in the folds (green); uv is the angle round her and the height, below 0 where
// a part has no seams.
struct Copper : ISurfaceMaterial {
    struct Params {
        float4 rows[16];                       // x: how far the seams of a row are shifted
        float row, first, wide;                // how high a sheet is, where the first row begins, how many degrees one is wide
        [Color] float3 pale, green, deep, stain, brown, umber, bright;
        [Range(0, 1)] float worn;
        float2 within;                         // how metallic and how rough the inside is
    };
    static const uint reads = kReadsUv | kReadsColor;

    static Material eval(Params p, MaterialPoint at) {
        const float3 said = encoded(at.color.rgb);
        const float side = said.r, fold = said.g;
        const bool sheet = at.uv.x >= 0.0;
        const float turn = (at.uv.x - 0.5) * 6.2831853, z = at.uv.y * 50.0;
        const float3 q = sheet ? float3(4.8 * sin(turn), -4.8 * cos(turn), z) : at.own;
        const float px = max(length(at.ownX), length(at.ownY));

        const float cloud = noise(7u, 0.45 * q, 0.45 * px, 5);
        const float rain = noise(11u, float3(2.6 * q.xy, 0.16 * q.z), 2.6 * px, 4);
        const float fine = noise(13u, 5.0 * q, 5.0 * px, 3);

        if (side > 0.75) {
            float3 c = lerp(p.umber, p.brown, smoothstep(0.3, 0.7, 0.6 * cloud + 0.4 * rain));
            // Where the bars were riveted on it is darker.
            const float up = (z - p.first) / p.row * 2.0, round_ = turn * 57.29578 / 10.0;
            const float d = min((0.5 - abs(frac(up) - 0.5)) * 0.5 * p.row, (0.5 - abs(frac(round_) - 0.5)) * 0.838);
            c *= 1.0 - 0.45 * saturate(0.5 + (0.05 - d) / max(px, 0.01)) * min(1.0, 0.1 / px);
            return metalRough(c * (0.85 + 0.3 * fine), p.within.x, p.within.y + 0.12 * (rain - 0.5));
        }
        if (side > 0.25) return metalRough(p.bright, 0.4, 0.55);

        float3 c = lerp(p.green, p.pale, smoothstep(0.35, 0.68, 0.55 * cloud + 0.45 * rain));
        c = lerp(c, p.pale, 0.35 * smoothstep(0.55, 0.8, fold));
        c = lerp(c, p.deep, 0.85 * smoothstep(0.52, 0.18, fold));
        c = lerp(c, p.stain, p.worn * smoothstep(0.56, 0.72, rain) * smoothstep(0.75, 0.4, fold));
        c *= 0.86 + 0.28 * fine;
        if (sheet) {
            const float up = (z - p.first) / p.row;
            const int row = clamp(int(floor(up)), 0, 15);
            const float round_ = (at.uv.x - 0.5) * 360.0 / p.wide - p.rows[row].x;
            const float dz = (0.5 - abs(frac(up) - 0.5)) * p.row;
            const float ds = (0.5 - abs(frac(round_) - 0.5)) * p.wide * 0.0838;
            const float d = min(dz, ds);
            const float line = saturate(0.5 + (0.03 - d) / max(px, 0.01)) * min(1.0, 0.05 / px);
            const float own = random(3u, 0, int3(row, int(floor(round_)), 1));
            c *= 0.90 + 0.20 * own;
            c = lerp(c, p.deep * 0.5, 0.75 * line);
        }
        return metalRough(c, 0.0, 0.68);
    }
};

// The pedestal's granite, in courses.
struct Granite : ISurfaceMaterial {
    struct Params { [Color] float3 stone, dark; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float px = max(length(ddx3(at)), length(ddy3(at)));
        const float along = abs(at.normal.x) > abs(at.normal.y) ? at.position.y : at.position.x;
        const float up = at.position.z / 1.15;
        const float side = along / 2.4 + 0.5 * frac(floor(up) * 0.5) * 2.0;
        const float d = min((0.5 - abs(frac(up) - 0.5)) * 1.15, (0.5 - abs(frac(side) - 0.5)) * 2.4);
        const float line = saturate(0.5 + (0.03 - d) / max(px, 0.01)) * min(1.0, 0.06 / px);
        const float own = random(9u, 0, int3(int(floor(up)), int(floor(side)), 0));
        const float grain = noise(21u, 1.3 * at.position, 1.3 * px, 5);
        const float3 c = lerp(p.dark, p.stone, 0.35 + 0.4 * own + 0.5 * (grain - 0.3));
        return metalRough(lerp(c, 0.3 * p.dark, abs(at.normal.z) > 0.5 ? 0.0 : 0.7 * line), 0.0, 0.85);
    }
    static float3 ddx3(MaterialPoint at) { return at.positionX; }
    static float3 ddy3(MaterialPoint at) { return at.positionY; }
};

// The torch's flame: leaf gold, and a fire when it is lit, white at its heart and red at its edges.
struct Flame : ISurfaceMaterial {
    struct Params { [Color] float3 gold, heart, edge; float lit; float2 middle; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float up = saturate((at.own.z - 41.75) / 4.4);
        const float round_ = atan2(at.own.x - p.middle.x, -(at.own.y - p.middle.y));
        const float lick = 0.5 + 0.5 * sin(6.0 * round_ + 9.0 * up + 2.0 * sin(5.0 * up));
        const float far = length(at.own.xy - p.middle);
        const float heat = saturate(1.15 - 0.75 * up - 0.55 * lick + 0.25 * (1.2 - far));
        const float3 fire = lerp(p.edge, p.heart, smoothstep(0.15, 0.95, heat));
        return metalRough(p.gold * (1.0 - 0.85 * saturate(p.lit)), 1.0 - 0.6 * saturate(p.lit), 0.32).emitting(fire * p.lit * (0.45 + 1.2 * heat));
    }
};

float bar(float d, float half_, float px) { return saturate(0.5 + (half_ - d) / px) * min(1.0, 2.0 * half_ / px); }

// A tower far away at dusk: the air before it has the evening's colour, and some of its windows are lit.
struct Tower : ISurfaceMaterial {
    struct Params { [Color] float3 air, lamp, cold; float thick, lit; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const bool roof = abs(at.normal.z) > 0.5;
        const float along = abs(at.normal.x) > abs(at.normal.y) ? at.position.y : at.position.x;
        const float2 cell = float2(along / 6.5, at.position.z / 6.0);
        const int3 id = int3(int2(floor(cell)), int(floor(at.position.x * 0.004)));
        const float2 off = abs(frac(cell) - 0.5);
        const float px = max(length(at.positionX), 0.01);          // a window is about a pixel, so it is as much of one as it covers
        const float on = step(0.66, random(5u, 0, id)) * bar(6.5 * off.x, 1.9, px) * bar(6.0 * off.y, 1.2, px) * (0.35 + 0.9 * random(8u, 0, id));
        const float3 c = lerp(p.lamp, p.cold, step(0.8, random(6u, 1, id)));
        const float low = (1.0 + 0.5 * exp(-(at.position.z + 47.0) / 45.0)) * lerp(0.75, 1.6, saturate((length(at.position.xy) - 2400.0) / 1200.0));
        return metalRough(float3(0.02), 0.0, 0.9).emitting(p.air * p.thick * low + (roof ? 0.0 : 1.0) * c * p.lit * on);
    }
};
