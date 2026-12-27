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
// What a pixel sees of an image: each number up to 255. With `spread` the fourth is four times blue's square, and `more` the
// squares of red and green together.
struct Seen {
    float4 c;
    float more;
};
Seen imagePixel(uint v, bool spread) {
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

Seen imageRead(uint* copy, uint pitch, int64_t2 at, uint bits, int64_t2 far_, bool square, float2 sharp, bool spread) {
    const int64_t half_ = int64_t(1) << (bits - 1u);
    const int64_t x = clamp(at.x, -half_, far_.x + half_) - half_, y = clamp(at.y, -half_, far_.y + half_) - half_;
    const float4 p = imageWeights(partOf((uint(x) << (32u - bits)) >> 9), square, sharp.x, spread);
    const float4 q = imageWeights(partOf((uint(y) << (32u - bits)) >> 9), square, sharp.y, spread);
    // Neither is below -1, so the pixels before them are in the border.
    uint word = uint(int(y >> bits) - 1 + IMAGE_BEFORE) * pitch + uint(int(x >> bits) - 1 + IMAGE_BEFORE);
    Seen sum = { float4(0.0f), 0.0f };
    [ForceUnroll] for (uint m = 0u; m < 4u; ++m) {
        const Seen a = imagePixel(copy[word], spread), b = imagePixel(copy[word + 1u], spread), c = imagePixel(copy[word + 2u], spread), d = imagePixel(copy[word + 3u], spread);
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
    return sum;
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
    return ((p.x * imagePixel(row[0], false).c + p.y * imagePixel(row[1], false).c) + p.z * imagePixel(row[2], false).c) + p.w * imagePixel(row[3], false).c;
}

// `pixel` in 256ths, as a place at rest has parts.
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
        const Seen c = imageRead(addressOf(coarse ? coarser.xy : finer.xy), coarse ? coarser.z : finer.z, inside, coarse ? bits + 1u : bits, far_, square, coarse ? sharp.zw : sharp.xy, spread);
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

uint4 imageColour(float4 sum, uint flags, float4 tint) {
    sum = sum * float4(float3(0.0039215688593685627f), asfloat(0x3B808089u));  // 1 / 255, the alpha's a little more: alphas of one, weighed, are one
    const float alpha = (flags & IMAGE_OPAQUE) != 0u ? 1.0f : clamp(sum.w, 0.0f, 1.0f);
    float4 c = float4(clamp(sum.x, 0.0f, alpha), clamp(sum.y, 0.0f, alpha), clamp(sum.z, 0.0f, alpha), alpha);
    if ((flags & IMAGE_TINTED) != 0u) c = float4((flags & IMAGE_INVERSE) != 0u ? 1.0f - alpha : alpha);
    c = c * tint;
    return uint4(fixedOf(c.x), fixedOf(c.y), fixedOf(c.z), fixedOf(c.w));
}
uint4 imageAt(uint4* place, float4 tint, int2 pixel) { return imageColour(imageMean(place, pixel, false).c, place[0][IMAGE_FLAGS], tint); }
// The two strokes whose middles lie the farthest from one another in the same pixel, in three numbers each, and how much of it the
// first takes.
struct TwoStrokes {
    float3 first, second;
    float share;
};
// The 16 strokes under a pixel, read from the picture whenever they are asked for: kept as an array they stood in the group's shared
// memory, 188 bytes a lane, and one group had a whole shader module to itself.
struct Strokes {
    uint* first;
    uint row;
    float4 a, b;
    float3 at(uint k) {
        const uint v = first[(k >> 2) * row + (k & 3u)];
        return float3(float(v & 255u), float((v >> 8) & 255u), float((v >> 16) & 255u)) * 0.0039215688593685627f;
    }
    float weight(uint k) { return a[k & 3u] * b[k >> 2]; }
    float3 farthest(float2 from) {
        float3 best = at(0u);
        float most = -1.0f;
        [loop] for (uint k = 0u; k < 16u; ++k) {
            const float3 one = at(k);
            const float2 d = one.xy - from;
            const float far_ = (d.x * d.x + d.y * d.y) * min(weight(k) * 40.0f, 1.0f);
            if (far_ > most) {
                most = far_;
                best = one;
            }
        }
        return best;
    }
};
TwoStrokes imageTwo(uint4* place, int2 pixel) {
    const uint4 finer = place[0], from = place[IMAGE_FROM / 4], end = place[IMAGE_END / 4], step = place[IMAGE_STEP / 4];
    const int4 turn = int4(place[IMAGE_TURN / 4]);
    const uint flags = finer[IMAGE_FLAGS], bits = IMAGE_BITS(flags);
    const int64_t half_ = int64_t(1) << (bits - 1u), on = int64_t(place[IMAGE_READS / 4][IMAGE_READS % 4] >> 1);  // to the middle one of its reads
    const int64_t2 at = int64_t2((((int64_t(turn.x) * int64_t(pixel.x) + int64_t(turn.z) * int64_t(pixel.y)) >> 8) + word64(from.xy)) + on * int64_t(int(step.x)),
                                 (((int64_t(turn.y) * int64_t(pixel.x) + int64_t(turn.w) * int64_t(pixel.y)) >> 8) + word64(from.zw)) + on * int64_t(int(step.y)));
    const int64_t2 far_ = int64_t2(word64(end.xy), word64(end.zw));
    const int64_t x = clamp(imageWrapped(at.x, far_.x, IMAGE_WRAP_U(flags)), -half_, far_.x + half_) - half_;
    const int64_t y = clamp(imageWrapped(at.y, far_.y, IMAGE_WRAP_V(flags)), -half_, far_.y + half_) - half_;
    Strokes strokes;
    strokes.a = imageWeights(partOf((uint(x) << (32u - bits)) >> 9), false, 1.0f, true);
    strokes.b = imageWeights(partOf((uint(y) << (32u - bits)) >> 9), false, 1.0f, true);
    strokes.row = finer.z;
    strokes.first = addressOf(finer.xy) + (uint(int(y >> bits) - 1 + IMAGE_BEFORE) * finer.z + uint(int(x >> bits) - 1 + IMAGE_BEFORE));
    float2 mean = float2(0.0f);
    [loop] for (uint k = 0u; k < 16u; ++k) mean = mean + strokes.weight(k) * strokes.at(k).xy;
    TwoStrokes o;
    o.first = strokes.farthest(mean);
    o.second = strokes.farthest(o.first.xy);
    const float2 d = o.first.xy - o.second.xy, to = mean - o.second.xy;
    o.share = clamp((to.x * d.x + to.y * d.y) * inverse((d.x * d.x + d.y * d.y) + asfloat(0x21800000u)), 0.0f, 1.0f);
    return o;
}
