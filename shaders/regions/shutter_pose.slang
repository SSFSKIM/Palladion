// What a pixel of a tile with several motions shows at a moment, from whole views of the frame: shutter.slang's search where the
// views' things have poses (POSED; view3d/poses.slang). A part of shutter.slang.
//
// The tile's list names the things that show in it or come to it within the shutter, the nearest first, each with a depth that
// a view has it in (things.slang). For each of them its pose says which place of the view is at the pixel then, if the view has
// it there in that depth. The depth is read there, and the place asked again with it, till both agree. The nearest one found is
// what the pixel shows. A thing that isn't at its place, where the view shows something farther, isn't at the pixel. Where
// something nearer stands in its place, the view hides it, and what is seen then nobody can tell from this view.
//
// A moment asks the view nearest to it in time and then, where that can't tell, the others by turns. How many whole views there
// are is a constant here (VIEWS), and each one's instant a value (ViewRef's `time`): one, in the middle of the shutter, is enough.
//
// Behind a view's nearest surfaces there may be the next ones, drawn from the same moment (UNDER; engine.surfaces.behind.wide):
// a view of its own after the whole ones, that is asked where something stands in the way (searchBehind). It is drawn in the
// tiles that csNeed opened. What bends isn't found there.
static const uint VIEWS = 1u, kBehind = VIEWS;
// What a view has for this beside its ViewRef; csRefs writes both. Of the layer behind there are no `ways`.
struct PosedRef {
    uint4 pad;
    Posed* posed;
    Ways* ways;  // what is solid and then the transparent layer, row after row
    Block* blocks;
    uint2 pad2[4];
    uint2 pad3;
    DescriptorHandle<Texture2D<uint2>> shown;  // each pixel's nearest surface (poses.slang's keepShown)
    uint2 pad4[3];
};
PosedRef posedOf(uint k) { return ((PosedRef*)(g.views + 2u))[k]; }

// A pixel of a view: the solid surface it shows, or what it shows of the transparent layer. `set` ~0: nothing of the layer.
// `samples`: a bit for each of the pixel's four that is of it.
struct Shown {
    float z;
    uint set, samples;
    // Whether the sample at a place of it is of it.
    bool has(float2 at) { return (samples >> placeNear(at) & 1u) != 0u; }
};
static const uint kNoLayer = ~0u;
Shown shownAt<let layer : uint>(ViewRef r, PosedRef q, int2 on) {
    const int3 p = int3(clamp(on, int2(0), int2(g.p->size) - 1), 0);
    if (layer == 0u) {
        const uint2 v = q.shown.Load(p);
        return { shownDepth(v), v.y, v.x & 15u };
    }
    const float2 v = r.near1.Load(p);
    if (v.x <= 0.0) return { shownDepth(q.shown.Load(p)), kNoLayer, 15u };  // the solid surface that is there, for that may hide it
    const float range = g.p->range[0];
    return { range > 0.0 ? 1.0 - (1.0 / v.x - 1.0) / range : v.x, setsOf(q.posed)[f2h(abs(v.y)) - 0x400u], 15u };
}

// Where the view shows a thing at a place. For the pixel's middle that is the pixel that the place lies in, or one of the three
// others about it, for just past its edge a thing is there still: from there the pixel's own places have some of it. A place
// itself (`own`) has what the view's sample there has. A sample that the pixel's nearest thing leaves free is of something
// farther, and nobody has kept what: the first farther one that asks has it, in the depth that it came with (`tells`: false).
struct Stand { int2 on; Shown s; bool tells; };
bool stands<let layer : uint>(ViewRef r, PosedRef q, Things* list, uint set, float z, float2 at, bool own, out Stand to) {
    to.on = int2(floor(at));
    to.s = shownAt<layer>(r, q, to.on);
    to.tells = true;
    if (own) {
        if ((to.s.samples >> placeNear(at) & 1u) != 0u) return to.s.set == set;
        to.tells = false;
        // Things that hold still together are one: then it is another where the list has one in a depth that is nearer to its own.
        bool other = to.s.set != set;
        for (uint m = 0; m < min(list->n & 0xffu, kMost) && !other; ++m) other = list->set[m] == set && abs(list->z[m] - to.s.z) < abs(z - to.s.z);
        const bool farther = other && to.s.z > z;
        to.s.z = 0.0;  // it hides nothing there
        return farther;
    }
    if (to.s.set == set) return true;
    const int2 side = select(at < float2(to.on) + 0.5, int2(-1), int2(1));
    for (uint j = 1u; j < 4u; ++j) {
        const int2 by = to.on + side * int2(j & 1u, j >> 1u);
        const Shown n = shownAt<layer>(r, q, by);
        if (n.set == set) { to.on = by; to.s = n; return true; }
    }
    return false;
}

struct Found {
    float2 at;    // of the view
    float depth;  // then, the raster's: nearer is more
    float z;      // the view's there
    uint set;
    bool any;
};
// What the moment before found, from which the next one starts: which entry of the list, and its depth in the view.
struct Last { uint m; float z; float2 way; uint set; };
Last none() { return { ~0u, 0.0, float2(0.0), 0u }; }

// px: how far what stands there may be from where it was sought and be what is seen. For a place no more than its own quarter, for a
// thin bar's neighbour may be another. The middle only says whether the places have to look.
static const float kNear = 0.25;
// How far a moment is from the view's instant towards the shutter's opening or its close: -1 to 1.
float beforeOrAfter(ViewRef r, float t) { return t < r.time.x ? (t - r.time.x) / r.time.x : (t - r.time.x) / (1.0 - r.time.x); }
// A thing that bends: each point has a way of its own. The place whose way leads here, by the last two that were read (Broyden's
// step).
Found bent<let layer : uint>(ViewRef r, PosedRef q, Things* list, uint set, float2 x, float t, float2 start, bool own) {
    Found f = { x, 0.0, 0.0, set, false };
    const float by = beforeOrAfter(r, t);
    float2 d = start, lastR = float2(0.0), lastStep = float2(0.0);
    for (uint i = 0; i < 6u; ++i) {
        const float2 at = x - d;
        if (!inside(at)) return f;
        Stand stand;
        if (!stands<layer>(r, q, list, set, 0.0, at, own, stand)) return f;
        const Shown s = stand.s;
        const int2 xy = stand.on;
        const uint3 p = q.ways[(layer * g.p->size.y + uint(xy.y)) * g.p->size.x + uint(xy.x)].packed;
        const float4 ways = float4(unpackHalf2(p.x), unpackHalf2(p.y));
        const float2 deep = unpackHalf2(p.z);
        const float2 to = onWay(ways.xy, ways.zw, by), off = to - d;
        f.at = x - to;
        f.z = s.z;
        f.depth = s.z * (1.0 + onWay(float2(deep.x - 1.0), float2(deep.y - 1.0), by).x);
        f.any = all(abs(off) < (own ? kNear : 0.75));
        if (all(abs(off) < 0.1)) return f;
        float2 step = off;
        if (i != 0u) {
            const float2 y = off - lastR;
            const float dy = -dot(lastStep, y), dd = dot(lastStep, lastStep);
            if (dy > 0.1 * dd) step = off + (lastStep + y) * (dot(lastStep, off) / dy);
            if (dot(step, step) > 16.0 * dot(off, off)) step = off;
        }
        lastR = off;
        lastStep = step;
        d += step;
    }
    return f;
}
// The nearest thing of the layer that is at x at the moment t. `hider`: not 0 where something of the list may be there and the view
// can't tell: the nearest that stands in the way there, or 1 where that isn't known.
// `own`: x is one of the pixel's places and not its middle.
Found search<let layer : uint>(uint k, uint slot, float2 x, float t, bool own, inout Last last, out float hider) {
    const ViewRef r = g.views[k];
    const PosedRef q = posedOf(k);
    Things* list = (Things*)g.lists + slot;
    const uint n = min(list->n & 0xffu, kMost);
    const bool more = (list->n & kMore) != 0u;
    PoseRows* rows = rowsOf(q.posed);
    Found best = { x, -1.0, 0.0, kNothing, false };
    uint bestM = ~0u;
    float2 way = float2(0.0);
    hider = 0.0;
    for (uint m = 0; m < n; ++m) {
        if (best.any && best.depth >= list->near[m]) break;  // the rest are farther
        const uint set = list->set[m];
        if (set == kNothing) {
            // Where the view has something, that may hide more than the background.
            if (layer == 0u && !best.any && (g.flags & UNDER) != 0u) hider = max(hider, shownAt<0>(r, q, int2(floor(x))).z);
            continue;
        }
        Found f = { x, -1.0, 0.0, set, false };
        if (posesIn(set) == 1u) {
            Stand stand;
            f.any = stands<layer>(r, q, list, set, list->z[m], x, own, stand);
            f.z = f.depth = stand.tells ? stand.s.z : list->z[m];
            // Another thing in front of it here hides it, if it goes on behind that; the list knows only that it is about.
            if (!f.any && stand.s.z > list->z[m]) hider = max(hider, stand.s.z);
        } else if (bends(set)) {
            const float2 from = unpacked(asuint(list->z[m]));
            const float by = beforeOrAfter(r, t);
            f = bent<layer>(r, q, list, set, x, t, m == last.m ? by * last.way : onWay(from, from + unpacked(list->v[m]), by), own);
            if (!f.any) hider = max(hider, shownAt<layer>(r, q, int2(floor(x))).z);
        } else {
            PoseRows pose = poseAt(rows, set, t);
            float z = m == last.m ? last.z : list->z[m], lastR = 0.0, lastStep = 0.0;
            uint its = set;
            if (more && m == last.m) { its = last.set; if (posesIn(its) > 1u && !bends(its)) pose = poseAt(rows, its, t); else its = set; }
            float2 at = comes(pose, x, z);
            for (uint i = 0; i < 6u; ++i) {
                f.any = false;
                if (!inside(at)) { hider = 1.0; break; }
                Stand stand;
                const bool there = stands<layer>(r, q, list, its, z, at, own, stand);
                const Shown s = stand.s;
                if (!there) {
                    // What isn't listed goes about as something listed does: from here on it is asked what stands there.
                    if (more && stand.tells && posesIn(s.set) > 1u && !bends(s.set) && s.set != set) {
                        its = s.set;
                        pose = poseAt(rows, its, t);
                        z = s.z;
                        lastStep = 0.0;
                        at = comes(pose, x, z);
                        continue;
                    }
                    if (s.z > z) hider = max(hider, s.z);
                    break;
                }
                if (!stand.tells) {
                    f.at = at;
                    f.z = z;
                    f.set = its;
                    f.any = true;
                    break;
                }
                const float2 to = comes(pose, x, s.z), miss = abs(to - at);
                f.at = to;
                f.z = s.z;
                f.set = its;
                f.any = all(miss < (own ? kNear : 0.75));
                if (all(miss < 0.1)) break;
                // On what is seen aslant the depth changes with the place, evenly as the raster has it: the last two tell how fast.
                const float r = s.z - z;
                float step = r;
                if (lastStep != 0.0) {
                    const float slope = (r - lastR) / lastStep;
                    if (abs(slope) > 0.05) step = -r / slope;
                    if (!(abs(step) < 8.0 * abs(r))) step = r;
                }
                lastR = r;
                lastStep = step;
                z = max(z + step, 0.25 * z);
                at = comes(pose, x, z);
                // Before a camera that moves, things that hold still are one: a nearer one may stand in the way of a farther.
                if (i == 5u && !f.any && s.z > list->z[m]) hider = max(hider, s.z);
            }
            if (f.any) f.depth = goes(pose, f.at, f.z).z;
        }
        if (f.any && f.depth > best.depth) {
            const float by = beforeOrAfter(r, t);
            best = f;
            bestM = m;
            way = (x - f.at) / (abs(by) > 1e-3 ? by : 1e-3);
        }
    }
    if (best.any) {
        // Things that hold still together are one, and yet are listed by their depths: the next moment looks for this one from here and
        // for a nearer one, that may come before it, from that one's own depth.
        for (uint m = 0u; m < n && !bends(best.set); ++m)
            if (list->set[m] == best.set && abs(list->z[m] - best.z) < abs(list->z[bestM] - best.z)) bestM = m;
        last = { bestM, best.z, way, best.set };
        hider = 0.0;
    }
    // Nothing of the list is there, and all of it could be told: the empty background, where the tile has any.
    else if (layer == 0u && hider == 0.0 && n != 0u && (more || list->set[n - 1u] != kNothing)) hider = 1.0;
    return best;
}
// px: what parts by less at a moment is read as one. Things that hold still before a camera that moves are one set, and yet part:
// it is where each is then that tells. As the limits of tile_class.slang it is what an eye can't tell, so in a picture's height (unit).
static const float kTogetherAt1080 = 0.35;
float together() { return kTogetherAt1080 * g.p->unit; }
// How far what the view shows at a place has gone from there at the moment t.
struct Seen { Shown s; float2 gone; };
Seen seenOf(ViewRef r, PosedRef q, float2 at, float t) {
    const int3 on = clamped(at);
    Seen to = { shownAt<0>(r, q, on.xy), past(r, t) * r.motion0.Load(on) };
    const uint set = to.s.set;
    if (bends(set)) {
        const uint3 p = q.ways[uint(on.y) * g.p->size.x + uint(on.x)].packed;
        to.gone = onWay(unpackHalf2(p.x), unpackHalf2(p.y), beforeOrAfter(r, t));
    } else if (!goesStraight(set)) to.gone = goes(poseAt(rowsOf(q.posed), set, t), float2(on.xy) + 0.5, to.s.z).xy - (float2(on.xy) + 0.5);
    return to;
}
bool part(Seen a, Seen b) { return distance(a.gone, b.gone) >= together(); }
// What a moment uncovers that the view hides, without a ray: against the way of what stands before it in the view, to where that
// ends. What is farther there is what comes to be seen, taken from just past the edge, be it a sample alone that the thing leaves
// free between two of its bars. What is nearer there hides more of the surface itself, which looks as it does just before that
// edge. All ways are seen from the farthest thing of the tile's list, so that a camera that moves makes no difference.
static const uint kThrough = ~1u;  // Found::set: a free sample, of something farther, and nobody has kept what
// Where what stands before something at `at` in the view ends, for a moment when that something is at x: the last place that is still of
// it, and the first past it, on the way `back`. `gone`: whether it ends on the way at all; `through`: at a sample that is free.
struct Edge { float2 before, past, back; Seen own, there; bool gone, through; };
Edge edgeFrom(ViewRef r, PosedRef q, float2 at, float2 x, float t) {
    // At 1 lies what is at x if it goes as that thing does. The edge lies between the two, where a sample is free or something
    // begins that goes another way (`back` is how far the two have parted): six steps find about where, four halves just where.
    Seen own = seenOf(r, q, at, t), there = own;
    const float2 back = x - (at + own.gone);
    float least = 0.0, past = 1.0;
    bool gone = !own.s.has(at);
    if (gone) past = 0.0;
    uint walked = 0u;
    [loop] for (uint i = 0; i < 10u && past != 0.0; ++i) {
        if (!gone && walked == 6u) break;
        const float on = gone ? 0.5 * (least + past) : float(++walked) / 6.0;
        const float2 place = at + on * back;
        const Seen s = seenOf(r, q, place, t);
        if (!s.s.has(place) || distance(own.gone, s.gone) > 0.25 * length(back)) { past = on; there = s; gone = true; }
        else { least = on; own = s; }
        if (gone && i < 5u) i = 5u;
    }
    const float2 on = at + past * back, low = float2(0.5), high = float2(g.p->size) - 0.5;
    const Edge to = { clamp(at + least * back, low, high), clamp(on, low, high), back, own, there, gone, gone && !there.s.has(on) };
    return to;
}
// Whether a pixel's own light has what is transparent there in it: one in which something solid ends before that (kNone), in a given view.
#ifdef GIVEN
bool hasBoth(ViewRef r, int3 on) { return r.layered != 0u && r.near1.Load(on).x == kNone; }
#else
bool hasBoth(ViewRef r, int3 on) { return false; }  // there each sample has it apart
#endif
// The place past an edge, or up to 2 px farther from it: the first where the transparent layer at the depth z would be seen or isn't there.
// The pixel in which something solid ends has what is transparent behind that in its own light, and not apart from it (kNone), and where
// solid things are nearer they hide it. An edge at a sample that is free may have the thing on either side. False where none is clear.
bool clearOf(ViewRef r, PosedRef q, Edge e, float z, out float2 at) {
    at = e.past;
    const float longest = max(abs(e.back.x), abs(e.back.y));
    if (longest == 0.0) return false;
    const float2 one = e.back / longest;
    const bool either = e.gone && !e.own.s.has(e.before);
    [loop] for (uint i = 0u; i < (either ? 5u : 3u); ++i) {
        const float by = !either ? float(i) : (i & 1u) != 0u ? float(i + 1u >> 1u) : -float(i >> 1u);
        at = clamp(e.past + by * one, float2(0.5), float2(g.p->size) - 0.5);
        const float near = r.near1.Load(clamped(at)).x;
        if (near > 0.0 || (near != kNone && shownAt<0>(r, q, int2(floor(at))).z <= z)) return true;
    }
    return false;
}
Found beside(uint k, uint slot, float2 x, float t) {
    const ViewRef r = g.views[k];
    const PosedRef q = posedOf(k);
    Things* list = (Things*)g.lists + slot;
    PoseRows* rows = rowsOf(q.posed);
    uint m = min(list->n & 0xffu, kMost);
    while (m > 0u && list->set[m - 1u] == kNothing) --m;
    float2 at = x;
    if (m > 0u && posesIn(list->set[m - 1u]) > 1u && !bends(list->set[m - 1u])) at = comes(poseAt(rows, list->set[m - 1u], t), x, list->z[m - 1u]);
    const Edge e = edgeFrom(r, q, clamp(at, float2(0.5), float2(g.p->size) - 0.5), x, t);
    Found f = { e.gone && !e.through && e.there.s.z > e.own.s.z ? e.before : e.past, 0.0, 0.0, kNothing, true };
    const Shown s = shownAt<0>(r, q, int2(floor(f.at)));
    f.z = e.through && m > 0u ? list->z[m - 1u] : s.z;  // through: that of the farthest thing here
    f.set = e.through ? kThrough : s.set;
    f.depth = f.z;
    return f;
}
// Whether the view shows something at x that is before what was found there for a moment.
bool isHidden(ViewRef r, PosedRef q, Found found, float2 x) {
    const Shown s = shownAt<0>(r, q, int2(floor(x)));
    return s.set != kNothing && (!found.any || s.z > (s.set == found.set ? 1.02 : 1.0) * found.z);
}
// The transparent layer at x where something solid hides it in the view: as it is just past that thing's edge, on the way that the thing
// leaves it free by. False where it isn't there, or, with `told` false, where nobody can tell. `found`: what is seen there under it.
bool layerBeside(uint k, uint slot, float2 x, float t, Found found, out float2 at, out float z, out bool told) {
    const ViewRef r = g.views[k];
    const PosedRef q = posedOf(k);
    Things* list = (Things*)g.lists + slot;
    PoseRows* rows = rowsOf(q.posed);
    at = x;
    z = 0.0;
    told = (list->n & kMore) == 0u;
    const uint n = min(list->n & 0xffu, kMost);
    for (uint m = 0u; m < n; ++m) {
        const uint set = list->set[m];
        if (set == kNothing) continue;
        const float2 from = posesIn(set) > 1u && !bends(set) ? comes(poseAt(rows, set, t), x, list->z[m]) : x;
        if (bends(set) || !inside(from)) { told = false; continue; }
        if (shownAt<0>(r, q, int2(floor(from))).z <= list->z[m]) continue;  // nothing hides it: it isn't there
        const Edge e = edgeFrom(r, q, from, x, t);
        if (!clearOf(r, q, e, list->z[m], at)) { told = false; continue; }
        const Shown s = shownAt<1>(r, q, int2(floor(at)));
        z = s.z;
        if (s.set == set) return true;
        told = told && e.gone;
    }
    if (!told || !isHidden(r, q, found, x)) return false;
    // The list has what some pixel of the tile shows: of what is hidden in all of them it says nothing.
    const Edge e = edgeFrom(r, q, x, x, t);
    if (!e.gone || !clearOf(r, q, e, max(found.z, 0.0), at)) { told = false; return false; }
    const Shown s = shownAt<1>(r, q, int2(floor(at)));
    z = s.z;
    if (s.set == kNoLayer || s.z < found.z) return false;
    for (uint m = 0u; m < n; ++m) if (list->set[m] == s.set) return false;
    return true;
}
// Whether one read about the place that the pixel's middle sees, along `way`, is all that its places see: they have the same
// thing, or what they have beside it is still as near to it as in the view. `apart`: how far the tile's things part, px.
bool isAlone(ViewRef r, PosedRef q, Found f, float t, float apart, float2 way) {
    if (abs(t - r.time.x) * apart < together()) return true;
    const Seen its = seenOf(r, q, f.at, t);
    const int2 on = int2(floor(f.at)), side = select(f.at < float2(on) + 0.5, int2(-1), int2(1));
    if (its.s.samples != 15u) return false;
    for (uint j = 1u; j < 4u; ++j) {
        const Seen s = seenOf(r, q, float2(on + side * int2(j & 1u, j >> 1u)) + 0.5, t);
        if (s.s.samples != 15u || part(its, s)) return false;
    }
    // Along the way what turns, or runs away from the camera, goes ever more unlike, as much more one way as less the other.
    const float far = dot(way, way);
    for (uint j = 0u; j < (far > 9.0 ? 2u : far > 2.25 ? 1u : 0u); ++j) {
        const float2 by = way * (j == 0u ? 0.5 : 0.25);
        if (length(seenOf(r, q, f.at - by, t).gone + seenOf(r, q, f.at + by, t).gone - 2.0 * its.gone) >= together()) return false;
    }
    return true;
}
// `apart`, `longest`: how far the tile's things part over the shutter, and the farthest that one goes, px.
struct Starts { float2 here; float apart, longest; Last solid, glassy; };
Starts startsOf<let kind : uint>(uint k, uint tile, uint2 xy) {
    Starts from = { float2(0.0), 0.0, 0.0, none(), none() };
    const float2 at = float2(xy) + 0.5;
    if ((g.kinds[tile] & kOne) != 0u) from.here = kind == ALONG_GLASS || kind == GLASS ? oneMotion<1>(tile, at) : oneMotion<0>(tile, at);
    else {
        Things* list = (Things*)g.lists + slotOf(k, 0, 0, tile);
        from.longest = list->longest;
        for (uint m = 0u; m < min(list->n & 0xffu, kMost); ++m)
            from.apart = max(from.apart, (list->n & kCurved << m) != 0u ? list->way[m] : length(unpacked(list->v[m]) - unpacked(list->v[0])));
    }
    return from;
}
// The same in the view k, whose part of the shutter t is in, and where that can't tell what is there in the others, the nearest
// in time first. `k` is then the view that it was found in.
Found searchAll<let layer : uint>(inout uint k, uint tile, float2 x, float t, bool place, inout Last last, out float hider) {
    const uint own = k;
    Found f = search<layer>(own, slotOf(own, layer, 0, tile), x, t, place, last, hider);
    [ForceUnroll] for (uint v = 1u; v < 2u * VIEWS; ++v) {
        if (f.any || hider == 0.0) break;
        const int other = int(own) + ((v & 1u) != 0u ? int(v + 1u) / 2 : -int(v / 2u));
        if (other < 0 || other >= int(VIEWS)) continue;
        Last from = none();
        float hides;
        const Found there = search<layer>(uint(other), slotOf(uint(other), layer, 0, tile), x, t, place, from, hides);
        if (!there.any && hides > 0.0) continue;
        f = there;
        k = uint(other);
        hider = hides;
    }
    return f;
}
// What the view hides, in the layer behind it. Of that no list tells, so each thing listed says where to look first, and from
// there on what the layer has at a place says by its own pose where it is seen. True where the layer tells, and be it that
// nothing is there.
bool searchBehind(uint slot, float2 x, float t, inout Found f, inout uint seen) {
    if ((g.flags & UNDER) == 0u) return false;
    const ViewRef r = g.views[kBehind];
    const PosedRef q = posedOf(kBehind);
    Things* list = (Things*)g.lists + slot;
    PoseRows* rows = rowsOf(q.posed);
    bool told = false;
    const uint n = min(list->n & 0xffu, kMost);
    for (uint m = 0; m <= n; ++m) {  // and the place itself, for what holds still
        const uint first = m < n ? list->set[m] : kNothing;
        const bool hasPose = posesIn(first) > 1u && !bends(first);
        if (!hasPose && m < n) continue;
        float2 at = x;
        if (hasPose) at = comes(poseAt(rows, first, t), x, list->z[m]);
        for (uint i = 0; i < 6u; ++i) {
            if (!inside(at)) break;
            const uint2 tile = uint2(at) / kTile;
            if ((g.kinds[tile.y * g.p->tiles.x + tile.x] & kSecond) == 0u) break;  // not drawn there
            const Shown s = shownAt<0>(r, q, int2(floor(at)));
            if (bends(s.set)) break;
            if (s.set == kNothing) { told = true; break; }
            const bool rests = posesIn(s.set) == 1u;
            PoseRows pose;
            if (!rests) pose = poseAt(rows, s.set, t);
            const float2 to = rests ? x : comes(pose, x, s.z);
            const bool there = all(abs(to - at) < 0.75);
            at = to;
            if (!there) continue;
            told = true;
            const float depth = rests ? s.z : goes(pose, to, s.z).z;
            if (!f.any || depth > f.depth) {
                f = { to, depth, s.z, s.set, true };
                seen = kBehind;
            }
            break;
        }
    }
    return told;
}
// What is seen at x at the moment t, in whichever view tells, and beside what hides it where none does. Not `any`: the empty
// background. `place`: x is one of the pixel's places and not its middle. `hider` as search() has it.
Found seenAt(inout uint k, uint tile, float2 x, float t, bool place, inout Last last, out float hider) {
    const uint own = k, slot = slotOf(own, 0, 0, tile);
    Found hit = searchAll<0>(k, tile, x, t, place, last, hider);
    if (!hit.any && hider > 0.0 && !searchBehind(slot, x, t, hit, k)) hit = beside(own, slot, x, t);
    return hit;
}
// The empty background's, one colour everywhere, with the layer over it where there is one.
void backgroundLight<let glass : bool>(Over over, Layer layer, out float4 c, out float3 d) {
    c = float4(0);
    d = float3(0);
    if (kTwoLights || glass || !kLit) c.xyz = float3(g.tables[0], g.tables[1], g.tables[2]);
#ifdef AIRED
    gMore = 0.0;
    if (airEach()) airOver(c, d, 0.0);
#endif
    if (over != Over.Found) return;
    c = layer.through * c + layer.ow;
    d = layer.through * d + layer.s;
#ifdef AIRED
    gMore *= layer.through * layer.through;
#endif
}
// How often each of the pixel's places looks within a moment that lasts `lasts` of the shutter, where things part by `apart` px over
// all of it: close enough for what is thin, and where they hardly part, for an edge that goes by a part of a pixel.
// Where all go farther than that together, a look reads the samples along the way till the next one, and then things may part by
// less until then. `share`: 1/4 of the pixel's places, which look in turn (placeTime): what one misses between two of its looks another meets.
static const float kStepAt1080 = 0.7;  // px between the samples of a place
float stepOfPlace() { return kStepAt1080 * g.p->unit; }
uint looks(Starts from, float lasts, float share = 1.0) {
    const float apart = share * from.apart, step = share * from.longest * lasts;
    const float between = stepOfPlace();
    uint n = clamp(uint(ceil(max(apart / between, min(8.0 * apart, 8.0)) * lasts)), 1u, 8u);
    if (step > between * float(n)) n = clamp(uint(ceil(apart * lasts / together())), n, 8u);
    return n;
}
// What a pixel's middle, or one of its places, sees at a moment: a thing or the empty background, and what lies over it (Source
// has the three). `hides`: as search() has it. `seen`: the view that the thing was found in.
struct Middle { Found hit; Over over; Layer layer; float near, hides; uint seen; };
Middle seenThen<let kind : uint>(uint k, uint tile, float2 at, float t, bool place, inout Starts starts, inout bool moved) {
    const ViewRef r = g.views[k];
    const PosedRef q = posedOf(k);
    Middle m;
    m.seen = k;
    m.hit = seenAt(m.seen, tile, at, t, place, starts.solid, m.hides);
    if (m.hit.any) moved = moved || any(abs(m.hit.at - at) > kStill);
    else moved = moved || shownAt<0>(r, q, int2(floor(at))).set != kNothing;
    m.over = Over.Nothing;
    m.layer = noLayer();
    m.near = kNone;
    if (kind != GLASS || (g.kinds[tile] & kSees) == 0u) return m;
    float hider, z;
    float2 past;
    bool told = false;
    const Found on = search<1>(k, slotOf(k, 1, 0, tile), at, t, false, starts.glassy, hider);  // the slab of the view that is nearest
    const bool hidden = !on.any && isHidden(r, q, m.hit, at);
    if (on.any) {
        moved = moved || any(abs(on.at - at) > kStill);
        m.near = keptOf(on.z);
        const Shares about = sharesOf(r, bilinear(on.at), m.near);
        float4 display = float4(0);
        if ((g.flags & DISPLAY_GLASS) != 0u) display = read(r.display, about);
        m.layer = layerOf(read(r.glass, about), display);
        m.over = about.none ? Over.Own : Over.Found;
        if (about.none) m.near = 1e30;
    } else if ((hider > 0.0 || hidden) && layerBeside(k, slotOf(k, 1, 0, tile), at, t, m.hit, past, z, told)) {
        const int3 on = clamped(past);
        m.near = keptOf(z);
        m.layer = layerOf(r.glass.Load(on), (g.flags & DISPLAY_GLASS) != 0u ? r.display.Load(on) : float4(0));
        m.over = Over.Found;
    } else if (m.hit.any && m.seen == kBehind && hider > 0.0) {
        // The layer hides with the surface behind it, and nothing has it there: both from beside.
        m.seen = k;
        m.hit = beside(k, slotOf(k, 0, 0, tile), at, t);
        m.over = Over.Own;
        m.near = keptOf(m.hit.z);
    } else if (told || (hider == 0.0 && !hidden && (((Things*)g.lists)[slotOf(k, 1, 0, tile)].n & kMore) == 0u)) {
        // Nothing transparent is there, though pixels about the place that is read may have some.
        m.over = Over.Found;
        m.near = 1e30;
    } else if (m.hit.any) {
        // Something solid may hide the layer, or nothing of it is here: about the place each pixel has its own, where it lies
        // behind what hides it or what was found.
        m.over = Over.Own;
        m.near = keptOf(max(hider, m.hit.z));
    }
    return m;
}
// The light at the middle of the pixel whose place falls on a surface at `middle` + its own `off`, where all about it is of that surface:
// false elsewhere. `fine`: by the cubic, else the texel's there.
bool onSurface(Source from, uint set, float2 middle, bool fine, out float4 c, out float3 d) {
    c = float4(0);
    d = float3(0);
    const Cubic q = cubicAt(middle);
    Surface its = Surface();
    for (uint j = 0u; j < 4u; ++j)
        if (!its.goesOnAt(from.r, texel(q, 5u + (j & 1u) + 4u * (j >> 1u))) || its.set != set) return false;
    if (!fine) {
        from.read<false, false>(clamped(middle), 0u, c, d);
        return true;
    }
    Read all = reading();
    float more = 0.0;
    for (uint j = 0u; j < 16u; ++j) {
        float4 a;
        float3 b;
        from.read<false, false>(texel(q, j), 0u, a, b);
        add<kTwoLights>(all, q, j, a, b);
#ifdef AIRED
        more += weight(q, j) * gMore;
#endif
    }
    close<kTwoLights>(all, c, d);
#ifdef AIRED
    gMore = max(more, 0.0);
#endif
    return true;
}
// The light of what one of a pixel's places, which lies `off` from its middle, sees at the moment t, by the samples that it falls on till the
// place looks again, `lasts` later, but for those of what has parted from it. A pattern on a surface is seen from the pixel's middle, as
// a plain step looks at it for all four places.
void placeLight<let layered : bool>(uint k, Middle m, Starts starts, float t, float lasts, float2 off, out float4 c, out float3 d) {
    c = float4(0);
    d = float3(0);
    if (!m.hit.any) {
        backgroundLight<layered>(m.over, m.layer, c, d);
        return;
    }
    const ViewRef r = g.views[k];
    const PosedRef q = posedOf(k), p = posedOf(m.seen);
    // Where it is known what lies over the thing, that is laid over the thing's own light. What the view has over the pixel says nothing of
    // it: that lies there, and at another moment.
    const bool known = layered && m.over == Over.Found, covered = known && keptOf(m.hit.z) <= m.near;
    const Source source = sourceOf(g.views[m.seen], m.hit.at, m.over, m.layer, m.near, kAll);
    // A sample that is free (kThrough) is of something farther than its pixel's nearest thing, whose way isn't its own: that is read where it is.
    const float2 goes = m.seen == k && m.hit.set != kThrough ? lasts / (r.time.z - r.time.y) * r.motion0.Load(clamped(m.hit.at)) : float2(0);
    const uint reads = starts.apart * lasts <= together() ? clamp(uint(ceil(length(goes) / stepOfPlace())), 1u, 8u) : 1u;
    Seen its;
    if (reads > 1u) its = seenOf(r, q, m.hit.at, t);
    uint had = 0u;
    float more = 0.0;
    [loop] for (uint e = 0u; e < reads || had == 0u; ++e) {
        const float2 place = e < reads ? m.hit.at - ((float(e) + 0.5) / float(reads) - 0.5) * goes : m.hit.at;
        const int3 to = clamped(place);
        uint sample = placeNear(place);
        if (e < reads && reads > 1u && part(its, seenOf(r, q, place, t))) continue;
        // Beside what hides it a thing's own sample.
        if (m.hides > 0.0) {
            const Shown s = shownAt<0>(r, p, to.xy);
            if (s.set == m.hit.set && (s.samples >> sample & 1u) == 0u && s.samples != 0u) sample = firstbitlow(s.samples);
        }
        float4 a;
        float3 b;
        if (known && !hasBoth(source.r, to)) {
            source.read<false, true>(to, sample, a, b);
            apart(a, b);
            if (covered) {
                a = m.layer.through * a + m.layer.ow;
                b = m.layer.through * b + m.layer.s;
#ifdef AIRED
                gMore *= m.layer.through * m.layer.through;
#endif
            }
        } else if (layered || m.hides > 0.0 || m.seen != k || !onSurface(source, m.hit.set, place - off, reads <= 2u, a, b)) source.read<layered, true>(to, sample, a, b);
        c += a, d += b;
#ifdef AIRED
        more += gMore;
#endif
        ++had;
    }
    c /= float(had), d /= float(had);
#ifdef AIRED
    gMore = more / float(had);
#endif
}
// Most pixels are of one thing at a moment, whose light one read about its place gives: true. Where an edge is about, each of the
// pixel's places has to look for itself: for what is there at its own instants, by that thing's own pose, and takes the light of the
// sample that it falls on, which is of one surface. What is thin may go by between two moments: so the middle looks at as many
// instants of this one as the places would.
bool isWhole<let kind : uint>(uint k, uint tile, float2 at, float t, float lasts, Starts starts, Middle m) {
    const ViewRef r = g.views[k];
    const PosedRef q = posedOf(k);
    const float interval = lasts / (r.time.z - r.time.y);
    if (m.seen != k || m.hides > 0.0 || (m.hit.any && !isAlone(r, q, m.hit, t, starts.apart, interval * r.motion0.Load(clamped(m.hit.at))))) return false;
    const uint n = looks(starts, lasts), slot = slotOf(k, 0, 0, tile);
    Last from = starts.solid;
    [loop] for (uint i = 0u; i < n && n > 1u; ++i) {
        const float then = t + ((float(i) + 0.5) / float(n) - 0.5) * lasts;
        float hides;
        const Found f = search<0>(k, slot, at, then, false, from, hides);
        if (hides > 0.0 || f.any != m.hit.any || f.set != m.hit.set || (f.any && !isAlone(r, q, f, then, starts.apart, interval * r.motion0.Load(clamped(f.at))))) return false;
    }
    return true;
}
// ---------------------------------------------------------------- a pixel's things over the whole shutter
// One thing alone.
//
// Most pixels of a tile whose things part see one of them from the shutter's opening to its close. Then its light is one read along the way
// that the thing goes, as in a tile that all goes as one, and nobody has to look at each instant who is there. The view's squares of one thing
// (Block) tell: where all squares about the thing's way through the view are its own, and all about the ways of the others, which might come
// before it, are not theirs and hide nothing of them.
static const float kBlockSide = 4.0, kFarthestWay = 128.0;  // px: a square's side; no longer way is gone through
Block blockAt(PosedRef q, float2 at) {
    const uint2 on = uint2(clamp(at, float2(0), float2(g.p->size) - 1.0));
    return q.blocks[kBlocks * (on.y / kTile * g.p->tiles.x + on.x / kTile) + (on.y % kTile / 4u) * 4u + on.x % kTile / 4u];
}
// Whether the squares about a place, 2 px to each side at least, are all of the thing `set` that goes on in the depth z; or with `none` whether
// it is in none of them, nor hidden by what they show.
bool isAround(PosedRef q, float2 at, uint set, float z, bool none) {
    for (uint j = 0u; j < 4u; ++j) {
        const Block b = blockAt(q, at + float2((j & 1u) != 0u ? 2.0 : -2.0, (j & 2u) != 0u ? 2.0 : -2.0));
        if (none ? b.set == kMixed || b.z >= (b.set == set ? 0.8 : 1.0) * z : b.set != set || abs(b.z - z) > 0.2 * z) return false;
    }
    return true;
}
// Whether a tile's things can be looked at by their ways: all are listed, and none bends.
bool goesByWays(uint k, uint tile) {
    Things* list = (Things*)g.lists + slotOf(k, 0, 0, tile);
    bool can = (list->n & kMore) == 0u && (g.kinds[tile] & kOne) == 0u;
    for (uint m = 0u; m < min(list->n & 0xffu, kMost); ++m) can = can && !bends(list->set[m]);
    return can;
}
struct Along { uint set; float z; float2 way; bool curved; };
bool allAlong(uint k, uint tile, float2 x, out Along to) {
    const ViewRef r = g.views[k];
    const PosedRef q = posedOf(k);
    Things* list = (Things*)g.lists + slotOf(k, 0, 0, tile);
    PoseRows* rows = rowsOf(q.posed);
    const Shown s = shownAt<0>(r, q, int2(floor(x)));
    to.set = s.set, to.z = s.z, to.way = float2(0), to.curved = false;
    const uint n = min(list->n & 0xffu, kMost);
    if ((list->n & kMore) != 0u || bends(s.set) || (s.set != kNothing && s.samples != 15u)) return false;
    [loop] for (uint m = 0u; m <= n; ++m) {
        const bool its = m == n;  // the pixel's own thing last
        const uint set = its ? s.set : list->set[m];
        const float z = its ? s.z : list->z[m];
        if (set == kNothing && !its) continue;
        if (!its && list->near[m] < 0.98 * s.z) continue;  // it stays behind
        if (bends(set)) return false;
        if (!its && set == s.set && abs(z - s.z) <= 0.2 * s.z) continue;
        const bool goes_ = posesIn(set) > 1u;
        const float way = !goes_ ? 0.0 : its ? wayOf(rows, set, x, z) : list->way[m];
        if (way > kFarthestWay) return false;
        const uint parts = goes_ ? uint(ceil(way / kBlockSide)) + 1u : 0u;
        PoseRows pose;
        [loop] for (uint i = 0u; i <= parts; ++i) {
            float2 at = x;
            if (goes_) {
                pose = poseAt(rows, set, float(i) / float(parts));
                at = comes(pose, x, z);
                if (!inside(at)) return false;
            }
            if (!isAround(q, at, set, z, !its)) return false;
            // A surface seen aslant has another depth there, which leads elsewhere.
            if (its && goes_ && any(abs(comes(pose, x, blockAt(q, at).z) - at) > 1.5)) return false;
        }
        if (its && goes_) {
            to.way = r.motion0.Load(clamped(x));
            const float2 from = goes(poseAt(rows, set, 0.0), x, z).xy, until = goes(poseAt(rows, set, 1.0), x, z).xy;
            to.curved = !goesStraight(set) || any(abs(from + until - 2.0 * x) > 1.0);
        }
    }
    return true;
}
#if !defined(NO_LIGHT) && !defined(BARE) && !defined(SOLIDS)
// The places of a pixel whose things part.
//
// Its four places look at the same few things at 32 instants and more. Where a thing's way through the view comes by the pixel is worked out
// once for all of them, at the ends of the shutter's eighths, which are straight enough between; and how that place goes on with the thing's
// depth, for the view may have another there than the list. Then a look is a read of the view for each thing, the nearest first.
static const uint kKnots = 9u;
struct Lean { uint open, close; };  // px from its place there for a depth half as much again, when the shutter opens and when it closes
groupshared uint sharedWays[kPlacesGroup * kMost * kKnots];
groupshared Lean sharedLean[kPlacesGroup * kMost];
groupshared uint sharedFar[kPlacesGroup * kMost];  // its depth at the two ends, over the view's
static const float kFine = 32.0;  // of a px
uint packedWay(float2 v) { const int2 i = int2(round(clamp(v, -1000.0, 1000.0) * kFine)); return uint(i.x) & 0xffffu | uint(i.y) << 16u; }
float2 wayFrom(uint v) { return float2(int2(int(v << 16u) >> 16, int(v) >> 16)) / kFine; }
void keepWay(uint k, uint tile, float2 x, uint mine, uint m) {
    const PosedRef q = posedOf(k);
    Things* list = (Things*)g.lists + slotOf(k, 0, 0, tile);
    if (m >= min(list->n & 0xffu, kMost)) return;
    const uint set = list->set[m], to = mine * kMost + m;
    const float z = list->z[m];
    if (posesIn(set) < 2u) {
        for (uint i = 0u; i < kKnots; ++i) sharedWays[to * kKnots + i] = 0u;
        sharedLean[to] = { 0u, 0u }, sharedFar[to] = packHalf2(1.0, 1.0);
        return;
    }
    PoseRows* rows = rowsOf(q.posed);
    float2 lean[2], far;
    for (uint i = 0u; i < kKnots; ++i) {
        const PoseRows pose = poseAt(rows, set, float(i) / float(kKnots - 1u));
        const float2 at = comes(pose, x, z);
        sharedWays[to * kKnots + i] = packedWay(at - x);
        if (i != 0u && i != kKnots - 1u) continue;
        const uint end = i == 0u ? 0u : 1u;
        lean[end] = clamp(comes(pose, x, 1.5 * z) - at, -500.0, 500.0);
        far[end] = goes(pose, at, z).z / max(z, 1e-9);
    }
    sharedLean[to] = { packHalf2(lean[0].x, lean[0].y), packHalf2(lean[1].x, lean[1].y) };
    sharedFar[to] = packHalf2(far.x, far.y);
}
// The nearest thing of a tile's list that one of a pixel's places sees at the moment t, as search() has it. `x`: the place.
Found lookedAt(uint k, uint slot, float2 x, float t, uint mine, inout Last last, out float hider) {
    const ViewRef r = g.views[k];
    const PosedRef q = posedOf(k);
    Things* list = (Things*)g.lists + slot;
    const uint n = min(list->n & 0xffu, kMost), knot = min(uint(t * float(kKnots - 1u)), kKnots - 2u);
    const float f = t * float(kKnots - 1u) - float(knot), by = beforeOrAfter(r, t);
    Found best = { x, -1.0, 0.0, kNothing, false };
    hider = 0.0;
    for (uint m = 0u; m < n; ++m) {
        if (best.any && best.depth >= list->near[m]) break;  // the rest are farther
        const uint set = list->set[m], from = mine * kMost + m;
        if (set == kNothing) {
            if (!best.any && (g.flags & UNDER) != 0u) hider = max(hider, shownAt<0>(r, q, int2(floor(x))).z);
            continue;
        }
        const float2 base = x + lerp(wayFrom(sharedWays[from * kKnots + knot]), wayFrom(sharedWays[from * kKnots + knot + 1u]), f);
        const uint its = by < 0.0 ? sharedLean[from].open : sharedLean[from].close;
        const float2 lean = 2.0 * abs(by) * unpackHalf2(its);  // for a depth that much larger
        const float listed = list->z[m];
        float z = m == last.m ? last.z : listed;
        float2 at = base + (z / listed - 1.0) * lean;
        for (uint i = 0u; i < 4u; ++i) {
            if (!inside(at)) { hider = 1.0; break; }
            Stand stand;
            if (!stands<0>(r, q, list, set, z, at, true, stand)) {
                if (stand.s.z > z) hider = max(hider, stand.s.z);
                break;
            }
            const float2 on = stand.tells ? base + (stand.s.z / listed - 1.0) * lean : at;
            const bool here = all(abs(on - at) < kNear);
            if (stand.tells) z = stand.s.z;
            at = on;
            if (!here) continue;
            const float2 far = unpackHalf2(sharedFar[from]);
            const float depth = z * lerp(1.0, by < 0.0 ? far.x : far.y, abs(by));
            if (depth > best.depth) {
                best = { at, depth, z, set, true };
                last.m = m, last.z = z;
            }
            break;
        }
    }
    if (best.any) hider = 0.0;
    else if (hider == 0.0 && n != 0u && list->set[n - 1u] != kNothing) hider = 1.0;
    return best;
}
// The light of one of a pixel's places over the shutter: its sum.
Parts lightOfPlace(uint k, uint tile, uint2 xy, uint place, uint mine, Starts starts) {
    const uint slot = slotOf(k, 0, 0, tile), n = kOverlays * looks(starts, 1.0 / float(kOverlays), 0.25);
    const float2 off = kPlaces[place] - 0.5, x = float2(xy) + kPlaces[place];
    const float lasts = 1.0 / float(n);
    Parts all = { float4(0), float4(0) };
    Last last = none();
    // What the view hides is found beside what hides it, some ten reads away; while it stays hidden, by the next look too, it is the same.
    Found aside = Found();
    [loop] for (uint i = 0u; i < n; ++i) {
        const float t = (float(i) + (float(place) + 0.5) * 0.25) * lasts;
#ifdef AIRED
        airAt(xy, t);
#endif
        Middle m;
        m.seen = k, m.over = Over.Nothing, m.layer = noLayer(), m.near = kNone;
        m.hit = lookedAt(k, slot, x, t, mine, last, m.hides);
        if (m.hit.any || m.hides == 0.0) aside.any = false;
        else if (aside.any) m.hit = aside;
        else if (!searchBehind(slot, x, t, m.hit, m.seen)) aside = m.hit = beside(k, slot, x, t);
        float4 c;
        float3 d;
        placeLight<false>(k, m, starts, t, lasts, off, c, d);
        gather(all, placeFrom(c, d, 1.0, false), lasts);
    }
    return all;
}
#endif
// Each place at instants of its own, so that together they look four times as often.
float placeTime(uint place, float t, float lasts) { return t + ((float(place & 3u) + 0.5) * 0.25 - 0.5) * lasts; }
#ifdef NO_LIGHT
static const uint kPlaceCount = 4u;
// The pixel at the moment t: true where one read does, and `m` says of what and where; else what its places see is in `sum`.
bool middleAt<let kind : uint>(uint k, uint tile, float2 at, float t, float lasts, float share, inout Starts starts, inout bool moved, out Middle m, inout float3 sum) {
    m = seenThen<kind>(k, tile, at, t, false, starts, moved);
    if (isWhole<kind>(k, tile, at, t, lasts, starts, m)) return true;
    const uint n = looks(starts, lasts, 0.25);
    [loop] for (uint i = 0u; i < kPlaceCount * n; ++i) {
        const uint j = i / n;
        if (i % n == 0u) starts.solid = starts.glassy = none();
        const float then = placeTime(j, t + ((float(i % n) + 0.5) / float(n) - 0.5) * lasts, lasts / float(n));
        const Middle one = seenThen<kind>(k, tile, at + kPlaces[j] - 0.5, then, true, starts, moved);
        float4 c;
        float3 d;
        placeLight<kind == GLASS>(k, one, starts, then, lasts / float(n), kPlaces[j] - 0.5, c, d);
        sum += share / float(kPlaceCount * n) * c.xyz;
    }
    return false;
}
#else
// Into how many each of those instants is parted for a pixel's place (shutter.slang, exposed).
uint finer<let kind : uint>(uint k, uint tile, Starts starts, float lasts, uint n) { return kind == PLAIN || (g.kinds[tile] & kOne) != 0u ? 1u : looks(starts, lasts, 0.25); }
// The light of a pixel of a tile whose things part, where one of them is all that it sees: true. Or where they part by much, and so it is its
// places' (`missed`): there an instant for all of them is seldom enough. `moved`: something goes by.
static const float kFew = 2.0;  // px
#ifndef SOLIDS
bool lightOfOne(uint tile, uint2 xy, inout bool moved, inout Exposure sum) {
    if ((g.kinds[tile] & kOne) != 0u || !goesByWays(0u, tile)) return false;
    const float2 at = float2(xy) + 0.5;
    const Starts starts = startsOf<GENERAL>(0u, tile, xy);
    Along one;
    if (!allAlong(0u, tile, at, one)) {
        if (starts.apart <= kFew) return false;
        moved = sum.missed = true;
        return true;
    }
    if (one.set == kNothing) {
        moved = true;  // what goes with nothing has one light everywhere
        uint parts = 1u;
#ifdef AIRED
        airOf(xy);
        if (airEach()) parts = airParts(airWord);
#endif
        [loop] for (uint k = 0u; k < parts; ++k) {
            float4 c;
            float3 d;
#ifdef AIRED
            airAt(xy, (float(k) + 0.5) / float(parts));
#endif
            backgroundLight<false>(Over.Nothing, noLayer(), c, d);
            gather(sum.all, placeFrom(c, d, 1.0, false), 1.0 / float(parts));
        }
        return true;
    }
    if (!any(abs(one.way) > kStill)) return true;  // as in a tile where nothing moves
    moved = true;
    if (!one.curved) {
        lightAlong<false>(g.views[0], at, one.way, sum);
        return true;
    }
    const ViewRef r = g.views[0];
    PoseRows* rows = rowsOf(posedOf(0u).posed);
    Moment moment = { 1.0 / float(kOverlays), 1.0, 0.0, one.way / float(kOverlays), length(one.way) };
    [loop] for (uint i = 0u; i < kOverlays; ++i) {
        const float t = (float(i) + 0.5) / float(kOverlays), before = lined() ? seenOf(sum.all) : 0.0;
        const PoseRows pose = poseAt(rows, one.set, t);
#ifdef AIRED
        airAt(xy, t);
#endif
        float2 on = comes(pose, at, one.z);
        on = comes(pose, at, shownAt<0>(r, posedOf(0u), int2(floor(on))).z);
        expose<false, ONE_READ>(sourceOf(r, on, Over.Nothing, noLayer(), kNone, kAll), on, moment, kPixel, sum);
        if (lined()) linesPass(xy, t, moment.share, seenOf(sum.all) - before, moment.share, r, on, Over.Nothing, noLayer());
    }
    return true;
}
#endif
// Adds a pixel's light at the moment t, or that of its place `of`, as shutter.slang's lightAt. Always true. By one read there is none
// of a pixel whose places have to look: it has missed something then.
bool lightAt<let kind : uint, let again : bool, let places : uint>(uint k, uint tile, float2 at, float t, float lasts, float share, float2 through, inout Starts starts, inout bool moved, uint of, inout Exposure sum) {
    const ViewRef r = g.views[k];
#ifdef AIRED
    airAt(uint2(at), t);
#endif
    const float before = lined() ? seenOf(sum.all) : 0.0;
    const float interval = lasts / (r.time.z - r.time.y);
    Moment moment = { share, through.x, through.y, interval * starts.here, length(starts.here) / (r.time.z - r.time.y) };
    if (kind == PLAIN || kind == ALONG_GLASS || (g.kinds[tile] & kOne) != 0u) {  // the whole tile as one
        moved = moved || any(abs(starts.here) > kStill);
        const Source from = { r, kind == GLASS || kind == ALONG_GLASS ? Over.Whole : Over.Nothing, noLayer(), 0.0, kAll };
        const float2 place = at - past(r, t) * starts.here;
        expose<kind == GLASS, places>(from, place, moment, of, sum);
        if (lined()) linesPass(uint2(at), t, lasts, seenOf(sum.all) - before, share * through.x, r, place, from.over, noLayer());
        return true;
    }
    const bool ofPlace = places == PLACES || (places == BOTH && of != kPixel);
    if (!ofPlace && sum.missed) return true;
    const float then = ofPlace ? placeTime(of, t, lasts) : t;
    const Middle m = seenThen<kind>(k, tile, at, then, ofPlace, starts, moved);
    if (ofPlace) {
        float4 c;
        float3 d;
        placeLight<kind == GLASS>(k, m, starts, then, lasts, kPlaces[of & 3u] - 0.5, c, d);
        gather(sum.all, placeFrom(c, d, through.x, kind == GLASS, through.y), share);
        if (lined()) linesPass(uint2(at), t, lasts, seenOf(sum.all) - before, share * through.x, r, m.hit.at, m.over, m.layer);
        return true;
    }
    if (!isWhole<kind>(k, tile, at, t, lasts, starts, m)) {
        sum.missed = moved = true;
        return true;
    }
    if (!m.hit.any) {
        float4 c;
        float3 d;
        backgroundLight<kind == GLASS>(m.over, m.layer, c, d);
        gather(sum.all, placeFrom(c, d, through.x, kind == GLASS, through.y), share);
        if (lined()) linesPass(uint2(at), t, lasts, seenOf(sum.all) - before, share * through.x, r, m.hit.at, m.over, m.layer);
        return true;
    }
    const float2 motion = r.motion0.Load(clamped(m.hit.at));
    moment.way = interval * motion;
    moment.whole = length(motion) / (r.time.z - r.time.y);
    expose<kind == GLASS, ONE_READ>(sourceOf(r, m.hit.at, m.over, m.layer, m.near, kAll), m.hit.at, moment, kPixel, sum);
    if (lined()) linesPass(uint2(at), t, lasts, seenOf(sum.all) - before, share * through.x, r, m.hit.at, m.over, m.layer);
    return true;
}
#endif
