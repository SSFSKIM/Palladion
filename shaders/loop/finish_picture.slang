// What the finish makes of a pixel (cpp/render/loop/include/palladion/render/loop/finish.h says what of it is asked for): one
// copy, for the pass that stores the finished picture and for the output kinds that code it as they make it.
//
// In this order. The light half: bloom and halation, darker corners, then the grade. The film half: the bend towards the screen's peak, grain,
// what is fixed to the frame. Between the two an author's effects may stand, and then each half is a pass of its own.
//
// Everything a pass reads is behind one address, `Finish`, which its record callback writes.
#include "palladion/glow_source.slang"
#include "../regions/overlay_record.slang"

static const uint FINISH_LIGHT = 1u, FINISH_FILM = 2u, FINISH_SPREAD = 4u, FINISH_GRADE = 8u, FINISH_WIDE = 16u, FINISH_CORNERS = 32u, FINISH_SHOULDER = 64u;
static const uint GRAIN_TILE = 256u;  // px
static const uint GRAIN_BLOCK = 64u;
static const uint SHOULDER = 64u;  // the nodes of each of `shoulder`'s two tables

struct Finish {
    DescriptorHandle<Texture2D<float4>> picture;
    DescriptorHandle<Texture2D<float4>> glow;
    DescriptorHandle<SamplerState> smooth;
    uint* grain;
    uint4* overlay;       // what is fixed to the frame, or null (overlay_record.slang)
    uint4* overlayTiles;
    float2 glowTexel;     // 1 / the glow's extent
    uint glowShift;       // a cell of its grid is 1 << this many px
    uint flags;
    float bloom, level, contrast, pivot;
    float saturation, grainAmount, dither, peak;
    float4 shadows, lights;  // three numbers each; then the exposure, and halation's share
    uint width, seed;
    // How a pixel reads the glow, by its place in its cell: the sampler's two reads along an axis, in cells from its own, and what
    // the second counts for. Behind an address, so that no pixel copies all of them.
    float4* glowRead;
    float4 toOutput[3];   // FINISH_WIDE: the matrix into the output's primaries, by row, and back
    float4 fromOutput[3];
    float2 middle, corners;  // half of the picture's sides, px, and by what a squared way from there comes to a half at its edge
    float vignette;
    float top;               // the code of the brightest that the screen shows; of a `contrast` above 1 `pivot` is what its curve is moved by
    float* shoulder;         // FINISH_SHOULDER (shoulderUp, shoulderDown)
    float shows;             // the brightest that the output shows, in either half
    float yRow[4], chromaRows[4];  // for a kernel that composes the picture too and codes it: the conversion's rows (fused_picture.slang)
    float contrastColor;           // 0 to 1: how much stronger a contrast and a saturation above 1 make strong colours (graded)
};

float encodeOne(float x) {
    const float a = abs(x);
    const float e = a <= 0.0031308 ? 12.92 * a : 1.055 * pow(a, 1.0 / 2.4) - 0.055;
    return x < 0.0 ? -e : e;
}
float decodeOne(float x) {
    const float a = abs(x);
    const float d = a <= 0.04045 ? a * (1.0 / 12.92) : pow((a + 0.055) * (1.0 / 1.055), 2.4);
    return x < 0.0 ? -d : d;
}
float3 encodeLight(float3 v) { return float3(encodeOne(v.x), encodeOne(v.y), encodeOne(v.z)); }
float3 decodeLight(float3 v) { return float3(decodeOne(v.x), decodeOne(v.y), decodeOne(v.z)); }
float lumaOf(float3 v) { return (v.x * 0.2126 + v.y * 0.7152) + v.z * 0.0722; }

// The glow's grid between its cells (finish.h, glow_read), in four of the sampler's reads: straight lines between them would show
// as bands.
float4 glowAt(Finish* f, uint2 xy) {
    const uint2 cell = xy >> f.glowShift, in_ = xy - (cell << f.glowShift);
    const float4 x = f.glowRead[in_.x], y = f.glowRead[in_.y];
    const float2 low = (float2(cell) + float2(x.x, y.x)) * f.glowTexel, high = (float2(cell) + float2(x.y, y.y)) * f.glowTexel;
    const float4 top = f.glow.SampleLevel(f.smooth, low, 0) * (1.0 - x.z) + f.glow.SampleLevel(f.smooth, float2(high.x, low.y), 0) * x.z;
    const float4 bottom = f.glow.SampleLevel(f.smooth, float2(low.x, high.y), 0) * (1.0 - x.z) + f.glow.SampleLevel(f.smooth, high, 0) * x.z;
    return top * (1.0 - y.z) + bottom * y.z;
}

// ---- The spread over 3D. What 3D spreads is its light on a screen 100 times as bright (look_light.slang), of which this one shows
// much less, by the shoulder of the look: a lit wall that is .9 there is .6 here. So there the light is added too, and taken away:
// the picture goes up by that shoulder, gets what is spread and loses what it spread itself, and comes down again. A wide even
// surface so stays as it is, a wall beside a lamp nears white and never burns out, and a lamp isn't darker than its glow.
//
// `shoulder` holds both ways for a grey, of the look and the screen that it is (finish.cpp, design_shoulder).

// What the brightest channel of the picture is on the bright screen.
float shoulderUp(Finish* f, float s) {
    const float v = (1.0 - sqrt(saturate(1.0 - s / f.shows))) * float(SHOULDER - 1u);
    const uint i = min(uint(v), SHOULDER - 2u);
    return max(lerp(f.shoulder[i], f.shoulder[i + 1u], v - float(i)), s);
}
// And back.
float shoulderDown(Finish* f, float h) {
    const float v = clamp((log2(max(h, 1e-6)) + 4.0) * (float(SHOULDER - 1u) / 11.0), 0.0, float(SHOULDER - 1u));
    const uint i = min(uint(v), SHOULDER - 2u);
    return lerp(f.shoulder[SHOULDER + i], f.shoulder[SHOULDER + i + 1u], v - float(i)) * min(max(h, 0.0) * 16.0, 1.0);
}
// `glow`: what is spread, and how much bloom took of the light near there, for each unit of it. A drawing over the 3D looks like 3D here, but lost only
// what it shows; so no more is taken than was near.
float3 spreadShown(Finish* f, float3 x, float4 glow) {
    const float s = max(max(x.x, x.y), x.z), to = max(max(glow.x, glow.y), glow.z);
    const float h = s > 1e-4 ? shoulderUp(f, s) : max(s, 0.0), white = max(f.level, 1.0);
    const float3 own = s > 1e-4 ? x * (h / s) : x;
    // The curve is a grey's, and a colour's own is a little off it: where a surface is wide, what was near is right to the number.
    const float lost = f.bloom * min(1.2 * glowBegins(max(h - f.level, 0.0)), glow.w) + f.lights.w * min(1.2 * max(h - white, 0.0), max(glow.w - (white - f.level), 0.0));
    const float3 up = own + (lost < to ? glow.rgb * (1.0 - lost / to) : (to - lost) * own / max(h, 1e-4));
    const float most = max(max(up.x, up.y), up.z);
    return up * (max(s + (shoulderDown(f, most) - shoulderDown(f, h)), 0.0) / max(most, 1e-6));
}

// What a lens lets through towards the picture's corners: q is 0 in the middle, 1 in the middle of a side and 2 in a corner, and the
// picture's shape is in it. Nothing is taken from the middle, and it has no edge anywhere.
float cornersAt(Finish* f, uint2 xy) {
    const float2 d = float2(xy) + 0.5 - f.middle;
    const float q = d.x * d.x * f.corners.x + d.y * d.y * f.corners.y, t = saturate((q - 0.35) * (1.0 / 1.55));
    return max(1.0 - f.vignette * (t * t * (3.0 - 2.0 * t)), 0.0);
}

// More contrast, of a channel: in codes, with t = code / top, t / (1 - t) goes to its power `by`, and so much more or less of it that
// the pivot stays. So it is as steep as the power itself about the pivot, turns to the blacks as that does, and never takes to white
// what isn't white: a sky keeps its clouds. What is brighter than the screen stays as it is.
float steeper(float x, float by, float move, float top) {
    const float t = encodeOne(x) / top;
    if (!(t > 0.0 && t < 1.0)) return x;
    return decodeOne(top / (1.0 + move * exp2(by * log2((1.0 - t) / t))));
}

// A curve on each channel makes what is light lighter and what is dark darker, and with it every colour stronger: the blue that a face in
// lamp light has left goes, and skin turns to orange paint. This is the colour of `x` with the brightness of `each`, what the curve
// made of it: the light of all three channels goes up or down by one factor. Where the largest would come out above that of `each`, as a
// yellow's near white can, the colour goes so far towards the grey of its brightness that it doesn't: nothing is cut off.
float3 asBright(float3 x, float3 each) {
    const float top = max(max(each.x, each.y), each.z);
    // A channel below 0 could leave next to nothing to go by. A grey's brightness is its channels', which the sum's rounding could pass.
    const float from = lumaOf(max(x, 0.0)), to = min(lumaOf(max(each, 0.0)), top);
    if (!(from > 1e-6)) return each;
    const float3 own = x * (to / from);
    const float most = max(max(own.x, own.y), own.z);
    return most > top ? to + (own - to) * ((top - to) / (most - to)) : own;
}

float3 graded(Finish* f, float3 x) {
    if (f.contrast > 1.0) {
        const float3 each = float3(steeper(x.x, f.contrast, f.pivot, f.top), steeper(x.y, f.contrast, f.pivot, f.top), steeper(x.z, f.contrast, f.pivot, f.top));
        x = f.contrastColor < 1.0 ? lerp(asBright(x, each), each, f.contrastColor) : each;
    }
    else if (f.contrast < 1.0) x *= exp2((f.contrast - 1.0) * log2(max(lumaOf(x), 1e-6) * (1.0 / f.pivot)));
    if (f.saturation != 1.0) {
        const float l = lumaOf(x);
        float by = f.saturation;
        if (by > 1.0 && f.contrastColor < 1.0) {  // a grey-green more, a red that is red already hardly
            const float most = max(max(x.x, x.y), x.z), least = min(min(x.x, x.y), x.z);
            by = 1.0 + (by - 1.0) * (1.0 - (1.0 - f.contrastColor) * saturate((most - least) / max(most, 1e-6)));
        }
        x = l + by * (x - l);
    }
    if (any(f.shadows.xyz != 0.0) || any(f.lights.xyz != 0.0)) {
        const float3 e = encodeLight(x);
        const float l = clamp(lumaOf(e), 0.0, 1.0), dark = 1.0 - l;
        x = decodeLight(e + dark * dark * dark * f.shadows.xyz + l * l * f.lights.xyz);
    }
    return x;
}

uint3 pcg3(uint3 v) {
    v = v * 1664525u + 1013904223u;
    v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y;
    v ^= v >> 16u;
    v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y;
    return v;
}
// Ten signed bits each, 4 at most.
float3 unpackGrain(uint w) { return float3(int3(int(w << 22) >> 22, int(w << 12) >> 22, int(w << 2) >> 22)) * (4.0 / 511.0); }
// The film's grain at a pixel: each block of the picture shows another place of the frame's one tile, turned another way. Grain
// is alike over a pixel or two, so the blocks' borders don't show.
float3 grainAt(Finish* f, uint2 xy) {
    const uint3 h = pcg3(uint3(xy / GRAIN_BLOCK, f.seed));
    uint2 p = xy % GRAIN_BLOCK;
    if ((h.z & 1u) != 0u) p.x = GRAIN_BLOCK - 1u - p.x;
    if ((h.z & 2u) != 0u) p.y = GRAIN_BLOCK - 1u - p.y;
    if ((h.z & 4u) != 0u) p = p.yx;
    p += (h.xy >> 8) % (GRAIN_TILE - GRAIN_BLOCK + 1u);
    return unpackGrain(f.grain[p.y * GRAIN_TILE + p.x]);
}
// Between -1/2 and 1/2, spread evenly among neighbours, the same in every frame: a still picture stays one to the byte.
float ditherAt(uint2 xy) {
    const float v = float(xy.x) * 0.06711056 + float(xy.y) * 0.00583715;
    const float w = 52.9829189 * (v - floor(v));
    return (w - floor(w)) - 0.5;
}

float3 turned(float4 rows[3], float3 v) {
    float3 l;
    [ForceUnroll] for (uint i = 0; i < 3u; ++i) l[i] = (v.x * rows[i].x + v.y * rows[i].y) + v.z * rows[i].z;
    return l;
}

// How a screen whose brightest is `peak` times white shows light above white: up to white nothing changes. What is brighter runs
// over a little into the other channels, and then each channel bends towards the peak by itself: a flame goes from orange
// through yellow to white, and paper to white. A channel below nothing, as a strong colour's is once it is more saturated,
// starts from nothing. Just above white, where a painter's cream would so turn to lemon, half of the way is that of the colour
// itself, which only pales as it brightens; that share is gone where a light is several times white. In the output's own
// primaries, so that a colour which only they can show is not taken for light above white.
//
// The bend is late: light at half of the room above white loses 1.5% of its way there, at the whole of it 16%. A look has taken
// 3D light to the peak already, and one that began to bend at white would take it down a second time: a lamp at 700 nits to 510
// as soon as a scene has a little bloom.
float bent(float over, float room) {
    const float x = over / room, x2 = x * x;
    return over / sqrt(sqrt(1.0 + x2 * x2));
}
float3 shownLight(float3 light, float peak) {
    const float most = min(max(max(light.x, light.y), light.z), 65504.0), over = most - 1.0;
    if (!(over > 0.0)) return light;
    const float3 there = max(light, 0.0), past = there + 0.035 * over * exp2(over * (-1.4426950409 / 40.0)) - 1.0;
    const float room = peak - 1.0;
    // A screen whose peak is white shows nothing past it, and what is fixed to the frame lies over what is shown.
    float3 each = 1.0 + min(past, 0.0);
    float top = 1.0;
    if (room > 0.0) {
        each = 1.0 + float3(past.x > 0.0 ? bent(past.x, room) : past.x, past.y > 0.0 ? bent(past.y, room) : past.y, past.z > 0.0 ? bent(past.z, room) : past.z);
        top += bent(over, room);
    }
    const float3 held = top * lerp(float3(1.0), min(there / most, 1.0), exp2((most / top - 1.0) * (-0.35 * 1.4426950409)));
    return each + (0.5 * exp2(over * (-1.4426950409 / 3.0))) * (held - each);
}

// What is seen of an encoded colour: what the screen cannot show, of either side, is not there for what lies over it.
float3 seen(Finish* f, float3 e) {
    if ((f.flags & FINISH_WIDE) == 0u) return clamp(e, 0.0, 1.0);
    return encodeLight(turned(f.fromOutput, clamp(turned(f.toOutput, decodeLight(e)), 0.0, f.peak)));
}

// The light a pixel of the composed picture `x` is finished to, display-linear in sRGB's primaries.
float3 finishedLight(Finish* f, uint2 xy, float3 x) {
    if ((f.flags & FINISH_LIGHT) != 0u) x *= f.shadows.w;
    x = glowNumbers(x);  // as the outputs take it
    if ((f.flags & FINISH_LIGHT) != 0u) {
        if ((f.flags & FINISH_SPREAD) != 0u) {
            // The light that is spread is missing where it came from: what the picture itself has above the level, never more than
            // it has.
            const float4 glow = glowAt(f, xy);
            if ((f.flags & FINISH_SHOULDER) != 0u) x = spreadShown(f, x, glow);
            else x = x - f.bloom * glowOf(x, f.level).rgb + glow.rgb;
        }
        if ((f.flags & FINISH_CORNERS) != 0u) x *= cornersAt(f, xy);
        if ((f.flags & FINISH_GRADE) != 0u) x = graded(f, x);
    }
    if ((f.flags & FINISH_FILM) == 0u) return x;

    if (any(x > 1.0)) {
        if ((f.flags & FINISH_WIDE) != 0u) x = turned(f.fromOutput, shownLight(turned(f.toOutput, x), f.peak));
        else x = shownLight(x, f.peak);
    }
    if (f.grain == nullptr && f.dither == 0.0 && f.overlay == nullptr) return x;
    float3 e = encodeLight(x);
    if (f.grain != nullptr) {
        const float l = clamp((e.x + e.y + e.z) * (1.0 / 3.0), 0.0, 1.0);
        e += (f.grainAmount * (0.35 + 2.6 * l * (1.0 - l))) * grainAt(f, xy);
    }
    if (f.dither != 0.0) e += f.dither * ditherAt(xy);
    if (f.overlay != nullptr) {
        // compose_step.slang's closeRun, over a backdrop that is encoded already.
        const uint4 raw = overlayRecord(f.overlay, f.overlayTiles, xy, f.width);
        const float2 rg = unpackHalf2(raw.x), ba = unpackHalf2(raw.y);
        const float3 o = float3(rg, ba.x);
        if (any(raw.xy != 0u)) {
            e = seen(f, e);
            const float3 sum = o + (1.0 - ba.y) * e;
            e = any(o > ba.y) ? min(sum, max(e, 1.0)) : sum;
        }
    }
    return decodeLight(e);
}
// As its form keeps it, so that the pass which codes it as it makes it codes the same.
float3 finished(Finish* f, uint2 xy, float3 composed) {
    const float3 x = finishedLight(f, xy, composed);
    return float3(formHalf(x.x), formHalf(x.y), formHalf(x.z));
}
float3 finished(Finish* f, uint2 xy) { return finished(f, xy, f.picture.Load(int3(int2(xy), 0)).rgb); }
