// What lines in space are drawn from (scene::Lines, package.fbs Lines): the product of engine.lines, which cpp's lines.h
// describes. Lengths across the picture are pixels of the view, whose margin is in them.
#pragma once
static const uint LINE_NONE = 0xFFFFFFFFu;
static const uint LINE_PLACE = 0u, LINE_SHOWN = 1u, LINE_START = 2u, LINE_END = 3u;  // scene::Lines::Of
static const uint LINE_LINE = 4u, LINE_WIDTH = 5u, LINE_COLOR = 6u, LINE_LIGHT = 7u, LINE_ALONG = 8u;
static const uint LINE_DOTS = 1u, LINE_CLOSED = 2u, LINE_COVERS = 4u, LINE_SPACE = 8u, LINE_LIT = 16u, LINE_ENCODED = 32u, LINE_ALPHA = 64u;
static const uint LINE_COMES = 128u;  // one picture has the whole shutter, and rows may be there for a part of it
static const uint LINE_CAP = 8u;  // the bits from here on: LineCap
static const uint LINE_DARK = 1u << 10;  // it sends nothing and covers nothing: there is only the light round it

struct LinesHead {
    uint draws, points, steps, ordered;  // `points`: of all draws, at one step; `steps`: how many pictures the shutter's part into
    uint camerasAt, drawsAt, stepsAt, pointsAt, slidAt, orderAt;  // in words from the head
    float2 middle;       // of the view, px
    uint perspective, moves;  // `moves`: the camera is not where it was at another step
    float2 size;         // of the view, px
    uint lies, liesAt;   // how many points, at one step, are looked at for what they lie on, and which those are
    uint given, pad;     // the steps of the shutter at which the rows and the cameras are known: `steps`, or more where one picture has all of it
};
struct LineCamera {
    float4 view[3], back[3];  // from the scene, from its origin on, to what the camera sees (x to the right, y down, z ahead), and back
    float focal, near;        // px at the distance 1, or for each unit where lines of sight are parallel
    float2 depth;             // air.slang's: the raster's depth at a distance
};
struct LineDraw {
    float* places;    // rows.v1, at the first step
    float* looks;
    float* matrices;  // of copies, and which child each shows; null where it is drawn once
    uint* which;
    uint at[9];       // words from places or looks to each value of the first row, LINE_NONE: none
    uint stride[4];   // of the first four, words from a step to the next
    uint matrixStride, whichStride, child;
    uint first, count, rows, flags;
    float color[4];   // linear, and its opacity
    float width;      // px, or units of its space
    float most, blur;
    uint shown;       // 1: shown as it is, else light
    uint lies;        // where its points begin among those that are looked at for what they lie on; LINE_NONE: they aren't
    uint glows;       // LineGlow: 0 it doesn't, 2 in `glow`, else in its own colour
    float glowSize;   // as its width: how far that spreads,
    uint pad;
    float glow[4];    // linear; and how bright it is
};
struct LineStep {
    float4 space[3];    // from where its rows are counted from to what the camera sees; of copies from where their matrices lead to
    float4 below[3];    // of copies: from where its rows are counted from to the copied thing's space
    float scale;        // of a width in its own space
    float2 part;
    uint pad;
};
struct LinePoint {
    float p0[3], pm[3], p1[3];  // at the opening, the middle and the close: px from the middle of the view times the distance, and that
    float width;                // px at the middle; below 0: it is not there
    uint color[2];              // four halves: its colour as its column has it, and its opacity
    float light, blur;          // the share of the shutter that it is seen for
    uint arc[2];                // how far along its line, in 256ths of a pixel
    uint first, last;           // its line's points
    uint there;                 // a bit for each of the steps `given` at which it is there and seen (bitOf); LINE_ALWAYS: at all
    float unit;                 // how long a unit of its space is in the middle, px; 0 where its width is of the frame
};
struct LineSlid {
    float a0[2], a1[2];   // where its line stands on the point's cross-section at the opening and at the close,
    float arc[2];         // and how far along itself that is, from its first end
    float near[2];        // and how near: one over the distance, or for parallel lines of sight that
    uint slides;          // two halves: linesAlong's, how far along itself its line has gone there since the opening, and till the close; 0 where the point keeps to its own place
    float whole[2];       // from its first end to its last; of a line without ends, past kEndless
    uint draw;            // with LINE_ROUND, where its line's last row is joined to its first
};
static const uint LINE_ROUND = 1u << 31;
static const float kEndless = 524288.0;  // px: eight pieces as long as a piece is taken to be at most (pieceLength)
// Where one picture has the whole shutter, so many targets have the light and the cover of a part of it each: two lines that pass a pixel one
// after the other do not hide one another, and those that lie there together do.
static const uint LINE_PARTS = 4u;

LineCamera* lineCameras(LinesHead* h) { return (LineCamera*)((uint*)h + h->camerasAt); }
LineDraw* lineDraws(LinesHead* h) { return (LineDraw*)((uint*)h + h->drawsAt); }
LineStep* lineSteps(LinesHead* h) { return (LineStep*)((uint*)h + h->stepsAt); }
LinePoint* linePoints(LinesHead* h) { return (LinePoint*)((uint*)h + h->pointsAt); }
LineSlid* lineSlid(LinesHead* h) { return (LineSlid*)((uint*)h + h->slidAt); }
static const uint LINE_ALWAYS = 0xFFFFFFFFu;
uint bitOf(LinesHead* h, uint step) { return h->given <= 32u ? step : step * 32u / h->given; }
// When it is, of the time that a line is seen for, from one time of the shutter to another: `blur` is that time's share of it. One that is at rest shows the middle.
float2 seenFor(float2 time, float blur) { return blur > 0.0 ? saturate((time - 0.5) / blur + 0.5) : time.x <= 0.5 && time.y > 0.5 ? float2(0.0, 1.0) : float2(0.0); }
// The one of `given` that a time of the shutter is in, and the camera in the middle of a picture's part.
uint givenAt(LinesHead* h, float time) { return min(uint(max(floor(time * float(h->given)), 0.0)), h->given - 1u); }
LineCamera lineCamera(LinesHead* h, uint step) { return lineCameras(h)[h->steps == h->given ? step : givenAt(h, (float(step) + 0.5) / float(h->steps))]; }
LineDraw lineDraw(LinesHead* h, LineSlid s) { return lineDraws(h)[s.draw & ~LINE_ROUND]; }
bool lineRound(LineSlid s) { return (s.draw & LINE_ROUND) != 0u; }

float3 v3(float a[3]) { return float3(a[0], a[1], a[2]); }
float2 v2(float a[2]) { return float2(a[0], a[1]); }
float3 mapped(float4 m[3], float3 p) { return float3(dot(m[0], float4(p, 1.0)), dot(m[1], float4(p, 1.0)), dot(m[2], float4(p, 1.0))); }
// Where in the view something is seen.
float2 pixelOf(LinesHead* h, float3 p) { return h->middle + (h->perspective != 0u ? p.xy / p.z : p.xy); }
// How long a straight piece is before the camera, px: what goes behind it ends at the nearest distance that is seen.
float pieceLength(LinesHead* h, float3 a, float3 b, float near) {
    if (a.z < near && b.z < near) return 0.0;
    if (a.z < near) a = lerp(b, a, (b.z - near) / (b.z - a.z));
    if (b.z < near) b = lerp(a, b, (a.z - near) / (a.z - b.z));
    return min(distance(pixelOf(h, a), pixelOf(h, b)), 65536.0);
}
// Between two ends of a straight piece, at the distances a and b: how far along its picture a share of it is, and the share of
// it that is as far along the picture.
float inPicture(LinesHead* h, float share, float a, float b) { return h->perspective != 0u ? share * b / lerp(a, b, share) : share; }
float inSpace(LinesHead* h, float share, float a, float b) { return h->perspective != 0u ? share * a / lerp(b, a, share) : share; }
