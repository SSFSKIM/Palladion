// Where a table's row stands, from engine.rows' matrices, between the moments that it is known at.
//
// The rows are known at n steps (rows.h's Layout::steps) that each stand in the middle of their share of the shutter: at the time f of
// it, from 0 to 1, a row is `f n - 1/2` steps past the first. In the middle of a shutter of two steps it is half way.
#pragma once
struct Stands { float3 x, y, z, at; };  // a matrix by columns
// `matrices`: of the step, engine.rows' words from Layout::matrices_of(step) on.
Stands standsAt(float* matrices, uint row) {
    float4* r = (float4*)(matrices + 12 * row);
    const float4 a = r[0], b = r[1], c = r[2];
    Stands s;
    s.x = float3(a.x, b.x, c.x), s.y = float3(a.y, b.y, c.y), s.z = float3(a.z, b.z, c.z), s.at = float3(a.w, b.w, c.w);
    return s;
}
// A row that comes round again (falls through the floor and begins at the top, by `mod`) is at one place and then at another, and at none
// in between: of three steps evenly apart 1 where it leaps after the first, 2 after the second, 0 where it goes. A leap is four times as far as
// it goes from the other step to the next, and more than twice its `size`, the longest way across it.
uint leapsAfter(float3 a, float3 b, float3 c, float size) {
    const float x = distance(a, b), y = distance(b, c), least = 2.0 * size;
    return x > max(4.0 * y, least) ? 1u : y > max(4.0 * x, least) ? 2u : 0u;
}
// Between two of its places, or beyond them: it goes straight on, and turns evenly.
Stands between(Stands a, Stands b, float f) {
    Stands o;
    o.at = lerp(a.at, b.at, f), o.x = lerp(a.x, b.x, f), o.y = lerp(a.y, b.y, f), o.z = lerp(a.z, b.z, f);
    // The turn from the one to the other, r, times how much it grows, s.
    const float3 u = cross(a.y, a.z), v = cross(a.z, a.x), w = cross(a.x, a.y);
    const float volume = dot(a.x, u);
    const float large = length(a.x) * length(a.y) * length(a.z);
    if (!(abs(volume) > 1e-6 * large)) return o;
    float3 r[3];  // rows
    [ForceUnroll] for (uint k = 0; k < 3; ++k) r[k] = (u * b.x[k] + v * b.y[k] + w * b.z[k]) / volume;
    const float grown = dot(r[0], cross(r[1], r[2]));
    if (!(grown > 1e-6)) return o;
    const float s = pow(grown, 1.0 / 3.0);
    [ForceUnroll] for (uint k = 0; k < 3; ++k) r[k] /= s;
    if (abs(dot(r[0], r[1])) + abs(dot(r[1], r[2])) + abs(dot(r[2], r[0])) > 1e-2 || abs(dot(r[0], r[0]) - 1) + abs(dot(r[1], r[1]) - 1) > 1e-2) return o;  // it is no turn
    const float3 axis = 0.5 * float3(r[2].y - r[1].z, r[0].z - r[2].x, r[1].x - r[0].y);
    const float sine = length(axis), cosine = 0.5 * (r[0].x + r[1].y + r[2].z - 1);
    if (sine < 1e-3) return o;  // straight is then within a millionth of its size
    const float angle = atan2(sine, cosine) * f, si = sin(angle), co = cos(angle), by = pow(s, f);
    const float3 n = axis / sine;
    o.x = by * (a.x * co + cross(n, a.x) * si + n * (dot(n, a.x) * (1 - co)));
    o.y = by * (a.y * co + cross(n, a.y) * si + n * (dot(n, a.y) * (1 - co)));
    o.z = by * (a.z * co + cross(n, a.z) * si + n * (dot(n, a.z) * (1 - co)));
    return o;
}
