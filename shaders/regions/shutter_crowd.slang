// Many copies of flat pictures laid on what a pixel shows (cpp's view3d/crowd.h): a part of shutter.slang (CROWD), for the tiles
// that have some, whose kernels are the same ones with this in them.
//
// The copies come as slabs: of a slice of the shutter, the light of all of them at a pixel and how much comes through them, over the
// slice and the pixel's area. What lies behind is known at the slice's own moments, so each is laid on what they show then
// (crowdLight), and where nothing moves behind them the shutter's mean on that (crowdStill). With glass, a card or whatever else
// lets them through there are two at a pixel, of the copies behind that and before it.
//
// place_picture.slang asks beside the light for C, at each instant the scene's cover times its light, so that what stands somewhere for
// a part of the time is no thinner thing. A copy that is shown as it is dims both of what it stands before: of a still one C is
// left the square of what comes through. Of copies that part within the slice it counts with what opacity each one stood there:
// of light the second slab has it, the light times that opacity, and of shown ones the frame does (CrowdHead::ownShown). Of copies
// one behind another more is covered than each covers, but by no less than the slab covers altogether: so the opacity counts
// where it is more. Where nothing moves the slab's cover is the opacity.
//
// A slab's cover is a share of the slice and of the pixel's area as one, and the look tells them apart: light goes through it at each
// place before the pixel is averaged. A bright card at rest over a quarter of a pixel is a quarter of white, and spread over all of
// it for a quarter of the time it would be more. Of the opaque cards it is known which of the pixel's places they stand on at all
// (crowdTouched): their light is those places' alone, and the others show what is behind.
#include "../view3d/crowd_over.slang"

struct CrowdRef {
    CrowdHead* head;
    uint flags, pad;  // kCrowdLow...
    DescriptorHandle<Texture2D<float4>> low, light, second, under, underSecond;
    DescriptorHandle<Texture2D<float2>> then;  // engine.crowd.hides', where something moves and there is a coarse layer
    float2* cards;                             // engine.crowd.cards' `about` (crowdTouched), with kCrowdTouched
    uint2 pad2[5];
};
static const uint kCrowdLow = 1u, kCrowdParted = 2u, kCrowdTouched = 4u;
CrowdRef* crowdRef() { return (CrowdRef*)((uint4*)(g.overlays + kOverlays) + 1); }  // behind the Filter

// What a slab does to whatever is behind it, as the picture asks for it (Parts): each of what comes out goes straight with each
// of what goes in. Films add up as long as what is behind them stays.
struct Film {
    float4 ow;      // what of it shows without the view, and how much its light covers
    float4 s;       // its light, and its C, that times the opacity at which it was sent
    float through;  // what comes through,
    float beside;   // of the light behind it what its own cover makes of that for C, for as much as nothing covers there,
    float dim;      // and what C loses because what is shown takes from the light and from its cover
    float left() { return through - beside - dim; }  // of the C behind it
};
static const Film kNoFilm = { float4(0), float4(0), 1.0, 0.0, 0.0 }, kNothingYet = { float4(0), float4(0), 0.0, 0.0, 0.0 };
Parts lay(Film f, Parts p) {
    Parts q;
    const float light = lightLuminance(f.s.xyz);
    q.ow = f.through * p.ow + f.ow;
    q.s.xyz = f.through * p.s.xyz + f.s.xyz;
    q.s.w = f.s.w + f.left() * p.s.w + f.beside * lightLuminance(p.s.xyz) + p.ow.w * max((f.through + f.ow.w) * light - f.s.w, 0.0);
    return q;
}
// Two as one, `f` before `b`: on whatever lies behind it is the two in turn.
Film lay(Film f, Film b) {
    const Parts behind = { b.ow, b.s }, q = lay(f, behind);
    Film to = { q.ow, q.s, f.through * b.through, f.beside * b.through + f.left() * b.beside, 0.0 };
    to.dim = to.through - to.beside - f.left() * b.left();
    return to;
}
void gather(inout Film to, Film f, float share) {
    to.ow += share * f.ow;
    to.s += share * f.s;
    to.through += share * f.through;
    to.beside += share * f.beside;
    to.dim += share * f.dim;
}
// `own`: the copies' opacity where no slab has it.
Film filmOf(float4 slab, float4 second, uint holds, bool still, CrowdHead* head) {
    const float cover = 1.0 - slab.a, shown = still ? cover : max(head->ownShown, cover);
    Film f = { float4(slab.rgb, 0), float4(0), slab.a, 0.0, 0.0 };
    if ((holds & kHoldsLight) == 0u) {
        f.dim = cover * (1.0 - shown);
        return f;
    }
    const float light = lightLuminance(slab.rgb);
    float w = cover, sent = still ? cover : max(head->own, cover);
    f.ow.xyz = float3(0);
    if ((holds & kHoldsShown) != 0u) {
        f.ow.xyz = second.rgb;
        w *= light / max(light + lightLuminance(second.rgb), 1e-9);
        f.dim = (cover - w) * (1.0 - shown);
    } else if ((holds & kHoldsSecond) != 0u && !still) sent = max(lightLuminance(second.rgb) / max(light, 1e-9), cover);
    sent = min(sent, 1.0);
    f.ow.w = w;
    f.s = float4(slab.rgb, sent * light);
    f.beside = w * (1.0 - sent);
    return f;
}
// The transparent layer at an instant.
Film filmOf(Layer l) {
    const float light = lightLuminance(l.s);
    const Film f = { l.ow, float4(l.s, l.ow.w * light), l.through, l.ow.w * l.through, max(1.0 - l.through - l.ow.w, 0.0) * l.through };
    return f;
}

// The pixel's slabs: before whatever lets them through, and behind it.
struct Crowd {
    Film before[4], behind[4];
    Film bare;       // `before` where none of the sharp copies stands
    float touched;   // how much of the pixel some of them stands on, where that is known: `before` is that part's
    uint places;     // and which of its places those are, where something moves: all of them, or some
    uint slices;
    bool any;        // some are behind
};
static Crowd gCrowd;
static Film gBehind = kNoFilm;            // at the moment that is looked up, and
static float3 gPane = float3(1.0, 0.0, 0.0);  // what the transparent layer lets through then, how much its light covers, and that light

// Adds what the coarse layer shows before something solid, `share` of the pixel's: before whatever lets it through, and behind that.
void addLow(CrowdRef ref, float2 at, float solid, float pane, float share, inout Film before, inout Film behind) {
    CrowdHead* head = ref.head;
    const uint holds = head->holds & ~kHoldsSecond;
    const bool still = head->poses < 2u;
    const float far = solid > 0.0 ? crowdDistance(head, solid) : 1e30, near = pane > 0.0 ? min(crowdDistance(head, pane), far) : far;
    gather(before, filmOf(crowdLow(head, ref.low, at, near), float4(0), holds, still, head), share);
    if (pane > 0.0) gather(behind, filmOf(crowdLowBetween(head, ref.low, at, near, far), float4(0), holds, still, head), share);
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
        low = lowBehind = kNothingYet;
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
    gCrowd.places = 15u;
    gCrowd.any = false;
    if ((ref.flags & (kCrowdTouched | kCrowdLow)) == kCrowdTouched) {
        uint on = crowdTouched(head, ref.cards)[crowdTouchedWord(head, out)] >> 4u * (out.x & 7u) & 15u;
        // Behind what lets them through they are laid under all of the places alike.
        [ForceUnroll] for (uint i = 0; i < 4u; ++i)
            if (parted && on != 0u && ref.under.Load(int3(int2(out + head->size * uint2(i & 1u, i >> 1u)), 0)).a < 1.0) on = 0u;
        if (on != 0u) gCrowd.places = on, gCrowd.touched = 0.25 * float(countbits(on));
    }
    [ForceUnroll] for (uint i = 0; i < 4u; ++i) {
        gCrowd.before[i] = gCrowd.behind[i] = kNoFilm;
        if (i >= head->slices) continue;
        if ((ref.flags & kCrowdLow) != 0u && !still) {  // before what is solid in each half of the slice, by its own motion
            const float2 solid = ref.then.Load(int3(int2(out + head->size * uint2(i & 1u, i >> 1u)), 0));
            float parts = 0.0;
            if (glass && parted) parts = ref.then.Load(int3(int2(out + head->size * uint2(i >> 1u, 2u)), 0))[i & 1u];
            low = lowBehind = kNothingYet;
            const bool one = solid.x == solid.y;
            addLow(ref, at, solid.x, parts, one ? 1.0 : 0.5, low, lowBehind);
            if (!one) addLow(ref, at, solid.y, parts, 0.5, low, lowBehind);
        }
        const int3 on = int3(int2(out + head->size * uint2(i % head->beside.x, i / head->beside.x)), 0);
        float4 slab = ref.light.Load(on), second = float4(0);
        if ((holds & kHoldsSecond) != 0u) second = ref.second.Load(on);
        if (still && holds == (kHoldsLight | kHoldsSecond)) gCrowd.touched = saturate(1.0 - second.a);
        if (gCrowd.touched < 1.0 && gCrowd.touched > 0.0) {
            slab = float4(slab.rgb / gCrowd.touched, saturate(1.0 - (1.0 - slab.a) / gCrowd.touched));
            if (!still) second.rgb /= gCrowd.touched;
        }
        Film f = filmOf(slab, second, holds, still, head);
        if ((ref.flags & kCrowdLow) != 0u) f = lay(f, low);
        if (parted) {
            second = float4(0);
            if ((holds & kHoldsSecond) != 0u) second = ref.underSecond.Load(on);
            slab = ref.under.Load(on);
            Film b = filmOf(slab, second, holds, still, head);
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
    Film sum = kNothingYet;
    [ForceUnroll] for (uint i = 0; i < 4u; ++i)
        if (i < gCrowd.slices) gather(sum, behind ? gCrowd.behind[i] : gCrowd.before[i], shareOf(i, from, to));
    return sum;
}

// The exposure of the places that no card stands on, beside that of the others.
static Exposure gOff;
// lightAt() with the copies. What is behind the transparent layer is laid where that is read (Source).
bool crowdLight<let kind : uint, let again : bool, let places : uint>(uint k, uint tile, float2 at, float t, float lasts, float share, inout Starts starts, inout bool moved, uint place, inout Exposure sum) {
    if ((places == ONE_READ || (places == BOTH && place == kPixel)) && sum.missed) return true;
    const float from = max(t - 0.5 * lasts, 0.0), to = min(t + 0.5 * lasts, 1.0);
    if (kind == GLASS && gCrowd.any) gBehind = crowdFrom<true>(from, to);
    Exposure one = unexposed();
    const bool found = lightAt<kind, again, places>(k, tile, at, t, lasts, 1.0, float2(1, 0), starts, moved, place, one);
    Film f = crowdFrom<false>(from, to);
    if (gCrowd.places != 15u) {
        if (place == kPixel) {
            gather(gOff.all, one.all, share);
            gOff.across += share * one.across, gOff.down += share * one.down, gOff.bare += share * one.bare;
        } else if ((gCrowd.places >> (place & 3u) & 1u) == 0u) f = kNoFilm;
    }
    gather(sum.all, lay(f, one.all), share);
    sum.across += share * f.through * one.across, sum.down += share * f.through * one.down;
    sum.way = max(sum.way, one.way);
    if (f.through == 1.0) sum.bare += share * one.bare;
    sum.missed = sum.missed || one.missed, sum.parted = sum.parted || one.parted;
    return found;
}
// onePicture() of what exposed() has: the picture of the places that cards stand on and that of the others.
float3 crowdPicture(Exposure sum, float m, uint place, out bool near) {
    if (gCrowd.places == 15u || place != kPixel) return onePicture(sum, m, near);
    gOff.way = sum.way, gOff.missed = sum.missed, gOff.parted = sum.parted;
    float3 picture = float3(0);
    near = true;
    [loop] for (uint i = 0; i < 2u; ++i) {
        Exposure of = sum;
        if (i != 0u) of = gOff;
        bool its;
        picture += (i == 0u ? gCrowd.touched : 1.0 - gCrowd.touched) * onePicture(of, m, its);
        near = near && its;
    }
    return picture;
}
bool crowdBehind() { return gCrowd.any; }
// What an instant has more of C than its cover `W` times its light: the copies behind the layer stood there for a part of the slice.
// What of the two is the solid thing's behind them follows from what they and the layer let through.
float sentBehind(float W, float light) {
    const bool seen = gPane.x * gBehind.through > 1e-3;
    const float solid = seen ? saturate(((W - gPane.y) / gPane.x - gBehind.ow.w) / gBehind.through) : 0.0;
    const float its = seen ? max((light - gPane.z) / gPane.x - lightLuminance(gBehind.s.xyz), 0.0) / gBehind.through : 0.0;
    const Parts behind = { float4(0, 0, 0, solid), float4(its, its, its, solid * its) }, all = lay(gBehind, behind);
    return gPane.x * gPane.x * (all.s.w - all.ow.w * lightLuminance(all.s.xyz));
}
float3 paneAt(ViewRef r, Middle m) {
    if (m.over == Over.Found) return float3(m.layer.through, m.layer.ow.w, lightLuminance(m.layer.s));
    const int3 on = clamped(m.hit.at);
    const float its = r.near1.Load(on).x;
    if (m.over != Over.Own || its <= 0.0 || its >= m.near) return float3(1.0, 0.0, 0.0);
    float4 display = float4(0);
    if ((g.flags & DISPLAY_GLASS) != 0u) display = r.display.Load(on);
    const Layer l = layerOf(r.glass.Load(on), display);
    return float3(l.through, l.ow.w, lightLuminance(l.s));
}

// A pixel over which nothing moves but the copies: the view's samples, and with copies behind it its glass by itself.
struct Rest { Places of; Film pane; };
Places standing<let glass : bool>(uint2 xy) {
    const StillPlaces still = { glass, xy, float2(1, 0), float3(0) };
    Places all;
    all.apart = true;
    [ForceUnroll] for (uint j = 0; j < 4u; ++j) all.at[j] = still.place(j);
    return all;
}
Rest crowdRest<let glass : bool>(uint2 xy) {
    Rest to;
    to.pane = kNoFilm;
    const ViewRef r = g.views[0];
    if (glass && gCrowd.any && r.near1.Load(int3(xy, 0)).x > 0.0) {
        float4 display = float4(0);
        if ((g.flags & DISPLAY_GLASS) != 0u) display = r.display.Load(int3(xy, 0));
        to.pane = filmOf(layerOf(r.glass.Load(int3(xy, 0)), display));
        to.of = standing<false>(xy);
    } else to.of = standing<glass>(xy);
    return to;
}
Places lay(Film f, Places p) {
    [ForceUnroll] for (uint j = 0; j < 4; ++j) p.at[j] = lay(f, p.at[j]);
    return p;
}
// `on`: where some sharp copy stands, else where none does.
Places crowdOver(Rest rest, float from, float to, bool on) {
    Film sum = kNothingYet;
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
float3 crowdStillOver<let glass : bool>(uint2 xy, uint2 out, uint width) {
    const Rest rest = crowdRest<glass>(xy);
    float3 picture = float3(0);
    [loop] for (uint i = 0; i < 2u; ++i) {
        const float share = i == 0u ? gCrowd.touched : 1.0 - gCrowd.touched;
        if (share <= 0.0) continue;
        for (uint first = 0; first < kOverlays;) {
            const uint4 raw = overlayOf(first, out, width);
            uint end = first + 1u;
            while (end < kOverlays && all(overlayOf(end, out, width) == raw)) ++end;
            const float run = float(end - first);
            picture += share * run * closeRun(crowdOver(rest, float(first) / float(kOverlays), float(end) / float(kOverlays), i == 0u), 1.0, unpackOverlay(raw));
            first = end;
        }
    }
    return picture;
}
#endif
