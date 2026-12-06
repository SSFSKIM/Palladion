#define STB_TRUETYPE_IMPLEMENTATION
#include "slug_build.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace slug {

uint16_t floatToHalf(float f) {
    uint32_t x = std::bit_cast<uint32_t>(f);
    uint32_t sign = (x >> 16) & 0x8000u;
    uint32_t fexp = (x >> 23) & 0xFFu;
    uint32_t mant = x & 0x7FFFFFu;
    if (fexp == 0xFF) return uint16_t(sign | 0x7C00u | (mant ? 0x200u : 0u));
    int32_t e = int32_t(fexp) - 127 + 15;
    if (e >= 31) return uint16_t(sign | 0x7C00u);
    if (e <= 0) {
        if (e < -10) return uint16_t(sign);
        mant |= 0x800000u;
        int shift = 14 - e;
        uint32_t h = mant >> shift, rem = mant & ((1u << shift) - 1), mid = 1u << (shift - 1);
        if (rem > mid || (rem == mid && (h & 1))) ++h;
        return uint16_t(sign | h);
    }
    uint32_t h = (uint32_t(e) << 10) | (mant >> 13), rem = mant & 0x1FFFu;
    if (rem > 0x1000u || (rem == 0x1000u && (h & 1))) ++h;  // carry into the exponent is correct rounding
    return uint16_t(sign | h);
}

float halfToFloat(uint16_t h) {
    uint32_t sign = uint32_t(h & 0x8000u) << 16, e = (h >> 10) & 31u, m = h & 0x3FFu;
    if (e == 0) {
        float v = std::ldexp(float(m), -24);
        return sign ? -v : v;
    }
    if (e == 31) return std::bit_cast<float>(sign | 0x7F800000u | (m << 13));
    return std::bit_cast<float>(sign | ((e - 15 + 127) << 23) | (m << 13));
}

static float q(float v) { return halfToFloat(floatToHalf(v)); }

bool SlugFont::load(const std::string& path, std::string* err) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) { if (err) *err = "cannot open font " + path; return false; }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    ttf_.resize(size_t(n));
    bool ok = fread(ttf_.data(), 1, ttf_.size(), f) == ttf_.size();
    fclose(f);
    if (!ok || !stbtt_InitFont(&font, ttf_.data(), stbtt_GetFontOffsetForIndex(ttf_.data(), 0))) {
        if (err) *err = "cannot parse font " + path;
        return false;
    }
    emScale = stbtt_ScaleForMappingEmToPixels(&font, 1.0f);
    return true;
}

const GlyphInfo& SlugFont::glyph(int cp) {
    auto it = cache_.find(cp);
    if (it != cache_.end()) return it->second;
    GlyphInfo& gi = cache_[cp];
    build(cp, gi);
    return gi;
}

float SlugFont::advance(int cp) const {
    int adv = 0, lsb = 0;
    stbtt_GetCodepointHMetrics(&font, cp, &adv, &lsb);
    return float(adv) * emScale;
}

float SlugFont::capHeight() const {
    int x0, y0, x1, y1;
    return stbtt_GetCodepointBox(&font, 'H', &x0, &y0, &x1, &y1) ? float(y1) * emScale : 0.0f;
}

float SlugFont::kern(int a, int b) const { return float(stbtt_GetCodepointKernAdvance(&font, a, b)) * emScale; }

namespace {
struct P2 { float x, y; };
struct Curve { P2 p1, p2, p3; };
inline bool same(P2 a, P2 b) { return a.x == b.x && a.y == b.y; }
inline float cmaxX(const Curve& c) { return std::max({c.p1.x, c.p2.x, c.p3.x}); }
inline float cminX(const Curve& c) { return std::min({c.p1.x, c.p2.x, c.p3.x}); }
inline float cmaxY(const Curve& c) { return std::max({c.p1.y, c.p2.y, c.p3.y}); }
inline float cminY(const Curve& c) { return std::min({c.p1.y, c.p2.y, c.p3.y}); }
}  // namespace

void SlugFont::build(int cp, GlyphInfo& gi) {
    gi.record = uint32_t(glyphs.size());
    gi.glyphIndex = stbtt_FindGlyphIndex(&font, cp);
    buildOrder.push_back(cp);

    // 1. Outline -> contours of quadratic curves in half-quantized em space.
    std::vector<std::vector<Curve>> contours;
    stbtt_vertex* v = nullptr;
    int nv = stbtt_GetGlyphShape(&font, gi.glyphIndex, &v);
    P2 pen{0, 0}, start{0, 0};
    auto em = [&](int x, int y) { return P2{q(float(x) * emScale), q(float(y) * emScale)}; };
    auto closeContour = [&]() {
        if (!contours.empty() && !contours.back().empty() && !same(pen, start))
            contours.back().push_back({pen, start, start});
        pen = start;
    };
    for (int i = 0; i < nv; ++i) {
        const stbtt_vertex& s = v[i];
        if (s.type == STBTT_vmove) {
            closeContour();
            contours.emplace_back();
            pen = start = em(s.x, s.y);
        } else if (s.type == STBTT_vline) {
            P2 p = em(s.x, s.y);
            if (!same(p, pen)) contours.back().push_back({pen, p, p});
            pen = p;
        } else if (s.type == STBTT_vcurve) {
            P2 c = em(s.cx, s.cy), p = em(s.x, s.y);
            if (!(same(p, pen) && same(c, pen))) contours.back().push_back({pen, c, p});
            pen = p;
        } else {
            fprintf(stderr, "slug: cubic outlines are not supported (codepoint U+%04X)\n", cp);
            exit(2);
        }
    }
    closeContour();
    stbtt_FreeShape(&font, v);
    std::erase_if(contours, [](const std::vector<Curve>& c) { return c.empty(); });

    // 2. Curve texels. loc[i] = (x,y) of curve i's first texel.
    std::vector<Curve> curves;
    std::vector<std::pair<uint16_t, uint16_t>> loc;
    auto curveTexel = [&](uint32_t x, uint32_t y) { return &curveTexels[(size_t(y) * kTexWidth + x) * 4]; };
    auto curveRow = [&]() { curveTexels.resize(size_t(curveY_ + 1) * kTexWidth * 4, 0); };
    if (curveTexels.empty()) curveRow();
    for (const auto& contour : contours) {
        bool continuing = false;
        for (const Curve& c : contour) {
            if (!continuing || curveX_ >= kTexWidth) {
                if (curveX_ + 2 > kTexWidth) { ++curveY_; curveX_ = 0; curveRow(); }
                uint16_t* t = curveTexel(curveX_, curveY_);
                t[0] = floatToHalf(c.p1.x); t[1] = floatToHalf(c.p1.y);
                ++curveX_;
            }
            uint16_t* t = curveTexel(curveX_ - 1, curveY_);  // holds p1 in .xy already (shared endpoint)
            t[2] = floatToHalf(c.p2.x); t[3] = floatToHalf(c.p2.y);
            loc.push_back({uint16_t(curveX_ - 1), uint16_t(curveY_)});
            uint16_t* e = curveTexel(curveX_, curveY_);
            e[0] = floatToHalf(c.p3.x); e[1] = floatToHalf(c.p3.y);
            ++curveX_;
            curves.push_back(c);
            continuing = true;
        }
    }
    if (curveY_ > 0xFFFF) { fprintf(stderr, "slug: curve texture exceeds 65536 rows\n"); exit(2); }
    gi.curveCount = uint32_t(curves.size());
    gi.empty = curves.empty();

    // 3. Bands.
    EmBox b;
    if (!curves.empty()) {
        b = {cminX(curves[0]), cminY(curves[0]), cmaxX(curves[0]), cmaxY(curves[0])};
        for (const Curve& c : curves) {
            b.x0 = std::min(b.x0, cminX(c)); b.y0 = std::min(b.y0, cminY(c));
            b.x1 = std::max(b.x1, cmaxX(c)); b.y1 = std::max(b.y1, cmaxY(c));
        }
    }
    gi.box = b;

    // Horizontal bands split y and exclude horizontal lines; vertical bands split x and exclude vertical lines.
    // Lists sorted by descending max x (hbands) / max y (vbands); ties by curve order (deterministic).
    auto bandLists = [&](bool horizontal, int n) {
        float lo0 = horizontal ? b.y0 : b.x0, span = (horizontal ? b.y1 : b.x1) - lo0;
        std::vector<std::vector<uint32_t>> lists(static_cast<size_t>(n));
        for (int j = 0; j < n; ++j) {
            float lo = lo0 + span * float(j) / float(n) - kBandEpsilon;
            float hi = lo0 + span * float(j + 1) / float(n) + kBandEpsilon;
            for (uint32_t i = 0; i < curves.size(); ++i) {
                const Curve& c = curves[i];
                bool flat = horizontal ? (c.p1.y == c.p2.y && c.p2.y == c.p3.y) : (c.p1.x == c.p2.x && c.p2.x == c.p3.x);
                if (flat) continue;
                float cmin = horizontal ? cminY(c) : cminX(c), cmax = horizontal ? cmaxY(c) : cmaxX(c);
                if (cmax >= lo && cmin <= hi) lists[size_t(j)].push_back(i);
            }
            std::stable_sort(lists[size_t(j)].begin(), lists[size_t(j)].end(), [&](uint32_t a, uint32_t c) {
                return horizontal ? cmaxX(curves[a]) > cmaxX(curves[c]) : cmaxY(curves[a]) > cmaxY(curves[c]);
            });
        }
        return lists;
    };
    auto choose = [&](bool horizontal) {
        float span = horizontal ? b.y1 - b.y0 : b.x1 - b.x0;
        int best = 1;
        size_t bestMax = SIZE_MAX;
        for (int n = 1; n <= (span > 0 ? kMaxBands : 1); ++n) {
            size_t m = 0;
            for (auto& l : bandLists(horizontal, n)) m = std::max(m, l.size());
            if (m < bestMax) { bestMax = m; best = n; }
        }
        return best;
    };
    int nH = choose(true), nV = choose(false);
    auto hl = bandLists(true, nH), vl = bandLists(false, nV);
    gi.hBands = uint32_t(nH);
    gi.vBands = uint32_t(nV);
    for (auto& l : hl) gi.maxCurvesPerBand = std::max(gi.maxCurvesPerBand, uint32_t(l.size()));
    for (auto& l : vl) gi.maxCurvesPerBand = std::max(gi.maxCurvesPerBand, uint32_t(l.size()));

    // 4. Band texels: headers contiguous in one row, then each distinct list within one row.
    auto bandTexel = [&](uint32_t x, uint32_t y) { return &bandTexels[(size_t(y) * kTexWidth + x) * 2]; };
    auto bandRow = [&]() { bandTexels.resize(size_t(bandY_ + 1) * kTexWidth * 2, 0); };
    if (bandTexels.empty()) bandRow();
    uint32_t headers = uint32_t(nH + nV);
    if (bandX_ + headers > kTexWidth) { ++bandY_; bandX_ = 0; bandRow(); }
    uint32_t gx = bandX_, gy = bandY_;
    bandX_ += headers;
    std::map<std::vector<uint32_t>, uint32_t> shared;
    auto emit = [&](uint32_t headerIndex, const std::vector<uint32_t>& list) {
        uint32_t offset = 0;
        if (!list.empty()) {
            auto it = shared.find(list);
            if (it != shared.end()) {
                offset = it->second;
            } else {
                if (bandX_ + list.size() > kTexWidth) { ++bandY_; bandX_ = 0; bandRow(); }
                uint64_t off = uint64_t(bandY_ - gy) * kTexWidth + bandX_ - gx;
                if (off > 0xFFFF) { fprintf(stderr, "slug: band list offset exceeds 16 bits\n"); exit(2); }
                offset = uint32_t(off);
                for (uint32_t ci : list) {
                    uint16_t* t = bandTexel(bandX_++, bandY_);
                    t[0] = loc[ci].first;
                    t[1] = loc[ci].second;
                }
                shared.emplace(list, offset);
            }
        }
        uint16_t* h = bandTexel(gx + headerIndex, gy);
        h[0] = uint16_t(list.size());
        h[1] = uint16_t(offset);
    };
    for (int j = 0; j < nH; ++j) emit(uint32_t(j), hl[size_t(j)]);
    for (int j = 0; j < nV; ++j) emit(uint32_t(nH + j), vl[size_t(j)]);
    if (bandY_ > 0xFFFF) { fprintf(stderr, "slug: band texture exceeds 65536 rows\n"); exit(2); }

    w3d::Glyph g{};
    g.bandLocX = gx;
    g.bandLocY = gy;
    g.bandMaxX = uint32_t(nV - 1);
    g.bandMaxY = uint32_t(nH - 1);
    float sx = (b.x1 > b.x0) ? float(nV) / (b.x1 - b.x0) : 0.0f;
    float sy = (b.y1 > b.y0) ? float(nH) / (b.y1 - b.y0) : 0.0f;
    g.bandScale[0] = sx;
    g.bandScale[1] = sy;
    g.bandOffset[0] = -b.x0 * sx;
    g.bandOffset[1] = -b.y0 * sy;
    glyphs.push_back(g);
}

std::vector<int> decodeUtf8(const std::string& s) {
    std::vector<int> out;
    for (size_t i = 0; i < s.size();) {
        unsigned char c = (unsigned char)s[i];
        int n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : 4;
        int cp = n == 1 ? c : n == 2 ? (c & 0x1F) : n == 3 ? (c & 0x0F) : (c & 0x07);
        for (int k = 1; k < n && i + size_t(k) < s.size(); ++k) cp = (cp << 6) | ((unsigned char)s[i + size_t(k)] & 0x3F);
        out.push_back(cp);
        i += size_t(n);
    }
    return out;
}

TextLayout layoutText(SlugFont& font, const std::string& utf8, bool kerning) {
    TextLayout t;
    std::vector<int> cps = decodeUtf8(utf8);
    float pen = 0;
    for (size_t i = 0; i < cps.size(); ++i) {
        const GlyphInfo& gi = font.glyph(cps[i]);
        if (!gi.empty) {
            GlyphQuad gq{};
            gq.codepoint = cps[i];
            gq.glyph = gi.record;
            float x0 = gi.box.x0 - kQuadPad, y0 = gi.box.y0 - kQuadPad, x1 = gi.box.x1 + kQuadPad, y1 = gi.box.y1 + kQuadPad;
            const float c[4][2] = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
            for (int k = 0; k < 4; ++k) {
                gq.em[k][0] = c[k][0];
                gq.em[k][1] = c[k][1];
                gq.pos[k][0] = pen + c[k][0];
                gq.pos[k][1] = c[k][1];
            }
            t.quads.push_back(gq);
        }
        pen += font.advance(cps[i]);
        if (kerning && i + 1 < cps.size()) pen += font.kern(cps[i], cps[i + 1]);
    }
    t.advance = pen;
    return t;
}

SlugData SlugData::from(const SlugFont& f) {
    return {f.glyphs.data(), f.glyphs.size(), f.curveTexels.data(), f.curveHeight(), f.bandTexels.data(), f.bandHeight()};
}
SlugData SlugData::from(const w3d::DisplayList& d) {
    return {d.glyphs.data(), d.glyphs.size(), d.curveTexels.data(), d.curveInfo.height, d.bandTexels.data(), d.bandInfo.height};
}

// ---- CPU port of the reference SlugRender (SlugPixelShader.hlsl) ----
namespace {
constexpr int kLogBandTextureWidth = 12;
struct F2 { float x, y; };
struct F4 { float x, y, z, w; };
struct I2 { int x, y; };

inline float saturate(float x) { return x > 0.0f ? (x < 1.0f ? x : 1.0f) : 0.0f; }  // NaN -> 0 as in HLSL

inline F4 curveLoad(const SlugData& d, I2 p) {
    if (p.x < 0 || p.y < 0 || p.x >= int(kTexWidth) || p.y >= int(d.curveHeight)) return {0, 0, 0, 0};
    const uint16_t* t = d.curve + (size_t(p.y) * kTexWidth + size_t(p.x)) * 4;
    return {halfToFloat(t[0]), halfToFloat(t[1]), halfToFloat(t[2]), halfToFloat(t[3])};
}
inline void bandLoad(const SlugData& d, I2 p, uint32_t& a, uint32_t& b) {
    if (p.x < 0 || p.y < 0 || p.x >= int(kTexWidth) || p.y >= int(d.bandHeight)) { a = b = 0; return; }
    const uint16_t* t = d.band + (size_t(p.y) * kTexWidth + size_t(p.x)) * 2;
    a = t[0];
    b = t[1];
}

inline uint32_t CalcRootCode(float y1, float y2, float y3) {
    uint32_t i1 = std::bit_cast<uint32_t>(y1) >> 31u;
    uint32_t i2 = std::bit_cast<uint32_t>(y2) >> 30u;
    uint32_t i3 = std::bit_cast<uint32_t>(y3) >> 29u;
    uint32_t shift = (i2 & 2u) | (i1 & ~2u);
    shift = (i3 & 4u) | (shift & ~4u);
    return (0x2E74u >> shift) & 0x0101u;
}

inline F2 SolveHorizPoly(F4 p12, F2 p3) {
    F2 a{p12.x - p12.z * 2.0f + p3.x, p12.y - p12.w * 2.0f + p3.y};
    F2 b{p12.x - p12.z, p12.y - p12.w};
    float ra = 1.0f / a.y;
    float rb = 0.5f / b.y;
    float d = std::sqrt(std::fmax(b.y * b.y - a.y * p12.y, 0.0f));
    float t1 = (b.y - d) * ra;
    float t2 = (b.y + d) * ra;
    if (std::fabs(a.y) < 1.0f / 65536.0f) t1 = t2 = p12.y * rb;
    return {(a.x * t1 - b.x * 2.0f) * t1 + p12.x, (a.x * t2 - b.x * 2.0f) * t2 + p12.x};
}

inline F2 SolveVertPoly(F4 p12, F2 p3) {
    F2 a{p12.x - p12.z * 2.0f + p3.x, p12.y - p12.w * 2.0f + p3.y};
    F2 b{p12.x - p12.z, p12.y - p12.w};
    float ra = 1.0f / a.x;
    float rb = 0.5f / b.x;
    float d = std::sqrt(std::fmax(b.x * b.x - a.x * p12.x, 0.0f));
    float t1 = (b.x - d) * ra;
    float t2 = (b.x + d) * ra;
    if (std::fabs(a.x) < 1.0f / 65536.0f) t1 = t2 = p12.x * rb;
    return {(a.y * t1 - b.y * 2.0f) * t1 + p12.y, (a.y * t2 - b.y * 2.0f) * t2 + p12.y};
}

inline I2 CalcBandLoc(I2 glyphLoc, uint32_t offset) {
    I2 bandLoc{glyphLoc.x + int(offset), glyphLoc.y};
    bandLoc.y += bandLoc.x >> kLogBandTextureWidth;
    bandLoc.x &= (1 << kLogBandTextureWidth) - 1;
    return bandLoc;
}

inline float CalcCoverage(float xcov, float ycov, float xwgt, float ywgt) {
    float coverage = std::fmax(std::fabs(xcov * xwgt + ycov * ywgt) / std::fmax(xwgt + ywgt, 1.0f / 65536.0f),
                               std::fmin(std::fabs(xcov), std::fabs(ycov)));
    return saturate(coverage);  // nonzero fill rule
}

inline int toInt(float v) { return int(std::fmax(std::fmin(v, 1.0e9f), -1.0e9f)); }  // HLSL int(): truncate
}  // namespace

float slugCoverageCPU(const SlugData& d, uint32_t glyph, float emX, float emY, float emsPerPixelX, float emsPerPixelY) {
    if (glyph >= d.glyphCount) return 0.0f;
    const w3d::Glyph& g = d.glyphs[glyph];
    const F2 renderCoord{emX, emY};
    const F2 pixelsPerEm{1.0f / emsPerPixelX, 1.0f / emsPerPixelY};
    I2 bandMax{int(g.bandMaxX), int(g.bandMaxY)};
    bandMax.y &= 0x00FF;
    I2 bandIndex{std::clamp(toInt(renderCoord.x * g.bandScale[0] + g.bandOffset[0]), 0, bandMax.x),
                 std::clamp(toInt(renderCoord.y * g.bandScale[1] + g.bandOffset[1]), 0, bandMax.y)};
    I2 glyphLoc{int(g.bandLocX), int(g.bandLocY)};

    float xcov = 0.0f, xwgt = 0.0f;
    uint32_t hCount, hOffset;
    bandLoad(d, {glyphLoc.x + bandIndex.y, glyphLoc.y}, hCount, hOffset);
    I2 hbandLoc = CalcBandLoc(glyphLoc, hOffset);
    for (int curveIndex = 0; curveIndex < int(hCount); curveIndex++) {
        uint32_t cx, cy;
        bandLoad(d, {hbandLoc.x + curveIndex, hbandLoc.y}, cx, cy);
        I2 curveLoc{int(cx), int(cy)};
        F4 t0 = curveLoad(d, curveLoc), t1 = curveLoad(d, {curveLoc.x + 1, curveLoc.y});
        F4 p12{t0.x - renderCoord.x, t0.y - renderCoord.y, t0.z - renderCoord.x, t0.w - renderCoord.y};
        F2 p3{t1.x - renderCoord.x, t1.y - renderCoord.y};
        if (std::fmax(std::fmax(p12.x, p12.z), p3.x) * pixelsPerEm.x < -0.5f) break;
        uint32_t code = CalcRootCode(p12.y, p12.w, p3.y);
        if (code != 0u) {
            F2 r = SolveHorizPoly(p12, p3);
            r.x *= pixelsPerEm.x;
            r.y *= pixelsPerEm.x;
            if ((code & 1u) != 0u) {
                xcov += saturate(r.x + 0.5f);
                xwgt = std::fmax(xwgt, saturate(1.0f - std::fabs(r.x) * 2.0f));
            }
            if (code > 1u) {
                xcov -= saturate(r.y + 0.5f);
                xwgt = std::fmax(xwgt, saturate(1.0f - std::fabs(r.y) * 2.0f));
            }
        }
    }

    float ycov = 0.0f, ywgt = 0.0f;
    uint32_t vCount, vOffset;
    bandLoad(d, {glyphLoc.x + bandMax.y + 1 + bandIndex.x, glyphLoc.y}, vCount, vOffset);
    I2 vbandLoc = CalcBandLoc(glyphLoc, vOffset);
    for (int curveIndex = 0; curveIndex < int(vCount); curveIndex++) {
        uint32_t cx, cy;
        bandLoad(d, {vbandLoc.x + curveIndex, vbandLoc.y}, cx, cy);
        I2 curveLoc{int(cx), int(cy)};
        F4 t0 = curveLoad(d, curveLoc), t1 = curveLoad(d, {curveLoc.x + 1, curveLoc.y});
        F4 p12{t0.x - renderCoord.x, t0.y - renderCoord.y, t0.z - renderCoord.x, t0.w - renderCoord.y};
        F2 p3{t1.x - renderCoord.x, t1.y - renderCoord.y};
        if (std::fmax(std::fmax(p12.y, p12.w), p3.y) * pixelsPerEm.y < -0.5f) break;
        uint32_t code = CalcRootCode(p12.x, p12.z, p3.x);
        if (code != 0u) {
            F2 r = SolveVertPoly(p12, p3);
            r.x *= pixelsPerEm.y;
            r.y *= pixelsPerEm.y;
            if ((code & 1u) != 0u) {
                ycov -= saturate(r.x + 0.5f);
                ywgt = std::fmax(ywgt, saturate(1.0f - std::fabs(r.x) * 2.0f));
            }
            if (code > 1u) {
                ycov += saturate(r.y + 0.5f);
                ywgt = std::fmax(ywgt, saturate(1.0f - std::fabs(r.y) * 2.0f));
            }
        }
    }
    return CalcCoverage(xcov, ycov, xwgt, ywgt);
}

}  // namespace slug
