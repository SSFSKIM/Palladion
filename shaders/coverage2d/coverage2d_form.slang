// N5: the paint that a form gives under its lights (paint_layout.h FORM_*): the same bits as coverage2d's form_read.cpp, in
// its order. `coverage2d_paint.slang` includes it, after the other paints.
#pragma once

struct Bump {  // a height, its slope and what that gains along x and y
    float h;
    float2 g;
    float3 c;  // along x twice, x and y, y twice
};

struct FormReader {
    uint* w;
    uint4* places;
    float4 frame;  // what a place in the pictures' frame gains along the form's x, then y

    // A piece's four fours of words.
    Bump capsule(float4 a_, float4 by, float4 more, float4 rounds, float2 p) {
        const float2 e = by.xy, along_ = more.xy;
        const float dz = by.z, dr = by.w, f = more.z;
        const float2 from_ = p - a_.xy;
        const float raw = from_.x * along_.x + from_.y * along_.y, t = clamp(raw, 0.0f, 1.0f);
        const float2 d = from_ - t * e;
        const float dd = d.x * d.x + d.y * d.y;
        const bool inside = raw > 0.0f && raw < 1.0f;
        const float3 k = inside ? float3(1.0f - e.x * along_.x, -(e.x * along_.y), 1.0f - e.y * along_.y) : float3(1.0f, 0.0f, 1.0f);
        const float round_ = rounds.x, per = rounds.y, past = raw - 1.0f;
        const float a = clamp((raw + round_) * per, 0.0f, 1.0f), b = clamp((past + round_) * per, 0.0f, 1.0f);
        const float s = (round_ * (a * a) + max(raw - round_, 0.0f)) - (round_ * (b * b) + max(past - round_, 0.0f)), s1 = a - b;
        const float s2 = (a > 0.0f && a < 1.0f ? per : 0.0f) - (b > 0.0f && b < 1.0f ? per : 0.0f);
        const float z = a_.z + s * dz, r = a_.w + s * dr, r1 = dr * s1, z1 = dz * s1;
        float along, away, bend;
        float2 u;
        Bump o;
        const bool dome = FORM_STEEP_OUT * dd <= FORM_STEEP_IN * (r * r);
        const float q2 = dome ? r * r - dd : dd, root = inverseRoot(q2 + asfloat(0x21800000u));  // 2^-60
        if (dome) {
            o.h = z + f * (q2 * root);
            along = r * root;
            away = f * root;
            bend = -(away * (root * root));
            u = (r * r1) * along_ - d;
        } else {
            o.h = z + f * (FORM_STEEP_AT * r - FORM_STEEP * (q2 * root));
            along = FORM_STEEP_AT;
            away = (FORM_STEEP * f) * root;
            bend = away * (root * root);
            u = d;
        }
        const float g = z1 + (f * along) * r1;
        const float on = s2 * (dz + (f * along) * dr) + (bend < 0.0f ? away * (r1 * r1) : 0.0f);
        o.g = g * along_ - away * d;
        o.c = ((on * along_.xxy) * along_.xyy - away * k) + (bend * u.xxy) * u.xyy;
        return o;
    }

    Bump picture(uint place, float2 span, float2 p) {
        uint4* at_ = places + place;
        const uint4 from_ = at_[0];
        const float4 turn = asfloat(at_[PICTURE_TURN / 4]);
        const uint packed = at_[PICTURE_SIZE / 4][PICTURE_SIZE % 4];
        const uint2 size = uint2(packed & 0xFFFFu, packed >> 16);
        const float2 to = (turn.xy * p.x + turn.zw * p.y) + asfloat(from_.zw);
        const float2 in_ = clamp(to, float2(0.0f), float2(size - 2u)), whole = min(floor(in_), float2(size - 3u));
        const float2 held = float2(in_.x == to.x ? 1.0f : 0.0f, in_.y == to.y ? 1.0f : 0.0f);  // level outside of it
        const float a = in_.x - whole.x, b = in_.y - whole.y, e = 1.0f - a, f = 1.0f - b;
        const float p0 = 0.5f * (e * e), p2 = 0.5f * (a * a), p1 = (1.0f - p0) - p2, q0 = 0.5f * (f * f), q2 = 0.5f * (b * b);
        const float3 m0 = float3(q0, (1.0f - q0) - q2, q2), m1 = float3(-f, f - b, b);
        uint* cells = addressOf(from_.xy);
        uint word = uint(whole.y) * size.x + uint(whole.x);
        float h = 0.0f, u = 0.0f, v = 0.0f, uu = 0.0f, uv = 0.0f, vv = 0.0f;
        [ForceUnroll] for (uint m = 0u; m < 3u; ++m) {
            const float c0 = cellsOf(cells[word]).x, c1 = cellsOf(cells[word + 1u]).x, c2 = cellsOf(cells[word + 2u]).x;
            const float along = (p0 * c0 + p1 * c1) + p2 * c2, by = (a * c2 - e * c0) + (e - a) * c1, bend = (c0 - 2.0f * c1) + c2;
            h = h + m0[m] * along;
            u = u + m0[m] * by;
            v = v + m1[m] * along;
            uu = uu + m0[m] * bend;
            uv = uv + m1[m] * by;
            vv = vv + (m == 1u ? -2.0f : 1.0f) * along;
            word += size.x;
        }
        const float2 x = (turn.xy * frame.x + turn.zw * frame.y) * held, y = (turn.xy * frame.z + turn.zw * frame.w) * held;
        const float ax = uu * x.x + uv * x.y, bx = uv * x.x + vv * x.y, ay = uu * y.x + uv * y.y, by_ = uv * y.x + vv * y.y;
        Bump o;
        o.h = span.x + span.y * h;
        o.g = span.y * float2(u * x.x + v * x.y, u * y.x + v * y.y);
        o.c = span.y * float3(ax * x.x + bx * x.y, ay * x.x + by_ * x.y, ay * y.x + by_ * y.y);
        return o;
    }

    Bump at(uint2 cell, float2 p, float2 framed) {
        const float melt = asfloat(w[FORM_MELT]), per = asfloat(w[FORM_MELT_PER]);
        uint* names = w + (w[FORM_LIST] + cell.x);
        uint4* pieces = (uint4*)(w + w[FORM_PIECES]);
        Bump g = { -1.0e30f, float2(0.0f), float3(0.0f) };
        [loop] for (uint k = 0u; k < cell.y; ++k) {
            uint4* q = pieces + (PIECE_WORDS / 4u) * names[k];
            const uint4 first = q[0], more = q[PIECE_ALONG / 4];
            const uint shape = more[PIECE_SHAPE % 4];
            if (shape == PIECE_IS_SWELL) {
                const float r = asfloat(q[PIECE_ROUND / 4][PIECE_SWELL_PER % 4]), high = asfloat(first.z);
                const float2 d = p - asfloat(first.xy);
                const float left = 1.0f - (d.x * d.x + d.y * d.y) * r;
                if (left > 0.0f) {
                    const float one = ((6.0f * high) * r) * (left * left), two = ((24.0f * high) * (r * r)) * left;
                    g.h = g.h + high * ((left * left) * left);
                    g.g = g.g - one * d;
                    g.c = g.c + ((two * d.xxy) * d.xyy - float3(one, 0.0f, one));
                }
                continue;
            }
            Bump v;
            if (shape == PIECE_IS_CAPSULE) v = capsule(asfloat(first), asfloat(q[PIECE_BY / 4]), asfloat(more), asfloat(q[PIECE_ROUND / 4]), p);
            else v = picture(first.x, asfloat(first.zw), framed);
            const float over_ = v.h - g.h;
            if (over_ <= -melt) continue;
            if (over_ >= melt) {
                g = v;
                continue;
            }
            const float share = 0.5f + over_ * per, less = melt - abs(over_);
            const float2 s = v.g - g.g;
            g.h = max(g.h, v.h) + (0.5f * per) * (less * less);
            g.c = (g.c + share * (v.c - g.c)) + (per * s.xxy) * s.xyy;
            g.g = g.g + share * (v.g - g.g);
        }
        if (g.h < -1.0e29f) g = { 0.0f, float2(0.0f), float3(0.0f) };
        return g;
    }
};

// Linear light of an encoded sRGB value and back, both in [0, 1] (reads.h light_of, code_of).
float lightOf(float v) {
    const float high = ((((asfloat(0x3D74DF40u) * v - asfloat(0x3E76F7C9u)) * v + asfloat(0x3F1C8473u)) * v + asfloat(0x3F09F27Du)) * v + asfloat(0x3CF70692u)) * v +
                       asfloat(0x3A84746Eu);
    return v <= asfloat(0x3D25AEE6u) ? v * asfloat(0x3D9E8391u) : high;
}
float codeOf(float v) {
    if (v <= asfloat(0x3B4D2E1Cu)) return v * asfloat(0x414EB852u);
    const float r = inverseRoot(inverseRoot(v));
    return min((((asfloat(0x3DA69051u) * r - asfloat(0x3EABC6DAu)) * r + asfloat(0x3F8FB408u)) * r + asfloat(0x3E48D7D9u)) * r - asfloat(0x3D84530Eu), 1.0f);
}
// The colour under a form's lights, of which each makes its own (reads.h Surface).
struct Surface {
    float3 b;
    float s;
    float alpha;
    float3 times(float4 by) {
        const float3 v = clamp(by.xyz * (b + by.w * s), float3(0.0f), float3(1.0f));
        return float3(codeOf(v.x), codeOf(v.y), codeOf(v.z));
    }
};
Surface surfaceOf(uint4 c) {
    const float unit = asfloat(0x33800000u), alpha = float(c.w) * unit;  // 2^-24
    const float per = c.w != 0u ? inverse(alpha) * unit : 0.0f;
    const float3 b = float3(lightOf(min(float(c.x) * per, 1.0f)), lightOf(min(float(c.y) * per, 1.0f)), lightOf(min(float(c.z) * per, 1.0f)));
    const float y = min((asfloat(0x40881062u) * b.x + asfloat(0x4164DD2Fu) * b.y) + asfloat(0x3FB8D4FEu) * b.z, 1.0f);
    const Surface s = { b, y * y, alpha };
    return s;
}

// `under`: the colour that the paint under the lights has there, with FORM_UNDER.
uint4 formAt(uint* table, uint4* places, Row row, PixelPlace place, uint4 under) {
    const RestPlace p = { place.at.at, place.bent };
    uint* w = table + row.at();
    const float4 turn = asfloat(((uint4*)w)[FORM_TURN / 4]), back = asfloat(((uint4*)w)[FORM_BACK / 4]);
    const float2 start = asfloat(((uint4*)w)[FORM_FROM / 4].xy), out_ = place.on.at;
    const float2 at = (turn.xy * out_.x + turn.zw * out_.y) + start;
    const float2 fx = p.turn.xy * back.x + p.turn.zw * back.y, fy = p.turn.xy * back.z + p.turn.zw * back.w;
    FormReader reader;
    reader.w = w;
    reader.places = places;
    reader.frame = float4(fx, fy);
    const uint4 corner = ((uint4*)w)[FORM_CORNER / 4];
    const int2 in_ = clamp((int2(floor(out_)) - int2(corner.xy)) >> int(w[FORM_SHIFT]), int2(0), int2(corner.zw) - 1);
    const uint2 cell = *(uint2*)(w + (FORM_HEADER + 2u * (uint(in_.y) * corner.z + uint(in_.x))));
    const Bump own = reader.at(cell, at, p.at);
    const float per = inverseRoot((own.g.x * own.g.x + own.g.y * own.g.y) + 1.0f);
    const float3 n0 = float3(-(own.g * per), per);
    float3 n = n0;
    float grain = 0.0f, kept = 1.0f;
    const uint strokes = w[FORM_STROKES];
    if (strokes != 0u) {
        const uint4 s = imageOn(places + (strokes - 1u), float4(1.0f), place);
        const float3 part = float3(s.xyz >> 4) * asfloat(0x35800000u);  // 2^-20
        const float2 red = part.xy - asfloat(0x3F008081u);  // 128 / 255
        grain = part.z - 0.5f;
        const float4 way = asfloat(((uint4*)w)[FORM_WAY / 4]);
        const float2 g = way.xy * red.x + way.zw * red.y;
        // Back through the net to the output's pixels.
        const float det = p.turn.x * p.turn.w - p.turn.y * p.turn.z, size = abs(det);
        if (size > asfloat(0x35800000u)) {
            const float one_ = inverse(size), by = det < 0.0f ? -one_ : one_, far_ = asfloat(w[FORM_FAR]);
            const float2 moved = clamp(float2(g.x * p.turn.w - g.y * p.turn.z, g.y * p.turn.x - g.x * p.turn.y) * by, float2(-far_), float2(far_));
            const Bump other = reader.at(cell, at + (turn.xy * moved.x + turn.zw * moved.y), p.at + g);
            const float share = asfloat(w[FORM_SHARE]), one = inverseRoot((other.g.x * other.g.x + other.g.y * other.g.y) + 1.0f) * share;
            kept = 1.0f - share;
            n = float3(kept * n0.xy - other.g * one, kept * n0.z + one);
        }
    }
    // What the own normal gains along the form's axes, less its part along itself.
    const float2 self = ((own.g.x * own.c.xy + own.g.y * own.c.yz) * per) * per;
    float4 sum = asfloat(((uint4*)w)[FORM_BASE / 4]);
    Surface surface = { float3(0.0f), 0.0f, 0.0f };
    if (w[FORM_UNDER] != 0u) {
        surface = surfaceOf(under);
        sum = float4(surface.times(asfloat(((uint4*)w)[FORM_SHADE / 4])) * surface.alpha, surface.alpha);
    }
    uint4* lights = (uint4*)(w + w[FORM_LIGHTS]);
    const uint count = w[FORM_COUNT];
    [loop] for (uint k = 0u; k < count; ++k) {
        uint4* l = lights + (LIGHT_WORDS / 4u) * k;
        const float4 lamp = asfloat(l[0]), edge_ = asfloat(l[LIGHT_SOFTNESS / 4]);
        const uint4 third = l[LIGHT_REACH_PER / 4], fourth = l[LIGHT_PER / 4];
        const uint what = fourth[LIGHT_WHAT % 4];
        float3 v = lamp.xyz;
        float fall = 1.0f, near = 0.0f;
        if ((what & LIGHT_FAR) == 0u) {
            v = v - float3(at, own.h);
            const float square = ((v.x * v.x + v.y * v.y) + v.z * v.z) + asfloat(0x21800000u);
            near = inverseRoot(square);
            v = v * near;
            fall = inverse(1.0f + square * asfloat(third[LIGHT_REACH_PER % 4]));
        }
        float share = clamp(edge_[LIGHT_GAIN % 4] * fall - edge_[LIGHT_CUT % 4], 0.0f, 1.0f);
        const float rim = asfloat(third[LIGHT_RIM_PER % 4]);
        if (rim != 0.0f) share = share * clamp(((1.0f - n.z) - asfloat(third[LIGHT_RIM % 4])) * rim, 0.0f, 1.0f);
        if (!(share > 0.0f)) continue;
        const float q = (n.x * v.x + n.y * v.y) + n.z * v.z, q0 = (n0.x * v.x + n0.y * v.y) + n0.z * v.z;
        const float2 g = q * (near * (v.xy + own.g * v.z)) - kept * (per * (own.c.xy * v.x + own.c.yz * v.y) + self * q0);
        float2 s = float2(turn.x * g.x + turn.y * g.y, turn.z * g.x + turn.w * g.y);
        if (LEANS(place)) s = float2(place.on.turn.x * s.x + place.on.turn.y * s.y, place.on.turn.z * s.x + place.on.turn.w * s.y);
        const float slope = lengthOf(s);
        const float by = inverse(max(max(edge_[LIGHT_SOFTNESS % 4], 0.0f), max(slope * asfloat(0x3A800000u), asfloat(0x35800000u))));
        const EdgeEnds ends = { asfloat(fourth[LIGHT_PER % 4]), asfloat(fourth[LIGHT_START % 4]), asfloat(fourth[LIGHT_PLAIN % 4]) };
        float4 one = edgeColour(List(table + third[LIGHT_LIST % 4], what >> 8), ends, clamp((lamp[LIGHT_AT % 4] - q) * by, -1048576.0f, 1048576.0f),
                                      slope * by, edge_[LIGHT_GRAIN % 4] * grain);
        // On the paint under it: as far as what it lies on covers, whose alpha stays.
        if ((what & LIGHT_ON_BASE) != 0u) one.xyz = surface.times(asfloat(l[LIGHT_FACTOR / 4])) * (one.w * sum.w);
        const float much = share * kWhole, less = (what & LIGHT_ADD) != 0u ? 1.0f : 1.0f - much * one.w;
        sum.xyz = much * one.xyz + less * sum.xyz;
        if ((what & (LIGHT_ADD | LIGHT_ON_BASE)) == 0u) sum.w = much * one.w + less * sum.w;
    }
    const float alpha = (row.what() & PAINT_OPAQUE) != 0u ? 1.0f : clamp(sum.w, 0.0f, 1.0f);
    return fixed4Of(float4(clamp(sum.xyz, float3(0.0f), float3(alpha)), alpha) * asfloat(row.color));
}
