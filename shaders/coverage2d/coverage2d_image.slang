// N5: an image of the package as a draw's paint: the same bits as coverage2d's image.cpp, whose operations these are, in
// its order. `coverage2d_paint.slang` includes it, after `word64`, `partOf`, `fixedOf` and `addressOf`.
#pragma once

// The weights of four pixels in a row, `t` from the second to the third.
float4 imageWeights(float t, bool square, float sharp, bool spread) {
    if (spread) {  // a B-spline's, all above 0
        const float e = 1.0f - t, tt = t * t, ee = e * e, sixth = asfloat(0x3E2AAAABu), most = asfloat(0x3F2AAAABu);
        return float4((ee * e) * sixth, (0.5f * t - 1.0f) * tt + most, (0.5f * e - 1.0f) * ee + most, (tt * t) * sixth);
    }
    if (square) {
        const float to = clamp((t - 0.5f) * sharp + 0.5f, 0.0f, 1.0f);
        return float4(0.0f, 1.0f - to, to, 0.0f);
    }
    return float4(((-0.5f * t + 1.0f) * t - 0.5f) * t, ((1.5f * t - 2.5f) * t) * t + 1.0f,
                  ((-1.5f * t + 2.0f) * t + 0.5f) * t, ((0.5f * t - 0.5f) * t) * t);
}
// What a pixel sees of an image: up to 65535 in light, 255 otherwise. With `spread` the fourth is four times blue's square, and `more` the
// squares of red and green together.
struct Seen {
    float4 c;
    float more;
};
// What a copy holds: with IMAGE_LIGHT light, and the one that is in codes those.
#define HOLDS_NUMBERS 0u
#define HOLDS_LIGHT 1u
#define HOLDS_CODES 2u
#ifdef LIGHT
float4 imageLit(float4 c) {
    if (!(c.w > 0.0f)) return float4(float3(0.0f), c.w);
    const float3 v = clamp(c.xyz * inverse(c.w), float3(0.0f), float3(1.0f));
    return float4(float3(lightOf(v.x), lightOf(v.y), lightOf(v.z)) * c.w, c.w);
}
#endif
Seen imagePixel(uint* copy, uint word, bool spread, bool square, uint holds) {
#ifdef LIGHT
    if (holds != HOLDS_NUMBERS) {
        const uint a = copy[2u * word], b = copy[2u * word + 1u];
        const float4 v = float4(a & 65535u, a >> 16, b & 65535u, b >> 16);
        const Seen c = { holds == HOLDS_CODES && square ? imageLit(v) : v, 0.0f };  // its pixels' sides are the output's to mix
        return c;
    }
#endif
    const uint v = copy[word];
    const uint red = v & 255u, green = (v >> 8) & 255u, blue = (v >> 16) & 255u, apart = v >> 24;
    Seen o;
    o.c = float4(float(red), float(green), float(blue), float(spread ? 4u * (blue * blue) + apart * apart : apart));
    o.more = spread ? float(red * red + green * green) : 0.0f;
    return o;
}

// `at` brought into the image, which is `side` long and repeats or, by `wrap`, is mirrored past it.
int64_t imageWrapped(int64_t at, int64_t side, uint wrap) {
    if (wrap == 0u) return at;
    const int64_t again = wrap == IMAGE_REFLECT ? int64_t(2) * side : side;
    int64_t to = at - int64_t(int(floor(float(at) / float(again)))) * again;  // off by one at most, however it is rounded
    if (to < int64_t(0)) to += again;
    else if (to >= again) to -= again;
    return to > side ? again - to : to;
}

Seen imageRead(uint* copy, uint pitch, int64_t2 at, uint bits, int64_t2 far_, bool square, float2 sharp, bool spread, uint holds) {
    const int64_t half_ = int64_t(1) << (bits - 1u);
    const int64_t x = clamp(at.x, -half_, far_.x + half_) - half_, y = clamp(at.y, -half_, far_.y + half_) - half_;
    const float4 p = imageWeights(partOf((uint(x) << (32u - bits)) >> 9), square, sharp.x, spread);
    const float4 q = imageWeights(partOf((uint(y) << (32u - bits)) >> 9), square, sharp.y, spread);
    // Neither is below -1, so the pixels before them are in the border.
    uint word = uint(int(y >> bits) - 1 + IMAGE_BEFORE) * pitch + uint(int(x >> bits) - 1 + IMAGE_BEFORE);
    Seen sum = { float4(0.0f), 0.0f };
    [ForceUnroll] for (uint m = 0u; m < 4u; ++m) {
        const Seen a = imagePixel(copy, word, spread, square, holds), b = imagePixel(copy, word + 1u, spread, square, holds);
        const Seen c = imagePixel(copy, word + 2u, spread, square, holds), d = imagePixel(copy, word + 3u, spread, square, holds);
        const float4 along = ((p.x * a.c + p.y * b.c) + p.z * c.c) + p.w * d.c;
        if (m == 0u) sum.c = q.x * along;
        else sum.c = sum.c + q[m] * along;
        if (spread) {
            const float more = ((p.x * a.more + p.y * b.more) + p.z * c.more) + p.w * d.more;
            if (m == 0u) sum.more = q.x * more;
            else sum.more = sum.more + q[m] * more;
        }
        word += pitch;
    }
#ifdef LIGHT
    if (holds == HOLDS_CODES && !square) sum.c = imageLit(sum.c);
#endif
    return sum;
}

// What the reads' sum, of 255ths, is as a colour.
float4 imageUnits(float4 sum, uint flags, float4 tint) {
    sum = sum * float4(float3(0.0039215688593685627f), asfloat(0x3B808089u));  // 1 / 255, the alpha's a little more: alphas of one, weighed, are one
    const float alpha = (flags & IMAGE_OPAQUE) != 0u ? 1.0f : clamp(sum.w, 0.0f, 1.0f);
    float4 c = float4(clamp(sum.x, 0.0f, alpha), clamp(sum.y, 0.0f, alpha), clamp(sum.z, 0.0f, alpha), alpha);
    if ((flags & IMAGE_TINTED) != 0u) c = float4((flags & IMAGE_INVERSE) != 0u ? 1.0f - alpha : alpha);
    return c * tint;
}
uint4 imageShown(float4 sum, uint flags, float4 tint) {
    const float4 c = imageUnits(sum, flags, tint);
    return uint4(fixedOf(c.x), fixedOf(c.y), fixedOf(c.z), fixedOf(c.w));
}

// An image with IMAGE_ROWS, along one axis: 0 along x and u, 1 along y and v. The operations are `imageMean`'s and `imageRead`'s.
struct ImageAxis {
    int cell;       // the first of the four, in the copy with its border
    bool back;      // it is mirrored there
    int64_t moved;  // from where the pixel lies along the image, which repeats, into it
    float4 weights;
};
struct ImageLine {
    int64_t from, side;
    int turn;
    uint bits, wrap;
    bool square;
    float sharp;
    __init(uint4* place, uint axis) {
        const uint4 from_ = place[IMAGE_FROM / 4], end = place[IMAGE_END / 4];
        const uint flags = place[0][IMAGE_FLAGS];
        const bool down = axis != 0u;
        from = word64(down ? from_.zw : from_.xy);
        side = word64(down ? end.zw : end.xy);
        turn = int(down ? place[IMAGE_TURN / 4].w : place[IMAGE_TURN / 4].x);
        bits = IMAGE_BITS(flags);
        wrap = down ? IMAGE_WRAP_V(flags) : IMAGE_WRAP_U(flags);
        square = (flags & IMAGE_SQUARE) != 0u;
        sharp = 1.0f;
        if (square) sharp = asfloat(down ? place[IMAGE_SHARP / 4].y : place[IMAGE_SHARP / 4].x);
    }
    ImageAxis at(int pixel) {
        const int64_t half_ = int64_t(1) << (bits - 1u), to = ((int64_t(turn) * int64_t(pixel)) >> 8) + from;
        ImageAxis r;
        int64_t inside = to;
        r.back = false;
        if (wrap != 0u) {
            inside = imageWrapped(to, side, wrap);
            r.back = wrap == IMAGE_REFLECT && imageWrapped(to + int64_t(1), side, wrap) < inside;
        }
        r.moved = r.back ? inside + to : inside - to;
        const int64_t x = clamp(inside, -half_, side + half_) - half_;
        r.cell = int(x >> bits) - 1 + IMAGE_BEFORE;
        r.weights = imageWeights(partOf((uint(x) << (32u - bits)) >> 9), square, sharp, false);
        return r;
    }
};
float4 imageAlong(uint* row, float4 p) {
    const float4 a = imagePixel(row, 0u, false, false, HOLDS_NUMBERS).c, b = imagePixel(row, 1u, false, false, HOLDS_NUMBERS).c;
    const float4 c = imagePixel(row, 2u, false, false, HOLDS_NUMBERS).c, d = imagePixel(row, 3u, false, false, HOLDS_NUMBERS).c;
    return ((p.x * a + p.y * b) + p.z * c) + p.w * d;
}

// What the pixel sees of it. `pixel` in 256ths, as a place at rest has parts.
Seen imageMean(uint4* place, int2 pixel, bool spread) {
    const uint4 finer = place[0], coarser = place[IMAGE_COARSER / 4], from = place[IMAGE_FROM / 4], end = place[IMAGE_END / 4], step = place[IMAGE_STEP / 4];
    const int4 turn = int4(place[IMAGE_TURN / 4]);
    const uint flags = finer[IMAGE_FLAGS], bits = IMAGE_BITS(flags), reads = coarser[IMAGE_READS % 4];
    const bool square = !spread && (flags & IMAGE_SQUARE) != 0u;
    const float4 sharp = square ? asfloat(place[IMAGE_SHARP / 4]) : float4(1.0f);
    const float share = asfloat(place[IMAGE_SHARE / 4][IMAGE_SHARE % 4]), last = asfloat(step[IMAGE_LAST % 4]);
    int64_t2 at = int64_t2(((int64_t(turn.x) * int64_t(pixel.x) + int64_t(turn.z) * int64_t(pixel.y)) >> 8) + word64(from.xy),
                           ((int64_t(turn.y) * int64_t(pixel.x) + int64_t(turn.w) * int64_t(pixel.y)) >> 8) + word64(from.zw));
    const int64_t2 far_ = int64_t2(word64(end.xy), word64(end.zw));
    const uint2 wrap = uint2(IMAGE_WRAP_U(flags), IMAGE_WRAP_V(flags));
    const uint each = share != 0.0f ? 2u : 1u;
    Seen sum = { float4(0.0f), 0.0f }, fine = sum;
    // One loop over both copies of every read, so that a read is compiled once.
    [loop] for (uint k = 0u; k < reads * each; ++k) {
        const bool coarse = share != 0.0f && (k & 1u) != 0u;
        const int64_t2 inside = int64_t2(imageWrapped(at.x, far_.x, wrap.x), imageWrapped(at.y, far_.y, wrap.y));
        const Seen c = imageRead(addressOf(coarse ? coarser.xy : finer.xy), coarse ? coarser.z : finer.z, inside, coarse ? bits + 1u : bits, far_, square, coarse ? sharp.zw : sharp.xy, spread, HOLDS_NUMBERS);
        if (!coarse && share != 0.0f) {
            fine = c;
            continue;
        }
        Seen one = c;
        if (coarse) {
            one.c = (1.0f - share) * fine.c + share * c.c;
            if (spread) one.more = (1.0f - share) * fine.more + share * c.more;
        }
        const uint nth = k / each;
        const float counts = nth == 0u || nth + 1u == reads ? last : 1.0f;
        if (reads == 1u) sum = one;
        else {
            sum.c = sum.c + counts * one.c;
            if (spread) sum.more = sum.more + counts * one.more;
        }
        at += int64_t2(int64_t(int(step.x)), int64_t(int(step.y)));
    }
    if (reads != 1u) {
        sum.c = sum.c * asfloat(place[IMAGE_PER / 4][IMAGE_PER % 4]);
        if (spread) sum.more = sum.more * asfloat(place[IMAGE_PER / 4][IMAGE_PER % 4]);
    }
    return sum;
}
#ifdef LIGHT
// One on a plane, where the pixel spans what `turn` gains it at rest: which of its copies the pixel reads, and how. For its spread, a
// copy with two pixels to the output's, as image.cpp's place_image has it.
struct Lean {
    float2 sharp, way;
    uint level;
    float share, side, long_;  // `side`: the step from one read to the next, in the image's pixels of the first copy
};
Lean leanOf(uint4* place, float4 turn, bool spread) {
    const float4 m = through(turn, asfloat(place[IMAGE_GAIN / 4]));
    const uint copies = place[IMAGE_COPIES / 4][IMAGE_COPIES % 4];
    const Ellipse e = ellipseOf(m);
    const float two = spread ? 2.0f : 1.0f, per = spread ? 0.5f : 1.0f;
    const float side = max(max(1.0f, e.least * per), (e.most * IMAGE_LONGEST) * per);
    Lean l;
    l.way = e.way;
    l.level = min((asuint(side) >> 23) - 127u, copies - 1u);
    const float unit = asfloat((127u - l.level) << 23), own = side * unit;  // of that copy
    l.share = l.level + 1u < copies ? min((own * own - 1.0f) * 0.333333343f, 1.0f) : 0.0f;
    l.side = two * side;
    l.long_ = max(1.0f, e.most * inverse(l.side));
    const float2 over_ = (abs(m.xy) + abs(m.zw)) * unit;
    l.sharp = float2(inverse(over_.x + asfloat(0x35800000u)), inverse(over_.y + asfloat(0x35800000u)));  // 2^-20
    return l;
}
Seen imageLean(uint4* place, RestPlace rest, bool spread) {
    const uint4 finer = place[0], from = place[IMAGE_FROM / 4], end = place[IMAGE_END / 4];
    const int4 turn = int4(place[IMAGE_TURN / 4]);
    const uint flags = finer[IMAGE_FLAGS], bits = IMAGE_BITS(flags);
    const bool square = !spread && (flags & IMAGE_SQUARE) != 0u;
    const Lean l = leanOf(place, rest.turn, spread);
    const float beside = ceil((l.long_ - 1.0f) * 0.5f), last = (l.long_ + 1.0f) * 0.5f - beside;
    const int2 steps = int2(floor((l.way * l.side) * 256.0f + 0.5f));
    const int64_t2 step = int64_t2(int64_t(steps.x) << (bits - 8u), int64_t(steps.y) << (bits - 8u));
    const int2 pixel = fineOf(rest.at);
    int64_t2 at = int64_t2(((int64_t(turn.x) * int64_t(pixel.x) + int64_t(turn.z) * int64_t(pixel.y)) >> 8) + word64(from.xy),
                           ((int64_t(turn.y) * int64_t(pixel.x) + int64_t(turn.w) * int64_t(pixel.y)) >> 8) + word64(from.zw));
    at -= int64_t2(int64_t(int(beside)) * step.x, int64_t(int(beside)) * step.y);
    const int64_t2 far_ = int64_t2(word64(end.xy), word64(end.zw));
    const uint2 wrap = uint2(IMAGE_WRAP_U(flags), IMAGE_WRAP_V(flags));
    uint* all_ = addressOf(finer.xy);
    const uint each = l.share != 0.0f ? 2u : 1u, reads = 2u * uint(beside) + 1u;
    Seen sum = { float4(0.0f), 0.0f }, fine = sum;
    [loop] for (uint k = 0u; k < reads * each; ++k) {
        const uint n = l.level + (l.share != 0.0f ? k & 1u : 0u);
        const int64_t2 inside = int64_t2(imageWrapped(at.x, far_.x, wrap.x), imageWrapped(at.y, far_.y, wrap.y));
        const Seen c = imageRead(all_ + all_[2u * n], all_[2u * n + 1u], inside, bits + n, far_, square, max(float2(1.0f), l.sharp * (n == l.level ? 1.0f : 2.0f)), spread, (flags & IMAGE_LIGHT) == 0u ? HOLDS_NUMBERS : n == 0u && (flags & IMAGE_CODES) != 0u ? HOLDS_CODES : HOLDS_LIGHT);
        if (n == l.level && l.share != 0.0f) {
            fine = c;
            continue;
        }
        Seen one = c;
        if (l.share != 0.0f) {
            one.c = (1.0f - l.share) * fine.c + l.share * c.c;
            if (spread) one.more = (1.0f - l.share) * fine.more + l.share * c.more;
        }
        const uint nth = k / each;
        const float counts = reads == 1u ? 1.0f : nth == 0u || nth + 1u == reads ? last : 1.0f;
        sum.c = sum.c + counts * one.c;
        if (spread) sum.more = sum.more + counts * one.more;
        at += step;
    }
    if (reads != 1u) {
        sum.c = sum.c * inverse(l.long_);
        if (spread) sum.more = sum.more * inverse(l.long_);
    }
    return sum;
}
#endif
Seen imageSeen(uint4* place, PixelPlace p, bool spread) {
#ifdef LIGHT
    if (p.leans) return imageLean(place, p.at, spread);
#endif
    return imageMean(place, fineOf(p.at.at), spread);
}
uint4 imageOn(uint4* place, float4 tint, PixelPlace p) {
    const uint flags = place[0][IMAGE_FLAGS];
    const float4 sum = imageSeen(place, p, false).c;
#ifdef LIGHT
    if (p.leans && (flags & IMAGE_LIGHT) != 0u) {
        const float alpha = (flags & IMAGE_OPAQUE) != 0u ? 1.0f : clamp(sum.w * (1.0000009536743164f / 65535.0f), 0.0f, 1.0f);
        if (!(alpha > 0.0f)) return uint4(0u);
        const float3 c = clamp(sum.xyz * (inverse(alpha) * (1.0f / 65535.0f)), float3(0.0f), float3(1.0f));
        return fixed4Of(float4(float3(codeOf(c.x), codeOf(c.y), codeOf(c.z)) * alpha, alpha) * tint);
    }
#endif
    return imageShown(sum, flags, tint);
}
// The light of a grain's image there, and of its strength what is left where a pixel holds several of its own.
float2 grainOn(uint4* place, PixelPlace p) {
    const uint4 c = imageOn(place, float4(1.0f), p);
    float left = 1.0f;
    if (LEANS(p)) left = clamp(asfloat(place[IMAGE_GRAIN / 4][IMAGE_GRAIN % 4]) * inverseRoot(abs(p.at.turn.x * p.at.turn.w - p.at.turn.y * p.at.turn.z) + asfloat(0x21800000u)), 0.0f, 1.0f);
    return float2(float(((c.x + c.y) + c.z) >> 4) * asfloat(0x34AAAAABu), left);  // a third of 2^-20
}
// The two strokes whose middles lie the farthest from one another in the same pixel, in three numbers each, and how much of it the
// first takes.
struct TwoStrokes {
    float3 first, second;
    float share;
};
// Where the reads of a spread lie, and what each counts, of the finer copy: as imageMean's and imageLean's.
struct ImageReads {
    int64_t2 at, step;
    uint reads, bits;
    float per, last;  // what a read counts, and the first and the last beside the others
    uint* copy;
    uint pitch;
};
ImageReads imageReadsOf(uint4* place, PixelPlace p) {
    const uint4 finer = place[0], from = place[IMAGE_FROM / 4], step = place[IMAGE_STEP / 4];
    const int4 turn = int4(place[IMAGE_TURN / 4]);
    const int2 pixel = fineOf(p.at.at);
    ImageReads o;
    o.at = int64_t2(((int64_t(turn.x) * int64_t(pixel.x) + int64_t(turn.z) * int64_t(pixel.y)) >> 8) + word64(from.xy),
                    ((int64_t(turn.y) * int64_t(pixel.x) + int64_t(turn.w) * int64_t(pixel.y)) >> 8) + word64(from.zw));
    o.step = int64_t2(int64_t(int(step.x)), int64_t(int(step.y)));
    o.reads = place[IMAGE_READS / 4][IMAGE_READS % 4];
    o.bits = IMAGE_BITS(finer[IMAGE_FLAGS]);
    o.per = asfloat(place[IMAGE_PER / 4][IMAGE_PER % 4]);
    o.last = asfloat(step[IMAGE_LAST % 4]);
    o.copy = addressOf(finer.xy);
    o.pitch = finer.z;
#ifdef LIGHT
    if (p.leans) {
        const Lean l = leanOf(place, p.at.turn, true);
        const float beside = ceil((l.long_ - 1.0f) * 0.5f);
        const int2 steps = int2(floor((l.way * l.side) * 256.0f + 0.5f));
        o.step = int64_t2(int64_t(steps.x) << (o.bits - 8u), int64_t(steps.y) << (o.bits - 8u));
        o.at -= int64_t2(int64_t(int(beside)) * o.step.x, int64_t(int(beside)) * o.step.y);
        o.reads = 2u * uint(beside) + 1u;
        o.per = inverse(l.long_);
        o.last = (l.long_ + 1.0f) * 0.5f - beside;
        o.bits += l.level;
        o.pitch = o.copy[2u * l.level + 1u];
        o.copy = o.copy + o.copy[2u * l.level];
    }
#endif
    if (o.reads == 1u) o.per = o.last = 1.0f;
    return o;
}
// `mean`: that of the spread's first two numbers.
TwoStrokes imageTwo(uint4* place, PixelPlace p, float2 mean) {
    const uint4 end = place[IMAGE_END / 4];
    const uint flags = place[0][IMAGE_FLAGS];
    const int64_t2 far_ = int64_t2(word64(end.xy), word64(end.zw));
    const ImageReads walk = imageReadsOf(place, p);
    const uint bits = walk.bits;
    const int64_t half_ = int64_t(1) << (bits - 1u);
    // First the stroke that lies the farthest from the mean, of all that the reads take, then the one from that. One that a read hardly
    // counts lies mostly in the next pixel, and so do most of an end read's: what a read counts is taken twice.
    TwoStrokes o;
    float2 from = mean;
    float3 best = float3(0.0f);
    [loop] for (uint pass = 0u; pass < 2u; ++pass) {
        float most = -1.0f;
        int64_t2 at = walk.at;
        [loop] for (uint k = 0u; k < walk.reads; ++k) {
            const int64_t x = clamp(imageWrapped(at.x, far_.x, IMAGE_WRAP_U(flags)), -half_, far_.x + half_) - half_;
            const int64_t y = clamp(imageWrapped(at.y, far_.y, IMAGE_WRAP_V(flags)), -half_, far_.y + half_) - half_;
            const float4 a = imageWeights(partOf((uint(x) << (32u - bits)) >> 9), false, 1.0f, true), b = imageWeights(partOf((uint(y) << (32u - bits)) >> 9), false, 1.0f, true);
            const uint word = uint(int(y >> bits) - 1 + IMAGE_BEFORE) * walk.pitch + uint(int(x >> bits) - 1 + IMAGE_BEFORE);
            const float own = (k == 0u || k + 1u == walk.reads ? walk.last : 1.0f) * walk.per, counts = (own * own) * 40.0f;
            [loop] for (uint i = 0u; i < 16u; ++i) {
                const uint v = walk.copy[word + (i >> 2) * walk.pitch + (i & 3u)];
                const float3 one = float3(float(v & 255u), float((v >> 8) & 255u), float((v >> 16) & 255u)) * 0.0039215688593685627f;
                const float2 d = one.xy - from;
                const float off = (d.x * d.x + d.y * d.y) * min((a[i & 3u] * b[i >> 2]) * counts, 1.0f);
                if (off > most) {
                    most = off;
                    best = one;
                }
            }
            at += walk.step;
        }
        if (pass == 0u) o.first = best;
        else o.second = best;
        from = best.xy;
    }
    const float2 d = o.first.xy - o.second.xy, to = mean - o.second.xy;
    o.share = clamp((to.x * d.x + to.y * d.y) * inverse((d.x * d.x + d.y * d.y) + asfloat(0x21800000u)), 0.0f, 1.0f);
    return o;
}
