// slug_selftest — compares the CPU Slug oracle (slugCoverageCPU over the built texel arrays) with
// stb_truetype's antialiased rasterization of the same glyphs on the same 64 px/em pixel grid.
// Usage: slug_selftest --font <ttf> --sheet <out.pgm> [--extended]
//   --extended also builds printable ASCII, Latin-1 and Latin Extended-A so the curve/band textures wrap rows.
#include "scene_text.h"
#include "slug_build.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <set>
#include <string>
#include <vector>

int main(int argc, char** argv) {
    std::string fontPath, sheetPath;
    bool extended = false;
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--font") && i + 1 < argc) fontPath = argv[++i];
        else if (!strcmp(argv[i], "--sheet") && i + 1 < argc) sheetPath = argv[++i];
        else if (!strcmp(argv[i], "--extended")) extended = true;
        else { fprintf(stderr, "usage: slug_selftest --font <ttf> --sheet <out.pgm> [--extended]\n"); return 2; }
    }
    if (fontPath.empty() || sheetPath.empty()) { fprintf(stderr, "usage: slug_selftest --font <ttf> --sheet <out.pgm> [--extended]\n"); return 2; }

    slug::SlugFont font;
    std::string err;
    if (!font.load(fontPath, &err)) { fprintf(stderr, "%s\n", err.c_str()); return 2; }

    // Build in the same order as w3d_gen (labels, then title), then optionally the extended set.
    std::vector<int> order;
    std::set<int> seen;
    auto addString = [&](std::string_view s) {
        for (int cp : slug::decodeUtf8(std::string(s)))
            if (seen.insert(cp).second) order.push_back(cp);
    };
    for (auto s : scene::kLabels) addString(s);
    addString(scene::kTitle);
    if (extended) {
        for (int cp = 0x21; cp <= 0x7E; ++cp) if (seen.insert(cp).second) order.push_back(cp);
        for (int cp = 0xA1; cp <= 0x17F; ++cp) if (seen.insert(cp).second) order.push_back(cp);
    }
    std::vector<int> tested;
    for (int cp : order) if (!font.glyph(cp).empty) tested.push_back(cp);

    const float ppem = 64.0f;
    const float scale = ppem * font.emScale;  // pixels per font unit
    const slug::SlugData data = slug::SlugData::from(font);

    // Common cell: pixel bounds (relative to the glyph origin, y down) covering every padded quad.
    int minX = 0, minY = 0, maxX = 1, maxY = 1;
    for (int cp : tested) {
        slug::EmBox b = font.bbox(cp);
        minX = std::min(minX, int(std::floor((b.x0 - slug::kQuadPad) * ppem)) - 2);
        maxX = std::max(maxX, int(std::ceil((b.x1 + slug::kQuadPad) * ppem)) + 2);
        minY = std::min(minY, int(std::floor(-(b.y1 + slug::kQuadPad) * ppem)) - 2);
        maxY = std::max(maxY, int(std::ceil(-(b.y0 - slug::kQuadPad) * ppem)) + 2);
    }
    const int cw = maxX - minX, ch = maxY - minY;

    // Contact sheet: per glyph a triple [CPU Slug | stb stock | |Slug - stb fine| x4], dark ink on white.
    const int perRow = 6, gap = 4;
    const int tripleW = 3 * cw + 2 * gap;
    const int rows = int((tested.size() + perRow - 1) / perRow);
    const int sheetW = perRow * tripleW + (perRow + 1) * 3 * gap, sheetH = rows * ch + (rows + 1) * 3 * gap;
    std::vector<uint8_t> sheet(size_t(sheetW) * size_t(sheetH), 128);

    double sumAll = 0, maxAll = 0, sumAllF = 0, maxAllF = 0;
    size_t nAll = 0, nAllF = 0;
    bool fail = false;
    printf("%-8s %5s %6s %5s | %-26s | %-26s\n", "", "", "", "", "vs stb stock (0.35px flat)", "vs stb fine (0.01px flat)");
    printf("%-8s %5s %6s %5s | %8s %8s %8s | %8s %8s %8s\n", "glyph", "rec", "curves", "HxV", "meanAbs", "maxAbs", "inkPx", "meanAbs", "maxAbs",
           "inkPx");
    for (size_t gi = 0; gi < tested.size(); ++gi) {
        int cp = tested[gi];
        const slug::GlyphInfo& info = font.glyph(cp);
        int ix0, iy0, ix1, iy1;
        stbtt_GetGlyphBitmapBoxSubpixel(&font.font, info.glyphIndex, scale, scale, 0, 0, &ix0, &iy0, &ix1, &iy1);
        int bw = ix1 - ix0, bh = iy1 - iy0;
        // Stock stb_truetype raster (curves flattened to 0.35 px) and the same rasterizer with 0.01 px flattening.
        std::vector<uint8_t> bmp(size_t(std::max(bw, 1)) * size_t(std::max(bh, 1)), 0), fine = bmp;
        if (bw > 0 && bh > 0) {
            stbtt_MakeGlyphBitmapSubpixel(&font.font, bmp.data(), bw, bh, bw, scale, scale, 0, 0, info.glyphIndex);
            stbtt_vertex* verts = nullptr;
            int nv = stbtt_GetGlyphShape(&font.font, info.glyphIndex, &verts);
            stbtt__bitmap gbm{bw, bh, bw, fine.data()};
            stbtt_Rasterize(&gbm, 0.01f, verts, nv, scale, scale, 0, 0, ix0, iy0, 1, nullptr);
            stbtt_FreeShape(&font.font, verts);
        }

        slug::EmBox b = info.box;
        float qx0 = b.x0 - slug::kQuadPad, qy0 = b.y0 - slug::kQuadPad, qx1 = b.x1 + slug::kQuadPad, qy1 = b.y1 + slug::kQuadPad;
        double sum = 0, mx = 0, sumF = 0, mxF = 0;
        size_t n = 0, nF = 0;
        int sx = 3 * gap + int(gi % perRow) * (tripleW + 3 * gap), sy = 3 * gap + int(gi / perRow) * (ch + 3 * gap);
        for (int py = minY; py < maxY; ++py) {
            for (int px = minX; px < maxX; ++px) {
                // Pixel (px,py) covers [px,px+1] x [py,py+1] in origin-relative pixels, y down.
                float ex = (float(px) + 0.5f) / ppem, ey = -(float(py) + 0.5f) / ppem;
                float s = 0;
                if (ex >= qx0 && ex <= qx1 && ey >= qy0 && ey <= qy1)  // GPU only shades inside the padded quad
                    s = slug::slugCoverageCPU(data, info.record, ex, ey, 1.0f / ppem, 1.0f / ppem);
                int bx = px - ix0, by = py - iy0;
                bool in = bx >= 0 && by >= 0 && bx < bw && by < bh;
                float r = in ? float(bmp[size_t(by) * size_t(bw) + size_t(bx)]) / 255.0f : 0.0f;
                float rf = in ? float(fine[size_t(by) * size_t(bw) + size_t(bx)]) / 255.0f : 0.0f;
                float dlt = std::fabs(s - r), dltF = std::fabs(s - rf);
                if (s > 0 || r > 0) { sum += dlt; ++n; mx = std::max(mx, double(dlt)); }
                if (s > 0 || rf > 0) { sumF += dltF; ++nF; mxF = std::max(mxF, double(dltF)); }
                size_t row = size_t(sy + py - minY) * size_t(sheetW);
                int cx = sx + px - minX;
                sheet[row + size_t(cx)] = uint8_t(std::lround(255.0f * (1.0f - s)));
                sheet[row + size_t(cx + cw + gap)] = uint8_t(std::lround(255.0f * (1.0f - r)));
                sheet[row + size_t(cx + 2 * (cw + gap))] = uint8_t(std::lround(255.0f * (1.0f - std::min(1.0f, 4.0f * dltF))));
            }
        }
        double mean = n ? sum / double(n) : 0, meanF = nF ? sumF / double(nF) : 0;
        sumAll += sum;
        nAll += n;
        maxAll = std::max(maxAll, mx);
        sumAllF += sumF;
        nAllF += nF;
        maxAllF = std::max(maxAllF, mxF);
        bool bad = mean > 0.05 || meanF > 0.05;
        fail |= bad;
        char name[16];
        if (cp < 0x80) snprintf(name, sizeof name, "'%c'", cp); else snprintf(name, sizeof name, "U+%04X", cp);
        printf("%-8s %5u %6u %2ux%-2u | %8.5f %8.5f %8zu | %8.5f %8.5f %8zu%s\n", name, info.record, info.curveCount, info.hBands, info.vBands,
               mean, mx, n, meanF, mxF, nF, bad ? "  FAIL (> 0.05)" : "");
    }
    double meanAll = nAll ? sumAll / double(nAll) : 0, meanAllF = nAllF ? sumAllF / double(nAllF) : 0;
    bool overallBad = meanAll > 0.02 || meanAllF > 0.02;
    fail |= overallBad;
    printf("glyphs tested %zu (records %zu), curve texture 4096x%u, band texture 4096x%u\n", tested.size(), font.glyphs.size(),
           font.curveHeight(), font.bandHeight());
    printf("OVERALL vs stb stock: mean abs diff %.5f (limit 0.02), max abs diff %.5f, over %zu ink pixels\n", meanAll, maxAll, nAll);
    printf("OVERALL vs stb fine:  mean abs diff %.5f (limit 0.02), max abs diff %.5f, over %zu ink pixels\n", meanAllF, maxAllF, nAllF);
    printf("(ink pixels = union of pixels where either coverage is nonzero; per-glyph limit 0.05 on both)\n");

    FILE* f = fopen(sheetPath.c_str(), "wb");
    if (!f) { fprintf(stderr, "cannot write %s\n", sheetPath.c_str()); return 2; }
    fprintf(f, "P5\n%d %d\n255\n", sheetW, sheetH);
    fwrite(sheet.data(), 1, sheet.size(), f);
    fclose(f);
    printf("contact sheet: %s (%dx%d; per glyph: CPU Slug | stb_truetype stock | |Slug - stb fine| x4)\n", sheetPath.c_str(), sheetW, sheetH);
    printf("%s\n", fail ? "SELFTEST FAILED" : "SELFTEST PASSED");
    return fail ? 1 : 0;
}
