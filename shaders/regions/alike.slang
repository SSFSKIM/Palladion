#pragma once
// Whether light from `low` to `high` can go through the view as its mean: the mean of such samples' pictures is then no more than
// half a code of 10 bits, an eighth of one of 8, from the picture of their mean, at any exposure and for every colour. The numbers are
// from alike_bound.py's search for the worst colours of each look: those at a corner of it, where a channel comes to the display's
// edge or becomes the brightest one. (Many searches over `film` 2, `soft` and `vivid` found 0.6 of such a code on an ordinary display, and on PQ,
// in the same steps of what is seen, 0.3.) Near black, where a code is a 13000th of the light, the second number does it: `by` is one over
// the exposure.
bool alikeLight(float3 low, float3 high, float by) { return all(high - low <= max(high / 1024.0, by / 65536.0)); }
// How far light, of luminances from `low` to `high`, lies apart as it is seen: over how many doublings it goes, by how bright its mean's picture `seen` is
// (the root, which is about the code on the screen). One look at the mean is never darker than the mean of the looks, for each of them
// bends down where light grows: it is too bright by no more than itself, and by little unless the light goes on over some doublings. So a lamp or a
// glint before the dark lies farthest apart, and what is dark all over hardly. `by` as above.
float apartOnScreen(float low, float high, float by, float3 seen) {
    return log2((high + by / 8192.0) / (low + by / 8192.0)) * sqrt(max(seen.x, max(seen.y, max(seen.z, 0.0))));
}
