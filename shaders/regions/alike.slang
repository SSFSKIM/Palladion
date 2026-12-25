#pragma once
// Whether light from `low` to `high` can go through the view as its mean: the mean of such samples' pictures is then no more than
// half a code of 10 bits, an eighth of one of 8, from the picture of their mean, at any exposure and for every colour. The numbers are
// from alike_bound.py's search for the worst colours of each look: those at a corner of it, where a channel comes to the display's
// edge or becomes the brightest one. (Many searches over `film` 2, `soft` and `vivid` found 0.6 of such a code on an ordinary display, and on PQ,
// in the same steps of what is seen, 0.3; in what moves 1.5 and 0.5, of 2.) Near black, where a code is a 13000th of the light, the second number does it: `by` is one over
// the exposure.
bool alikeLight(float3 low, float3 high, float by) { return all(high - low <= max(high / 1024.0, by / 65536.0)); }
// The same in what moves, whose places are samples of it anyway: within half a code of 8 bits.
bool alikeMoving(float3 low, float3 high, float by) { return all(high - low <= max(high / 512.0, by / 32768.0)); }
// The same, asked of the look itself: `seen` is the picture of the mean, `off` how far from it the mean of the pictures of two lights is that
// lie as far to one side of it as to the other. Asked so for the farthest that the light goes along each of two ways, what lies between
// is within a code of 8 bits, whether the light goes on evenly there or has an edge: the search's worst is
// 0.9 of one, and in films' frames all but 1 in 100 pixels are within half a one.
bool sameCode(float3 seen, float3 off) { return all(abs(off) <= min(sqrt(max(seen, 0.0)) / 1000.0, max(seen, 0.0) / 75.0) + 1e-6); }
