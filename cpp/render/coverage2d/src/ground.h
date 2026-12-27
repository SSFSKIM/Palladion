// The arithmetic of planes shared by form_read.cpp and coverage2d_form.slang. Keep each product and sum
// separate, as in the rest of the paint reader. A GroundPoint carries what its place gains per drawing unit.
#pragma once
#ifdef __cplusplus
struct float2 { float x, y; };
struct float3 { float x, y, z; };
struct float4 { float x, y, z, w; };
using std::abs;
using std::min;
using std::max;
inline float inverseRoot(float a) { return inverse_root(a); }
#endif

struct GroundPoint {
  float3 p, dx, dy;
};
float planeDot(float3 a, float3 b) {
  return (a.x * b.x + a.y * b.y) + a.z * b.z;
}
float planeRow(float4 a, float3 b) {
  return (a.x * b.x + a.y * b.y) + a.z * b.z;
}
GroundPoint onGround(float4 n, float4 eye, float x, float y) {
  const float u = x - eye.x, v = y - eye.y, k = eye.z;
  const float d = n.z - k * (n.x * u + n.y * v), per = inverse(max(d, PLANE_HORIZON));
  const float z = -((n.x * x + n.y * y) + n.w) * per, away = z * k, scale = 1.0f - away;
  const float slope = -(d > PLANE_HORIZON ? scale : 1.0f) * per, zx = slope * n.x, zy = slope * n.y;
  const GroundPoint g = {{x - away * u, y - away * v, z}, {scale - (k * zx) * u, -(k * zx) * v, zx}, {-(k * zy) * u, scale - (k * zy) * v, zy}};
  return g;
}

struct SheetRead {
  float x, y;      // the meeting point in the drawing
  float blur;      // the blur to use there
  float dx, dy;    // how far apart to read along the wider axis
  int taps;        // zero when the ray missed, -1 for a hit beyond the drawing
};

// What the projection on a sheet gains along each pixel axis. First differentiate the meeting
// with the plane, then the quotient taking that place to the drawing.
float3 rayChange(float3 dp, float4 plane, float3 v, float per) {
  const float t = planeRow(plane, dp) * per;
  return float3(dp.x - t * v.x, dp.y - t * v.y, dp.z - t * v.z);
}
float sheetGain(float4 row, float4 denominator, float q, float3 change, float scale) {
  return (planeRow(row, change) - q * planeRow(denominator, change)) * scale;
}
// How a pixel that gains (ux, uy) of the drawing along its x and (vx, vy) along its y reads round (x, y), where that is blurred by `blur`.
SheetRead overPixel(float x, float y, float blur, float ux, float uy, float vx, float vy) {
  if (!(max(max(abs(ux), abs(uy)), max(abs(vx), abs(vy))) < 1.e8f)) {
    const SheetRead beyond = {x, y, 1.e8f, 0, 0, 1};
    return beyond;
  }
  const float xx = ux * ux + vx * vx, yy = uy * uy + vy * vy, xy = ux * uy + vx * vy;
  SheetRead read = {x, y, blur, 0, 0, 1};
  // A pixel's variance along a unit axis is 1/12. No need to find the axes when its full
  // spread fits in the blur; otherwise diagonalise J J^T, using the determinant for the thin side.
  if (!(xx + yy > 12.0f * (blur * blur))) return read;
  const float d = xx - yy, disc = d * d + (4.0f * xy) * xy;
  const float wide = 0.5f * ((xx + yy) + disc * inverseRoot(disc + 1.e-30f));
  const float perWide = inverseRoot(wide + 1.e-30f), thin = abs(ux * vy - uy * vx) * perWide;
  const float span = wide * perWide;
  read.blur = max(blur, 0.28867513f * max(thin, 0.125f * span));
  const float left = wide - 12.0f * (read.blur * read.blur);
  if (!(left > 0.0f)) return read;
  const float alongX = xx >= yy ? wide - yy : xy, alongY = xx >= yy ? xy : wide - xx;
  read.taps = min(8, max(2, int(span * inverse(max(2.0f * read.blur, 1.e-15f))) + 1));
  // The variance of N evenly spaced samples is (N² - 1)/12, in steps.
  const float steps = float(read.taps * read.taps - 1);
  const float step = (left * inverseRoot(left * steps + 1.e-30f)) * inverseRoot((alongX * alongX + alongY * alongY) + 1.e-30f);
  read.dx = step * alongX;
  read.dy = step * alongY;
  return read;
}

SheetRead onSheet(GroundPoint g, float3 v, bool far, bool overAll, float4 plane, float4 m0, float4 m1, float4 m2, float4 edge, float4 turn) {
  const SheetRead missed = {0, 0, 0, 0, 0, 0};
  const float distance = -(planeRow(plane, g.p) + plane.w), along = planeRow(plane, v);
  // A lamp's own opening can lie under a protruding surface. Its projection then starts right there.
  const bool here = overAll && distance * along <= 0.0f;
  if (!here && !(distance * along > 0.0f && (far || abs(distance) < abs(along)))) return missed;
  const float per = here ? 0.0f : (along < 0.0f ? -1.0f : 1.0f) * inverse(max(abs(along), 1.e-18f));
  const float t = distance * per;
  const float3 h = {g.p.x + t * v.x, g.p.y + t * v.y, g.p.z + t * v.z};
  const float den = planeRow(m2, h) + m2.w;
  if (!(den > 1.e-9f)) {
    const SheetRead outside = {0, 0, 0, 0, 0, -1};
    return outside;
  }
  const float by = inverse(den), x = (planeRow(m0, h) + m0.w) * by, y = (planeRow(m1, h) + m1.w) * by;
  const float square = planeDot(v, v), blur = max(edge.y, edge.z * (t * (square * inverseRoot(square + 1.e-18f)))) * by;

  const float3 a = rayChange(g.dx, plane, v, per), b = rayChange(g.dy, plane, v, per);
  const float scale = far ? by : (1.0f - t) * by;
  const float ax = sheetGain(m0, m2, x, a, scale), ay = sheetGain(m1, m2, y, a, scale);
  const float bx = sheetGain(m0, m2, x, b, scale), by_ = sheetGain(m1, m2, y, b, scale);
  const float ux = turn.x * ax + turn.y * bx, uy = turn.x * ay + turn.y * by_;
  const float vx = turn.z * ax + turn.w * bx, vy = turn.z * ay + turn.w * by_;
  return overPixel(x, y, blur, ux, uy, vx, vy);
}

// Where the way from `g` along `v` goes through what lies flat at a height over the drawing, the share `t` of that way on, and how
// a pixel reads it. `up`: how much of `high` the way rises by; `side`: how much of the farthest that its shadow goes it is long, `per`
// of a length. `falls`: how much less high that is over a place that is higher by one.
SheetRead onFlat(GroundPoint g, float3 v, bool far, float t, float up, float side, float per, float high, float falls, float blur, float4 turn) {
  const float over = inverse(max(high, 9.5367432e-7f)), on = t * up, along = t * side, back = far ? 0.0f : 1.0f;
  const float2 flat = {v.x * inverseRoot((v.x * v.x + v.y * v.y) + 1.e-30f), v.y * inverseRoot((v.x * v.x + v.y * v.y) + 1.e-30f)};
  // What t gains by a unit along each axis: t is one over the root of up and side squared.
  const float ga = t * (on * ((v.z > 0.0f ? back * g.dx.z : 0.0f) - up * (falls * g.dx.z)) * over + along * (per * back) * (flat.x * g.dx.x + flat.y * g.dx.y));
  const float gb = t * (on * ((v.z > 0.0f ? back * g.dy.z : 0.0f) - up * (falls * g.dy.z)) * over + along * (per * back) * (flat.x * g.dy.x + flat.y * g.dy.y));
  const float keeps = 1.0f - back * t;
  const float ax = keeps * g.dx.x + (t * ga) * v.x, ay = keeps * g.dx.y + (t * ga) * v.y;
  const float bx = keeps * g.dy.x + (t * gb) * v.x, by_ = keeps * g.dy.y + (t * gb) * v.y;
  return overPixel(g.p.x + t * v.x, g.p.y + t * v.y, blur, turn.x * ax + turn.y * bx, turn.x * ay + turn.y * by_, turn.z * ax + turn.w * bx, turn.z * ay + turn.w * by_);
}
