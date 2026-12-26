// A blurred frame in which nothing sends light (NO_LIGHT, shutter_shown.slang's module): all of it is shown as it is, drawings
// and formulas on their background. No look bends what is averaged, so a pixel has one sum, three channels of it, and its
// places have none of their own. What a thread holds decides how many of them run at once: that is why such frames have kernels
// without the other form's sums, and not a branch in them. Values above white are averaged as any other.
//
// Included by shutter.slang, whose lookup it uses. A view keeps what is shown in `ow`; `s` isn't bound.

// The mean of what is read, kept between the least and the most of the pixels about the place, as Read.
struct Sum {
    float3 of, low, high;
    float all_;  // the weights
    __init() { of = float3(0), low = float3(1e30), high = float3(-1e30), all_ = 0.0; }
    [mutating] void add(float w, bool about, float3 v) {
        of += w * v, all_ += w;
        if (about) low = min(low, v), high = max(high, v);
    }
    float3 mean(float over = 1.0) { return clamp(of / over, low, high); }
};
float3 shownAt(ViewRef r, int3 on, bool whole) { return (whole ? r.sharpOw.Load(on) : r.ow.Load(on)).xyz; }
float3 shownAbout<let glass : bool>(ViewRef r, float2 at) {
    const Cubic q = cubicAt(at);
    Sum sum = Sum();
    for (uint j = 0; j < 16u; ++j) {
        const int3 on = texel(q, j);
        sum.add(weight(q, j), innermost(j), shownAt(r, on, glass && listed(r, uint2(on.xy))));
    }
    return sum.mean();
}

// A way through a view. Its mean along that line is a fixed weight for each texel about it: along the line's longer side a
// column of texels has exactly the weight that the cubic filter has when it goes along the line (integral()); across, the
// column is read where the line passes it. A way that shrinks goes over into the pixel itself, so nothing
// changes over between a short one and none.
struct Way {
    bool steep;  // its columns are rows
    float low, high, row, slope;
    int first, last;
    __init(float2 from, float2 to) {
        float2 a = from - 0.5, b = to - 0.5;
        steep = abs(b.y - a.y) > abs(b.x - a.x);
        if (steep) { a = a.yx; b = b.yx; }
        if (a.x > b.x) { const float2 c = a; a = b; b = c; }
        const float way = b.x - a.x, least = 1.0 / 64.0, more = max(least - way, 0.0) * 0.5;
        slope = way > least ? (b.y - a.y) / way : 0.0;
        low = a.x - more, high = b.x + more, row = way > least ? a.y : 0.5 * (a.y + b.y);
        first = int(floor(low)) - 1, last = min(int(floor(high)) + 2, first + kColumns - 1);
    }
    float weight(int column) { return (integral(high - float(column)) - integral(low - float(column))) / (high - low); }
    float across(int column) { return row + slope * (clamp(float(column), low, high) - low); }
    // Its texels one by one, two a column, and their weights.
    uint texels() { return 2u * uint(last - first + 1); }
    int3 texel(uint j, out float w) {
        const int column = first + int(j >> 1u);
        const float place = across(column), below = floor(place);
        const int2 to = int2(column, int(below) + int(j & 1u));
        w = weight(column) * ((j & 1u) != 0u ? place - below : 1.0 - (place - below));
        return int3(clamp(steep ? to.yx : to, int2(0), int2(g.p->size) - 1), 0);
    }
};
// What such a way shows, each column by the same filter (Column). `whole`: the finished picture, as lightAlong has it.
float3 shownAlong<let whole : bool>(ViewRef r, float2 from, float2 to) {
    const Way way = Way(from, to);
    const DescriptorHandle<SamplerState> between = ((Filter*)(g.overlays + kOverlays))->between;
    uint2 room;
    r.ow.GetDimensions(room.x, room.y);
    const float2 texel = 1.0 / float2(room), edge = float2(g.p->size - 1u);  // the textures may have more than the view, which nobody wrote
    Sum sum = Sum();
    for (int k = way.first; k <= way.last; ++k) {
        const Column over = Column(way.across(k));
        const float w = way.weight(k);
        [loop] for (uint i = 0; i < over.reads; ++i) {
            const float2 to = float2(float(k), over.places[i]), on = (clamp(way.steep ? to.yx : to, float2(0.0), edge) + 0.5) * texel;
            sum.add(w * over.weights[i], i == 0u, (whole ? r.sharpOw.SampleLevel(between, on, 0.0) : r.ow.SampleLevel(between, on, 0.0)).xyz);
        }
    }
    return sum.mean();
}
// What is seen at a place within a moment goes on by `way`, and is read along all of it, so that the moments' ways follow on
// each other: read at the middle alone, a line narrower than the way from one moment to the next leaves a comb. A short way is
// read as one place, by the cubic both ways: up to a px and a half that is as near the exact picture and costs half as much.
static const float kShortWay = 1.5;
bool longWay(float2 way) { return dot(way, way) > kShortWay * kShortWay; }
// Whether a texel shows what goes by `motion`.
bool goesBy(ViewRef r, int3 on, float2 motion) { return between(r.motion0.Load(on), motion) <= g.p->tolerance; }
// Whether all of such a way about `at` does, as the texels tell that lie a pixel or so from each other on it.
bool allGoesBy(ViewRef r, float2 at, float2 way, float2 motion) {
    const uint n = dot(way, way) > 9.0 ? 2u : 1u;
    for (uint i = 1u; i <= n; ++i) {
        const float2 off = way * (0.5 * float(i) / float(n));
        if (!goesBy(r, clamped(at - off), motion) || !goesBy(r, clamped(at + off), motion)) return false;
    }
    return true;
}
// Of the texels along such a way at a thing's edge, those that count for what goes by `motion` and is as near as `near`.
//   All: each of them.
//   Unhidden: not those of something nearer, which goes another way and is seen at other moments. The rest stand for them.
//   Nearer by more than one object's own depth, here and in passes(): what lies close to a wall and nearly goes with it counts as
//   one motion with it in the tile's list, so nothing else would bring its colour.
//   Itself: its own alone, and no more than their share: what else is there is another read's.
enum Take { All, Unhidden, Itself };
struct Taken {
    Take take;
    float2 motion;
    float near;
    bool has(ViewRef r, int3 on) {
        if (take == Take.All || goesBy(r, on, motion)) return true;
        return take == Take.Unhidden && !behind(near, solidNear(r, on));
    }
};
// The mean of those, texel by texel, each with what lies over it where `layered`; a short way as one place. `share`: of the way.
float3 shownOf<let layered : bool>(Source from, float2 at, float2 goes, Taken taken, out float share) {
    const Cubic q = cubicAt(at);
    const bool along = longWay(goes);
    const Way way = Way(at - 0.5 * goes, at + 0.5 * goes);
    const uint reads = along ? way.texels() : 16u;
    Sum sum = Sum();
    for (uint j = 0; j < reads; ++j) {
        int3 on;
        float w;
        if (along) on = way.texel(j, w);
        else on = texel(q, j), w = weight(q, j);
        // The one in the middle is what was found.
        if (w == 0.0 || (!(taken.take == Take.Unhidden && all(on.xy == int2(floor(at)))) && !taken.has(from.r, on))) continue;
        float4 a;
        float3 none;
        from.read<layered, false>(on, 0u, a, none);
        sum.add(w, along || innermost(j), a.xyz);
    }
    share = 1.0;
    if (taken.take == Take.All) return sum.mean();
    if (sum.all_ >= 0.125) {
        if (taken.take == Take.Itself) share = min(sum.all_, 1.0);
        return sum.mean(sum.all_);
    }
    share = 0.0;
    if (taken.take == Take.Itself) return float3(0);
    share = 1.0;  // too little of the way counts, which leaves the middle
    float4 a;
    float3 none;
    from.read<layered, false>(clamped(at), 0u, a, none);
    return a.xyz;
}
#ifdef POSED
// The same from a view in the middle whose things have poses (shutter_pose.slang).
bool shownThen<let kind : uint, let again : bool>(uint k, uint tile, float2 at, float t, float lasts, float share, inout Starts starts, inout bool moved, inout float3 sum) {
    const ViewRef r = g.views[k];
    const float interval = lasts / (r.time.z - r.time.y);
    Middle m;
    float2 goes;
    if (kind == PLAIN || kind == ALONG_GLASS || (g.kinds[tile] & kOne) != 0u) {
        moved = moved || any(abs(starts.here) > kStill);
        m = { { at - past(r, t) * starts.here, 0.0, 0.0, kNothing, true }, kind == GLASS ? Over.Whole : Over.Nothing, noLayer(), 0.0, 0.0, k };
        goes = interval * starts.here;
    } else {
        if (!middleAt<kind>(k, tile, at, t, lasts, share, starts, moved, m, sum)) return true;
        goes = m.hit.any ? interval * r.motion0.Load(clamped(m.hit.at)) : float2(0);
    }
    float its;
    if (!m.hit.any) {
        float4 c;
        float3 d;
        backgroundLight<kind == GLASS>(m.over, m.layer, c, d);
        sum += share * c.xyz;
    } else if (kind == GLASS) sum += share * shownOf<true>(sourceOf(r, m.hit.at, m.over, m.layer, m.near, kNowhere), m.hit.at, goes, {Take.All, float2(0), 0.0}, its);
    else if (longWay(goes)) sum += share * shownAlong<false>(r, m.hit.at - 0.5 * goes, m.hit.at + 0.5 * goes);
    else sum += share * shownAbout<false>(r, m.hit.at);
    return true;
}
#else
// Whether one of the motions that the pixel's reads start from brings something here at an end of the moment that is nearer than
// what was found in its middle, `passing.near`: a thing's edge, or a thing that is narrower than its way. `f` and `part`: the
// moment's middle and length, over the view's part of the shutter. The nearest of them.
bool passes(ViewRef r, Starts starts, float2 at, float f, float part, float2 found, inout Taken passing, out float2 place, out float2 goes) {
    place = goes = float2(0);
    bool some = false;
    if (starts.own < 2u) return false;
    for (uint m = 0; m < min(starts.own, 4u); ++m) {
        const float2 v = starts.solid.v[m];
        if (!longWay(part * v) || between(v, found) <= g.p->tolerance) continue;
        for (int side = -1; side <= 1; side += 2) {
            const int3 on = clamped(at - (f + 0.5 * float(side) * part) * v);
            const float2 its = r.motion0.Load(on);
            if (between(its, v) > g.p->tolerance || !behind(passing.near, solidNear(r, on))) continue;
            passing.motion = its;
            passing.near = solidNear(r, on);
            place = at - f * its;
            goes = part * its;
            some = true;
        }
    }
    return some;
}
// Adds `share` of what a pixel shows at `t`, in a moment that is `lasts` of the shutter.
// False: both views hide it (never with `again`).
bool shownThen<let kind : uint, let again : bool>(uint k, uint tile, float2 at, float t, float lasts, float share, inout Starts starts, inout bool moved, inout float3 sum) {
    const ViewRef r = g.views[k];
    const float f = past(r, t), interval = lasts / (r.time.z - r.time.y);
    float its;
    if (kind == PLAIN || kind == ALONG_GLASS || (g.kinds[tile] & kOne) != 0u) {
        moved = moved || any(abs(starts.here) > kStill);
        const float2 place = at - f * starts.here, goes = interval * starts.here;
        const Source from = {r, Over.Whole, noLayer(), 0.0, kNowhere};
        if (kind == GLASS) sum += share * shownOf<true>(from, place, goes, {Take.All, float2(0), 0.0}, its);
        else if (longWay(goes)) sum += share * shownAlong<false>(r, place - 0.5 * goes, place + 0.5 * goes);
        else sum += share * shownAbout<false>(r, place);
        return true;
    }
    Found found;
    if (!findAt<kind, again>(k, tile, at, t, starts, moved, found)) return false;
    float near = 0.0;
    float3 seen = float3(0);
    [loop] for (uint v = 0; v < (again ? 3u : 2u); ++v) {
        if (v != found.v) continue;
        const ViewRef of = g.views[v];
        // What lies under the nearest surfaces is stored about the places alone that were asked for (openAround). The views'
        // intervals are as long as each other.
        const float2 goes = v == 2u ? float2(0) : interval * found.motion;
        const bool edge = longWay(goes) && !allGoesBy(of, found.at, goes, found.motion);
        near = solidNear(of, clamped(found.at));
        const Taken taken = {edge ? Take.Unhidden : Take.All, found.motion, near};
        if (kind == GLASS || edge) seen = shownOf<kind == GLASS>(sourceOf(of, found.at, found.over, found.layer, found.near, kNowhere), found.at, goes, taken, its);
        else if (longWay(goes)) seen = shownAlong<false>(of, found.at - 0.5 * goes, found.at + 0.5 * goes);
        else seen = shownAbout<false>(of, found.at);
    }
    // Something nearer that is here for a part of the moment alone, and not in its middle.
    float2 place, goes;
    Taken passing = {Take.Itself, float2(0), near};
    if (passes(r, starts, at, f, interval, found.motion, passing, place, goes)) {
        const float3 light = shownOf<kind == GLASS>(sourceOf(r, place, found.over, found.layer, found.near, kNowhere), place, goes, passing, its);
        seen = lerp(seen, light, its);
    }
    sum += share * seen;
    return true;
}

#endif
// The picture of a run of steps from their mean, under the overlay: closeRun without a look.
// What lines lie over (shutter.slang), of which none is light: `shown` in a part of the shutter.
float3 linesOver(float3 shown, uint2 xy, float2 during = float2(0.0, 1.0)) {
    LineSpot l;
    if (!lined() || !lineSpot(linedRef(), 1u, int2(xy - g.p->margin), during, l)) return shown;
    return l.light + (1.0 - saturate(l.light - l.cover)) * (1.0 - min(l.cover * l.much, 1.0)) * shown;
}
float3 closeShown(float3 shown, OverlayRec ov) { return ov.a == 1.0 ? srgbDecode(ov.o) : underOverlay(shown, ov); }
float3 shownUnder(Samples c, OverlayRec ov) {
    const float4 q = sampleShares(ov);
    float3 sum = float3(0);
    for (uint j = 0; j < 4u; ++j) sum += q[j] * c.ow[j].xyz;
    return sum;
}
// The same of a pixel over which nothing moves. A stored one is the mean of its samples (with one overlay for all steps, one with
// something transparent has that one's shares already): they are asked for one by one only where an overlay lets more through at
// one than at another.
float3 shownStill<let glass : bool>(uint2 xy, OverlayRec ov) {
    const ViewRef r = g.views[0];
    const bool whole = glass && listed(r, xy);
    if (!kBare && !(whole && overlays() < 2u) && any(sampleShares(ov) != 0.25)) return shownUnder(samplesOf<glass>(xy), ov);
    return shownAt(r, int3(xy, 0), whole);
}

void shade<let kind : uint, let again : bool>(uint tile, uint2 xy) {
    const uint2 out = xy - g.p->margin, extent = g.p->size - 2u * g.p->margin;
    if (any(xy < g.p->margin) || any(out >= extent)) return;
    uint4 raw = uint4(0u);
#ifndef BARE
    if (overlays() > 1u) {
        raw = overlayOf(0u, out, extent.x);
        bool varies = false;
        for (uint k = 1; k < overlays(); ++k) varies = varies || any(overlayOf(k * kOverlays / overlays(), out, extent.x) != raw);
        if (varies) {
            if (!again) list(g.varied, xy);
            else shadeOver<kind, true, ONE_READ>(tile, xy);
            return;
        }
    } else if (g.overlay != nullptr) raw = overlayRecord(g.overlay, (uint4*)g.over, out, extent.x);
#endif
    const OverlayRec ov = unpackOverlay(raw);
    if (ov.a == 1.0) {  // nothing of the views is seen
        leave(out, srgbDecode(ov.o));
        return;
    }
    if (kind == COVERED) {
        leave(out, closeShown(linesOver(CardsOver(out).light(), xy), ov));
        return;
    }
    const float2 at = float2(xy) + 0.5;
    // A tile that is read as one whole along its way has none over it (tile_class.slang's withCards).
    const bool among = kind == AMONG_CARDS || kind == AMONG_STILL, over = kCards && !among && kind != ALONG && kind != ALONG_GLASS && (g.kinds[tile] & kOverCards) != 0u;
    bool moved = kind == AMONG_CARDS && cardsMove(tile);
    float3 sum = float3(0);
    if (kind == ALONG || kind == ALONG_GLASS) {
        const float2 motion = oneMotion<kind == ALONG_GLASS ? 1u : 0u>(tile, at);
        moved = any(motion != 0.0);
        // Where what is seen here at the shutter's two ends is in the view.
        if (moved) sum = shownAlong<kind == ALONG_GLASS>(g.views[0], at - past(g.views[0], 0.0) * motion, at - past(g.views[0], 1.0) * motion);
    } else if (kind == AMONG_CARDS) {
        MeanLight mean = {float3(0)};
        if ((moved || (g.kinds[tile] & 0xffffu) != 0u) && !alongCards<again>(tile, xy, 1u, moved, mean)) {
            hide(xy);
            return;
        }
        sum = mean.all;
    } else if (kind != STILL && kind != AMONG_STILL && (g.kinds[tile] & 0xffffu) != 0u) {
        CardsOver cards;
        if (over) cards = CardsOver(out);
        bool hidden = false;
        for (uint k = 0; k < (onlyFirst(tile) ? 1u : g.p->views); ++k) {
            const float2 part = partOf(k, tile);
            const float share = part.y - part.x;
            const uint n = max(instants(k, tile), 1u);
            const float lasts = share / float(n);
            Starts starts = startsOf<kind>(k, tile, xy);
            for (uint i = 0; i < n; ++i) {
                float through = 1.0;
                if (over) through = cards.through(part.x + share * float(i) / float(n), part.x + share * float(i + 1u) / float(n)).x;
                if (!shownThen<kind, again>(k, tile, at, part.x + share * (float(i) + 0.5) / float(n), lasts, lasts * through, starts, moved, sum)) hidden = true;
            }
        }
        if (!again && hidden) {
            hide(xy);
            return;
        }
    }
    // Over the shutter's mean, which has no samples: at an overlay's edge they are kept apart only where nothing moved.
    if (!moved) {
        if (among) sum = shownUnder(samplesAmong(xy, tile), ov);
        else sum = shownStill<kind != PLAIN && kind != ALONG && kind != GENERAL>(xy, ov);
        if (over) sum *= CardsOver(out).mean();
    }
    if (over) sum += CardsOver(out).light();
    leave(out, closeShown(linesOver(sum, xy), ov));
}
// The same where the overlay is another one at another step, as the other form's shadeOver.
void shadeOver<let kind : uint, let again : bool, let places : uint>(uint tile, uint2 xy) {  // `places`: of shutter.slang's, nothing here
    const uint2 out = xy - g.p->margin;
    const uint width = g.p->size.x - 2u * g.p->margin, steps = kOverlays, half = steps / 2u;
    const float2 at = float2(xy) + 0.5;
    float3 picture = float3(0);
    bool hidden = false, moved = kind == AMONG_CARDS && cardsMove(tile);
    if ((g.kinds[tile] & 0xffffu) != 0u || moved) {
        LightOfSteps each;
        if (kind == AMONG_CARDS) {
            [ForceUnroll] for (uint j = 0; j < kOverlays; ++j) each.at[j] = float3(0);
            hidden = !alongCards<again>(tile, xy, steps, moved, each);
        }
        const bool one = onlyFirst(tile) || g.p->views == 1u;  // the first view for both halves
        Starts starts;
        float3 sum = float3(0);
        uint run = 0u;
        uint4 raw = overlayOf(0u, out, width);
        for (uint j = 0; j < steps; ++j) {
            if (kind == AMONG_CARDS) sum += each.at[j];
            else {
                const uint k = one ? 0u : j / half, every = one ? steps : half;
                const uint n = max((instants(k, tile) + every - 1u) / every, 1u);
                if (j % half == 0u) starts = startsOf<kind>(k, tile, xy);
                for (uint i = 0; i < n; ++i)
                    if (!shownThen<kind, again>(k, tile, at, (float(j) + (float(i) + 0.5) / float(n)) / float(steps), 1.0 / float(steps * n), 1.0 / float(n), starts, moved, sum)) hidden = true;
            }
            ++run;
            const uint4 next = j + 1u < steps ? overlayOf(j + 1u, out, width) : uint4(0u);
            if (j + 1u < steps && all(next == raw)) continue;
            picture += float(run) * closeShown(linesOver(sum / float(run), xy, float2(j + 1u - run, j + 1u) / float(steps)), unpackOverlay(raw));
            sum = float3(0);
            run = 0u;
            raw = next;
        }
    }
    if (!again && hidden) {
        hide(xy);
        return;
    }
    if (!moved) {
        Samples still;
        if (kind == AMONG_CARDS) still = samplesAmong(xy, tile);
        else still = samplesOf<kind == GLASS>(xy);
        picture = float3(0);
        for (uint j = 0; j < steps; ++j) {
            const OverlayRec ov = unpackOverlay(overlayOf(j, out, width));
            picture += closeShown(linesOver(shownUnder(still, ov), xy, float2(j, j + 1u) / float(steps)), ov);
        }
    }
    leave(out, picture / float(steps));
}
