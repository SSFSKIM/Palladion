import palladion.shader;

// A map worked out from the heights of the land alone: tints by height, light from the upper left, a line every 100 m and
// the sea up to its level, with clouds passing over. It is printed onto the white sheet that the scene draws, so what the
// scene has on the sheet stays as ink does.
struct Relief : IFrameEffect {
    struct Params {
        Field2<float> land;   // metres high, over kilometres
        Field2<float> cover;  // how much of the sky is cloud there, at this moment
        float2 corner;        // the sheet's lower left, in the frame
        float2 sheet;         // its size there
        float perKm;          // the frame's units to a kilometre
        float sea;            // metres
        [Color] float3 shallow, deep, shore, wood, rock, snow;
    };

    static float3 tint(Params p, float h) {
        const float3 low = lerp(p.shore, p.wood, smoothstep(0.0, 250.0, h));
        const float3 high = lerp(p.rock, p.snow, smoothstep(1150.0, 1500.0, h));
        return lerp(low, high, smoothstep(350.0, 1100.0, h));
    }

    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) {
        const float2 inside = min(at.position - p.corner, p.corner + p.sheet - at.position) / at.step;
        const float on = saturate(min(inside.x, inside.y) + 0.5);
        const float2 km = (at.position - p.corner) / p.perKm;
        const float h = p.land.at(km);

        // The slope across the samples on either side, metres to a metre: a grid's cells don't show.
        const float2 s = abs(p.land.step);
        const float2 slope = float2(p.land.at(km + float2(s.x, 0.0)) - p.land.at(km - float2(s.x, 0.0)),
                                    p.land.at(km + float2(0.0, s.y)) - p.land.at(km - float2(0.0, s.y))) / (2000.0 * s);
        const float lit = dot(normalize(float3(-6.0 * slope, 1.0)), normalize(float3(-0.55, 0.55, 0.8)));

        // A line where the height is a whole hundred, as wide everywhere: a pixel is so many metres of height here.
        const float pixel = max(length(slope) * 1000.0 * at.step / p.perKm, 1e-3);
        const float from100 = abs(frac(h / 100.0 + 0.5) - 0.5) * 100.0, from500 = abs(frac(h / 500.0 + 0.5) - 0.5) * 500.0;
        const float width = 0.007 / at.step;
        const float line = 0.35 * saturate(0.5 * width + 0.5 - from100 / pixel) + 0.4 * saturate(width + 0.5 - from500 / pixel);

        const float3 dry = tint(p, h) * (0.35 + 0.75 * saturate(lit)) * (1.0 - line);
        const float depth = p.sea - h;
        const float3 wet = lerp(p.shallow, p.deep, 1.0 - exp(-max(depth, 0.0) / 180.0));
        const float shore = saturate(0.5 + depth / pixel);
        float3 map = lerp(dry, wet, shore);

        // The clouds' shadow falls a little to the lower right of them.
        const float shadow = smoothstep(0.0, 0.6, p.cover.at(km + float2(-1.4, 1.4))), cloud = smoothstep(0.0, 0.7, p.cover.at(km));
        map = lerp(map * (1.0 - 0.4 * shadow), float3(0.94), 0.8 * cloud);
        return float4(lerp(colour.rgb, linear(encoded(map) * encoded(colour.rgb)), on), colour.a);
    }
};
