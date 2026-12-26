// Lines in space (engine.lines) over a shutter that is looked up in few views: each straight piece is drawn once for all of it
// (view3d/lines_draw.slang), and here is what hides it then. A line needs no view of its own. Where it is at a moment is known,
// and what is at the pixel at that moment the views say, as they do for the picture itself (shutter.slang's place). A part of shutter.slang,
// with THREADS.
//
// While a line passes a pixel, something may come before it or leave. So the pixel asks at several moments of that, as many as the
// tile's own instants are close: how much of the line is seen, and how much of all that the pixel shows is of what the line hides.
// Where the line is seen all along the last is 1, and the line takes its share of the picture as it is. Where a bright ball goes past
// before a line on a dark ground, the line takes nothing of the ball.
//
// What is transparent goes as one layer, as everywhere here: a line is before all of it at a pixel or behind all of it. The cards that are read
// as pictures are gone through at each of those moments.
#include "../view3d/lines_draw.slang"

static const uint kMostLooks = 16u, CARDED = 256u;
float2 rasterIn(uint v) { return v == 0u ? g.p->depth.xy : g.p->depth.zw; }
float rasterAt(float2 depth, float away) { return depth.x + (g.head->perspective != 0u ? depth.y / away : depth.y * away); }
// How far away a view's thing is `f` intervals after the view's instant, of how far it is in the view. False: it changes its shape, or its lines
// of sight are parallel, and nobody has kept that.
bool goesAway(uint v, float code, float2 at, float raster, float f, out float times) {
    times = 1.0;
    if (code == 0.0) return true;
    const DrawMotion d = g.draws[v][drawOf(code)];
    if (changes(d) || g.head->perspective == 0u) return false;
    const float4 p = float4(at, raster, 1.0);
    times = max(1.0 + f * g.scale * (dot(d.to.dw, p) - dot(d.from.dw, p)), 0.05);
    return true;
}
float luminance(float4 ow, float3 s) { return max(lightLuminance(ow.xyz) + lightLuminance(s), 0.0); }

// What a line at a pixel has before it at one moment. `delta`: how far the line lies before each sample of the solid thing there, as the raster has
// depths, and `code` whose that is. `light`: the light that comes through the lit glass before it; `open`: how much shown things leave open. Of all
// that the pixel shows then, `hidden` is what the line hides.
struct Look { float4 delta; float code, light, open, hidden, all_; };
// The line's front is `away` then, and `own` at the view's instant.
Look lookPast(uint tile, uint2 pixel, uint v, float2 on, float t, float away, float own, bool layered, float2 sheet, uint of) {
    const ViewRef r = g.views[v];
    const int3 p = clamped(on);
    const float2 depth = rasterIn(v);
    Look to;
    float times;
#ifdef GIVEN
    const uint2 its = r.near0.Load(p);
    const float solid = its.y != 0u ? rasterAt(depth, 1.0 / asfloat(its.x)) : 0.0, code = its.y != 0u && its.y <= kCodedDraws ? drawCode(its.y - 1u, false) : 0.0;
    const bool told = its.y <= kCodedDraws;
    to.code = float(its.y);
#else
    const float2 its = r.near0.Load(p);
    const float solid = depthOf(its.x, g.p->range[v]), code = abs(its.y);  // below 0 where the samples differ
    const bool told = true;
    to.code = code;
#endif
    const bool knows = goesAway(v, code, on, solid, past(r, t), times) && told;
    // What nobody knows the way of is taken to go with the line or to stay as far away as it is: before neither, the line is seen.
    const float before = rasterAt(depth, max(knows ? away / times : min(away, own), 1e-6));
#ifdef GIVEN
    to.delta = float4(before - solid);
#else
    [ForceUnroll] for (uint s = 0; s < 4u; ++s) to.delta[s] = before - (v == 0u ? loadMS(g.depth0, p.xy, int(s)) : loadMS(g.depth1, p.xy, int(s)));
#endif
    float4 c;
    float3 d;
    pixelOf(r, p, false, c, d);
    apart(c, d);
    const float light = luminance(c, d);
    float through = 1.0;
    to.light = to.open = 1.0, to.hidden = to.all_ = light;
    if (layered) {
        [loop] for (uint w = 0; w < g.p->views; ++w) {
            if (w != of) continue;
            const ViewRef o = g.views[w];
            const int3 q = clamped(sheet);
            const float2 near = o.near1.Load(q);
            if (near.x <= 0.0) continue;
            float4 display = float4(0);
            if ((g.flags & DISPLAY_GLASS) != 0u) display = o.display.Load(q);
            const Layer layer = layerOf(o.glass.Load(q), display);
            to.all_ = luminance(layer.ow, layer.s) + layer.through * light;
            const float2 its = rasterIn(w);
            const float kept = depthOf(near.x * (1.0 - 1.0 / 1024.0), g.p->range[w]);
            const bool go = goesAway(w, near.y, sheet, kept, past(o, t), times);
            const float line = rasterAt(its, max(go ? away / times : min(away, own), 1e-6));
            if (kept > line) through = layer.through, to.hidden = layer.through * light;
            else to.hidden = to.all_;
        }
    }
    if ((g.flags & DISPLAY_GLASS) != 0u) to.open = through;
    else to.light = through;
#ifndef GIVEN
    if ((g.flags & CARDED) != 0u) {
        // What the cards before the line show and let through, and what those between it and the rest do.
        Cards* cards = cardsOf();
        const CardWord word = CardWord(cards->tiles[tile]);
        const uint2 xy = pixel - g.p->margin;
        if (word.word != 0u && all(pixel >= g.p->margin) && all(xy < cards->size)) {
            const float z = rasterAt(depth, max(own, 1e-6));
            const uint atLine = cardRank(cards, v, z), atRest = code != 0.0 ? cardRank(cards, v, solid) : cards->count;
            const uint2 line = CardPlaces::key(atLine, cardsBehind(cards, v, on, z), atLine);
            const uint2 rest = CardPlaces::key(atRest, code != 0.0 ? cardsBehind(cards, v, on, solid) : 0u, atRest);
            const CardPlaces places = CardPlaces(cards, xy, word);
            float4 front = float4(0, 0, 0, 1), between = float4(0, 0, 0, 1);
            CardBits bits = CardBits(cards, xy);
            while (front.w * between.w > 1.0 / 1024.0 && bits.more()) {
                const uint k = bits.next();
                if (k >= word.until()) break;
                if (places.under(k, rest)) continue;
                CardReader card = CardReader(cards, k);
                const float4 one = card.time(cards, xy, t, word.still());
                if (places.under(k, line)) between = float4(between.xyz + between.w * one.xyz, between.w * (1.0 - one.w));
                else front = float4(front.xyz + front.w * one.xyz, front.w * (1.0 - one.w));
            }
            const float among = lightLuminance(between.xyz);
            to.open *= front.w;
            to.hidden = front.w * (among + between.w * to.hidden);
            to.all_ = lightLuminance(front.xyz) + front.w * (among + between.w * to.all_);
        }
    }
#endif
    return to;
}
// How long each sample sees the line from one look to the next: where the same thing is there at both and the line goes through its surface between them, up
// to there or from there on.
float4 seenBetween(Look a, Look b) {
    if (a.code != b.code) return select(a.delta >= 0.0, 0.5, 0.0) + select(b.delta >= 0.0, 0.5, 0.0);
    const float4 front = max(max(a.delta, b.delta), 0.0), back = max(max(-a.delta, -b.delta), 0.0);
    return select(back <= 0.0, 1.0, front / max(front + back, 1e-20));
}

Sight sight(Piece i, Cover k, float2 x, float z) {
    const LineCamera camera = lineCamera(g.head, g.step);
    const uint2 xy = uint2(x) + g.p->margin;
    const uint tile = xy.y / kTile * g.p->tiles.x + xy.x / kTile, word = g.kinds[tile];
    // A thread is hidden as the thread is, not as the pixel that it is widened to; and it lies before its own middle by half of its width.
    const float2 at = x - across(i) * (k.off * (1.0 - k.thin)) + float(g.p->margin);
    const float half = max(lerp(i.z.z, i.z.w, k.s), 0.5) * (g.head->perspective != 0u ? z : 1.0) / camera.focal, front = z - half;
    const float2 during = i.more.z + i.more.w * (2.0 * k.during - 1.0);  // of the shutter
    const float middle = 0.5 * (during.x + during.y), all_ = max(during.y - during.x, 1e-5);
    const bool still = (word & 0xffffu) == 0u, one = onlyFirst(tile), layered = (g.p->flags & LAYERED) != 0u && (word & kSees) != 0u;
    // How far away what passes the pixel is: where on the piece that is changes as the piece goes along itself, and so does its distance.
    const float going = (i.more.y + (i.z.y - i.z.x) * k.slides) / max(2.0 * i.more.w, 1e-4);
    const bool rests = k.goes < 0.1 && abs(going) * all_ <= 1e-6 * z;
    uint cardLooks = 0u;
#ifndef GIVEN
    if ((g.flags & CARDED) != 0u) {
        const CardWord cards = CardWord(cardsOf()->tiles[tile]);
        if (cards.word != 0u && !cards.still()) cardLooks = still || one ? cards.moments() : (cards.moments() + 1u) / 2u;
    }
#endif
    float4 long = float4(0.0);
    float light = 0.0, open = 0.0, hidden = 0.0, shows = 0.0;
    [loop] for (uint v = 0; v < g.p->views; ++v) {
        const ViewRef r = g.views[v];
        if ((still || one) && v != 0u) break;
        float2 part = during;
        if (!still && !one) {
            part = v == 0u ? min(during, 0.5) : max(during, 0.5);
            if (part.y <= part.x && (during.y > during.x || (during.x < 0.5) != (v == 0u))) continue;
        }
        const float share = during.y > during.x ? (part.y - part.x) / (during.y - during.x) : 1.0;
        uint n = 1u;
        if (!still || cardLooks != 0u) n = clamp(uint(ceil(float(max(instants(v, tile), cardLooks)) * (part.y - part.x) * (one || still ? 1.0 : 2.0) - 0.01)), 1u, kMostLooks);
        Starts starts;
        if (!still && !one) starts = startsOf<GLASS>(v, tile, xy);
        const bool once = still && rests && cardLooks == 0u;
        Look last = (Look)0;
        for (uint j = 0; j <= n; ++j) {
            const float t = once ? middle : lerp(part.x, part.y, float(j) / float(n));
            float2 on = at, sheet = at;
            uint from = v, of = v;
            bool under = layered;
            if (one && !still) {
                const float f = past(r, t);
                on = at - f * motionAt<0>(r, at);
                on = at - f * motionAt<0>(r, on);
                if (layered) sheet = at - f * motionAt<1>(r, on);
            } else if (!still) {
                on = place<0, false>(v, tile, at, t, starts.own, starts.solid, starts.here, from).at;
                if (layered) {
                    const Hit hit = place<1, false>(v, tile, at, t, starts.ownGlass, starts.glassy, starts.hereGlass, of);
                    sheet = hit.at, under = hit.near != kNone;
                }
            }
            Look now = last;
            [loop] for (uint w = 0; w < g.p->views; ++w)
                if (w == from) now = lookPast(tile, xy, w, on, t, front + going * (t - middle), front + going * (g.views[w].time.x - middle), under, sheet, of);
            if (once) last = now;
            if (j != 0u || once) {
                const float so = once ? share : share / float(n);
                const float4 each = so * seenBetween(last, now);
                const float part = dot(each, float4(0.25));
                long += each;
                light += part * 0.5 * (last.light + now.light);
                open += part * 0.5 * (last.open + now.open);
                hidden += part * 0.5 * (last.hidden + now.hidden);
                shows += so * 0.5 * (last.all_ + now.all_);
            }
            if (once) break;
            last = now;
        }
    }
    const float seen = saturate(dot(long, float4(0.25))), most = max(max(long.x, long.y), max(long.z, long.w));
    if (seen <= 0.0) return { 0.0, 0.0, 1.0, 1.0, 1.0 };
    return { seen, saturate(seen / most), saturate(light / seen), saturate(open / seen), shows > 1e-6 ? clamp(hidden / (seen * shows), 0.0, 8.0) : 1.0 };
}
