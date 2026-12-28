// A TRIAL, NOT PART OF THE PACKAGE: it compiles against shaders/package and has drawn no frame. It reads the field as it was before held.py also kept
// what passes over a cell between two steps (16 bytes a cell and not 20), so its part between two steps is behind held.py's.
//
// The way between two pictures of one thing, at any share of it (raw.py has how it is found, held.py how it is kept). A few steps of the
// way are kept, and at each a grid of cells: where in two of three sources, the picture before, the picture after and the
// patches, the cell's paint lies, how much either counts, the colour that is to be there, and where the cell has gone by the
// next step. No picture between is kept, so the paint is the pictures' own at any size.
//
// A pixel asks its four cells. Where they agree their places are mixed, and the paint is read once. Where they don't, at an
// edge, each has another paint for the pixel: the one is taken whose paint is nearest the colour that is to be there, which
// goes smoothly from cell to cell, so the edge lies where it should and not at the side of a cell.
import palladion.shader;

struct Way : IPaint {
    struct Params {
        Tex2D before, after, patches;  // premultiplied
        Tex2D cells, tiles;            // bytes, read one by one: held.py's pack() says which is which
        Sampler s;
        float2 size;      // of the pictures, in their pixels
        float cell;       // a cell's side, in the same
        [Range(1, 63)] int last;    // the last step
        float place;      // on the way, counted in steps
        [Range(0, 1)] float turned; // how far the picture before has given way to the one after, where both show a place
    };
    static const uint reads = 0;
    static const int kTile = 8, kAcross = 32;  // cells along a tile's side, tiles in a row of `cells`

    struct Cell {
        float4 at;     // two places, from the pixel's own
        float2 much;   // how much each counts
        int2 source;   // 0 before, 1 after, 2 patches
        float4 colour;
        float2 goes;
    }
    static uint4 bytes(Tex2D t, int2 texel) { return uint4(t.Load(int3(texel, 0)) * 255.0 + 0.5); }
    static float2 places(uint4 b) {  // two numbers of 16 bits, 16ths of a pixel
        const int2 v = int2(b.xz | b.yw << 8);
        return float2(v - select(v > 32767, 65536, 0)) / 16.0;
    }
    static int2 cells(Params p) { return int2(ceil(p.size / (p.cell * float(kTile)))) * kTile; }
    // Which tile holds cell `c` of a step, or -1 where nothing moves and both pictures lie as they are.
    static int held(Params p, int2 c, int step) {
        const uint4 b = bytes(p.tiles, c / kTile + int2(0, step * (cells(p).y / kTile)));
        return int(b.x | b.y << 8 | b.z << 16) - 1;
    }
    static int2 texel(int tile, int2 c) { return int2(tile % kAcross, tile / kAcross) * int2(kTile * 4, kTile) + c % kTile * int2(4, 1); }
    static Cell cell(Params p, int2 c, int tile) {
        const int2 t = texel(tile, c);
        const uint4 last = bytes(p.cells, t + int2(3, 0));
        const uint more = last.x | last.y << 8, colour = last.z | last.w << 8;
        Cell o;
        o.at = float4(places(bytes(p.cells, t)), places(bytes(p.cells, t + int2(1, 0))));
        o.goes = places(bytes(p.cells, t + int2(2, 0)));
        o.much = float2(more & 15u, more >> 4 & 15u) / 15.0;
        o.source = int2(more >> 8 & 3u, more >> 10 & 3u);
        o.colour = float4(float3(colour >> 11, colour >> 5 & 63u, colour & 31u) / float3(31.0, 63.0, 31.0), float(more >> 12) / 15.0);
        return o;
    }

    struct Pixel {
        float2 place;  // in the pictures' pixels
        float2 right, down;
        bool fine;     // no wider than theirs
    }
    static float4 read(Tex2D t, Params p, Pixel at, float2 place, bool best) {
        uint2 size;
        t.GetDimensions(size.x, size.y);
        const float2 one = 1.0 / float2(size);
        if (!at.fine) return t.SampleGrad(p.s, place * one, at.right * one, at.down * one);
        if (!best) return t.SampleLevel(p.s, place * one, 0.0);
        // Catmull and Rom's spline over four by four pixels, as the engine reads a picture, in nine looks between pixels.
        const float2 m = floor(place - 0.5) + 0.5, f = place - m;
        const float2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f)), w1 = 1.0 + f * f * (-2.5 + 1.5 * f), w2 = f * (0.5 + f * (2.0 - 1.5 * f)), w3 = f * f * (-0.5 + 0.5 * f);
        const float2 w = w1 + w2, a = (m - 1.0) * one, b = (m + w2 / w) * one, c = (m + 2.0) * one;
        const float4 sum = (t.SampleLevel(p.s, float2(a.x, a.y), 0.0) * w0.x + t.SampleLevel(p.s, float2(b.x, a.y), 0.0) * w.x + t.SampleLevel(p.s, float2(c.x, a.y), 0.0) * w3.x) * w0.y
            + (t.SampleLevel(p.s, float2(a.x, b.y), 0.0) * w0.x + t.SampleLevel(p.s, float2(b.x, b.y), 0.0) * w.x + t.SampleLevel(p.s, float2(c.x, b.y), 0.0) * w3.x) * w.y
            + (t.SampleLevel(p.s, float2(a.x, c.y), 0.0) * w0.x + t.SampleLevel(p.s, float2(b.x, c.y), 0.0) * w.x + t.SampleLevel(p.s, float2(c.x, c.y), 0.0) * w3.x) * w3.y;
        const float alpha = saturate(sum.a);
        return float4(clamp(sum.rgb, 0.0, alpha), alpha);
    }
    static float4 source(Params p, Pixel at, int which, float2 from, bool best) {
        if (which == 0) return read(p.before, p, at, at.place + from, best);
        if (which == 1) return read(p.after, p, at, at.place + from, best);
        return read(p.patches, p, at, at.place + from, best);
    }
    static float4 paint(Params p, Pixel at, Cell c, bool best) {
        const float all = c.much.x + c.much.y;
        float4 sum = 0.0;
        if (c.much.x > 0.0) sum += c.much.x * source(p, at, c.source.x, c.at.xy, best);
        if (c.much.y > 0.0) sum += c.much.y * source(p, at, c.source.y, c.at.zw, best);
        return lerp(c.colour, sum / max(all, 1e-4), saturate(3.0 * all));  // what nobody shows has the colour alone
    }
    static float3 tone(float4 v) { return float3((v.r + v.g + v.b) / 3.0, 1.5 * (v.r - v.g), 1.5 * (v.g - v.b)); }

    // What one step says of a pixel; `off`, how far that is from the colour that is to be there.
    static float4 step(Params p, Pixel at, int step, out float off) {
        const int2 most = cells(p) - 1;
        const float2 q = at.place / p.cell - 0.5, low = floor(q), f = q - low;
        const int2 a = clamp(int2(low), int2(0), most), b = clamp(int2(low) + 1, int2(0), most);
        off = 0.0;
        Cell c[4];
        float w[4];
        [ForceUnroll] for (int i = 0; i < 4; ++i) {
            const int2 at_ = int2((i & 1) != 0 ? b.x : a.x, i > 1 ? b.y : a.y);
            const int tile = held(p, at_, step);
            if (tile < 0) {  // and so of all four: a tile is kept where one of the cells round it moves
                float4 still = 0.0;
                if (p.turned < 1.0) still += (1.0 - p.turned) * read(p.before, p, at, at.place, true);
                if (p.turned > 0.0) still += p.turned * read(p.after, p, at, at.place, true);
                return still;
            }
            c[i] = cell(p, at_, tile);
            w[i] = ((i & 1) != 0 ? f.x : 1.0 - f.x) * (i > 1 ? f.y : 1.0 - f.y);
        }
        Cell mean;
        mean.source = c[0].source;
        mean.goes = 0.0;
        mean.at = c[0].at * w[0] + c[1].at * w[1] + c[2].at * w[2] + c[3].at * w[3];
        mean.much = c[0].much * w[0] + c[1].much * w[1] + c[2].much * w[2] + c[3].much * w[3];
        mean.colour = c[0].colour * w[0] + c[1].colour * w[1] + c[2].colour * w[2] + c[3].colour * w[3];
        bool agree = true;
        [ForceUnroll] for (int i = 0; i < 4; ++i) {
            const float4 d = abs(c[i].at - mean.at);
            agree = agree && all(c[i].source == mean.source) && (c[i].much.x == 0.0 || max(d.x, d.y) < 0.75) && (c[i].much.y == 0.0 || max(d.z, d.w) < 0.75);
        }
        const float dark = dot(mean.colour.rgb, float3(1.0 / 3.0)) + 0.1;
        if (agree) {
            const float4 got = paint(p, at, mean, true);
            off = length(tone(got) - tone(mean.colour)) / dark;
            return got;
        }
        float4 looks[4];
        float far = 1e9;
        int one = 0;
        [ForceUnroll] for (int i = 0; i < 4; ++i) {
            looks[i] = paint(p, at, c[i], false);
            const float away = length(float4(tone(looks[i]) - tone(mean.colour), looks[i].a - mean.colour.a)) / dark;
            if (away - 0.05 * w[i] < far) {
                far = away - 0.05 * w[i];
                off = away;
                one = i;
            }
        }
        // Those that say the same as the nearest are mixed with it by their places, and those that look the same by their looks.
        Cell mine = c[one];
        float4 places = 0.0, others = 0.0;
        float2 much = 0.0;
        float same = 0.0, alike = 0.0;
        const float bright = dot(looks[one].rgb, float3(1.0 / 3.0)) + 0.1;
        [ForceUnroll] for (int i = 0; i < 4; ++i) {
            if (all(c[i].source == mine.source)) {
                const float x = c[i].much.x == 0.0 && mine.much.x == 0.0 ? 0.0 : length(c[i].at.xy - mine.at.xy);
                const float y = c[i].much.y == 0.0 && mine.much.y == 0.0 ? 0.0 : length(c[i].at.zw - mine.at.zw);
                const float m = max(w[i], i == one ? 1e-3 : 0.0) * saturate(1.0 - (max(x, y) - 1.5) / 2.5);
                places += m * c[i].at;
                much += m * c[i].much;
                same += m;
            } else {
                const float m = w[i] * saturate(1.0 - 6.0 * length(looks[i] - looks[one]) / bright);
                others += m * looks[i];
                alike += m;
            }
        }
        mine.at = places / same;
        mine.much = much / same;
        mine.colour = mean.colour;
        return (same * paint(p, at, mine, true) + others) / (same + alike);
    }
    static float2 goes(Params p, float2 place, int step) {
        const int2 c = clamp(int2(floor(place / p.cell)), int2(0), cells(p) - 1);
        const int tile = held(p, c, step);
        return tile < 0 ? float2(0.0) : places(bytes(p.cells, texel(tile, c) + int2(2, 0)));
    }

    static float4 eval(Params p, PaintPoint point, uint seed) {
        Pixel at;
        at.place = float2(point.box.x, 1.0 - point.box.y) * p.size;
        at.right = float2(point.boxX.x, -point.boxX.y) * p.size;
        at.down = float2(point.boxY.x, -point.boxY.y) * p.size;
        at.fine = max(dot(at.right, at.right), dot(at.down, at.down)) < 1.02;
        const float place = clamp(p.place, 0.0, float(p.last));
        const int j = min(int(place), p.last - 1);
        const float t = place - float(j);
        float off;
        if (t < 1e-3) return step(p, at, j, off);
        if (t > 0.999) return step(p, at, j + 1, off);
        // Between two steps what is here now came from `from`: what was near and goes slowly, or else what comes over it, which is
        // found from where it would have started.
        const float2 x = at.place;
        float2 from = x, over = x - goes(p, x, j);
        [ForceUnroll] for (int i = 0; i < 3; ++i) from = x - t * goes(p, from, j);
        [ForceUnroll] for (int i = 0; i < 3; ++i) over = x - t * goes(p, over, j);
        float2 g = goes(p, from, j);
        const float2 o = goes(p, over, j);
        const float missed = length(over + t * o - x);
        if (missed < 3.0 && missed < length(from + t * g - x) + 1.0 && length(o) > length(g) + 1.0) {
            from = over;
            g = o;
        }
        float offFrom, offTo;
        at.place = from;
        const float4 a = step(p, at, j, offFrom);
        at.place = from + g;
        const float4 b = step(p, at, j + 1, offTo);
        return lerp(a, b, t * exp(-6.0 * offTo) / (t * exp(-6.0 * offTo) + (1.0 - t) * exp(-6.0 * offFrom)));
    }
};
