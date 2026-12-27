// N5: the paint that a form gives under its lights (paint_layout.h FORM_*): the same bits as coverage2d's form_read.cpp, in
// its order. `coverage2d_paint.slang` includes it, after the other paints.
#pragma once
#include "../../cpp/render/coverage2d/src/ground.h"

struct Bump {  // a height, its slope and what that gains along x and y
    float h;
    float2 g;
    float3 c;  // along x twice, x and y, y twice
};

// How much of a light what stands before a place takes, one thing after another.
struct Behind {
    float left, all_, whole;
    float3 through;  // what the colours of glass leave of it, encoded
    [mutating] void take(float takes, float alpha) {
        left = left * (1.0f - takes);
        all_ = all_ + takes;
        whole = whole + takes * alpha;
    }
    float2 shade() {
        const float taken = 1.0f - left;
        return float2(taken, max(all_ > 0.0f ? whole * inverse(all_) : 1.0f, taken));
    }
};
// By what takes every lamp, and by what takes this one alone; of each how much of the light, and how much of it is there.
struct Shades {
    float2 every, alone;
    float3 through;  // of what comes past the latter
};
// How the border of a shadow is torn along the strokes (0 of `per`: not at all).
struct Tear {
    float torn, per, grain, pixel, mixed, blue;
    float takes(float2 of) {
        if (per == 0.0f) return of.x;
        const float t = min(of.x * inverse(of.y), 1.0f) - 0.5f, room = 1.0f - (4.0f * t) * t, rough = (torn * grain) * room;
        const float per_wide = max(min(per, inverse(lengthOf(float2(pixel * room, rough * mixed)) + asfloat(0x35800000u))), 1.0f);
        return of.y * clamp((t + rough * blue) * per_wide + 0.5f, 0.0f, 1.0f);
    }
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

    // What the ball that is the share `s` of the axis on takes (shadow's). `lamp`: how far the line goes, how long it is, and how
    // much of it lies across the plane.
    float ball(float s, float4 from_, float4 by, float3 u, float3 of, float2 line, float3 lamp, float per, float spread) {
        const float r = from_.w + s * by.w, t = clamp(line.x + s * line.y, 0.0f, lamp.x);
        const float3 d = t * u - (of + s * by.xyz);
        const float dd = (d.x * d.x + d.y * d.y) + d.z * d.z;
        const float3 l = u - (of + s * by.xyz);
        const float rr = r * r, free = lamp.x > 1.0f ? 1.0f : clamp((((l.x * l.x + l.y * l.y) + l.z * l.z) - rr) * inverse(8.0f * rr + asfloat(0x21800000u)), 0.0f, 1.0f);
        const float in_ = rr - dd, back = in_ > 0.0f ? in_ * inverseRoot(in_ + asfloat(0x21800000u)) : 0.0f, way = t * lamp.y, wide = per * inverse(1.0f + (way * lamp.z) * spread);
        const float share = (clamp((r - dd * inverseRoot(dd + asfloat(0x21800000u))) * wide + 0.5f, 0.0f, 1.0f) * clamp((2.0f * r) * wide, 0.0f, 1.0f)) * clamp(way * per, 0.0f, 1.0f);
        return (share * free) * clamp(asfloat(w[FORM_CAST + 1]) - ((way - back) * lamp.z) * asfloat(w[FORM_CAST + 2]), 0.0f, 1.0f);
    }

<<<<<<< HEAD
    // How much of a light from `lamp`, or along that where it is `far`, what stands before the place takes (package.fbs FormPaint).
    // `there`: how much of that is there. `hard`: formAt's.
    float shadow(uint2 cell, float3 p, float3 lamp, bool far, float hard, out float there) {
        const float softness_per = asfloat(w[FORM_CAST]) * hard;
||||||| merged common ancestors
    // How much of a light from `lamp`, or along that where it is `far`, what stands before the place takes (package.fbs FormPaint).
    // `there`: how much of that is there.
    float shadow(uint2 cell, float3 p, float3 lamp, bool far, out float there) {
=======
    float4 sheetSample(uint4* place, float2 at, bool colour) {
        const float2 first = floor(at);
        const uint size = place[PICTURE_SIZE / 4][PICTURE_SIZE % 4];
        const Cells cells = Cells(place[0].xy, size & 0xFFFFu, colour);
        const uint2 from_cell = uint2(clamp(first, float2(0.0f), float2(float((size & 0xFFFFu) - 3u), float((size >> 16) - 3u))));
        const Weights weights = Weights(at - first, float3(0.0f));
        float4 has = float4(0.0f);
        [branch] if (colour) has = clamp(cells.colourMean(from_cell, weights) * kWhole, float4(0.0f), float4(1.0f));
        else has.w = clamp(cells.alphaMean(from_cell, weights) * kWhole, 0.0f, 1.0f);
        return has;
    }

    float4 sheetColour(SheetRead read, uint level, bool colour) {
        uint4* q = (uint4*)(w + level);
        const float4 m = asfloat(q[0]);
        uint4* pic = places + q[1].w;
        const float2 at = (m.xy * read.x + m.zw * read.y) + asfloat(q[1].xy);
        const float2 ds = m.xy * read.dx + m.zw * read.dy;
        float4 sum = float4(0.0f);
        [loop] for (int k = 0; k < read.taps; ++k) {
            const float by = float(k) - 0.5f * float(read.taps - 1);
            sum += sheetSample(pic, at + by * ds, colour);
        }
        return read.taps == 1 ? sum : sum * inverse(float(read.taps));
    }

    void sheet(uint4* c, GroundPoint p, float3 v, bool far, inout Behind to) {
        const uint4 more = c[FLAT_ALPHA / 4];
        const uint which = more[FLAT_PICTURE % 4];
        const bool colour = (which & FLAT_COLOUR) != 0u;
        const uint s = c[0].x;
        float4* m = (float4*)(w + s);
        const float4 edge = m[4];
        const SheetRead read = onSheet(p, v, far, (which & FLAT_OVER_ALL) != 0u, m[0], m[1], m[2], m[3], edge, asfloat(((uint4*)w)[FORM_TURN / 4]));
        const float a = asfloat(more[FLAT_ALPHA % 4]) * edge.x;
        const bool back = more[FLAT_INVERSE % 4] != 0u;
        if (read.taps <= 0) {
            if (read.taps < 0 && back) to.take(a, a);
            return;
        }
        uint level = s + FORM_SHEET_WORDS;
        const uint end = level + (c[0].y - 1u) * LEVEL_WORDS;
        [loop] while (level < end) {
            if (read.blur < asfloat(w[level + LEVEL_WORDS + LEVEL_WIDTH])) break;
            level += LEVEL_WORDS;
        }
        const float low = asfloat(w[level + LEVEL_WIDTH]);
        const uint levels = level < end && read.blur > low ? 2u : 1u;
        float4 has = float4(0.0f);
        [loop] for (uint k = 0u; k < levels; ++k) {
            const float4 next = sheetColour(read, level + k * LEVEL_WORDS, colour);
            if (k == 0u) has = next;
            else {
                const float mix = min(1.0f, (read.blur - low) * inverse(asfloat(w[level + LEVEL_WORDS + LEVEL_WIDTH]) - low));
                has += mix * (next - has);
            }
        }
        if (colour && !back) {
            to.through *= 1.0f - a * (has.w - edge.w * min(has.xyz, float3(has.w)));
            return;
        }
        to.take(a * (back ? 1.0f - has.w : has.w), a);
        if (colour && has.w > 0.0f) {
            const float with = a * has.w, share = with * inverse(((1.0f - a) + with) + asfloat(0x21800000u)), per = inverse(has.w);
            to.through *= 1.0f - share * (1.0f - min(has.xyz * per, float3(1.0f)));
        }
    }

    // One flat thing that shades it from the way `v`, `across` long along the form. `whole`: 1 where neither the reach nor how near it is
    // makes it less.
    void flat(uint k, float whole, float3 p, float3 v, float across, bool far, inout Behind to) {
        uint4* c = (uint4*)(w + w[FORM_FLATS]) + (FLAT_WORDS / 4u) * k;
        const float4 turn = asfloat(c[0]), from_ = asfloat(c[FLAT_FROM / 4]);
        const uint4 more = c[FLAT_ALPHA / 4];
        const uint which = more[FLAT_PICTURE % 4];
        const float over_it = from_[FLAT_HIGH % 4] - from_[FLAT_STANDS % 4] * p.z, high = (which & FLAT_OVER_ALL) != 0u ? max(over_it, asfloat(0x35800000u)) : over_it;  // over the place; 2^-20
        const float per_far = asfloat(more[FLAT_FAR % 4]), back = asfloat(more[FLAT_INVERSE % 4]);
        const bool through = v.z > high * asfloat(0x39800000u) || per_far > 0.0f;  // 2^-12; else the way there never comes to it
        if (!(high > 0.0f && (through || back > 0.0f))) return;
        const float up = max(v.z, 0.0f) * inverse(high), side = across * per_far;
        const float t = inverseRoot((up * up + side * side) + asfloat(0x21800000u));  // 2^-60
        const float2 onto = p.xy + t * v.xy, at = (turn.xy * onto.x + turn.zw * onto.y) + from_.xy;
        const float free = far ? 1.0f : clamp(2.0f - 2.0f * t, 0.0f, 1.0f);  // less where the lamp comes down to it
        const bool colour = (which & FLAT_COLOUR) != 0u;
        const float4 has = sheetSample(places + (which & FLAT_AT), at, colour);
        const float shows = has.w;
        const float seen = back + (1.0f - 2.0f * back) * (through ? shows : 0.0f), alpha = asfloat(more[FLAT_ALPHA % 4]);
        const float over = max(min(high * asfloat(w[FORM_CAST]), 1.0f), whole);  // from nothing where it touches the place
        const float reaches = max(clamp(asfloat(w[FORM_CAST + 1]) - (t * across) * asfloat(w[FORM_CAST + 2]), 0.0f, 1.0f), max(back, whole));
        to.take(alpha * (((seen * free) * over) * reaches), alpha);
        if (colour && through && shows > 0.0f) {  // of all that comes, the share that its colours are in
            const float there = alpha * free, with = there * shows, share = with * inverse(((1.0f - there) + with) + asfloat(0x21800000u)), per_shows = inverse(shows);
            to.through = to.through * (1.0f - share * (1.0f - min(has.xyz * per_shows, float3(1.0f))));
        }
    }

    // How much of a light from `lamp`, or along that where it is `far`, what stands before the place takes: what takes every lamp, and
    // the `own.y` flat things from `own.x` on that take this one alone (package.fbs FormPaint, FormCaster).
    Shades shadow(uint2 cell, GroundPoint seen, float3 lamp, bool far, uint2 own) {
        const float3 p = seen.p;
>>>>>>> d7780de4f5bce207f539a3547509991009eb2beb
        const float end = far ? 1.0e30f : 1.0f;
        const float3 v = far ? lamp : lamp - p;
        const float across = lengthOf(v.xy);
        uint* names = w + (w[FORM_CAST_LIST] + cell.x);
        uint4* all = (uint4*)(w + w[FORM_CASTERS]);
        Behind behind = { 1.0f, 0.0f, 0.0f, float3(1.0f) }, alone = { 1.0f, 0.0f, 0.0f, float3(1.0f) };
        [loop] for (uint k = 0u; k < cell.y; ++k) {
            uint4* c = all + (CAST_WORDS / 4u) * names[k];
            const float4 turn = asfloat(c[0]), from_ = asfloat(c[CAST_FROM / 4]), by = asfloat(c[CAST_BY / 4]), rest = asfloat(c[CAST_PER / 4]);
            const float high = rest[CAST_HIGH % 4], spread = rest[CAST_SPREAD % 4] * hard;
            const float3 u = float3(turn.xy * v.x + turn.zw * v.y, v.z * high);
            const float3 of = float3(from_.xy - (turn.xy * p.x + turn.zw * p.y), from_.z - p.z * high);
            const float square = ((u.x * u.x + u.y * u.y) + u.z * u.z) + asfloat(0x21800000u), root = inverseRoot(square), one = root * root;
            const float along_ = ((of.x * u.x + of.y * u.y) + of.z * u.z) * one, bent = (by.x * u.x + by.y * u.y) + by.z * u.z;
            const float2 line = float2(along_, bent * one);
            const float3 to = float3(end, square * root, across * root);
            float much = ball(0.0f, from_, by, u, of, line, to, softness_per, spread);
            const float per = rest[CAST_PER % 4];
            if (per != 0.0f) {
                const float with = bent * per, level = max(1.0f - (with * with) * one, asfloat(0x39800000u));  // its lean to the lamp's line, never quite along it
                const float s = clamp(((with * along_ - ((of.x * by.x + of.y * by.y) + of.z * by.z) * per) * per) * inverse(level), 0.0f, 1.0f);
                much = max(max(much, ball(1.0f, from_, by, u, of, line, to, softness_per, spread)), ball(s, from_, by, u, of, line, to, softness_per, spread));
            }
            behind.take(rest[CAST_ALPHA % 4] * much, rest[CAST_ALPHA % 4]);
        }
        const uint flats = w[FORM_FLAT_COUNT];
        [loop] for (uint j = 0u; j < flats + own.y; ++j) {
            const uint k = j < flats ? j : own.x + (j - flats);
            uint4* c = (uint4*)(w + w[FORM_FLATS]) + (FLAT_WORDS / 4u) * k;
            const uint which = c[FLAT_ALPHA / 4][FLAT_PICTURE % 4];
            const bool joined = j < flats || (which & FLAT_SHADOW) != 0u;
            Behind to = behind;
            if (!joined) to = alone;
            [branch] if ((which & FLAT_SHEET) != 0u) sheet(c, seen, v, far, to);
            else flat(k, j < flats ? 0.0f : 1.0f, p, v, across, far, to);
            if (joined) behind = to;
            else alone = to;
        }
        const Shades out_ = { behind.shade(), alone.shade(), alone.through };
        return out_;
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
<<<<<<< HEAD
uint4 formAt(uint* table, uint4* places, Row row, PixelPlace place, uint4 under) {
    const RestPlace p = { place.at.at, place.bent };
||||||| merged common ancestors
uint4 formAt(uint* table, uint4* places, Row row, uint2 pixel, RestPlace p, uint4 under) {
=======
uint4 formAt<let DIRECT : uint>(uint* table, uint4* places, Row row, uint2 pixel, RestPlace p, uint4 under) {
>>>>>>> d7780de4f5bce207f539a3547509991009eb2beb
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
    const uint in_cells = 2u * (uint(in_.y) * corner.z + uint(in_.x));
    const uint2 cell = *(uint2*)(w + (FORM_HEADER + in_cells));
    const uint plane = w[FORM_PLANE];
    Bump own = {0.0f, float2(0.0f), float3(0.0f)};
    GroundPoint here;
    [branch] if (plane != 0u) {
        float4* q = (float4*)(w + plane);
        here = onGround(q[0], q[1], at.x, at.y);
    } else {
        own = reader.at(cell, at, p.at);
        here.p = float3(at, own.h);
        here.dx = float3(1.0f, 0.0f, own.g.x);
        here.dy = float3(0.0f, 1.0f, own.g.y);
    }
    const float per = inverseRoot((own.g.x * own.g.x + own.g.y * own.g.y) + 1.0f);
    const float3 n0 = plane != 0u ? ((float4*)(w + plane))[0].xyz : float3(-(own.g * per), per);
    const uint strokes = DIRECT == FORM_SIMPLE ? 0u : w[FORM_STROKES];
    const float torn = asfloat(w[FORM_TORN]), torn_per = DIRECT == FORM_SIMPLE ? 0.0f : asfloat(w[FORM_TORN_PER]);
    // Back through the net to the output's pixels.
    const float det = p.turn.x * p.turn.w - p.turn.y * p.turn.z, size = abs(det);
    // On a plane a pixel of the output covers so much of the drawing's frame, and so much of that of the strokes' picture. A shadow's
    // edge, of which `edge_pixel` lies in the pixel, is no narrower than that: `hard` is its softness as form.cpp has it over that which
    // it needs there.
    float covers = 1.0f, spans = size, hard = 1.0f, edge_pixel = asfloat(w[FORM_CAST_PIXEL]);
    if (LEANS(place)) {
        const float4 on = place.on.turn, all_ = place.at.turn;
        covers = abs(on.x * on.w - on.y * on.z);
        spans = max(abs(all_.x * all_.w - all_.y * all_.z), asfloat(0x35800000u));
        edge_pixel = edge_pixel * (covers * inverseRoot(covers + asfloat(0x21800000u)));
        hard = inverse(max(edge_pixel, 1.0f));
        edge_pixel = edge_pixel * hard;
    }
    // The strokes in the pixel, as numbers of their picture, and for what is torn how far their hairs are apart, and their middles, in
    // pixels and one, where they are read as one. Two of them are told apart, for between their middles may lie another light than
    // at either: then `first` is how much of the pixel the first takes.
    float3 part = float3(0.0f), second = float3(0.0f);
    float mixed = 0.0f, apart = 1.0f, first = 1.0f;
    uint many = 1u;
    if (strokes != 0u) {
        const Seen seen_ = imageSeen(places + (strokes - 1u), place, true);
        const float code = 0.0039215688593685627f, wide = asfloat(w[FORM_WAY_WIDE]);  // 1 / 255
        const float4 s = seen_.c * code;
        const float square = max((s.w * code) * 0.25f - s.z * s.z, 0.0f);
        const float spread = max(seen_.more * asfloat(0x37810183u) - (s.x * s.x + s.y * s.y), 0.0f);  // by code * code, which a compiler makes of the two
        mixed = 3.0f * (square * inverseRoot(square + asfloat(0x21800000u)));
        part = s.xyz;
        if (size > asfloat(0x35800000u)) {
            const float middles = ((9.0f * (wide * wide)) * spread) * inverse(spans);
            const float over = 1.0f + max(middles - 1.5f, 0.0f);  // a stroke's own way is not even over a pixel: 1.5 is its share
            apart = over * inverseRoot(over);
            const float far_ = asfloat(w[FORM_FAR]);
            if (middles > FORM_TWO_APART && (LEANS(place) ? far_ * far_ > (FORM_TWO_FAR * FORM_TWO_FAR) * covers : far_ > FORM_TWO_FAR)) {
                const TwoStrokes two = imageTwo(places + (strokes - 1u), place, s.xy);
                apart = 1.0f;  // it is of the one alone, or of two that are
                if (two.share > 1.0f - FORM_TWO_MOST && two.share < FORM_TWO_MOST) {
                    many = 2u;
                    first = two.share;
                    part = two.first;
                    second = two.second;
                    mixed = 0.0f;
                }
            }
        }
    }
    // What the own normal gains along the form's axes, less its part along itself.
    const float2 self = ((own.g.x * own.c.xy + own.g.y * own.c.yz) * per) * per;
    Surface surface = { float3(0.0f), 0.0f, 0.0f };
    if (DIRECT == 0u && w[FORM_UNDER] != 0u) surface = surfaceOf(under);
    float4 shown = float4(0.0f);
    [loop] for (uint i = 0u; i < many; ++i) {
        float3 n = n0;
        GroundPoint seen = here;  // where shadows are read
        float grain = 0.0f, kept = 1.0f;
        if (strokes != 0u) {
            const float3 read = i == 0u ? part : second;
            const float2 red = read.xy - asfloat(0x3F008081u);  // 128 / 255
            grain = read.z - 0.5f;
            const float4 way = asfloat(((uint4*)w)[FORM_WAY / 4]);
            const float2 g = way.xy * red.x + way.zw * red.y;
            if (size > asfloat(0x35800000u)) {
                const float one_ = inverse(size), by = det < 0.0f ? -one_ : one_, far_ = asfloat(w[FORM_FAR]);
                const float2 moved = clamp(float2(g.x * p.turn.w - g.y * p.turn.z, g.y * p.turn.x - g.x * p.turn.y) * by, float2(-far_), float2(far_));
                const float2 off = turn.xy * moved.x + turn.zw * moved.y;
                const float share = asfloat(w[FORM_SHARE]);
                const float2 movedAt = at + share * off;
                if (plane != 0u) {
                    float4* q = (float4*)(w + plane);
                    seen = onGround(q[0], q[1], movedAt.x, movedAt.y);
                } else {
                    const Bump other = reader.at(cell, at + off, p.at + g);
                    seen.p = float3(movedAt, own.h + share * (other.h - own.h));
                    const float one = inverseRoot((other.g.x * other.g.x + other.g.y * other.g.y) + 1.0f) * share;
                    kept = 1.0f - share;
                    n = float3(kept * n0.xy - other.g * one, kept * n0.z + one);
                }
            }
        }
        float4 sum = asfloat(((uint4*)w)[FORM_BASE / 4]);
        if (DIRECT == 0u && w[FORM_UNDER] != 0u) {
            sum = float4(surface.times(asfloat(((uint4*)w)[FORM_SHADE / 4])) * surface.alpha, surface.alpha);
        }
        uint4* lights = (uint4*)(w + w[FORM_LIGHTS]);
        const uint count = w[FORM_COUNT];
        seen.p.z = seen.p.z + asfloat(w[FORM_CAST + 3]);
        const float turns = torn_per != 0.0f ? 1.0f : kept;  // what is torn has the form's own slope between its strokes
        uint cast = 0u;  // the cells that `shades` are by
        Shades shades = { float2(0.0f, 1.0f), float2(0.0f, 1.0f), float3(1.0f) };
        [loop] for (uint k = 0u; k < count; ++k) {
            uint4* l = lights + (LIGHT_WORDS / 4u) * k;
            const float4 lamp = asfloat(l[0]), edge_ = asfloat(l[LIGHT_SOFTNESS / 4]);
            const uint4 third = l[LIGHT_REACH_PER / 4], fourth = l[LIGHT_PER / 4];
            const uint what = fourth[LIGHT_WHAT % 4];
            float3 v = lamp.xyz;
            float fall = 1.0f, near = 0.0f;
            if ((what & LIGHT_FAR) == 0u) {
                v = v - here.p;
                const float square = ((v.x * v.x + v.y * v.y) + v.z * v.z) + asfloat(0x21800000u);
                near = inverseRoot(square);
                v = v * near;
                fall = inverse(1.0f + square * asfloat(third[LIGHT_REACH_PER % 4]));
            }
            float share = clamp(edge_[LIGHT_GAIN % 4] * fall - edge_[LIGHT_CUT % 4], 0.0f, 1.0f);
            const float rim = asfloat(third[LIGHT_RIM_PER % 4]);
            if (rim != 0.0f) share = share * clamp(((1.0f - n.z) - asfloat(third[LIGHT_RIM % 4])) * rim, 0.0f, 1.0f);
            float3 glass = float3(1.0f);
            if (DIRECT != FORM_BRUSH && (what & LIGHT_SHADED) != 0u && share > 0.0f) {
                const uint4 fifth = l[LIGHT_SHADOWED / 4];
                const uint2 alone = uint2(fifth[LIGHT_OWN % 4], fifth[LIGHT_OWN_COUNT % 4]);
                if (fifth[LIGHT_CAST % 4] != cast) {
                    cast = fifth[LIGHT_CAST % 4];
<<<<<<< HEAD
                    taken = reader.shadow(*(uint2*)(w + (cast + in_cells)), seen, lamp.xyz, (what & LIGHT_FAR) != 0u, hard, there);
||||||| merged common ancestors
                    taken = reader.shadow(*(uint2*)(w + (cast + in_cells)), seen, lamp.xyz, (what & LIGHT_FAR) != 0u, there);
=======
                    shades = reader.shadow(*(uint2*)(w + (cast + in_cells)), seen, lamp.xyz, (what & LIGHT_FAR) != 0u, alone);
>>>>>>> d7780de4f5bce207f539a3547509991009eb2beb
                }
<<<<<<< HEAD
                float takes = taken;
                if (torn_per != 0.0f) {
                    const float t = min(taken * inverse(there), 1.0f) - 0.5f, room = 1.0f - (4.0f * t) * t, rough = (torn * edge_[LIGHT_GRAIN % 4]) * room;
                    const float per_wide = max(min(torn_per, inverse(lengthOf(float2((edge_pixel * apart) * room, rough * mixed)) + asfloat(0x35800000u))), 1.0f);
                    takes = there * clamp((t + rough * grain) * per_wide + 0.5f, 0.0f, 1.0f);
||||||| merged common ancestors
                float takes = taken;
                if (torn_per != 0.0f) {
                    const float t = min(taken * inverse(there), 1.0f) - 0.5f, room = 1.0f - (4.0f * t) * t, rough = (torn * edge_[LIGHT_GRAIN % 4]) * room;
                    const float per_wide = max(min(torn_per, inverse(lengthOf(float2((asfloat(w[FORM_CAST_PIXEL]) * apart) * room, rough * mixed)) + asfloat(0x35800000u))), 1.0f);
                    takes = there * clamp((t + rough * grain) * per_wide + 0.5f, 0.0f, 1.0f);
=======
                const Tear tear = { torn, torn_per, edge_[LIGHT_GRAIN % 4], asfloat(w[FORM_CAST_PIXEL]) * apart, mixed, grain };
                share = share * (1.0f - asfloat(fifth[LIGHT_SHADOWED % 4]) * tear.takes(shades.every));
                if (alone.y != 0u) {
                    share = share * (1.0f - tear.takes(shades.alone));
                    glass = shades.through;
>>>>>>> d7780de4f5bce207f539a3547509991009eb2beb
                }
            }
            if (!(share > 0.0f)) continue;
<<<<<<< HEAD
            const float q = (n.x * v.x + n.y * v.y) + n.z * v.z, q0 = (n0.x * v.x + n0.y * v.y) + n0.z * v.z;
            const float2 g = q * (near * (v.xy + own.g * v.z)) - turns * (per * (own.c.xy * v.x + own.c.yz * v.y) + self * q0);
            float2 s = float2(turn.x * g.x + turn.y * g.y, turn.z * g.x + turn.w * g.y);
            if (LEANS(place)) s = float2(place.on.turn.x * s.x + place.on.turn.y * s.y, place.on.turn.z * s.x + place.on.turn.w * s.y);
            const float slope = lengthOf(s);
            const float by = inverse(max(max(edge_[LIGHT_SOFTNESS % 4], 0.0f), max(slope * asfloat(0x3A800000u), asfloat(0x35800000u))));
            const EdgeEnds ends = { asfloat(fourth[LIGHT_PER % 4]), asfloat(fourth[LIGHT_START % 4]), asfloat(fourth[LIGHT_PLAIN % 4]) };
            float t = clamp((lamp[LIGHT_AT % 4] - q) * by, -1048576.0f, 1048576.0f), wide = slope * by, rough = edge_[LIGHT_GRAIN % 4] * grain;
            if (torn_per != 0.0f) {
                const float some = edge_[LIGHT_GRAIN % 4] * max(1.0f - (4.0f * t) * t, 0.0f);
                t = (t + some * grain) * torn_per;
                wide = lengthOf(float2(wide * apart, some * mixed)) * torn_per;
                rough = 0.0f;
||||||| merged common ancestors
            const float q = (n.x * v.x + n.y * v.y) + n.z * v.z, q0 = (n0.x * v.x + n0.y * v.y) + n0.z * v.z;
            const float2 g = q * (near * (v.xy + own.g * v.z)) - turns * (per * (own.c.xy * v.x + own.c.yz * v.y) + self * q0);
            const float slope = lengthOf(float2(turn.x * g.x + turn.y * g.y, turn.z * g.x + turn.w * g.y));
            const float by = inverse(max(max(edge_[LIGHT_SOFTNESS % 4], 0.0f), max(slope * asfloat(0x3A800000u), asfloat(0x35800000u))));
            const EdgeEnds ends = { asfloat(fourth[LIGHT_PER % 4]), asfloat(fourth[LIGHT_START % 4]), asfloat(fourth[LIGHT_PLAIN % 4]) };
            float t = clamp((lamp[LIGHT_AT % 4] - q) * by, -1048576.0f, 1048576.0f), wide = slope * by, rough = edge_[LIGHT_GRAIN % 4] * grain;
            if (torn_per != 0.0f) {
                const float some = edge_[LIGHT_GRAIN % 4] * max(1.0f - (4.0f * t) * t, 0.0f);
                t = (t + some * grain) * torn_per;
                wide = lengthOf(float2(wide * apart, some * mixed)) * torn_per;
                rough = 0.0f;
=======
            float4 one;
            if (DIRECT == FORM_SIMPLE && (what & LIGHT_PREPARED) != 0u) one = asfloat(l[LIGHT_FACTOR / 4]);
            else {
                const float q = (n.x * v.x + n.y * v.y) + n.z * v.z, q0 = (n0.x * v.x + n0.y * v.y) + n0.z * v.z;
                const float2 g = plane != 0u ? q * (near * float2(planeDot(here.dx, v), planeDot(here.dy, v))) : q * (near * (v.xy + own.g * v.z)) - turns * (per * (own.c.xy * v.x + own.c.yz * v.y) + self * q0);
                const float slope = lengthOf(float2(turn.x * g.x + turn.y * g.y, turn.z * g.x + turn.w * g.y));
                const float by = inverse(max(max(edge_[LIGHT_SOFTNESS % 4], 0.0f), max(slope * asfloat(0x3A800000u), asfloat(0x35800000u))));
                const EdgeEnds ends = { asfloat(fourth[LIGHT_PER % 4]), asfloat(fourth[LIGHT_START % 4]), asfloat(fourth[LIGHT_PLAIN % 4]) };
                float t = clamp((lamp[LIGHT_AT % 4] - q) * by, -1048576.0f, 1048576.0f), wide = slope * by, rough = edge_[LIGHT_GRAIN % 4] * grain;
                if (torn_per != 0.0f) {
                    const float some = edge_[LIGHT_GRAIN % 4] * max(1.0f - (4.0f * t) * t, 0.0f);
                    t = (t + some * grain) * torn_per;
                    wide = lengthOf(float2(wide * apart, some * mixed)) * torn_per;
                    rough = 0.0f;
                }
                one = edgeColour(List(table + third[LIGHT_LIST % 4], what >> 8), ends, t, wide, rough);
>>>>>>> d7780de4f5bce207f539a3547509991009eb2beb
            }
            // On the paint under it: as far as what it lies on covers, whose alpha stays.
            if (DIRECT == 0u && (what & LIGHT_ON_BASE) != 0u) one.xyz = surface.times(asfloat(l[LIGHT_FACTOR / 4])) * (one.w * sum.w);
            const float much = share * kWhole;  // through glass each colour has its own
            const float3 of = much * glass, less = (what & LIGHT_ADD) != 0u ? float3(1.0f) : 1.0f - of * one.w;
            sum.xyz = of * one.xyz + less * sum.xyz;
            if ((what & (LIGHT_ADD | LIGHT_ON_BASE)) == 0u) sum.w = much * one.w + (1.0f - much * one.w) * sum.w;
        }
        const float alpha = (row.what() & PAINT_OPAQUE) != 0u ? 1.0f : clamp(sum.w, 0.0f, 1.0f), counts = i != 0u ? 1.0f - first : first;
        const float4 one_ = float4(clamp(sum.xyz, float3(0.0f), float3(alpha)), alpha);
        shown = many == 1u ? one_ : shown + counts * one_;
    }
    return fixed4Of(shown * asfloat(row.color));
}
