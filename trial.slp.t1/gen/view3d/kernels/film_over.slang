// A film (see_through.slang) over a sample's four words, and those of a sample from under one. No film hides much.
#pragma once
uint4 filmOver(uint4 words, float4 film) {
    if (film.a == 0.0) return words;
    const float through = 1.0 - film.a;
    const float4 o = float4(unpackHalf2(words.x), unpackHalf2(words.y)) * through;
    const float2 last = unpackHalf2(words.w);
    const float3 l = float3(unpackHalf2(words.z), last.x) * through + film.rgb;
    const float c = last.y > 0.0 ? through * last.y + (o.a + film.a) * lightLuminance(film.rgb) : 0.0;  // endSample's
    return uint4(packHalf2(o.r, o.g), packHalf2(o.b, o.a + film.a), packHalf2(l.r, l.g), packHalf2(l.b, c));
}
uint4 fromUnder(uint4 words, float4 film) {
    if (film.a == 0.0) return words;
    const float by = 1.0 / max(1.0 - film.a, 1.0 / 64.0);
    const float4 ow = float4(unpackHalf2(words.x), unpackHalf2(words.y));
    const float2 last = unpackHalf2(words.w);
    const float3 o = ow.rgb * by, l = max(float3(unpackHalf2(words.z), last.x) - film.rgb, 0.0) * by;
    const float c = last.y > 0.0 ? max(last.y - ow.a * lightLuminance(film.rgb), 0.0) * by : 0.0;
    return uint4(packHalf2(o.r, o.g), packHalf2(o.b, saturate((ow.a - film.a) * by)), packHalf2(l.r, l.g), packHalf2(l.b, c));
}
