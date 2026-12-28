// Many copies of flat pictures laid on what a pixel shows (cpp's view3d/crowd.h): a part of shutter.slang (CROWD), for the tiles
// that have some, whose kernels are the same ones with this in them.
//
// The copies come as slabs: of a slice of the shutter, the light of all of them at a pixel and how much comes through them, over the
// slice and the pixel's area. What lies behind is known at the slice's own moments, so each is laid on what they show then
// (crowdLight), and where nothing moves behind them the shutter's mean on that (crowdStill). With glass, a card or whatever else
// lets them through there are two at a pixel, of the copies behind that and before it.
//
// What that does to a pixel's light and to C is crowd_film.slang's.
//
// A slab's cover is a share of the slice and of the pixel's area as one, and the look tells them apart: light goes through it at each
// place before the pixel is averaged. A bright card at rest over a quarter of a pixel is a quarter of white, and spread over all of
// it for a quarter of the time it would be more. Of the opaque cards it is known which of the pixel's places they stand on at all
// (crowdTouched): their light is those places' alone, and the others show what is behind.
#include "../view3d/crowd_over.slang"
#include "../view3d/crowd_behind.slang"
#include "../view3d/crowd_film.slang"

struct CrowdRef {
    CrowdHead* head;
    uint flags, pad;  // kCrowdLow...
    DescriptorHandle<Texture2D<float4>> low, light, second, under, underSecond;
    CrowdBehind stands;  // what stands there, with a coarse layer
    float2* cards;       // engine.crowd.cards' `about` (crowdTouched), with kCrowdTouched
    uint2 pad2[2];
};
static const uint kCrowdTouched = 4u;  // beside crowd_film.slang's
CrowdRef* crowdRef() { return (CrowdRef*)((uint4*)(g.overlays + kOverlays) + 1); }  // behind the Filter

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

// Adds what the coarse layer shows before something solid, `share` of the pixel's: before whatever lets it through, and behind that. How near those
// are is one over the distance, 0 where they aren't.
void addLow(CrowdRef ref, float2 at, float solid, float pane, float share, inout Film before, inout Film behind) {
    CrowdHead* head = ref.head;
    const uint holds = head->holds & ~kHoldsSecond;
    const bool still = head->poses < 2u;
    const float far = solid > 0.0 ? 1.0 / solid : 1e30, near = pane > 0.0 ? min(1.0 / pane, far) : far;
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
    Film low = kNoFilm, lowBehind = kNoFilm;
    float4 panes = float4(0.0);
    StandsThere there = {};
    if ((ref.flags & kCrowdLow) != 0u) {
        there = standsThere(ref.stands, head, out);
        if (glass && parted) panes = veilsThere(ref.stands, head, out);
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
    [ForceUnroll] for (uint i = 0; i < 4u; ++i) gCrowd.before[i] = gCrowd.behind[i] = kNoFilm;
    [loop] for (uint i = 0; i < min(head->slices, 4u); ++i) {
        if ((ref.flags & kCrowdLow) != 0u) {  // before what is solid in each half of the slice; where nothing moves, at each of the four places
            const uint n = still ? 4u : 2u;
            float4 solid = float4(0.0);
            [ForceUnroll] for (uint k = 0; k < 4u; ++k)
                if (k < n) solid[k] = there.near(2u * i + k);
            const bool one = solid.x == solid.y && (!still || (solid.z == solid.x && solid.w == solid.x));
            low = lowBehind = kNothingYet;
            [loop] for (uint k = 0; k < (one ? 1u : n); ++k) addLow(ref, at, solid[k], panes[i], one ? 1.0 : 1.0 / float(n), low, lowBehind);
            if (i == 0u) gCrowd.bare = low;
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
                    [ForceUnroll] for (uint j = 0; j < 4u; ++j)
                        if (j == i) gCrowd.behind[j] = b;
                    gCrowd.any = true;
                } else {
                    f = lay(f, b);
                    gCrowd.bare = lay(low, b);
                }
            }
        }
        [ForceUnroll] for (uint j = 0; j < 4u; ++j)  // an array that is written by a number the compiler knows stays in registers
            if (j == i) gCrowd.before[j] = f;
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
    const bool all = gCrowd.touched == 1.0 || (gCrowd.places != 15u && place != kPixel);  // where it is known which of the places those are, one is of the one or of the other
    gOff.way = sum.way, gOff.missed = sum.missed, gOff.parted = sum.parted;
    float3 picture = float3(0);
    near = true;
    [loop] for (uint i = 0; i < (all ? 1u : 2u); ++i) {  // the look is a large function: it is here once
        Exposure of = sum;
        if (i != 0u) of = gOff;
        bool its;
        picture += (all ? 1.0 : i == 0u ? gCrowd.touched : 1.0 - gCrowd.touched) * onePicture(of, m, its);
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
    if (m.over == Over.Found) {
        if (m.hit.any && keptOf(m.hit.z) > m.near) return float3(1.0, 0.0, 0.0);  // the thing is before it
        return float3(m.layer.through, m.layer.ow.w, lightLuminance(m.layer.s));
    }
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
Rest crowdRest<let glass : bool>(uint2 xy) {
    Rest to;
    to.pane = kNoFilm;
    bool with = glass;
    const ViewRef r = g.views[0];
    if (glass && gCrowd.any && r.near1.Load(int3(xy, 0)).x > 0.0) {
        float4 display = float4(0);
        if ((g.flags & DISPLAY_GLASS) != 0u) display = r.display.Load(int3(xy, 0));
        to.pane = filmOf(layerOf(r.glass.Load(int3(xy, 0)), display));
        with = false;
    }
    const StillPlaces still = { with, xy, float2(1, 0), float3(0) };
    to.of.apart = true;
    [ForceUnroll] for (uint j = 0; j < 4u; ++j) to.of.at[j] = { float4(0), float4(0) };
    [loop] for (uint j = 0; j < 4u; ++j) {  // what reads a sample is large
        const Parts its = still.place(j);
        [ForceUnroll] for (uint k = 0; k < 4u; ++k)
            if (k == j) to.of.at[k] = its;
    }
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
// The same as exposed() has a pixel over the part of the shutter from `from` to `to`, or one of its places: `m` times that. In the kernels that look things
// up the look is there once, for what moves and for what doesn't.
void crowdResting(Rest rest, float from, float to, uint place, float4 shares, float m, inout Exposure sum) {
    gOff = unexposed();
    const bool ofPlace = place != kPixel, known = gCrowd.places != 15u;
    [loop] for (uint i = 0; i < (gCrowd.touched == 1.0 || (ofPlace && known) ? 1u : 2u); ++i) {
        const Places p = crowdOver(rest, from, to, ofPlace && known ? (gCrowd.places >> (place & 3u) & 1u) != 0u : i == 0u);
        Parts its = p.at[0];
        bool missed = false;
        if (ofPlace) {
            [ForceUnroll] for (uint j = 1u; j < 4u; ++j)
                if (j == (place & 3u)) its = p.at[j];
        } else {
            const Held held = { p };
            const Mean mean = meanOf(held, shares, 1.0);
            its = mean.p, missed = !nearEnough(mean, 1.0);
        }
        its = { m * its.ow, m * its.s };
        sum.missed = sum.missed || missed;
        if (i == 0u) sum.all = its;
        else gOff.all = its;
    }
}
