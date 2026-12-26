// N5: an image of the package as a draw's paint: the same bits as coverage2d's image.cpp, whose operations these are, in
// its order. `coverage2d_paint.slang` includes it, after `word64`, `partOf`, `fixedOf` and `addressOf`.
#pragma once

// The weights of four pixels in a row, `t` from the second to the third.
float4 imageWeights(float t, bool square, float sharp) {
    if (square) {
        const float to = clamp((t - 0.5f) * sharp + 0.5f, 0.0f, 1.0f);
        return float4(0.0f, 1.0f - to, to, 0.0f);
    }
    return float4(((-0.5f * t + 1.0f) * t - 0.5f) * t, ((1.5f * t - 2.5f) * t) * t + 1.0f,
                  ((-1.5f * t + 2.0f) * t + 0.5f) * t, ((0.5f * t - 0.5f) * t) * t);
}
float4 imagePixel(uint v) { return float4(float(v & 255u), float((v >> 8) & 255u), float((v >> 16) & 255u), float(v >> 24)); }

// `at` brought into the image, which is `side` long and repeats or, by `wrap`, is mirrored past it.
int64_t imageWrapped(int64_t at, int64_t side, uint wrap) {
    if (wrap == 0u) return at;
    const int64_t again = wrap == IMAGE_REFLECT ? int64_t(2) * side : side;
    int64_t to = at - int64_t(int(floor(float(at) / float(again)))) * again;  // off by one at most, however it is rounded
    if (to < int64_t(0)) to += again;
    else if (to >= again) to -= again;
    return to > side ? again - to : to;
}

float4 imageRead(uint* copy, uint pitch, int64_t2 at, uint bits, int64_t2 far_, bool square, float2 sharp) {
    const int64_t half_ = int64_t(1) << (bits - 1u);
    const int64_t x = clamp(at.x, -half_, far_.x + half_) - half_, y = clamp(at.y, -half_, far_.y + half_) - half_;
    const float4 p = imageWeights(partOf((uint(x) << (32u - bits)) >> 9), square, sharp.x);
    const float4 q = imageWeights(partOf((uint(y) << (32u - bits)) >> 9), square, sharp.y);
    // Neither is below -1, so the pixels before them are in the border.
    uint word = uint(int(y >> bits) - 1 + IMAGE_BEFORE) * pitch + uint(int(x >> bits) - 1 + IMAGE_BEFORE);
    float4 sum = float4(0.0f);
    [ForceUnroll] for (uint m = 0u; m < 4u; ++m) {
        const float4 along = ((p.x * imagePixel(copy[word]) + p.y * imagePixel(copy[word + 1u])) + p.z * imagePixel(copy[word + 2u])) +
                             p.w * imagePixel(copy[word + 3u]);
        if (m == 0u) sum = q.x * along;
        else sum = sum + q[m] * along;
        word += pitch;
    }
    return sum;
}

// What the reads' sum, of 255ths, is as a colour.
uint4 imageShown(float4 sum, uint flags, float4 tint) {
    sum = sum * 0.0039215688593685627f;  // 1 / 255
    const float alpha = (flags & IMAGE_OPAQUE) != 0u ? 1.0f : clamp(sum.w, 0.0f, 1.0f);
    float4 c = float4(clamp(sum.x, 0.0f, alpha), clamp(sum.y, 0.0f, alpha), clamp(sum.z, 0.0f, alpha), alpha);
    if ((flags & IMAGE_TINTED) != 0u) c = float4((flags & IMAGE_INVERSE) != 0u ? 1.0f - alpha : alpha);
    c = c * tint;
    return uint4(fixedOf(c.x), fixedOf(c.y), fixedOf(c.z), fixedOf(c.w));
}

// `pixel` in 256ths, as a place at rest has parts.
uint4 imageAt(uint4* place, float4 tint, int2 pixel) {
    const uint4 finer = place[0], coarser = place[IMAGE_COARSER / 4], from = place[IMAGE_FROM / 4], end = place[IMAGE_END / 4], step = place[IMAGE_STEP / 4];
    const int4 turn = int4(place[IMAGE_TURN / 4]);
    const uint flags = finer[IMAGE_FLAGS], bits = IMAGE_BITS(flags), reads = coarser[IMAGE_READS % 4];
    const bool square = (flags & IMAGE_SQUARE) != 0u;
    const float4 sharp = square ? asfloat(place[IMAGE_SHARP / 4]) : float4(1.0f);
    const float share = asfloat(place[IMAGE_SHARE / 4][IMAGE_SHARE % 4]), last = asfloat(step[IMAGE_LAST % 4]);
    int64_t2 at = int64_t2(((int64_t(turn.x) * int64_t(pixel.x) + int64_t(turn.z) * int64_t(pixel.y)) >> 8) + word64(from.xy),
                           ((int64_t(turn.y) * int64_t(pixel.x) + int64_t(turn.w) * int64_t(pixel.y)) >> 8) + word64(from.zw));
    const int64_t2 far_ = int64_t2(word64(end.xy), word64(end.zw));
    const uint2 wrap = uint2(IMAGE_WRAP_U(flags), IMAGE_WRAP_V(flags));
    const uint each = share != 0.0f ? 2u : 1u;
    float4 sum = float4(0.0f), fine = float4(0.0f);
    // One loop over both copies of every read, so that a read is compiled once.
    [loop] for (uint k = 0u; k < reads * each; ++k) {
        const bool coarse = share != 0.0f && (k & 1u) != 0u;
        const int64_t2 inside = int64_t2(imageWrapped(at.x, far_.x, wrap.x), imageWrapped(at.y, far_.y, wrap.y));
        const float4 c = imageRead(addressOf(coarse ? coarser.xy : finer.xy), coarse ? coarser.z : finer.z, inside, coarse ? bits + 1u : bits, far_, square, coarse ? sharp.zw : sharp.xy);
        if (!coarse && share != 0.0f) {
            fine = c;
            continue;
        }
        const float4 one = coarse ? (1.0f - share) * fine + share * c : c;
        const uint nth = k / each;
        const float counts = nth == 0u || nth + 1u == reads ? last : 1.0f;
        if (reads == 1u) sum = one;
        else sum = sum + counts * one;
        at += int64_t2(int64_t(int(step.x)), int64_t(int(step.y)));
    }
    if (reads != 1u) sum = sum * asfloat(place[IMAGE_PER / 4][IMAGE_PER % 4]);
    return imageShown(sum, flags, tint);
}
#ifdef LIGHT
// One on a plane, where the pixel spans what `at` gains it at rest.
uint4 imageLean(uint4* place, float4 tint, RestPlace rest) {
    const uint4 finer = place[0], from = place[IMAGE_FROM / 4], end = place[IMAGE_END / 4], count = place[IMAGE_COPIES / 4];
    const int4 turn = int4(place[IMAGE_TURN / 4]);
    const uint flags = finer[IMAGE_FLAGS], bits = IMAGE_BITS(flags), copies = count[IMAGE_COPIES % 4];
    const bool square = (flags & IMAGE_SQUARE) != 0u;
    const float4 m = through(rest.turn, asfloat(place[IMAGE_GAIN / 4]));
    const Ellipse e = ellipseOf(m);
    const float side = max(max(1.0f, e.least), e.most * IMAGE_LONGEST);
    const uint level = min((asuint(side) >> 23) - 127u, copies - 1u);
    const float unit = asfloat((127u - level) << 23), own = side * unit;  // of that copy
    const float share = level + 1u < copies ? min((own * own - 1.0f) * 0.333333343f, 1.0f) : 0.0f;
    const float long_ = max(1.0f, e.most * inverse(side)), beside = ceil((long_ - 1.0f) * 0.5f), last = (long_ + 1.0f) * 0.5f - beside;
    const int2 steps = int2(floor((e.way * side) * 256.0f + 0.5f));
    const int64_t2 step = int64_t2(int64_t(steps.x) << (bits - 8u), int64_t(steps.y) << (bits - 8u));
    const int2 pixel = fineOf(rest.at);
    int64_t2 at = int64_t2(((int64_t(turn.x) * int64_t(pixel.x) + int64_t(turn.z) * int64_t(pixel.y)) >> 8) + word64(from.xy),
                           ((int64_t(turn.y) * int64_t(pixel.x) + int64_t(turn.w) * int64_t(pixel.y)) >> 8) + word64(from.zw));
    at -= int64_t2(int64_t(int(beside)) * step.x, int64_t(int(beside)) * step.y);
    const int64_t2 far_ = int64_t2(word64(end.xy), word64(end.zw));
    const uint2 wrap = uint2(IMAGE_WRAP_U(flags), IMAGE_WRAP_V(flags));
    const float2 over_ = (abs(m.xy) + abs(m.zw)) * unit;
    const float2 sharp = max(float2(1.0f), float2(inverse(over_.x + asfloat(0x35800000u)), inverse(over_.y + asfloat(0x35800000u))));  // 2^-20
    uint* all_ = addressOf(finer.xy);
    const uint each = share != 0.0f ? 2u : 1u, reads = 2u * uint(beside) + 1u;
    float4 sum = float4(0.0f), fine = float4(0.0f);
    [loop] for (uint k = 0u; k < reads * each; ++k) {
        const uint n = level + (share != 0.0f ? k & 1u : 0u);
        const int64_t2 inside = int64_t2(imageWrapped(at.x, far_.x, wrap.x), imageWrapped(at.y, far_.y, wrap.y));
        const float4 c = imageRead(all_ + all_[2u * n], all_[2u * n + 1u], inside, bits + n, far_, square, max(float2(1.0f), sharp * (n == level ? 1.0f : 2.0f)));
        if (n == level && share != 0.0f) {
            fine = c;
            continue;
        }
        const float4 one = share != 0.0f ? (1.0f - share) * fine + share * c : c;
        const uint nth = k / each;
        sum = sum + (reads == 1u ? 1.0f : nth == 0u || nth + 1u == reads ? last : 1.0f) * one;
        at += step;
    }
    if (reads != 1u) sum = sum * inverse(long_);
    return imageShown(sum, flags, tint);
}
#endif
uint4 imageOn(uint4* place, float4 tint, PixelPlace p) {
#ifdef LIGHT
    if (p.leans) return imageLean(place, tint, p.at);
#endif
    return imageAt(place, tint, fineOf(p.at.at));
}
// The light of a grain's image there, and of its strength what is left where a pixel holds several of its own.
float2 grainOn(uint4* place, PixelPlace p) {
    const uint4 c = imageOn(place, float4(1.0f), p);
    float left = 1.0f;
    if (LEANS(p)) left = clamp(asfloat(place[IMAGE_GRAIN / 4][IMAGE_GRAIN % 4]) * inverseRoot(abs(p.at.turn.x * p.at.turn.w - p.at.turn.y * p.at.turn.z) + asfloat(0x21800000u)), 0.0f, 1.0f);
    return float2(float(((c.x + c.y) + c.z) >> 4) * asfloat(0x34AAAAABu), left);  // a third of 2^-20
}
