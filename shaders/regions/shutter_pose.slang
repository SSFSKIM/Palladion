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
    uint2 pad2[5];
    uint2 pad3;
    DescriptorHandle<Texture2D<uint2>> shown;  // each pixel's nearest surface: the raster's depth as a float's bits, and its set
    uint2 pad4[3];
};
PosedRef posedOf(uint k) { return ((PosedRef*)(g.views + 2u))[k]; }

// A pixel of a view: the solid surface it shows, or what it shows of the transparent layer. `set` ~0: nothing of the layer.
struct Shown { float z; uint set; };
static const uint kNoLayer = ~0u;
Shown shownAt<let layer : uint>(ViewRef r, PosedRef q, int2 on) {
    const int3 p = int3(clamp(on, int2(0), int2(g.p->size) - 1), 0);
    if (layer == 0u) {
        const uint2 v = q.shown.Load(p);
        return { asfloat(v.x), v.y };
    }
    const float2 v = r.near1.Load(p);
    if (v.x <= 0.0) return { asfloat(q.shown.Load(p).x), kNoLayer };  // the solid surface that is there, for that may hide it
    const float range = g.p->range[0];
    return { range > 0.0 ? 1.0 - (1.0 / v.x - 1.0) / range : v.x, setsOf(q.posed)[f2h(abs(v.y)) - 0x400u] };
}

// The pixel that shows a thing at a place: the one that the place lies in, or one of the three others about it, for just past
// its edge a thing is there still: the light between the pixels has some of it (lightOfThing's cubic).
bool stands<let layer : uint>(ViewRef r, PosedRef q, uint set, float2 at, out int2 on, out Shown s) {
    on = int2(floor(at));
    s = shownAt<layer>(r, q, on);
    if (s.set == set) return true;
    const int2 side = select(at < float2(on) + 0.5, int2(-1), int2(1));
    for (uint j = 1u; j < 4u; ++j) {
        const int2 by = on + side * int2(j & 1u, j >> 1u);
        const Shown n = shownAt<layer>(r, q, by);
        if (n.set == set) { on = by; s = n; return true; }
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

// How far a moment is from the view's instant towards the shutter's opening or its close: -1 to 1.
float beforeOrAfter(ViewRef r, float t) { return t < r.time.x ? (t - r.time.x) / r.time.x : (t - r.time.x) / (1.0 - r.time.x); }
// A thing that bends: each point has a way of its own. The place whose way leads here, by the last two that were read (Broyden's
// step).
Found bent<let layer : uint>(ViewRef r, PosedRef q, uint set, float2 x, float t, float2 start) {
    Found f = { x, 0.0, 0.0, set, false };
    const float by = beforeOrAfter(r, t);
    float2 d = start, lastR = float2(0.0), lastStep = float2(0.0);
    for (uint i = 0; i < 6u; ++i) {
        const float2 at = x - d;
        if (!inside(at)) return f;
        Shown s;
        int2 xy;
        if (!stands<layer>(r, q, set, at, xy, s)) return f;
        const uint3 p = q.ways[(layer * g.p->size.y + uint(xy.y)) * g.p->size.x + uint(xy.x)].packed;
        const float4 ways = float4(unpackHalf2(p.x), unpackHalf2(p.y));
        const float2 deep = unpackHalf2(p.z);
        const float2 to = onWay(ways.xy, ways.zw, by), off = to - d;
        f.at = x - to;
        f.z = s.z;
        f.depth = s.z * (1.0 + onWay(float2(deep.x - 1.0), float2(deep.y - 1.0), by).x);
        f.any = all(abs(off) < 0.75);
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
Found search<let layer : uint>(uint k, uint slot, float2 x, float t, inout Last last, out float hider) {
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
            const Shown s = shownAt<layer>(r, q, int2(floor(x)));
            f.any = s.set == set;
            f.z = s.z;
            f.depth = s.z;
            // Another thing in front of it here hides it, if it goes on behind that; the list knows only that it is about.
            if (!f.any && s.z > list->z[m]) hider = max(hider, s.z);
        } else if (bends(set)) {
            const float2 from = unpacked(asuint(list->z[m]));
            const float by = beforeOrAfter(r, t);
            f = bent<layer>(r, q, set, x, t, m == last.m ? by * last.way : onWay(from, from + unpacked(list->v[m]), by));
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
                Shown s;
                int2 on;
                if (!stands<layer>(r, q, its, at, on, s)) {
                    // What isn't listed goes about as something listed does: from here on it is asked what stands there.
                    if (more && posesIn(s.set) > 1u && !bends(s.set) && s.set != set) {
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
                const float2 to = comes(pose, x, s.z), miss = abs(to - at);
                f.at = to;
                f.z = s.z;
                f.set = its;
                f.any = all(miss < 0.75);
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
    if (best.any) { last = { bestM, best.z, way, best.set }; hider = 0.0; }
    // Nothing of the list is there, and all of it could be told: the empty background, where the tile has any.
    else if (layer == 0u && hider == 0.0 && n != 0u && (more || list->set[n - 1u] != kNothing)) hider = 1.0;
    return best;
}
// What a moment uncovers that the view hides, without a ray: against the way of what stands before it in the view, to where that
// ends. What is farther there is what comes to be seen, taken from just past the edge. What is nearer there hides more of the
// surface itself, which looks as it does just before that edge. All ways are seen from the farthest thing of the tile's list,
// so that a camera that moves makes no difference.
Found beside(uint k, uint slot, float2 x, float t) {
    const ViewRef r = g.views[k];
    const PosedRef q = posedOf(k);
    Things* list = (Things*)g.lists + slot;
    PoseRows* rows = rowsOf(q.posed);
    uint m = min(list->n & 0xffu, kMost);
    while (m > 0u && list->set[m - 1u] == kNothing) --m;
    float2 at = x;
    if (m > 0u && posesIn(list->set[m - 1u]) > 1u && !bends(list->set[m - 1u])) at = comes(poseAt(rows, list->set[m - 1u], t), x, list->z[m - 1u]);
    at = clamp(at, float2(0.5), float2(g.p->size) - 0.5);
    const Shown own = shownAt<0>(r, q, int2(floor(at)));
    float2 then = at;
    if (posesIn(own.set) > 1u && !bends(own.set)) then = goes(poseAt(rows, own.set, t), at, own.z).xy;
    else if (bends(own.set)) then = at + (t - r.time.x) * r.motion0.Load(clamped(at));
    const float2 back = x - then;
    Shown there = own;
    float past = 1.0, least = 0.0;  // the edge lies between the two
    bool gone = false, behindIt = false;
    for (uint i = 0; i < 6u; ++i) {
        there = shownAt<0>(r, q, int2(floor(at + past * back)));
        if (there.set != own.set) { gone = true; behindIt = there.z > own.z; break; }
        least = past;
        past *= 1.4;
    }
    for (uint i = 0; gone && i < 4u; ++i) {
        const float half = 0.5 * (least + past);
        const Shown s = shownAt<0>(r, q, int2(floor(at + half * back)));
        if (s.set == own.set) least = half;
        else { past = half; there = s; }
    }
    Found f = { at + (gone && !behindIt ? past : least) * back, 0.0, 0.0, kNothing, true };
    f.at = clamp(f.at, float2(0.5), float2(g.p->size) - 0.5);
    const Shown s = shownAt<0>(r, q, int2(floor(f.at)));
    f.z = s.z;
    f.set = s.set;
    f.depth = s.z;
    return f;
}
// The light of what was found: the cubic read, without the pixels of what stands before it in the view, whose colour has
// nothing to do with it; its own nearest pixel where all are. With GLASS_TOO as lightUnder() has it, the two lights apart.
void lightOfThing<let glass : bool>(uint k, Found f, Over over, Layer layer, float near, out float4 c, out float3 d) {
    const ViewRef r = g.views[k];
    const PosedRef p = posedOf(k);
    const Cubic q = cubicAt(f.at);
    Read sum = reading();
    float4 own = float4(0), most = float4(0);
    float3 ownS = float3(0), mostS = float3(0);
    float weights = 0.0, best = -1.0;
    bool others = false;
    for (uint j = 0; j < 16u; ++j) {
        const int3 on = texel(q, j);
        const Shown s = shownAt<0>(r, p, on.xy);
        // Nor, in the layer behind, those that have nothing.
        if (s.set != f.set && (s.z > f.z * 1.01 || (k == kBehind && s.set == kNothing))) { others = true; continue; }
        float4 a;
        float3 b;
        bool whole = false;
#ifdef GIVEN
        whole = glass && r.layered != 0u && r.near1.Load(on).x == kNone;  // lightUnder's
#endif
        pixelOf(r, on, whole, a, b);
        if (glass) {
            apart(a, b);
            bool covered = over == Over.Found && solidNear(r, on) <= near;
            if (over == Over.Own) {
                const float its = r.near1.Load(on).x;
                covered = its > 0.0 && its < near;
                if (covered) {
                    float4 display = float4(0);
                    if ((g.flags & DISPLAY_GLASS) != 0u) display = r.display.Load(on);
                    layer = layerOf(r.glass.Load(on), display);
                }
            }
            if (covered) {
                a = layer.through * a + layer.ow;
                b = layer.through * b + layer.s;
            }
        }
        add<glass || kTwoLights>(sum, q, j, a, b);
        const float w = weight(q, j), v = max(w, 0.0);
        own += v * a;
        ownS += v * b;
        weights += v;
        if (w > best) { best = w; most = a; mostS = b; }
    }
    if (!others) close<glass || kTwoLights>(sum, c, d);
    else if (weights > 1e-3) { c = own / weights; d = ownS / weights; }
    else { c = most; d = mostS; }
}
struct Starts { float2 here; Last solid, glassy; };
Starts startsOf<let kind : uint>(uint k, uint tile, uint2 xy) {
    Starts from = { float2(0.0), none(), none() };
    const float2 at = float2(xy) + 0.5;
    if ((g.kinds[tile] & kOne) != 0u) from.here = kind == ALONG_GLASS || kind == GLASS ? oneMotion<1>(tile, at) : oneMotion<0>(tile, at);
    return from;
}
// The same in the view k, whose part of the shutter t is in, and where that can't tell what is there in the others, the nearest
// in time first. `k` is then the view that it was found in.
Found searchAll<let layer : uint>(inout uint k, uint tile, float2 x, float t, inout Last last, out float hider) {
    const uint own = k;
    Found f = search<layer>(own, slotOf(own, layer, 0, tile), x, t, last, hider);
    [ForceUnroll] for (uint v = 1u; v < 2u * VIEWS; ++v) {
        if (f.any || hider == 0.0) break;
        const int other = int(own) + ((v & 1u) != 0u ? int(v + 1u) / 2 : -int(v / 2u));
        if (other < 0 || other >= int(VIEWS)) continue;
        Last from = none();
        float hides;
        const Found there = search<layer>(uint(other), slotOf(uint(other), layer, 0, tile), x, t, from, hides);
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
        const bool goesOn = posesIn(first) > 1u && !bends(first);
        if (!goesOn && m < n) continue;
        float2 at = x;
        if (goesOn) at = comes(poseAt(rows, first, t), x, list->z[m]);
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
// Adds a pixel's light at the moment t, as shutter.slang's lightAt. Always true: what no view shows comes from beside it.
bool lightAt<let kind : uint, let again : bool>(uint k, uint tile, float2 at, float t, float lasts, float share, float through, inout Starts starts, inout bool moved, inout Exposure sum) {
    const ViewRef r = g.views[k];
    if (kind == PLAIN || kind == ALONG_GLASS || (g.kinds[tile] & kOne) != 0u) {
        moved = moved || any(abs(starts.here) > kStill);
        const float interval = lasts / (r.time.z - r.time.y);
        const Moment moment = { share, through, interval * starts.here, starts.here, past(r, t), interval, 0u, {} };
        const float2 place = at - past(r, t) * starts.here;
        const Source from = { r, kind == GLASS || kind == ALONG_GLASS ? Over.Whole : Over.Nothing, noLayer(), 0.0, true };
        expose<kind == GLASS>(from, at, place, moment, sum);
        return true;
    }
    float4 c = float4(0);
    float3 d = float3(0);
    float hider;
    uint seen = k;
    Found hit = searchAll<0>(seen, tile, at, t, starts.solid, hider);
    if (!hit.any && hider > 0.0 && !searchBehind(slotOf(k, 0, 0, tile), at, t, hit, seen)) hit = beside(k, slotOf(k, 0, 0, tile), at, t);
    if (hit.any) moved = moved || any(abs(hit.at - at) > kStill);
    else moved = moved || shownAt<0>(r, posedOf(k), int2(floor(at))).set != kNothing;
    Over over = Over.Nothing;
    Layer layer = noLayer();
    float near = kNone;
    if (kind == GLASS && (g.kinds[tile] & kSees) != 0u) {
        const Found on = search<1>(k, slotOf(k, 1, 0, tile), at, t, starts.glassy, hider);  // the slab of the view that is nearest
        if (on.any) {
            moved = moved || any(abs(on.at - at) > kStill);
            near = keptOf(on.z);
            const Shares q = sharesOf(r, bilinear(on.at), near);
            float4 display = float4(0);
            if ((g.flags & DISPLAY_GLASS) != 0u) display = read(r.display, q);
            layer = layerOf(read(r.glass, q), display);
            over = q.none ? Over.Own : Over.Found;
            if (q.none) near = 1e30;
        } else if (hit.any && seen == kBehind && hider > 0.0) {
            // The layer hides with the surface behind it, and nothing has it there: both from beside.
            seen = k;
            hit = beside(k, slotOf(k, 0, 0, tile), at, t);
            over = Over.Own;
            near = keptOf(hit.z);
        } else if (hit.any) {
            // Something solid may hide the layer, or nothing of it is here: about the place each pixel has its own, where it lies
            // behind what hides it or what was found.
            over = Over.Own;
            near = keptOf(max(hider, hit.z));
        }
    }
    if (hit.any) lightOfThing<kind == GLASS>(seen, hit, over, layer, near, c, d);
    else {
        // The empty background, one colour everywhere.
        if (kTwoLights || kind == GLASS) c.xyz = float3(g.tables[0], g.tables[1], g.tables[2]);
        if (over == Over.Found) {
            c = layer.through * c + layer.ow;
            d = layer.through * d + layer.s;
        }
    }
    gather(sum.every, placeFrom(c, d, through, kind == GLASS), share);
    return true;
}
