// Where a copy stands at a moment that two of its places tell, as cpp's scene::Between has a thing: its origin goes straight on, it
// turns evenly about that, and grows by as much in equal times. One rule for what rays meet (rays/scene.slang) and for the places
// that they start from (copied.slang), which must agree to a few of a float's last bits, or a thing would shade itself.
#pragma once
struct Stand { float3 x, y, z, at; };  // the columns of a matrix

float3 besideSide(Stand p, uint k) { return k == 0 ? cross(p.y, p.z) : k == 1 ? cross(p.z, p.x) : cross(p.x, p.y); }
float3 columnOf(Stand p, uint k) { return k == 0 ? p.x : k == 1 ? p.y : p.z; }
float3 goneRound(float3 v, float3 axis, float sine, float cosine) { return v * cosine + cross(axis, v) * sine + axis * (dot(axis, v) * (1.0 - cosine)); }

// `a` is the earlier and `b` the later, since of two that lie half a turn apart nothing else tells which way it goes. `s`: 0 at `a`,
// 1 at `b`, and past either as it went between them. A thing without thickness turns too; of one that is a line or a point at an end
// the corners go straight. One that would be turned inside out on the way keeps the shape that it has at the nearer.
Stand standBetween(Stand a, Stand b, float s) {
    Stand o = a;
    if (s > .5) o = b;
    o.at = a.at + (b.at - a.at) * s;
    // An upright frame in each that turns as it does: across its widest side, and along one column of that.
    uint k = 0;
    float widest = 0.0;
    [ForceUnroll] for (uint i = 0; i < 3; ++i) {
        const float3 n = besideSide(a, i);
        if (dot(n, n) > widest) widest = dot(n, n), k = i;
    }
    const float3 up = besideSide(b, k);
    float3 axis = float3(0.0, 0.0, 1.0);
    float sine = 0.0, cosine = 1.0;
    if (widest > 1e-36 && dot(up, up) > 1e-36) {
        const uint along = k == 2 ? 0 : k + 1;
        float3 from[3], to[3];
        from[0] = normalize(columnOf(a, along)), from[2] = normalize(besideSide(a, k)), from[1] = cross(from[2], from[0]);
        to[0] = normalize(columnOf(b, along)), to[2] = normalize(up), to[1] = cross(to[2], to[0]);
        const float3 twice = cross(from[0], to[0]) + cross(from[1], to[1]) + cross(from[2], to[2]);  // the axis, times two sines
        sine = length(twice) / 2.0, cosine = (dot(from[0], to[0]) + dot(from[1], to[1]) + dot(from[2], to[2]) - 1.0) / 2.0;
        if (cosine > -.9) {
            if (sine > 1e-7) axis = twice / (2.0 * sine);
        } else {  // near half a turn the sines say little: the longest column of what the turn keeps
            const float3 keeps = from[0] * to[0] + from[1] * to[1] + from[2] * to[2];
            const uint j = keeps.x >= max(keeps.y, keeps.z) ? 0 : keeps.y >= keeps.z ? 1 : 2;
            axis = (to[0] * from[0][j] + from[0] * to[0][j] + to[1] * from[1][j] + from[1] * to[1][j] + to[2] * from[2][j] + from[2] * to[2][j]) / 2.0;
            axis[j] -= cosine;
            axis = normalize(dot(axis, twice) < 0.0 ? -axis : axis);
        }
        const float all = length(float2(sine, cosine));  // of a float's last bits, one
        sine /= all, cosine /= all;
    }
    const float angle = atan2(sine, cosine) * s, much = sin(angle), rest = cos(angle);
    const float3 x = goneRound(a.x + (goneRound(b.x, axis, -sine, cosine) - a.x) * s, axis, much, rest);
    const float3 y = goneRound(a.y + (goneRound(b.y, axis, -sine, cosine) - a.y) * s, axis, much, rest);
    const float3 z = goneRound(a.z + (goneRound(b.z, axis, -sine, cosine) - a.z) * s, axis, much, rest);
    if (dot(cross(x, y), z) * dot(cross(a.x, a.y), a.z) >= 0.0) o.x = x, o.y = y, o.z = z;
    return o;
}
