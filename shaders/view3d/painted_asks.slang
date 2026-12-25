// What find_materials.slang writes of a painted surface's point for who works out what arrives there (gather_painted.slang), in
// the place where that will lie.
#pragma once
static const uint kAskWords = 2u;
struct PaintedAsk {
    int2 pixel;
    uint surface;  // which of the pixel's
    uint place;    // the number of the place that its light is asked at (shadows/placed.slang), or all ones: at itself
};
void writePaintedAsk(uint* to, PaintedAsk a) { to[0] = uint(a.pixel.x) | uint(a.pixel.y) << 15 | a.surface << 30, to[1] = a.place; }
PaintedAsk readPaintedAsk(uint* from) {
    const PaintedAsk a = { int2(from[0] & 32767u, from[0] >> 15 & 32767u), from[0] >> 30, from[1] };
    return a;
}
// find_materials.slang's Code::reads of a material, from its tables.
static const uint kTables = 8u;
uint codeReads(uint* tables, uint code) { return tables[kTables + 4u * code]; }
