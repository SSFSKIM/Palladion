// In-world 2D content of Tier 1 (FD10; snapshot.fbs InWorldCard): each Draw2D of a card is a quad on
// the card's plane whose coverage is the area of the path inside the pixel's footprint, riding the
// transparency pass with alpha = paint alpha x coverage and sub-element = its position in the card's
// draws. Included by tier1_card_build (abuf_px_cs) and tier1_tile (tile), so both variants shade a card
// fragment alike.
//
// Coverage (K6.h) is the exact area of the glyph's path inside the pixel's footprint on the card,
// first-order: the parallelogram P = {at + s dX + t dY : |s|, |t| <= 1/2}, `at` the path-local point at
// the pixel's centre and dX, dY its derivatives per pixel, all from the card's pixel map (internal.h,
// card_pixel_map) and the glyph's inverse map, so neither the rasteriser's interpolation nor its
// quad differences enter. Each curve, monotone in y (slug.cpp), adds the integral of F(x(t), y(t)) y'(t),
// F(x, y) the length of P's slice at height y left of x: a curve right of P adds P's area between its
// end heights (footArea), one left of it nothing, and one that crosses an edge of P the edge-wise form
// F = -o sum_e sgn(dy_e) [y in e] ramp(x - x_e(y)) (footEdge). Each switch is between two values equal
// but for rounding, so coverage is continuous in the card's pose: no discrete choice decides a pixel.
// Its error against the exact area of the true footprint (the pixel's square through the card's
// homography) is the parallelogram's, which is exact for an affine view and grows only near edge-on
// (tier1.h, Cards).
//
// The curve data, the horizontal bands and the walk of a band's curves by descending largest x with its
// break are Slug's (Lengyel, JCGT 6(2), 2017), ported from the reference pixel shader:
//   Reference pixel shader for the Slug algorithm. This code is made available under the MIT
//   License. Copyright 2017, by Eric Lengyel. (https://github.com/EricLengyel/Slug, MIT OR
//   Apache-2.0; NOTICE: "Slug shader code Copyright 2017 by Eric Lengyel." The patent on the
//   algorithm is dedicated to the public domain.) The MIT License's full text, with that notice, is
//   in LICENSE-Slug.txt beside this file.
// Changes from the reference: curves and bands come from linear storage buffers (one float4 pair a
// curve, band headers and lists as words) instead of textures; both fill rules; no SLUG_WEIGHT. K6.h:
// the coverage is the footprint's area above, not the reference's two rays (slugRootCode,
// slugSolveHoriz, slugSolveVert, slugCoverage and the sub-pixel grid of K6.b are gone); the walk covers
// every band the footprint spans, each over its own heights; curves are monotone in y; vertical bands
// are not built. The CPU builds the data (cpp/render/tier1/src/slug.cpp).
#pragma once
#include "tier1_geometry.slang"
#include "tier1_depth.slang"

// One Draw2D of a card at the frame (tier1 internal.h CardGlyph).
struct CardGlyph {
    float4 xf;     // a, b, c, d of the path-local -> card-plane affine map (x' = a x + c y + e, y' = b x + d y + f)
    float4 xfe;    // e, f; 0, 0
    float4 inv;    // the inverse of xf's linear part: card plane (less e, f) -> path-local
    float4 box;    // the quad in path-local units: x0, y0, x1, y1 (the curves' bounds, padded)
    float4 band;   // horizontal bands: index = y scale + offset (scale, offset); band j from y0 + j h (y0, h)
    float4 color;  // rgb: display-linear (DisplayReferred) or the base colour (SceneReferred); a: paint alpha x opacity
    uint4 loc;     // x: the first curve; y: the first band word; z: horizontal bands
    uint4 meta;    // x: the card's draw; y: the sub-element; z: 1 even-odd, 0 non-zero
};

struct CardParams {
    StructuredBuffer<CardGlyph> glyphs;
    StructuredBuffer<float4> curves;   // two a curve: (x1, y1, x2, y2), (x3, y3, 0, 0)
    StructuredBuffer<uint> words;      // band headers (count, offset) then lists of curve indices
};
ParameterBlock<CardParams> gCard;

// A coverage within this of 0 or 1 is 0 or 1. Where no curve enters the pixel's footprint the exact
// coverage is 0 or 1, and cardCoverage's sum gets there by cancellation: each curve right of P adds P's
// area below its two end heights with opposite signs, and over closed contours they cancel (or leave
// the whole area). Computed, they leave a residue of rounding, about 1e-7 in a plain float sum, and a
// fragment of any stored alpha adds a layer and claims the pixel's entity (tier1_list.slang's under),
// so without the snap a glyph would claim pixels it does not cover, differently on each backend. The
// ends go through one vector expression (footArea: equal heights give equal bits) and a compensated
// sum, whose error is at most about m^3 u^2 of P's area for m terms (two a curve; u = 2^-24): under a
// quarter of 2^-14 for up to 800 curves in the bands a footprint spans (the build puts no cap on a
// band's curves; a typeset glyph has tens; tier1_test.cpp's Tier1CardCoverage holds 800 in float32).
// What is left are fragments whose exact coverage lies within rounding of 2^-14 or 1 - 2^-14, or that a
// curve enters by less than rounding (an edge within float resolution of the footprint's boundary);
// 2^-14 is below what one code of a stored half shows.
static const float kCardCoverageSnap = 1.0 / 16384.0;

// The area of P (normalized: P spans [-1/2, 1/2] in both axes, |det| in all) below heights y.x and
// y.y: P's slice width rises linearly over [-1/2, -m], is wmax to m, and falls over [m, 1/2]. Both of a
// curve's ends go through this one vector expression, so a height gives the same bits wherever it is
// evaluated (the ends of two joined curves, a band's edge in two bands), lane for lane, whatever a
// compiler contracts: cardCoverage's sum relies on it.
[ForceInline]
float2 footArea(float2 y, float m, float wmax, float k, float total) {
    float2 s = clamp(y + 0.5, 0.0, 1.0);
    float2 h = min(s, 1.0 - s);
    float r = 0.5 - m;
    float2 base = select(h <= r, k * h * h, wmax * (r * 0.5 + (h - r)));
    return select(s <= 0.5, base, total - base);
}

// t at which a curve monotone in y reaches height Y, clamped to [0, 1] (y(t) = a t^2 + b t + c0, y(1) = y1).
[ForceInline]
float footT(float a, float b, float c0, float y1, float Y) {
    float lo = min(c0, y1), hi = max(c0, y1);
    if (Y <= lo) return c0 <= y1 ? 0.0 : 1.0;
    if (Y >= hi) return c0 <= y1 ? 1.0 : 0.0;
    precise float c = c0 - Y;
    precise float t;
    if (abs(a) <= 1e-7 * abs(b)) {
        t = -c / b;
    } else {
        precise float bb = b * b;
        precise float ac4 = 4.0 * a * c;
        precise float q = -0.5 * (b + (b >= 0.0 ? 1.0 : -1.0) * sqrt(max(bb - ac4, 0.0)));
        precise float t1 = q / a;
        precise float t2 = c / q;
        t = abs(t2 - 0.5) < abs(t1 - 0.5) ? t2 : t1;
    }
    return clamp(t, 0.0, 1.0);
}

// The integral of ramp(x(t) - x_e(y(t))) y'(t) over the t where y(t) lies in [ylo, yhi] and on the
// edge (vi, vj), x_e its line, for the curve (x, y)(t) = A t^2 + B t + C, evaluated about the
// interval's start so that an edge near horizontal (a steep slope over a short height) loses nothing
// to cancellation. `crossed`: set when the curve crosses the edge inside the interval (not at its ends:
// a curve through a vertex is classified by footSide).
[ForceInline]
float footEdge(float2 A, float2 B, float2 C, float y1, float2 vi, float2 vj, float ylo, float yhi, inout bool crossed) {
    float dy = vj.y - vi.y;
    if (abs(dy) <= 1e-12) return 0.0;
    float lo = max(min(vi.y, vj.y), ylo), hi = min(max(vi.y, vj.y), yhi);
    if (!(hi > lo)) return 0.0;
    float ta = footT(A.y, B.y, C.y, y1, lo), tb = footT(A.y, B.y, C.y, y1, hi);
    float t0 = min(ta, tb), t1 = max(ta, tb);
    if (!(t1 > t0)) return 0.0;
    float al = (vj.x - vi.x) / dy;
    float2 p = (A * t0 + B) * t0 + C;
    float2 dp = A * (2.0 * t0) + B;
    float g0 = (p.x - vi.x) - al * (p.y - vi.y);
    float g1 = dp.x - al * dp.y;
    float g2 = A.x - al * A.y;
    float y0 = dp.y, yA = 2.0 * A.y;  // y'(t0 + u) = y0 + yA u
    float L = t1 - t0;
    float r1 = L, r2 = L;
    if (abs(g2) <= 1e-7 * abs(g1)) {
        if (g1 != 0.0) {
            float u = -g0 / g1;
            crossed = crossed || (u > 0.0 && u < L);
            r1 = clamp(u, 0.0, L);
            r2 = r1;
        }
    } else {
        float D = g1 * g1 - 4.0 * g2 * g0;
        if (D >= 0.0) {
            float q = -0.5 * (g1 + (g1 >= 0.0 ? 1.0 : -1.0) * sqrt(D));
            float u1 = q / g2, u2 = q != 0.0 ? g0 / q : u1;
            crossed = crossed || (u1 > 0.0 && u1 < L) || (u2 > 0.0 && u2 < L);
            r1 = clamp(min(u1, u2), 0.0, L);
            r2 = clamp(max(u1, u2), 0.0, L);
        }
    }
    float c0 = g0 * y0, c1 = (g0 * yA + g1 * y0) * 0.5, c2 = (g1 * yA + g2 * y0) * (1.0 / 3.0), c3 = g2 * yA * 0.25;
    float h1 = (((c3 * r1 + c2) * r1 + c1) * r1 + c0) * r1;
    float h2 = (((c3 * r2 + c2) * r2 + c1) * r2 + c0) * r2;
    float h3 = (((c3 * L + c2) * L + c1) * L + c0) * L;
    float m0 = r1 * 0.5, m1 = (r1 + r2) * 0.5, m2 = (r2 + L) * 0.5;
    float sum = 0.0;
    if ((g2 * m0 + g1) * m0 + g0 > 0.0) sum += h1;
    if ((g2 * m1 + g1) * m1 + g0 > 0.0) sum += h2 - h1;
    if ((g2 * m2 + g1) * m2 + g0 > 0.0) sum += h3 - h2;
    return sum;
}

// The x of P's edge (vi, vj) at height y, and whether the edge spans y.
[ForceInline]
bool footSlice(float2 vi, float2 vj, float y, out float x) {
    x = 0.0;
    if (vj.y == vi.y || y < min(vi.y, vj.y) || y > max(vi.y, vj.y)) return false;
    precise float s = (y - vi.y) * (vj.x - vi.x) / (vj.y - vi.y);
    precise float xs = vi.x + s;
    x = xs;
    return true;
}

// Where a curve that crosses no edge of P inside an edge's interval lies at height y: -1 left of P's
// slice there, 1 right of it, 0 inside it (y(t) = A.y t^2 + B.y t + C.y, its end at y1). The point and
// the slice's ends are precise (footT's and footSlice's arithmetic too), which fixes these statements'
// rounding on Vulkan (NoContraction); Slang emits nothing for precise on Metal, where they may still
// contract. Either way the sides this branch chooses between agree but for rounding, so a difference
// between two compilations moves a coverage's last bits only (issue #2).
[ForceInline]
int footSide(float2 A, float2 B, float2 C, float y1, float2 V0, float2 V1, float2 V2, float2 V3, float y) {
    float t = footT(A.y, B.y, C.y, y1, y);
    precise float pa = A.x * t + B.x;
    precise float px = pa * t + C.x;
    float xl = 1e30, xr = -1e30, x;
    if (footSlice(V0, V1, y, x)) { xl = min(xl, x); xr = max(xr, x); }
    if (footSlice(V1, V2, y, x)) { xl = min(xl, x); xr = max(xr, x); }
    if (footSlice(V2, V3, y, x)) { xl = min(xl, x); xr = max(xr, x); }
    if (footSlice(V3, V0, y, x)) { xl = min(xl, x); xr = max(xr, x); }
    return xl <= xr && px <= xl ? -1 : xl <= xr && px >= xr ? 1 : 0;
}

// The coverage of glyph g's path over the footprint of the pixel at path-local `at`, d = (dX, dY) its
// derivatives per pixel (P above). P is first sheared along x by the least-squares slope k of its two
// sides, x' = x - k (y - at.y), which keeps horizontal lines (so the bands and their order hold) and
// turns a long thin P near edge-on into one near the axes, then normalized to [-1/2, 1/2] on both axes.
// A curve that meets P's strip of heights but crosses no edge of P inside an edge's interval keeps its
// side of P between P's vertex heights (-1/2, -m, m, 1/2), so one point of it on each such piece of the
// strip classifies it: left on every piece (nothing), right on every piece (P's area between its
// heights, as footArea's), else inside (the edge-wise form, which also takes a curve through a vertex):
// a curve that never enters P adds exactly what one wholly right or left of it adds, so a pixel that no
// curve enters is 0 or 1 by construction, not by cancellation.
[ForceInline]
float cardCoverage(CardGlyph g, float2 at, float4 d) {
    float2 a0 = d.xy, b0 = d.zw;
    float sc = max(max(abs(a0.x), abs(a0.y)), max(abs(b0.x), abs(b0.y)));
    if (!(sc > 0.0)) return 0.0;
    float2 an = a0 / sc, bn = b0 / sc;  // the shear's slope from derivatives of order 1, whatever the path's units
    float den = an.y * an.y + bn.y * bn.y;
    if (!(den > 0.0)) return 0.0;  // derivatives whose y parts are below 2^-63 of the largest: tier1.h, Limits
    float ks = (an.x * an.y + bn.x * bn.y) / den;
    float2 as = float2(a0.x - ks * a0.y, a0.y), bs = float2(b0.x - ks * b0.y, b0.y);
    float2 h = max(float2(abs(as.x) + abs(bs.x), abs(a0.y) + abs(b0.y)), float2(1e-30, 1e-30));
    float2 ih = 1.0 / h;
    float hx = 0.5 * (abs(a0.x) + abs(b0.x));  // P's half width before the shear: the lists' order is in x
    float2 a = as * ih, b = bs * ih;
    float det = a.x * b.y - a.y * b.x;
    float adet = abs(det);
    if (!(adet > 0.0)) return 0.0;
    float o = det > 0.0 ? 1.0 : -1.0;
    float m = abs(abs(a.y) - abs(b.y)) * 0.5;
    float wmax = adet / (0.5 + m);
    float r = 0.5 - m;
    float kk = r > 0.0 ? wmax / (2.0 * r) : 0.0;
    float2 V0 = (-a - b) * 0.5, V1 = (a - b) * 0.5, V2 = (a + b) * 0.5, V3 = (b - a) * 0.5;
    float s0 = V1.y > V0.y ? 1.0 : -1.0, s1 = V2.y > V1.y ? 1.0 : -1.0, s2 = V3.y > V2.y ? 1.0 : -1.0, s3 = V0.y > V3.y ? 1.0 : -1.0;

    int nh = int(g.loc.z);
    float yl = at.y - 0.5 * h.y, yh = at.y + 0.5 * h.y;
    int j0 = clamp(int(yl * g.band.x + g.band.y), 0, nh - 1);
    int j1 = clamp(int(yh * g.band.x + g.band.y), 0, nh - 1);
    uint words = g.loc.y;
    float Ks = 0.0, Ke = 0.0;  // K = Ks + Ke, compensated (cardTwoSum)
    for (int j = j0; j <= j1; ++j) {  // at most the glyph's bands (slug.cpp: 8)
        float Ylo = j == j0 ? -0.5 : (g.band.z + float(j) * g.band.w - at.y) * ih.y;
        float Yhi = j == j1 ? 0.5 : (g.band.z + float(j + 1) * g.band.w - at.y) * ih.y;
        uint count = gCard.words[words + uint(j) * 2u];
        uint list = words + gCard.words[words + uint(j) * 2u + 1u];
        for (uint q = 0u; q < count; ++q) {
            uint c = (g.loc.x + gCard.words[list + q]) * 2u;
            float4 p12 = gCard.curves[c] - float4(at, at);
            float2 p3 = gCard.curves[c + 1u].xy - at;
            if (max(max(p12.x, p12.z), p3.x) < -hx) break;  // this and every later curve lies left of P
            float2 q1 = float2((p12.x - ks * p12.y) * ih.x, p12.y * ih.y);
            float2 q2 = float2((p12.z - ks * p12.w) * ih.x, p12.w * ih.y);
            float2 q3 = float2((p3.x - ks * p3.y) * ih.x, p3.y * ih.y);
            float ymin = min(q1.y, q3.y), ymax = max(q1.y, q3.y);  // monotone in y
            if (ymax <= Ylo || ymin >= Yhi) continue;
            if (max(max(q1.x, q2.x), q3.x) < -0.5) continue;
            // Right of P: P's area between the curve's end heights, its two ends added as they are (not their
            // difference), so that over a contour right of P they cancel exactly in the compensated sum.
            float2 fa = footArea(clamp(float2(q3.y, q1.y), Ylo, Yhi), m, wmax, kk, adet);
            if (min(min(q1.x, q2.x), q3.x) >= 0.5) {
                cardTwoSum(Ks, Ke, fa.x);
                cardTwoSum(Ks, Ke, -fa.y);
                continue;
            }
            float2 A = q1 - q2 * 2.0 + q3, B = (q2 - q1) * 2.0, C = q1;
            bool crossed = false;
            float e = footEdge(A, B, C, q3.y, V0, V1, Ylo, Yhi, crossed) * s0 + footEdge(A, B, C, q3.y, V1, V2, Ylo, Yhi, crossed) * s1 +
                      footEdge(A, B, C, q3.y, V2, V3, Ylo, Yhi, crossed) * s2 + footEdge(A, B, C, q3.y, V3, V0, Ylo, Yhi, crossed) * s3;
            if (!crossed) {
                float lo = max(ymin, Ylo), hi = min(ymax, Yhi);
                int side = 2;  // 2: none seen yet; -1 left, 1 right, 0 inside or mixed
                for (int k = 0; k < 3; ++k) {
                    float plo = max(lo, k == 0 ? -0.5 : k == 1 ? -m : m), phi = min(hi, k == 0 ? -m : k == 1 ? m : 0.5);
                    if (!(phi > plo)) continue;
                    int sd = footSide(A, B, C, q3.y, V0, V1, V2, V3, (plo + phi) * 0.5);
                    side = side == 2 || side == sd ? sd : 0;
                }
                if (side == -1) continue;
                if (side == 1) {
                    cardTwoSum(Ks, Ke, fa.x);
                    cardTwoSum(Ks, Ke, -fa.y);
                    continue;
                }
            }
            cardTwoSum(Ks, Ke, -o * e);
        }
    }
    precise float K = Ks + Ke;
    float coverage = abs(K) / adet;
    coverage = g.meta.z != 0u ? 1.0 - abs(1.0 - frac(coverage * 0.5) * 2.0) : saturate(coverage);
    return coverage < kCardCoverageSnap ? 0.0 : coverage > 1.0 - kCardCoverageSnap ? 1.0 : coverage;
}

// The path-local point of glyph g at the centre of pixel p and its derivatives per pixel in x and y,
// from the card's pixel map's rows m0, m1, m2 (internal.h, card_pixel_map), which take the pixel's
// offset from the card's anchor pixel (its bits as card_depth_plane's): small integers, exact, so the
// map is evaluated about the card rather than about the frame's corner. False where the map puts the
// pixel behind the camera or the card is edge-on (a map of zeros).
[ForceInline]
bool cardFootprint(CardGlyph g, float3 m0, float3 m1, float3 m2, uint anchor, int2 p, out float2 at, out float4 d) {
    at = float2(0.0, 0.0);
    d = float4(0.0, 0.0, 0.0, 0.0);
    float2 o = float2(float(p.x - int(anchor & 0xFFFFu)), float(p.y - int(anchor >> 16)));
    float w = m2.x * o.x + m2.y * o.y + m2.z;
    if (!(w > 0.0)) return false;
    float iw = 1.0 / w;
    float cx = (m0.x * o.x + m0.y * o.y + m0.z) * iw, cy = (m1.x * o.x + m1.y * o.y + m1.z) * iw;
    float4 j = float4(m0.x - cx * m2.x, m1.x - cy * m2.x, m0.y - cx * m2.y, m1.y - cy * m2.y) * iw;  // d(cx, cy)/dX, d(cx, cy)/dY
    float2 c = float2(cx - g.xfe.x, cy - g.xfe.y);
    at = float2(g.inv.x * c.x + g.inv.z * c.y, g.inv.y * c.x + g.inv.w * c.y);
    d = float4(g.inv.x * j.x + g.inv.z * j.y, g.inv.y * j.x + g.inv.w * j.y, g.inv.x * j.z + g.inv.z * j.w, g.inv.y * j.z + g.inv.w * j.w);
    return true;
}

// The pixel map of card draw `draw` and its anchor, from its plane record (the list variant reads them
// per fragment; the tile variant's vertex passes them flat, tier1_tile.slang).
[ForceInline]
void cardPixelMap(uint draw, out float3 m0, out float3 m1, out float3 m2, out uint anchor) {
    DrawRec q = gScene.draws[gScene.draws[draw].meta.w];
    m0 = q.model[0].xyz;
    m1 = q.model[1].xyz;
    m2 = q.model[2].xyz;
    anchor = asuint(q.mvp[2].z);
}

struct CardVSOut {
    float4 pos : SV_Position;
    float3 world : WORLDPOS;
    nointerpolation uint glyph : GLYPHIDX;
};

// Six vertices a glyph (two triangles over its quad), vertex v of glyph v / 6: the vertex range of a
// card's glyphs is the range of its records, times six. Both variants' card vertex (vsCard; tile's
// vsTileCard adds the card's plane and pixel map).
[ForceInline]
CardVSOut cardVertex(uint vid) {
    uint gi = vid / 6u;
    uint k = vid % 6u;
    CardGlyph g = gCard.glyphs[gi];
    uint corner = (k == 0u || k == 3u) ? 0u : k == 1u ? 1u : (k == 2u || k == 4u) ? 2u : 3u;
    float2 l = float2(corner == 0u || corner == 3u ? g.box.x : g.box.z, corner < 2u ? g.box.y : g.box.w);
    float3 q = float3(g.xf.x * l.x + g.xf.z * l.y + g.xfe.x, g.xf.y * l.x + g.xf.w * l.y + g.xfe.y, 0.0);
    DrawRec d = gScene.draws[g.meta.x];
    CardVSOut o;
    o.pos = mulCols(d.mvp, q, 1.0);
    o.world = mulCols(d.model, q, 1.0).xyz;
    o.glyph = gi;
    return o;
}

[shader("vertex")]
CardVSOut vsCard(uint vid : SV_VulkanVertexID) { return cardVertex(vid); }

// A card fragment's premultiplied colour (display-linear, or pre-exposed radiance lit as a surface
// of the paint's colour with the card's normal, roughness 1 and no metal), alpha = paint alpha x
// coverage of pixel p; m0, m1, m2 and anchor the card's pixel map. A glyph whose
// path-to-card map mirrors (negative determinant) has its quad wound the other way, so the
// rasteriser's facing is turned back to the card's before lighting.
[ForceInline]
float4 cardColour<let NL : int>(uint gi, int2 p, float3 m0, float3 m1, float3 m2, uint anchor, float3 world, bool front) {
    CardGlyph g = gCard.glyphs[gi];
    float2 at;
    float4 d;
    float a = cardFootprint(g, m0, m1, m2, anchor, p, at, d) ? g.color.a * cardCoverage(g, at, d) : 0.0;
    DrawRec r = gScene.draws[g.meta.x];
    if ((r.meta.x & kFlagDisplay) != 0) return float4(g.color.rgb * a, a);
    r.base = float4(g.color.rgb, 1.0);
    bool mirrored = g.xf.x * g.xf.w - g.xf.z * g.xf.y < 0.0;
    return float4(sceneRadiance<NL>(r, world, r.normal[2].xyz, front != mirrored) * a, a);
}

// The depth of card draw `draw`'s plane at the centre of pixel p, and its slopes per pixel: (z, A, B)
// (tier1_depth.slang's cardPlaneDepth says why and how).
[ForceInline]
float3 cardDepth(uint draw, int2 p) {
    DrawRec q = gScene.draws[gScene.draws[draw].meta.w];  // the card's depth plane, in that record's mvp
    return cardPlaneDepth(q.mvp[0], q.mvp[1], q.mvp[2], q.mvp[3], p);
}

// Whether a card fragment adds a layer: its premultiplied colour or its alpha, as the layer stores
// them (halves), is not zero. A layer whose alpha rounds to zero still adds its radiance (a faint card
// of high radiance). Both variants decide by this, at this precision; whether the layer is an entity
// (FD5) is decided by its stored alpha alone, when the list is composited (tier1_list.slang's under).
[ForceInline]
bool cardLayerKept(float4 c) { return ((f2h(c.r) | f2h(c.g) | f2h(c.b) | f2h(c.a)) & 0x7fffu) != 0u; }
