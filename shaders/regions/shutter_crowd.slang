// Many copies of flat pictures laid on what a pixel shows (cpp's view3d/crowd.h): a part of shutter.slang (CROWD), for the tiles
// that have some, whose kernels are the same ones with this in them.
//
// The copies come as slabs: of a slice of the shutter, the light of all of them at a pixel and how much comes through them, over the
// slice and the pixel's area. What lies behind is known at the slice's own moments, so each is laid on what they show then
// (crowdLight), and where nothing moves behind them the shutter's mean on that (crowdStill). With glass, a card or whatever else
// lets them through there are two at a pixel, of the copies behind that and before it.
//
// place_picture.slang asks beside the light for C, so that what stands somewhere for a part of the time is no thinner thing: at each
// instant the scene's cover times the light. Of copies that part within the slice the second slab has it, the light times the
// opacity of the copy that sent it. Of copies one behind another more is covered than each covers, but by no less than the
// slab covers altogether: so the opacity counts where it is more. Where nothing moves the slab's cover is the opacity.
#include "../view3d/crowd_over.slang"

struct CrowdRef {
    CrowdHead* head;
    uint flags, pad;  // kCrowdLow...
    DescriptorHandle<Texture2D<float4>> low, light, second, under, underSecond;
    DescriptorHandle<Texture2D<float2>> then;  // engine.crowd.hides', where something moves and there is a coarse layer
    uint2 pad2[6];
};
static const uint kCrowdLow = 1u, kCrowdParted = 2u;
CrowdRef* crowdRef() { return (CrowdRef*)((uint4*)(g.overlays + kOverlays) + 1); }  // behind the Filter

// What a slab does to whatever is behind it, as the picture asks for it (Parts). Films add up as long as what is behind them stays.
struct Film {
    float4 ow;      // what of it shows without the view, and how much its light covers
    float4 s;       // its light, and that times the opacity at which it was sent
    float through;  // what comes through
    float beside;   // of light behind it that nothing covers, what its cover adds to C
};
static const Film kNoFilm = { float4(0), float4(0), 1.0, 0.0 };
Parts lay(Film f, Parts p) {
    Parts q;
    q.ow = f.through * p.ow + f.ow;
    q.s.xyz = f.through * p.s.xyz + f.s.xyz;
    q.s.w = f.through * p.s.w + f.s.w + p.ow.w * (luminanceOf(f.s.xyz) - f.s.w) + f.beside * (1.0 - p.ow.w) * luminanceOf(p.s.xyz);
    return q;
}
float besideOf(float cover, float light, float sent) { return cover * (1.0 - (light > 0.0 ? saturate(sent / light) : cover)); }
// Two as one, `f` before `b`. On what covers all and on what covers nothing it is the two in turn.
Film lay(Film f, Film b) {
    const Parts behind = { b.ow, b.s }, q = lay(f, behind);
    const Film to = { q.ow, q.s, f.through * b.through, besideOf(q.ow.w, luminanceOf(q.s.xyz), q.s.w) };
    return to;
}
Places lay(Film f, Places p) {
    p.at[0] = lay(f, p.at[0]);
    if (p.apart)
        [ForceUnroll] for (uint j = 1; j < 4; ++j) p.at[j] = lay(f, p.at[j]);
    return p;
}
void gather(inout Film to, Film f, float share) {
    to.ow += share * f.ow;
    to.s += share * f.s;
    to.through += share * f.through;
    to.beside += share * f.beside;
}
// `own`: the copies' opacity where no slab has it.
Film filmOf(float4 slab, float4 second, uint holds, bool still, float own) {
    const float cover = 1.0 - slab.a;
    Film f = { float4(slab.rgb, 0), float4(0), slab.a, 0.0 };
    if ((holds & kHoldsLight) == 0u) return f;
    const float light = luminanceOf(slab.rgb);
    float w = cover, sent = still ? cover : max(own, cover);
    f.ow.xyz = float3(0);
    if ((holds & kHoldsShown) != 0u) {
        f.ow.xyz = second.rgb;
        w *= light / max(light + luminanceOf(second.rgb), 1e-9);
    } else if ((holds & kHoldsSecond) != 0u && !still) sent = max(luminanceOf(second.rgb) / max(light, 1e-9), cover);
    sent = min(sent, 1.0);
    f.ow.w = w;
    f.s = float4(slab.rgb, sent * light);
    f.beside = w * (1.0 - sent);
    return f;
}
// The transparent layer at an instant.
Film filmOf(Layer l) {
    const float light = luminanceOf(l.s);
    const Film f = { l.ow, float4(l.s, l.ow.w * light), l.through, l.ow.w * (1.0 - l.ow.w) };
    return f;
}

// The pixel's slabs: before whatever lets them through, and behind it.
struct Crowd {
    Film before[4], behind[4];
    Film bare;       // `before` where none of the sharp copies stands
    float touched;   // of a pixel over which nothing moves, how much some of them stands on
    uint slices;
    bool any;        // some are behind
};
static Crowd gCrowd;
static Film gBehind = kNoFilm;            // at the moment that is looked up, and
static float2 gPane = float2(1.0, 0.0);   // what the transparent layer lets through then, and how much its light covers

// Adds what the coarse layer shows before something solid, `share` of the pixel's: before whatever lets it through, and behind that.
void addLow(CrowdRef ref, float2 at, float solid, float pane, float share, inout Film before, inout Film behind) {
    CrowdHead* head = ref.head;
    const uint holds = head->holds & ~kHoldsSecond;
    const bool still = head->poses < 2u;
    const float far = solid > 0.0 ? crowdDistance(head, solid) : 1e30, near = pane > 0.0 ? min(crowdDistance(head, pane), far) : far;
    gather(before, filmOf(crowdLow(head, ref.low, at, near), float4(0), holds, still, head->own), share);
    if (pane > 0.0) gather(behind, filmOf(crowdLowBetween(head, ref.low, at, near, far), float4(0), holds, still, head->own), share);
    else gather(behind, kNoFilm, share);
}
void crowdAt<let glass : bool>(uint2 xy) {
    const CrowdRef ref = *crowdRef();
    CrowdHead* head = ref.head;
    const uint holds = head->holds;
    const bool still = head->poses < 2u, parted = (ref.flags & kCrowdParted) != 0u;
    const uint2 out = xy - g.p->margin;
    const float2 at = float2(out) + 0.5;
    float pane = 0.0;
    if (glass && parted) pane = g.views[0].near1.Load(int3(xy, 0)).x;
    Film low = kNoFilm, lowBehind = kNoFilm;
    if ((ref.flags & kCrowdLow) != 0u && still) {
        low = lowBehind = { float4(0), float4(0), 0.0, 0.0 };
        const uint2 own = posedOf(0).shown.Load(int3(xy, 0));
        const float share = own.y == kNothing ? 1.0 : 0.25 * float(countbits(own.x & 15u));
        addLow(ref, at, shownDepth(own), pane, share, low, lowBehind);
        if (share < 1.0) {  // past its edge the farthest thing beside it
            float past = shownDepth(own);
            [ForceUnroll] for (int k = 0; k < 4; ++k) past = min(past, shownDepth(posedOf(0).shown.Load(clamped(float2(xy) + 0.5 + float2(int2(k & 1, 1 - (k & 1)) * (1 - (k & 2)))))));
            addLow(ref, at, past, pane, 1.0 - share, low, lowBehind);
        }
    }
    gCrowd.slices = head->slices;
    gCrowd.bare = low;
    gCrowd.touched = 1.0;
    gCrowd.any = false;
    [ForceUnroll] for (uint i = 0; i < 4u; ++i) {
        gCrowd.before[i] = gCrowd.behind[i] = kNoFilm;
        if (i >= head->slices) continue;
        if ((ref.flags & kCrowdLow) != 0u && !still) {  // before what is solid in each half of the slice, by its own motion
            const float2 solid = ref.then.Load(int3(int2(out + head->size * uint2(i & 1u, i >> 1u)), 0));
            float parts = 0.0;
            if (glass && parted) parts = ref.then.Load(int3(int2(out + head->size * uint2(i >> 1u, 2u)), 0))[i & 1u];
            low = lowBehind = { float4(0), float4(0), 0.0, 0.0 };
            const bool one = solid.x == solid.y;
            addLow(ref, at, solid.x, parts, one ? 1.0 : 0.5, low, lowBehind);
            if (!one) addLow(ref, at, solid.y, parts, 0.5, low, lowBehind);
        }
        const int3 on = int3(int2(out + head->size * uint2(i % head->beside.x, i / head->beside.x)), 0);
        float4 slab = ref.light.Load(on), second = float4(0);
        if ((holds & kHoldsSecond) != 0u) second = ref.second.Load(on);
        if (still && holds == (kHoldsLight | kHoldsSecond)) {
            gCrowd.touched = saturate(1.0 - second.a);
            if (gCrowd.touched > 0.0) slab = float4(slab.rgb / gCrowd.touched, saturate(1.0 - (1.0 - slab.a) / gCrowd.touched));
        }
        Film f = filmOf(slab, second, holds, still, head->own);
        if ((ref.flags & kCrowdLow) != 0u) f = lay(f, low);
        if (parted) {
            second = float4(0);
            if ((holds & kHoldsSecond) != 0u) second = ref.underSecond.Load(on);
            slab = ref.under.Load(on);
            Film b = filmOf(slab, second, holds, still, head->own);
            if ((ref.flags & kCrowdLow) != 0u) b = lay(b, lowBehind);
            if (b.through < 1.0 || any(slab.rgb > 0.0)) {
                if (glass) {
                    gCrowd.behind[i] = b;
                    gCrowd.any = true;
                } else {
                    f = lay(f, b);
                    gCrowd.bare = lay(low, b);
                }
            }
        }
        gCrowd.before[i] = f;
    }
}
// How much of slice i lies from `from` to `to` of the shutter, of that part.
float shareOf(uint i, float from, float to) {
    const float n = float(gCrowd.slices);
    return max(min(to * n, float(i + 1u)) - max(from * n, float(i)), 0.0) / ((to - from) * n);
}
Film crowdFrom<let behind : bool>(float from, float to) {
    Film sum = { float4(0), float4(0), 0.0, 0.0 };
    [ForceUnroll] for (uint i = 0; i < 4u; ++i)
        if (i < gCrowd.slices) gather(sum, behind ? gCrowd.behind[i] : gCrowd.before[i], shareOf(i, from, to));
    return sum;
}

// lightAt() with the copies. What is behind the transparent layer is laid where that is read (Source).
bool crowdLight<let kind : uint, let again : bool>(uint k, uint tile, float2 at, float t, float lasts, float share, inout Starts starts, inout bool moved, inout Exposure sum) {
    const float from = max(t - 0.5 * lasts, 0.0), to = min(t + 0.5 * lasts, 1.0);
    if (kind == GLASS && gCrowd.any) gBehind = crowdFrom<true>(from, to);
    Exposure one = unexposed();
    const bool found = lightAt<kind, again>(k, tile, at, t, lasts, 1.0, 1.0, starts, moved, one);
    const Places p = lay(crowdFrom<false>(from, to), placesOf(one));
    if (!p.apart) gather(sum.every, p.at[0], share);
    else
        [ForceUnroll] for (uint j = 0; j < 4u; ++j) gather(sum.at[j], p.at[j], share);
    sum.apart = sum.apart || p.apart;
    return found;
}
bool crowdBehind() { return gCrowd.any; }
// What an instant's light, W and all, has more of C than W times its luminance: from the copies behind the layer, where that lets them
// through and nothing solid stands behind them.
float sentBehind(float W) {
    const float cover = gBehind.ow.w, light = luminanceOf(gBehind.s.xyz), more = gBehind.s.w - cover * light, through = gPane.x * gBehind.through;
    if (more <= 0.0) return 0.0;
    const float solid = through > 1e-3 ? saturate(((W - gPane.y) / gPane.x - cover) / gBehind.through) : 1.0;
    return gPane.x * (1.0 - solid) * more;
}
float2 paneAt(ViewRef r, Middle m) {
    if (m.over == Over.Found) return float2(m.layer.through, m.layer.ow.w);
    const int3 on = clamped(m.hit.at);
    const float its = r.near1.Load(on).x;
    if (m.over != Over.Own || its <= 0.0 || its >= m.near) return float2(1.0, 0.0);
    float4 display = float4(0);
    if ((g.flags & DISPLAY_GLASS) != 0u) display = r.display.Load(on);
    const Layer l = layerOf(r.glass.Load(on), display);
    return float2(l.through, l.ow.w);
}

// A pixel over which nothing moves but the copies: the view's samples, and with copies behind it its glass by itself.
struct Rest { Places of; Film pane; };
Rest crowdRest<let glass : bool>(uint2 xy) {
    Rest to;
    to.pane = kNoFilm;
    const ViewRef r = g.views[0];
    if (glass && gCrowd.any && r.near1.Load(int3(xy, 0)).x > 0.0) {
        float4 display = float4(0);
        if ((g.flags & DISPLAY_GLASS) != 0u) display = r.display.Load(int3(xy, 0));
        to.pane = filmOf(layerOf(r.glass.Load(int3(xy, 0)), display));
        to.of = placesOf(samplesOf<false>(xy));
    } else to.of = stillPlaces<glass>(xy);
    return to;
}
// `on`: where some sharp copy stands, else where none does.
Places crowdOver(Rest rest, float from, float to, bool on) {
    Film sum = { float4(0), float4(0), 0.0, 0.0 };
    [ForceUnroll] for (uint i = 0; i < 4u; ++i) {
        if (i >= gCrowd.slices) continue;
        Film f = gCrowd.before[i];
        if (!on) f = gCrowd.bare;
        if (gCrowd.any) f = lay(f, lay(rest.pane, gCrowd.behind[i]));
        gather(sum, f, shareOf(i, from, to));
    }
    return lay(sum, rest.of);
}
// Light over a part of the pixel's area goes through the view before it is averaged over that.
float3 crowdStill<let glass : bool>(uint2 xy, OverlayRec ov) {
    const Rest rest = crowdRest<glass>(xy);
    float3 sum = float3(0);
    [loop] for (uint i = 0; i < 2u; ++i) {
        const float share = i == 0u ? gCrowd.touched : 1.0 - gCrowd.touched;
        if (share > 0.0) sum += share * closeRun(crowdOver(rest, 0.0, 1.0, i == 0u), 1.0, ov);
    }
    return sum;
}
#ifndef BARE
// The same under overlays that change: the sum of its steps.
float3 crowdStillOver<let glass : bool>(uint2 xy, uint2 out, uint width, uint steps) {
    const Rest rest = crowdRest<glass>(xy);
    float3 picture = float3(0);
    [loop] for (uint i = 0; i < 2u; ++i) {
        const float share = i == 0u ? gCrowd.touched : 1.0 - gCrowd.touched;
        if (share <= 0.0) continue;
        for (uint first = 0; first < steps;) {
            const uint4 raw = overlayOf(first, out, width);
            uint end = first + 1u;
            while (end < steps && all(overlayOf(end, out, width) == raw)) ++end;
            const float run = float(end - first);
            picture += share * run * closeRun(crowdOver(rest, float(first) / float(steps), float(end) / float(steps), i == 0u), 1.0, unpackOverlay(raw));
            first = end;
        }
    }
    return picture;
}
#endif
