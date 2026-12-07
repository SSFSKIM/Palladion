// Tier 0's GPU resolve (C1 FD9): a strip buffer (palladion/render/tier0/strips.h) becomes Y5's
// per-pixel record, following the CPU mirror (resolve.cpp) step for step. Ported from S1's
// resolve (spike/s1 at 5197ba0, shaders/resolve.slang) to C1's scope: solid paints, no layers,
// clips, gradients or images, a transparent base, and the entity index of FD5.
//
// Two entry points (and their `_entity` forms, which also write FD5's entity buffer in group 1):
// `resolve_simple` over the wide tiles with no complex 4 x 4 tile, where each
// pixel has at most one partially covering command and coverage composites as an alpha, and
// `resolve_complex` over the rest, where the pixels of complex 4 x 4 tiles keep up to KF
// fragments (a sample set with one premultiplied colour each) and the others take the simple
// arithmetic, so a pixel's result never depends on its wide tile's width.
//
// A group is 256 threads: 64 / wide_w wide tiles of wide_w x 4 pixels, one thread per pixel, one
// tile per 32-thread slice when wide_w is 8. With one tile per group (wide_w 64) commands and their
// paints are staged in group memory a chunk at a time (S1: the L4 prefers it there).
//
// Output (Y5, palladion/render/tier0/gpu_resolve.h): per pixel a uint4 of halves, premultiplied
// colour and alpha (sRGB-encoded), then the alpha at the four 3D sample positions; and, from the
// `_entity` entry points, the entity index. Halves are packed with integer code (half.slang), so SPIR-V needs no 16-bit
// capability, and rounded to nearest even, which an RGBA16Float store would not do.
//
// Arithmetic that the mirror must match bit for bit (FD15: b_s and entity identical) has no sum of
// products a compiler could fuse: b_s is 1 - prod(1 - a). A complex tile's fragments are integer
// fixed point, so their decisions and colours match the mirror exactly; a simple tile's colour is
// float and may differ by rounding (FD15: one code).

#include "half.slang"

static const uint KF = 6;          // fragments per pixel in complex 4 x 4 tiles (resolve.h kFragments)
static const uint kGroup = 256;    // threads per group
static const uint kChunk = 64;     // commands staged per chunk
static const uint kOpFill = 1, kOpMask = 2, kOpAlpha = 3;
static const uint kPaintOpaque = 256;
static const float kInvSamples = 1.0 / 64.0;
static const float kInv255 = 1.0 / 255.0;

// One step of one frame; 64 bytes (gpu_resolve.cpp's StepUniforms).
struct Uniforms {
    uint tiles_x, wide_w, width, height;
    uint tile_base, cmd_base, data_base, paint_base;      // into words (in words) and paints
    uint simple_base, simple_n, complex_base, complex_n;  // wide-tile lists, in words
    uint sample_bits;                                     // byte k: the mask bit of 3D sample position k
    uint out_base;                                        // this step's first record in `overlay`
    uint pad0, pad1;
};

struct Paint {  // strips.h Paint: 48 bytes
    uint flags, entity, r0, r1;
    float4 color;  // premultiplied, sRGB-encoded
    uint4 fixed;   // the colour in fixed point (fixed.h), for a complex tile's fragments
};

struct Resolve {
    ConstantBuffer<Uniforms> u;
    StructuredBuffer<uint> words;  // tiles, commands, data and the two lists of every step
    StructuredBuffer<Paint> paints;
    RWStructuredBuffer<uint4> overlay;
};
ParameterBlock<Resolve> gR;

// Group 1, bound only by the `_entity` entry points: FD5's entity buffer, written on request and at
// the first step only, so a pass that does not write it does not declare it.
struct EntityOut {
    RWStructuredBuffer<uint> entity;
};
ParameterBlock<EntityOut> gE;

groupshared uint sh_cmd[2 * kChunk];
groupshared Paint sh_paint[kChunk];

float4 over(float4 dst, float4 c) { return c + (1.0 - c.w) * dst; }

uint popc2(uint2 m) { return countbits(m.x) + countbits(m.y); }
uint maskBit(uint2 m, uint k) { return ((k < 32u ? m.x : m.y) >> (k & 31u)) & 1u; }

// What every pixel tracks whatever its arithmetic: transmittance at the 3D sample positions and
// the frontmost entity covering position 0 with non-zero alpha.
struct Points {
    float4 t;
    uint entity;
    [mutating] void update(Paint p, uint bits) {
        float a = p.color.w;
        [ForceUnroll] for (int k = 0; k < 4; k++)
            if (((bits >> uint(k)) & 1u) != 0u) t[k] = t[k] * (1.0 - a);
        if ((bits & 1u) != 0u && a > 0.0) entity = p.entity;
    }
};

// Fixed point (fixed.h, kFixedOne = 2^24), uint32 arithmetic only: the mirror's fragment
// decisions and colours, bit for bit (the same functions as fixed.h).
static const uint kFixedOne = 1u << 24;
static const float kInvFixedOne = 1.0 / 16777216.0;  // 2^-24

uint mulFixed(uint a, uint b) {  // a * b / kFixedOne rounded half up, from 12-bit halves
    uint ah = a >> 12, al = a & 0xFFFu, bh = b >> 12, bl = b & 0xFFFu;
    uint low = al * bl + (1u << 23), mid = ah * bl + al * bh;
    return ah * bh + ((mid + (low >> 12)) >> 12);
}
uint4 overFixed(uint4 dst, uint4 c) {
    uint k = kFixedOne - c.w;
    return c + uint4(mulFixed(k, dst.x), mulFixed(k, dst.y), mulFixed(k, dst.z), mulFixed(k, dst.w));
}
uint4 meanFixed(uint4 a, uint na, uint4 b, uint nb) {
    uint n = na + nb;
    return (a * na + b * nb + uint4(n / 2u)) / n;
}
uint distanceFixed(uint4 a, uint4 b) {  // squared differences at 2^-14
    uint4 e = (max(a, b) - min(a, b)) >> 10;
    return e.x * e.x + e.y * e.y + e.z * e.z + e.w * e.w;
}

struct Fragments {
    uint2 fm[KF];
    uint4 fc[KF];  // fixed point

    [mutating] void reset() {
        [ForceUnroll] for (uint f = 0; f < KF; f++) { fm[f] = uint2(0u); fc[f] = uint4(0u); }
        fm[0] = uint2(0xFFFFFFFFu);
    }

    // Paint colour c on samples M (opaque: every covered sample becomes exactly c).
    [mutating] void applyMask(uint2 M, uint4 c, bool opaque) {
        if ((M.x | M.y) == 0u) return;
        if (opaque) {
            int same = -1, freeSlot = -1;
            [ForceUnroll] for (uint f = 0; f < KF; f++) {
                fm[f] &= ~M;
                bool nz = (fm[f].x | fm[f].y) != 0u;
                if (nz && same < 0 && all(fc[f] == c)) same = int(f);
                if (!nz && freeSlot < 0) freeSlot = int(f);
            }
            int g = same >= 0 ? same : freeSlot;
            if (g < 0) {  // overflow: merge into the fragment nearest in colour, the lowest index among equals
                uint best = 0xFFFFFFFFu;
                [ForceUnroll] for (uint f = 0; f < KF; f++) {
                    uint d = distanceFixed(fc[f], c);
                    if (d < best) { best = d; g = int(f); }
                }
                uint pm = popc2(M);
                [ForceUnroll] for (uint f = 0; f < KF; f++) {
                    if (int(f) == g) {
                        fc[f] = meanFixed(fc[f], popc2(fm[f]), c, pm);
                        fm[f] |= M;
                    }
                }
                return;
            }
            [ForceUnroll] for (uint f = 0; f < KF; f++) {
                if (int(f) == g) {
                    if (g == freeSlot) fc[f] = c;
                    fm[f] |= M;
                }
            }
            return;
        }
        uint occupied = 0u;
        [ForceUnroll] for (uint f = 0; f < KF; f++)
            if ((fm[f].x | fm[f].y) != 0u) occupied |= 1u << f;
        uint taken = occupied;
        [ForceUnroll] for (uint f = 0; f < KF; f++) {
            if (((occupied >> f) & 1u) == 0u) continue;
            uint2 inM = fm[f] & M, outM = fm[f] & ~M;
            if ((inM.x | inM.y) == 0u) continue;
            uint4 nc = overFixed(fc[f], c);
            if ((outM.x | outM.y) == 0u) { fc[f] = nc; continue; }
            bool placed = false;
            [ForceUnroll] for (uint g = 0; g < KF; g++) {
                if (!placed && ((taken >> g) & 1u) == 0u) {  // split: the covered samples move to a free fragment
                    placed = true;
                    taken |= 1u << g;
                    fm[g] = inM;
                    fc[g] = nc;
                }
            }
            if (placed) {
                fm[f] = outM;
            } else {  // overflow: the fragment takes the sample-weighted mean
                fc[f] = meanFixed(fc[f], popc2(outM), nc, popc2(inM));
            }
        }
    }

    [mutating] void applyAll(uint4 c, bool opaque) {  // full coverage
        if (opaque) {
            [ForceUnroll] for (uint f = 0; f < KF; f++) fm[f] = uint2(f == 0u ? 0xFFFFFFFFu : 0u);
            fc[0] = c;
            return;
        }
        [ForceUnroll] for (uint f = 0; f < KF; f++) fc[f] = overFixed(fc[f], c);
    }

    float4 mean() {  // the sum (at most 2^30) over 64, rounded half up: at most 2^24, exact as a float
        uint4 acc = uint4(0u);
        [ForceUnroll] for (uint f = 0; f < KF; f++) acc = acc + popc2(fm[f]) * fc[f];
        return float4((acc + uint4(32u)) >> 6) * kInvFixedOne;
    }
};

// A pixel's place in its group and wide tile.
struct Site {
    uint tile;      // wide-tile index, or ~0u when the group's slot has no tile
    uint lx, ly;    // within the wide tile
    uint px, py;    // in the frame
};

Site site(uint3 gid, uint lid, uint listBase, uint listN) {
    Uniforms U = gR.u;
    uint ww = U.wide_w, tpw = 64u / ww;
    uint slot = lid / (ww * 4u), local = lid - slot * ww * 4u;
    Site s;
    s.lx = local % ww;
    s.ly = local / ww;
    uint li = (gid.y * 65535u + gid.x) * tpw + slot;
    s.tile = li < listN ? gR.words[listBase + li] : ~0u;
    uint t = s.tile == ~0u ? 0u : s.tile;
    s.px = (t % U.tiles_x) * ww + s.lx;
    s.py = (t / U.tiles_x) * 4u + s.ly;
    return s;
}

void store<let ENTITY : bool>(Site s, float4 c, Points p) {
    Uniforms U = gR.u;
    if (s.px >= U.width || s.py >= U.height) return;
    uint i = s.py * U.width + s.px;
    float4 b = float4(1.0) - p.t;
    gR.overlay[U.out_base + i] = uint4(f2h(c.x) | (f2h(c.y) << 16), f2h(c.z) | (f2h(c.w) << 16),
                                       f2h(b.x) | (f2h(b.y) << 16), f2h(b.z) | (f2h(b.w) << 16));
    if (ENTITY) gE.entity[i] = p.entity;
}

// One command's coverage of this pixel: cov in [0, 1], the 3D sample bits, and for a mask the
// 64-sample mask itself.
struct Cover {
    float cov;
    uint cov255;  // an alpha command's coverage byte; 255 for a fill
    uint bits;
    uint2 M;
};

Cover cover(uint op, uint w, uint ly, uint col, uint sampleBits) {
    Cover c;
    c.cov = 1.0;
    c.cov255 = 255u;
    c.bits = 15u;
    c.M = uint2(0xFFFFFFFFu);
    if (op == kOpMask) {
        uint b = w + (col * 4u + ly) * 2u;
        c.M = uint2(gR.words[b], gR.words[b + 1u]);
        c.bits = 0u;
        [ForceUnroll] for (uint k = 0; k < 4; k++) c.bits |= maskBit(c.M, (sampleBits >> (8u * k)) & 255u) << k;
        c.cov = float(popc2(c.M)) * kInvSamples;
    } else if (op == kOpAlpha) {
        uint aw = gR.words[w + col * 2u], bw = gR.words[w + col * 2u + 1u];
        c.cov255 = (aw >> (8u * ly)) & 255u;
        c.cov = float(c.cov255) * kInv255;
        c.bits = (bw >> (4u * ly)) & 15u;
    }
    return c;
}

// One pixel's state over its wide tile's commands.
struct Pixel<let COMPLEX : bool> {
    bool frag;      // a complex 4 x 4 tile: fragments; otherwise one fragment composited as alphas
    uint lx, ly, dbase, sampleBits;
    float4 fc;      // the single fragment
    Fragments F;
    Points P;

    [mutating] void apply(uint w0, uint off, Paint p) {
        uint op = w0 & 15u, x0 = (w0 >> 4) & 63u, x1 = (w0 >> 10) & 63u;
        if (lx < x0 || lx > x1) return;
        Cover cv = cover(op, dbase + off, ly, lx - x0, sampleBits);
        bool opaque = (p.flags & kPaintOpaque) != 0u;
        if (!COMPLEX || !frag) {
            float4 cc = p.color * cv.cov;
            fc = (opaque && cv.cov >= 1.0) ? cc : over(fc, cc);
        } else if (op == kOpMask) {
            F.applyMask(cv.M, p.fixed, opaque);
        } else {  // coverage as a byte: (c * cov255) / 255, rounded half up
            F.applyAll((p.fixed * cv.cov255 + uint4(127u)) / 255u, opaque && cv.cov255 == 255u);
        }
        P.update(p, cv.bits);
    }
};

// The commands of the pixel's wide tile, in paint order.
void resolveTile<let COMPLEX : bool, let ENTITY : bool>(uint3 gid, uint lid, uint listBase, uint listN) {
    Uniforms U = gR.u;
    Site s = site(gid, lid, listBase, listN);
    uint start = 0u, count = 0u;
    Pixel<COMPLEX> px;
    px.lx = s.lx;
    px.ly = s.ly;
    px.dbase = 0u;
    px.sampleBits = U.sample_bits;
    px.frag = false;
    px.fc = float4(0.0);
    px.P.t = float4(1.0);
    px.P.entity = 0u;
    if (s.tile != ~0u) {
        uint tb = U.tile_base + 4u * s.tile;
        start = gR.words[tb];
        count = gR.words[tb + 1u];
        px.dbase = U.data_base + gR.words[tb + 2u];
        px.frag = COMPLEX && ((gR.words[tb + 3u] >> (s.lx / 4u)) & 1u) != 0u;
    }
    if (COMPLEX) px.F.reset();
    if (U.wide_w == 64u) {
        // One tile per group, so `count` is the group's: commands and their paints are staged in
        // group memory a chunk at a time.
        for (uint c0 = 0u; c0 < count; c0 += kChunk) {
            uint n = min(kChunk, count - c0);
            GroupMemoryBarrierWithGroupSync();
            for (uint k = lid; k < 2u * n; k += kGroup) sh_cmd[k] = gR.words[U.cmd_base + 2u * (start + c0) + k];
            GroupMemoryBarrierWithGroupSync();
            for (uint k = lid; k < n; k += kGroup) sh_paint[k] = gR.paints[U.paint_base + (sh_cmd[2u * k] >> 16)];
            GroupMemoryBarrierWithGroupSync();
            for (uint ci = 0u; ci < n; ci++) px.apply(sh_cmd[2u * ci], sh_cmd[2u * ci + 1u], sh_paint[ci]);
        }
    } else {
        for (uint ci = 0u; ci < count; ci++) {
            uint cb = U.cmd_base + 2u * (start + ci);
            uint w0 = gR.words[cb];
            px.apply(w0, gR.words[cb + 1u], gR.paints[U.paint_base + (w0 >> 16)]);
        }
    }
    if (s.tile == ~0u) return;
    store<ENTITY>(s, px.frag ? px.F.mean() : px.fc, px.P);
}

[shader("compute")]
[numthreads(256, 1, 1)]
void resolve_simple(uint3 gid : SV_GroupID, uint lid : SV_GroupIndex) {
    resolveTile<false, false>(gid, lid, gR.u.simple_base, gR.u.simple_n);
}

[shader("compute")]
[numthreads(256, 1, 1)]
void resolve_complex(uint3 gid : SV_GroupID, uint lid : SV_GroupIndex) {
    resolveTile<true, false>(gid, lid, gR.u.complex_base, gR.u.complex_n);
}

[shader("compute")]
[numthreads(256, 1, 1)]
void resolve_simple_entity(uint3 gid : SV_GroupID, uint lid : SV_GroupIndex) {
    resolveTile<false, true>(gid, lid, gR.u.simple_base, gR.u.simple_n);
}

[shader("compute")]
[numthreads(256, 1, 1)]
void resolve_complex_entity(uint3 gid : SV_GroupID, uint lid : SV_GroupIndex) {
    resolveTile<true, true>(gid, lid, gR.u.complex_base, gR.u.complex_n);
}
