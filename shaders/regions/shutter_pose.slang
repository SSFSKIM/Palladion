// What a pixel of a tile with several motions shows at a moment, from whole views of the frame: shutter.slang's search where the
// views' things have poses (POSED; view3d/poses.slang). A part of shutter.slang.
//
// The tile's list names the things that show in it or come to it within the shutter, the nearest first, each with a depth that
// a view has it in (things.slang). For each of them its pose says which place of the view is at the pixel then, if the view has
// it there in that depth. The depth is read there, and the place asked again with it, till both agree. The nearest one found is
// what the pixel shows. A thing that isn't at its place, where the view shows something farther, isn't at the pixel. Where
// something nearer stands in its place, the view hides it, and what is seen then nobody can tell from this view.
//
// A moment asks the view nearest to it in time and then the others. One view in the middle is the usual number (VIEWS).
static const uint VIEWS = 1u;
// What a view has for this beside its ViewRef; csRefs writes both.
struct PosedRef {
    uint4 pad;
    Posed* posed;
    uint2 pad2[2];
    // Of what bends, by the layer: from here to where it is when the shutter opens and when it closes, px, and its depths there,
    // each over the one here.
    DescriptorHandle<Texture2D<float4>> ways0;
    DescriptorHandle<Texture2D<float2>> deeps0;
    DescriptorHandle<Texture2D<float4>> ways1;
    DescriptorHandle<Texture2D<float2>> deeps1;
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

// A thing that bends: each point has a way of its own, straight from the opening to the middle and from there to the close. The
// place whose way leads here, by the last two that were read (Broyden's step).
Found bent<let layer : uint>(ViewRef r, PosedRef q, uint set, float2 x, float t, float2 start) {
    Found f = { x, 0.0, 0.0, set, false };
    const float by = abs(t - 0.5) * 2.0;
    float2 d = start, lastR = float2(0.0), lastStep = float2(0.0);
    for (uint i = 0; i < 6u; ++i) {
        const float2 at = x - d;
        if (!inside(at)) return f;
        const Shown s = shownAt<layer>(r, q, int2(floor(at)));
        if (s.set != set) return f;
        const int3 on = int3(int2(floor(at)), 0);
        const float4 ways = layer == 0u ? q.ways0.Load(on) : q.ways1.Load(on);
        const float2 deep = layer == 0u ? q.deeps0.Load(on) : q.deeps1.Load(on);
        const float2 to = by * (t < 0.5 ? ways.xy : ways.zw), off = to - d;
        f.at = x - to;
        f.z = s.z;
        f.depth = s.z * lerp(1.0, t < 0.5 ? deep.x : deep.y, by);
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
// The nearest thing of the layer that is at x at the moment t. `hides`: something of the list may be there and the view can't tell.
Found search<let layer : uint>(uint k, uint slot, float2 x, float t, inout Last last, out bool hides) {
    const ViewRef r = g.views[k];
    const PosedRef q = posedOf(k);
    Things* list = (Things*)g.lists + slot;
    const uint n = min(list->n & 0xffu, kMost);
    const bool more = (list->n & kMore) != 0u;
    PoseRows* rows = rowsOf(q.posed);
    Found best = { x, -1.0, 0.0, kNothing, false };
    uint bestM = ~0u;
    float2 way = float2(0.0);
    hides = false;
    for (uint m = 0; m < n; ++m) {
        if (best.any && best.depth >= list->near[m]) break;  // the rest are farther
        const uint set = list->set[m];
        if (set == kNothing) continue;
        Found f = { x, -1.0, 0.0, set, false };
        if (posesIn(set) == 1u) {
            const Shown s = shownAt<layer>(r, q, int2(floor(x)));
            f.any = s.set == set;
            f.z = s.z;
            f.depth = s.z;
            // Another thing in front of it here hides it, if it goes on behind that; the list knows only that it is about.
            if (!f.any && s.z > list->z[m]) hides = true;
        } else if (bends(set)) {
            const float by = abs(t - 0.5) * 2.0;
            const float2 from = unpacked(asuint(list->z[m]));
            f = bent<layer>(r, q, set, x, t, by * (m == last.m ? last.way : t < 0.5 ? from : from + unpacked(list->v[m])));
            if (!f.any) hides = true;
        } else {
            PoseRows pose = poseAt(rows, set, t);
            float z = m == last.m ? last.z : list->z[m], lastR = 0.0, lastStep = 0.0;
            uint its = set;
            bool beside = false;
            if (more && m == last.m) { its = last.set; if (posesIn(its) > 1u && !bends(its)) pose = poseAt(rows, its, t); else its = set; }
            float2 at = comes(pose, x, z);
            for (uint i = 0; i < 6u; ++i) {
                f.any = false;
                if (!inside(at)) { hides = true; break; }
                const Shown s = shownAt<layer>(r, q, int2(floor(at)));
                if (s.set != its) {
                    // What isn't listed goes about as something listed does: from here on it is asked what stands there.
                    if (more && posesIn(s.set) > 1u && !bends(s.set) && s.set != set) {
                        its = s.set;
                        pose = poseAt(rows, its, t);
                        z = s.z;
                        lastStep = 0.0;
                        at = comes(pose, x, z);
                        continue;
                    }
                    // Just past its edge it is there still: the light between the pixels has some of it (lightOfThing's cubic).
                    if (!beside) {
                        const float2 on = floor(at) + 0.5, side = select(at < on, float2(-1.0), float2(1.0));
                        float2 by = float2(0.0);
                        for (uint j = 1u; j < 4u && !beside; ++j) {
                            by = on + side * float2(j & 1u, j >> 1u);
                            const Shown n = shownAt<layer>(r, q, int2(by));
                            if (n.set != its) continue;
                            z = n.z;
                            beside = true;
                        }
                        if (beside) {
                            const float2 to = comes(pose, x, z);
                            if (any(floor(to) != floor(at))) { at = to; lastStep = 0.0; continue; }
                            f.at = to;
                            f.z = z;
                            f.set = its;
                            f.any = true;
                            break;
                        }
                    }
                    if (s.z > z) hides = true;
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
        if (f.any && f.depth > best.depth) { best = f; bestM = m; way = (x - f.at) / max(abs(t - 0.5) * 2.0, 1e-3); }
    }
    if (best.any) { last = { bestM, best.z, way, best.set }; hides = false; }
    // Nothing of the list is there, and all of it could be told: the empty background, where the tile has any.
    else if (layer == 0u && !hides && n != 0u && (more || list->set[n - 1u] != kNothing)) hides = true;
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
    else if (bends(own.set)) then = at + (t < 0.5 ? -1.0 : 1.0) * abs(t - 0.5) * r.motion0.Load(clamped(at));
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
        if (s.set != f.set && s.z > f.z * 1.01) { others = true; continue; }
        float4 a;
        float3 b;
        pixelOf(r, on, false, a, b);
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
// A pixel's light at the moment t. Always true: what the view hides comes from beside it.
bool lightAt<let kind : uint, let again : bool>(uint k, uint tile, float2 at, float t, inout Starts starts, inout bool moved, out float4 c, out float3 d) {
    const ViewRef r = g.views[k];
    c = float4(0);
    d = float3(0);
    if (kind == PLAIN || kind == ALONG_GLASS || (g.kinds[tile] & kOne) != 0u) {
        moved = moved || any(abs(starts.here) > kStill);
        const float2 place = at - past(r, t) * starts.here;
        if (kind == GLASS) lightUnder(r, place, Over.Whole, {float4(0), float3(0), 1.0}, 0.0, c, d);
        else lightOf<kind == ALONG_GLASS>(r, place, c, d);
        return true;
    }
    bool hides;
    const uint slot = slotOf(k, 0, 0, tile);
    Found hit = search<0>(k, slot, at, t, starts.solid, hides);
    if (!hit.any && hides) hit = beside(k, slot, at, t);
    if (hit.any) moved = moved || any(abs(hit.at - at) > kStill);
    else moved = moved || shownAt<0>(r, posedOf(k), int2(floor(at))).set != kNothing;
    Over over = Over.Nothing;
    Layer layer = {float4(0), float3(0), 1.0};
    float near = kNone;
    if (kind == GLASS && (g.kinds[tile] & kSees) != 0u) {
        const Found on = search<1>(k, slotOf(k, 1, 0, tile), at, t, starts.glassy, hides);
        if (on.any) {
            moved = moved || any(abs(on.at - at) > kStill);
            const float range = g.p->range[0];
            near = roundHalf(range > 0.0 ? 1.0 / (1.0 + (1.0 - on.z) * range) : on.z);
            const Shares q = sharesOf(r, bilinear(on.at), near);
            float4 display = float4(0);
            if ((g.flags & DISPLAY_GLASS) != 0u) display = read(r.display, q);
            layer = layerOf(read(r.glass, q), display);
            over = q.none ? Over.Own : Over.Found;
            if (q.none) near = 1e30;
        } else if (hides && hit.any) {
            over = Over.Own;
            near = solidNear(r, clamped(hit.at));
        }
    }
    if (hit.any) {
        lightOfThing<kind == GLASS>(k, hit, over, layer, near, c, d);
        return true;
    }
    // The empty background, one colour everywhere.
    if (kTwoLights || kind == GLASS) c.xyz = float3(g.tables[0], g.tables[1], g.tables[2]);
    if (over == Over.Found) {
        c = layer.through * c + layer.ow;
        d = layer.through * d + layer.s;
    }
    return true;
}
