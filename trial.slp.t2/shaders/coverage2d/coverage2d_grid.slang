// Closed bands and exact grid arithmetic for both binning and fine.
#pragma once
typedef int64_t gc;
// Exact 32 x 32 -> 64 products of grid coordinates or differences.
int64_t mul32(int64_t a, int64_t b) { return int64_t(int(a)) * int64_t(int(b)); }
gc gmul(gc a, gc b) { return mul32(a,b); }
gc gtile(gc v) { return v >> G2_TILE_GRID_BITS; }
// floor(n / d) for d > 0 where it lies in [-most, most], most <= 2^20; outside
// a value on the same side of that range. Neither product nor conversion nor
// division is off by more than 2^-22 of the quotient in all, a quarter at
// most, so the estimate's floor is off by one at most, and the products are
// exact: |n| < 2^50 and most*d < 2^59.
int floorNear(int64_t n, int64_t d, float most) {
  int q = int(clamp(floor(float(n)/float(d)),-most,most));
  if (int64_t(q)*d > n) q -= 1;
  else if (int64_t(q+1)*d <= n) q += 1;
  return q;
}
// The tile column of a crossing, num / den grid units.
int64_t floor_tiles(int64_t num, int64_t den) { return floorNear(num,den*G2_TILE_GRID,16384.0f); }
// ---------------------------------------------------------------- the edge rule (FXP's; oracle.cpp Edge)
struct Edge {
  gc xt, yt, dx, dy;
  int dir;
  gc sx, sy, ex, ey;
};
Edge edge_of(int4 s) {
  Edge e;
  e.sx = gc(s.x); e.sy = gc(s.y); e.ex = gc(s.z); e.ey = gc(s.w);
  if (s.y < s.w) {
    e.xt = gc(s.x); e.yt = gc(s.y); e.dx = gc(s.z) - gc(s.x); e.dy = gc(s.w) - gc(s.y); e.dir = 1;
  } else if (s.y > s.w) {
    e.xt = gc(s.z); e.yt = gc(s.w); e.dx = gc(s.x) - gc(s.z); e.dy = gc(s.y) - gc(s.w); e.dir = -1;
  } else {
    e.xt = gc(s.x); e.yt = gc(s.y); e.dx = gc(s.z) - gc(s.x); e.dy = gc(0); e.dir = 0;
  }
  return e;
}
bool in_rows(Edge e, gc Y) { return e.yt <= Y && Y < e.yt + e.dy; }
bool right_of(Edge e, gc X, gc Y) { return gmul(X - e.xt, e.dy) - gmul(Y - e.yt, e.dx) > gc(0); }
// x extent where the segment meets the closed band ylo <= y <= yhi, as numerators over den
bool x_in_band(Edge e, gc ylo, gc yhi, out gc lo, out gc hi, out gc den) {
  lo = gc(0); hi = gc(0); den = gc(1);
  if (e.dy == gc(0)) {
    if (e.yt < ylo || e.yt > yhi) return false;
    lo = min(e.xt, e.xt + e.dx); hi = max(e.xt, e.xt + e.dx); den = gc(1);
    return true;
  }
  gc a = max(ylo, e.yt), b = min(yhi, e.yt + e.dy);
  if (a > b) return false;
  gc na = gmul(e.xt, e.dy) + gmul(a - e.yt, e.dx), nb = gmul(e.xt, e.dy) + gmul(b - e.yt, e.dx);
  lo = min(na, nb); hi = max(na, nb); den = e.dy;
  return true;
}
bool cover(int64_t w, uint rule) { return rule != 0u ? (w & 1) != 0 : w != 0; }

bool meets(Edge e, gc x0, gc x1, gc y0, gc y1) {
  gc lo, hi, den;
  if (!x_in_band(e, y0, y1, lo, hi, den)) return false;
  return lo <= gmul(x1, den) && hi >= gmul(x0, den);
}
