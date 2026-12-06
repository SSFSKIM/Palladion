// slug_build — builds Slug (Lengyel 2017) glyph data from a TrueType font into the W3D1 arrays
// (GLYF records, RGBA16F curve texels, RG16UI band texels), lays out UTF-8 text into glyph quads,
// and provides a C++ port of the reference pixel shader's SlugRender as a CPU oracle.
//
// Em space: font units / unitsPerEm, y up, origin at the glyph origin on the baseline.
// Curve texture (4096 wide): curve = texel (x1,y1,x2,y2) + next texel's (x3,y3); consecutive curves of a
// contour share the endpoint texel; a curve's two texels never straddle a row end. Lines are {p1,p2,p2}.
// Band texture (4096 wide): per glyph, hband headers then vband headers, contiguous in one row at
// (bandLocX, bandLocY); header = (curve count, offset from glyphLoc to the list, wrapped as CalcBandLoc does);
// each list lies within one row (the shader indexes list entries without wrapping); entry = curve location.
#pragma once
#include "../renderer/w3d_format.h"
#include "../third_party/stb_truetype.h"
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace slug {

constexpr uint32_t kTexWidth = 4096;
constexpr float kQuadPad = 0.06f;            // em padding of every glyph quad on each side
constexpr float kBandEpsilon = 1.0f / 1024;  // em overlap of adjacent bands
constexpr int kMaxBands = 8;                 // per axis

uint16_t floatToHalf(float f);               // round to nearest even
float halfToFloat(uint16_t h);

struct EmBox { float x0 = 0, y0 = 0, x1 = 0, y1 = 0; };

struct GlyphInfo {
    uint32_t record = 0;          // index into SlugFont::glyphs
    int glyphIndex = 0;           // TrueType glyph id
    bool empty = true;            // no outline (e.g. space): no quad is emitted for it
    EmBox box;                    // em-space bbox of the (half-quantized) control points
    uint32_t curveCount = 0;
    uint32_t hBands = 1, vBands = 1;
    uint32_t maxCurvesPerBand = 0;
};

struct SlugFont {
    bool load(const std::string& ttfPath, std::string* err = nullptr);

    uint32_t glyphRecord(int codepoint) { return glyph(codepoint).record; }  // builds on first use
    const GlyphInfo& glyph(int codepoint);                                    // builds on first use
    EmBox bbox(int codepoint) { return glyph(codepoint).box; }
    float advance(int codepoint) const;
    float kern(int left, int right) const;
    float capHeight() const;  // em, top of the 'H' outline box (does not create a glyph record)

    uint32_t curveHeight() const { return uint32_t(curveTexels.size() / (4 * kTexWidth)); }
    uint32_t bandHeight() const { return uint32_t(bandTexels.size() / (2 * kTexWidth)); }

    std::vector<w3d::Glyph> glyphs;
    std::vector<uint16_t> curveTexels;  // 4 per texel, always whole rows
    std::vector<uint16_t> bandTexels;   // 2 per texel, always whole rows
    std::vector<int> buildOrder;        // codepoints in record order

    stbtt_fontinfo font{};
    float emScale = 0;                  // 1 / unitsPerEm

private:
    std::vector<unsigned char> ttf_;
    std::map<int, GlyphInfo> cache_;
    uint32_t curveX_ = 0, curveY_ = 0, bandX_ = 0, bandY_ = 0;
    void build(int codepoint, GlyphInfo& gi);
};

// One quad per non-empty glyph; corners in order bottom-left, bottom-right, top-right, top-left
// (counter-clockwise in a y-up plane). `em` is the em-space sample coordinate at the corner (Vertex::uv);
// `pos` is the corner position in em units relative to the string origin (pen start on the baseline).
struct GlyphQuad {
    int codepoint;
    uint32_t glyph;
    float em[4][2];
    float pos[4][2];
};
struct TextLayout {
    std::vector<GlyphQuad> quads;
    float advance = 0;  // total pen advance in em
};
std::vector<int> decodeUtf8(const std::string& s);
TextLayout layoutText(SlugFont& font, const std::string& utf8, bool kerning = true);

// Read-only view of the texel arrays the GPU reads; built from a SlugFont or a loaded display list.
struct SlugData {
    const w3d::Glyph* glyphs = nullptr;
    size_t glyphCount = 0;
    const uint16_t* curve = nullptr;
    uint32_t curveHeight = 0;
    const uint16_t* band = nullptr;
    uint32_t bandHeight = 0;
    static SlugData from(const SlugFont& f);
    static SlugData from(const w3d::DisplayList& d);
};

// Faithful port of the reference SlugRender (nonzero fill, no SLUG_WEIGHT). emsPerPixel = fwidth(renderCoord).
float slugCoverageCPU(const SlugData& data, uint32_t glyph, float emX, float emY, float emsPerPixelX, float emsPerPixelY);

}  // namespace slug
