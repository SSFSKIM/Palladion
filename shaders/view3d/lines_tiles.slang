// The lines of a frame whose shutter is looked up in few views, sorted into the picture's tiles (engine.lines.tiles, cpp's lines_tiles.cpp). Each
// straight piece is set up once for all of the shutter (csSet), and goes into the tiles of 16 pixels that it can touch in it: csCount counts them,
// csScan and csBases sum, csFill writes, and csOrder puts the nearest first. What lies behind all that is solid in a tile goes into none.
//
// A pixel wants a piece whose ends and joints go evenly from the opening to the close, and it to the side by a bend at the most. One that turns
// round, or that goes otherwise, is cut into two or four times of the shutter, in each of which it goes so.
import palladion.gpu.push;
#include "lines_piece.slang"
#include "lines_tiles.h.slang"
#include "palladion/light_colour.slang"
struct Push {
    LinesHead* head;
    LineQuick* quick;       // of each piece, then of the other times of those that are cut
    LineRoom* rooms;        // likewise
    uint* asked;            // [tile]
    LineLists* lists;
    uint* ends;             // [tile]
    uint* bases;            // [tile / 256]
    uint* entries;
    uint* sorted;
    SolidTile* solids;      // [tile]
    uint width, height;
    uint shown;
};
[[vk::push_constant]] ConstantBuffer<Push> g;
// Where a piece is at a time: an upright rectangle about it, and how near it is along that.
struct LineRoom {
    float2 at, u;       // its middle; its way
    float x0, x1, va;   // from there on along that, and to either side; of one that is nowhere x1 lies before x0
    uint whose;         // the piece and which of its times, as an entry has them
    float b, c, slides; // where its two ends are along it, and how far they go
    float wide;         // how far from the line a pixel may lie that it covers
    float4 near;        // one over the distance, the least and the most, at either end
};

float3 decoded(float3 c) { return select(c <= 0.04045, c / 12.92, pow((max(c, 0.04045) + 0.055) / 1.055, 2.4)); }
// Its light and opacity at a share of the way between its two rows.
float4 colorAt(Piece i, float share) {
    float4 c = lerp(i.ca, i.cb, share);
    if ((i.flags & LINE_ENCODED) != 0u) c.rgb = decoded(saturate(c.rgb));
    else if ((i.flags & LINE_ALPHA) != 0u) c.rgb = c.a > 0.0 ? lerp(i.ca.rgb * i.ca.a, i.cb.rgb * i.cb.a, share) / c.a : i.ca.rgb;
    c.rgb *= lerp(i.light.x, i.light.y, share);
    c *= i.tint;
    if (g.shown == 0u) c.rgb = toLight(c.rgb);
    return float4(min(c.rgb * c.a, 65024.0), c.a);
}
// On the parabola through three places.
float bent(float a, float b, float c, float t) { return a + t * (4.0 * b - 3.0 * a - c + 2.0 * t * (a + c - 2.0 * b)); }
float2 bent(float2 a, float2 b, float2 c, float t) { return a + t * (4.0 * b - 3.0 * a - c + 2.0 * t * (a + c - 2.0 * b)); }

// The line at a moment: its normal and how far that lies off, where the ends of the piece's own line are along it, and the piece's two ends.
struct Pose1 { float3 n; float2 ends; float2 b, c; };
float2 alongOf(float2 n) { return float2(n.y, -n.x); }
struct Ends { bool sharpB, sharpC; float arc0, arcm, arc1, len0, lenm, len1; };
Pose1 poseAt(float2 b, float2 c, float2 u, float arc, float len, Ends e) {
    Pose1 p;
    const float2 n = across(u);
    p.n = float3(n, dot(n, b)), p.b = b, p.c = c;
    const float start = dot(u, b) - arc;
    p.ends = float2(e.sharpB ? dot(u, b) : start, e.sharpC ? dot(u, c) : start + len);
    return p;
}
// How far a row's point is, at a time, from where the parabola through its three places in the picture has it: what comes near goes the faster there.
float2 nearerThan(LinesHead* h, uint point, float2 b0, float2 bm, float2 b1, float t) {
    const LinePoint p = linePoints(h)[point];
    const float3 a = v3(p.p0), m = v3(p.pm), c = v3(p.p1), at = a + t * (4.0 * m - 3.0 * a - c + 2.0 * t * (a + c - 2.0 * m));
    if (t == 0.0 || t == 1.0 || h->perspective == 0u || at.z < lineCamera(h, 0u).near) return float2(0.0);
    return pixelOf(h, at) - bent(b0, bm, b1, t);
}
// Seen from its other side.
Pose1 turned(Pose1 p) { return { -p.n, -p.ends.yx, p.b, p.c }; }
// A joint's plane, which stands `s` from its place at the time ta and `t` at tb: dot(xy, x) - z is when it passes x.
float3 passes(float3 j, float s, float t, float ta, float tb, out bool rises) {
    const float each = (t - s) / (tb - ta);
    const float d = abs(each) < 1e-4 ? 1e-4 : each;
    rises = d > 0.0;
    return float3(j.xy, j.z + s - d * ta) / d;
}
// Turned as `u` is from `from`.
float2 turnedAs(float2 v, float2 from, float2 u) { return v * dot(from, u) + across(v) * dot(across(from), u); }

// The record of the time from ta to tb, at whose ends the line stands as p and q say. `turns`: its joints turn with it.
void put(uint to, uint k, Piece i, Stand s, Ends e, Pose1 p, Pose1 q, float ta, float tb, float2 bends, bool turns, uint first, uint time) {
    LineQuick o = (LineQuick)0;
    LineRoom room = (LineRoom)0;
    LinesHead* h = g.head;
    const bool perspective = h->perspective != 0u;
    const float focal = lineCamera(h, 0u).focal, R = max(max(i.z.z, i.z.w), 0.5), over = 1.0 / (tb - ta);
    const float2 during = float2(max(i.during.x, ta), min(i.during.y, tb));
    room.x0 = 1.0, room.x1 = -1.0, room.whose = k | time << ENTRY_TIME;
    if (during.y <= during.x) {  // the first of its times still says where the others are
        o.first = first;
        g.quick[to] = o, g.rooms[to] = room;
        return;
    }
    // One that turns round by way of a point goes on as it began.
    const bool flips = dot(p.n.xy, q.n.xy) < 0.0;
    if (flips) q = turned(q);
    const float2 middleN = normalize(p.n.xy + q.n.xy);
    float3 n0 = p.n - (q.n - p.n) * (ta * over), n1 = n0 + (q.n - p.n) * over;
    // Of the same bend its straight way, from what it is in that time.
    const float bend = 0.5 * (bends.x + bends.y), side = 0.25 * (tb - ta) * (tb - ta) * max(abs(bends.x), abs(bends.y));
    n0.z += bend * ta * tb, n1.z += bend * (1.0 - ta) * (1.0 - tb);
    const float2 e0 = p.ends - (q.ends - p.ends) * (ta * over), e1 = e0 + (q.ends - p.ends) * over;
    o.opens = float4(n0, R + 0.75 + 0.25 * max(abs(bends.x), abs(bends.y))), o.shuts = float4(n1, i.z.z);
    o.ends = float4(e0.x, e1.x, e0.y - e0.x, e1.y - e1.x);
    uint f = perspective ? 0u : QUICK_PARALLEL;
    // Its joints' planes, which turn with it. Of one that hardly does they are the middle's, so that the two pieces of a joint have the same.
    float3 ja = i.ja.xyz, jb = i.jb.xyz;
    if (turns) ja.xy = turnedAs(ja.xy, s.um, alongOf(middleN)), jb.xy = turnedAs(jb.xy, s.um, alongOf(middleN)), ja.z += dot(ja.xy, s.Bm) - dot(i.ja.xy, s.Bm), jb.z += dot(jb.xy, s.Cm) - dot(i.jb.xy, s.Cm);
    bool untilA = true, fromB = true;
    float3 a = float3(0.0, 0.0, -2.0), b = float3(0.0, 0.0, 2.0);  // the pixel is the piece's where it lies past the first and before the second
    if (i.ja.z > -1e8) a = passes(ja, dot(ja.xy, p.b - s.Bm), dot(ja.xy, q.b - s.Bm), ta, tb, untilA);
    if (i.jb.z < 1e8) b = passes(jb, dot(jb.xy, p.c - s.Cm), dot(jb.xy, q.c - s.Cm), ta, tb, fromB);
    if (untilA) f |= QUICK_UNTIL_A;
    if (fromB) f |= QUICK_FROM_B;
    o.a = float4(a, perspective ? 1.0 / i.z.x : i.z.x), o.b = float4(b, perspective ? 1.0 / i.z.y : i.z.y);
    const float2 pb = 0.5 * (p.b + q.b), pc = 0.5 * (p.c + q.c), bc = pc - pb;
    const float long = max(length(bc), 1e-3);
    if (ta == 0.0 && tb == 1.0) o.on.xyz = float3(alongOf(i.lm.xy), i.lm.w) / max(i.ja.w, 1e-3);
    else o.on.xyz = float3(bc, dot(bc, pb)) / (long * long);
    // How much of its own length it goes along itself in the shutter: that part of it is beside a pixel later.
    const float slide = clamp(dot(bc, (q.b + q.c) - (p.b + p.c)) * 0.5 * over / (long * long), -65024.0, 65024.0);
    o.on.z += slide * 0.5 * (during.x + during.y - ta - tb);
    const Box box = square(middleN);
    o.box = float3(box.p, box.q, box.k), o.bend = packHalf2(bends.x, bends.y);
    o.more = float4(asfloat(packHalf2(s.goes.x, s.goes.y)), 1.0 / focal, i.z.w - i.z.z, asfloat(packHalf2(2.0 * i.more.w, slide))), o.during = during, o.first = first;
    o.part = packHalf2(i.light.z, i.light.w);
    const float4 ca = colorAt(i, i.light.z), cb = colorAt(i, i.light.w);
    o.color = uint4(packHalf2(ca.x, ca.y), packHalf2(ca.z, ca.w), packHalf2(cb.x, cb.y), packHalf2(cb.z, cb.w));
    const float4 other = abs(i.ca - i.cb);
    const bool dims = abs(i.light.x - i.light.y) > 0.01 * max(abs(i.light.x), abs(i.light.y));
    if (any(other.rgb > 0.004) && (i.flags & LINE_ENCODED) != 0u || any(other > 0.004) && dims) f |= QUICK_COLOR;
    if ((i.flags & LINE_COVERS) != 0u) f |= QUICK_HIDES;
    if (during.x > 0.0 || during.y < 1.0) f |= QUICK_COMES;

    // How fast it goes by, where it is: at its two ends.
    const float2 by = float2(dot(n1.xy - n0.xy, pb), dot(n1.xy - n0.xy, pc)) - (n1.z - n0.z);
    const float least = by.x * by.y > 0.0 ? min(abs(by.x), abs(by.y)) : 0.0, along = max(abs(e1.x - e0.x), abs(e1.y - e0.y));
    if (any(bends != 0.0)) f |= QUICK_BENDS;
    else if (least > 8.0) f |= QUICK_FAST;
    const float longest = max(max(e.len0, e.lenm), e.len1);
    const bool point = longest < 1.0;
    const uint cap = point ? 1u : i.flags >> LINE_CAP & 3u, cap1 = e.sharpB ? 1u : cap, cap2 = e.sharpC ? 1u : cap;
    f |= cap1 << QUICK_CAP | cap2 << QUICK_CAP2;
    // Whether it comes so near an end that it matters.
    const float beside_ = R + 2.0 + along;
    const bool nearB = longest < kEndless && min(min(e.arc0, e.arcm), e.arc1) < beside_;
    const bool nearC = longest < kEndless && min(min(e.len0 - e.arc0 - i.jb.w, e.lenm - e.arcm - i.ja.w), e.len1 - e.arc1 - i.more.x) < beside_;
    if (e.sharpB || e.sharpC || nearB || nearC) {
        f |= QUICK_ENDS;
        if (R > 0.7 && (cap1 == 1u || cap2 == 1u) && max(least, along) < 8.0) f |= QUICK_ROUND;
        if (point) f |= QUICK_POINT;
    }
    o.on.w = asfloat(f);
    // Where it is: about its ends at both ends of that time, those of its line where these are its own.
    const float hw = R + 0.75 + side;
    const float2 u = length(bc) < 1e-3 ? alongOf(middleN) : bc / long, n = across(u);
    float2 lo = float2(1e9), hi = float2(-1e9);
    float aslant = 0.0;  // how far from that way the line turns: the corners of its ends stand out by so much more
    const float2 at = 0.5 * (pb + pc);
    [ForceUnroll] for (uint c = 0u; c < 2u; ++c) {
        Pose1 o_ = p;
        if (c == 1u) o_ = q;
        if (c == 1u && flips) o_ = turned(o_);
        float2 bs = o_.b, cs = o_.c;
        const float2 its = alongOf(o_.n.xy), own = o_.ends;
        aslant = max(aslant, abs(dot(its, n)));
        [ForceUnroll] for (uint m = 0u; m < 2u; ++m) {
            const float2 x = float2(dot(u, bs - at), dot(n, bs - at)), y = float2(dot(u, cs - at), dot(n, cs - at));
            lo = min(lo, min(x, y)), hi = max(hi, max(x, y));
            if (s.cutB) bs = o_.b - its * s.caps.x;
            else if ((i.flags & JOINED_FIRST) == 0u) bs = o_.b + its * (own.x - dot(its, o_.b));
            if (s.cutC) cs = o_.c + its * s.caps.y;
            else if ((i.flags & JOINED_LAST) == 0u) cs = o_.c + its * (own.y - dot(its, o_.c));
        }
    }
    const float middle = 0.5 * (lo.y + hi.y), out_ = hw * (1.0 + aslant);
    room.at = at + n * middle, room.u = u, room.x0 = lo.x - out_, room.x1 = hi.x + out_, room.va = 0.5 * (hi.y - lo.y) + out_;
    room.wide = 1.4143 * (R + 0.5);  // beside it and past its end
    room.b = dot(u, pb - at), room.c = dot(u, pc - at), room.slides = 0.5 * (hi.x - lo.x - long);
    const float2 turn = 0.5 * abs(s.goes) * i.z.xy, far = i.z.xy + turn, close = max(i.z.xy - turn, 1e-3 * i.z.xy);
    // Its front lies before its middle by half of its width.
    const float2 front = max(perspective ? close * (1.0 - min(R / focal, 0.9)) : close - R / focal, 1e-6);
    room.near = float4(1.0 / far.x, 1.0 / front.x, 1.0 / far.y, 1.0 / front.y);
    if (!perspective) room.near = float4(min(room.near.x, room.near.z), max(room.near.y, room.near.w), min(room.near.x, room.near.z), max(room.near.y, room.near.w));
    g.quick[to] = o, g.rooms[to] = room;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csSet(uint3 id : SV_DispatchThreadID) {
    const uint k = id.y * 32768u * 64u + id.x;
    LinesHead* h = g.head;
    if (k >= h->points) return;
    Piece i;
    Stand s;
    if (!pieceOf(h, 0u, g.shown, k, i, s)) {
        g.rooms[k].x0 = 1.0, g.rooms[k].x1 = -1.0;
        return;
    }
    Ends e;
    // In the middle the line is as much shorter than half-way between as this piece of it is; one without ends has none then either.
    const float shorter = max(i.ends.x, i.ends.y) >= kEndless ? 1.0 : clamp(i.ja.w / max(0.5 * (i.jb.w + i.more.x), 1e-3), 0.0, 4.0);
    e.arc0 = i.ends.z, e.arc1 = i.ends.w, e.arcm = 0.5 * (i.ends.z + i.ends.w) * shorter;
    e.len0 = i.ends.x, e.len1 = i.ends.y, e.lenm = 0.5 * (i.ends.x + i.ends.y) * shorter;
    // Where a line turns sharply it is round, as a thread is: its pieces end there, unless the line itself does before. The sharper for a thin one, whose corner
    // nobody sees.
    const float corner = 1.0 - 0.3 / max(max(i.z.z, i.z.w), 1.0);
    const float2 begun = i.ends.zw, goesOn = float2(i.ends.x - i.ends.z - i.jb.w, i.ends.y - i.ends.w - i.more.x);
    e.sharpB = (i.flags & JOINED_FIRST) != 0u && !s.cutB && dot(i.ja.xy, s.um) < corner && all(begun >= 0.0);
    e.sharpC = (i.flags & JOINED_LAST) != 0u && !s.cutC && dot(i.jb.xy, s.um) < corner && all(goesOn >= 0.0);
    // How far from half-way between the ends of the shutter it is in the middle: across, its joints, and its ends.
    const float2 nb = float2(dot(i.l0.xy, s.Bm) - i.l0.z, dot(i.l1.xy, s.Bm) - i.l1.z), nc = float2(dot(i.l0.xy, s.Cm) - i.l0.z, dot(i.l1.xy, s.Cm) - i.l1.z);
    const float most = max(abs(nb.y - nb.x), abs(nc.y - nc.x)), turns = min(dot(i.l0.xy, i.lm.xy), dot(i.l1.xy, i.lm.xy));
    float2 bends = -2.0 * float2(nb.x + nb.y, nc.x + nc.y);
    if (max(abs(bends.x), abs(bends.y)) < max(0.25, 0.04 * most)) bends = float2(0.0);
    float off = max(0.05 * max(abs(bends.x), abs(bends.y)), 0.5 * max(i.ja.z > -1e8 ? abs(i.way.x + i.way.y) : 0.0, i.jb.z < 1e8 ? abs(i.way.z + i.way.w) : 0.0));
    if (max(e.len0, e.len1) < kEndless) {  // the ends' own way
        const float reach = max(i.z.z, i.z.w) + 3.0 + most;
        if (min(e.arc0, e.arc1) < reach || min(e.len0 - e.arc0 - i.jb.w, e.len1 - e.arc1 - i.more.x) < reach) off = max(off, max(abs(e.arcm - 0.5 * (e.arc0 + e.arc1)), abs(e.lenm - 0.5 * (e.len0 + e.len1))));
    }
    // And one that comes and goes back along itself, whose ends are its line's.
    const float2 back = float2(dot(s.um, s.Bm - 0.5 * (s.sB0 + s.sB1)), dot(s.um, s.Cm - 0.5 * (s.sC0 + s.sC1)));
    if ((i.flags & JOINED_FIRST) == 0u && !s.cutB) off = max(off, abs(back.x));
    if ((i.flags & JOINED_LAST) == 0u && !s.cutC) off = max(off, abs(back.y));
    const bool round = turns < 0.9 || off > 2.0;
    const uint wants = round ? 4u : off > 0.5 ? 2u : 1u;
    float2 cuts[4];
    uint times = timesThere(h, s, cuts), first = 0u;
    if (max(times, wants) > 1u) {
        // The longest in two, till there are enough, and where a quarter begins: what covers a pixel within one is laid once.
        [loop] for (; times < wants; ++times) {
            uint which = ~0u;
            float longest = 0.0, at = 0.0;
            [ForceUnroll] for (uint j = 0u; j < 4u; ++j) {
                const float x = cuts[j].x, y = cuts[j].y, middle = 0.25 * floor(2.0 * (x + y) + 0.5);
                if (j < times && y - x > longest && middle > x + 0.01 && middle < y - 0.01) which = j, longest = y - x, at = middle;
            }
            if (which == ~0u) break;
            cuts[times] = float2(at, cuts[which].y), cuts[which].y = at;
        }
        InterlockedAdd(g.lists->times, times - 1u, first);
        if (first + times - 1u > g.lists->timesRoom) {  // the frame is drawn again, with room for them
            [loop] for (uint j = first; j < min(first + times - 1u, g.lists->timesRoom); ++j) g.rooms[h->points + j].x0 = 1.0, g.rooms[h->points + j].x1 = -1.0;
            times = 1u, first = 0u;
        } else first += h->points;
    }
    if (times == 1u) {
        put(k, k, i, s, e, poseAt(s.sB0, s.sC0, s.u0, e.arc0, e.len0, e), poseAt(s.sB1, s.sC1, s.u1, e.arc1, e.len1, e), 0.0, 1.0, bends, false, 0u, 0u);
        return;
    }
    const float longest = max(e.len0, e.len1);
    for (uint j = 0u; j < times; ++j) {
        Pose1 at[2];
        [ForceUnroll] for (uint m = 0u; m < 2u; ++m) {
            const float t = cuts[j][m];
            float2 b = bent(s.sB0, s.Bm, s.sB1, t), c = bent(s.sC0, s.Cm, s.sC1, t);
            if (s.own.x) b += nearerThan(h, s.b, s.B0, s.Bm, s.B1, t);
            if (s.own.y) c += nearerThan(h, s.c, s.C0, s.Cm, s.C1, t);
            // Of its line as much lies before it and after it as this piece of it is long then, against what it is half-way between.
            const float as_ = longest >= kEndless ? 1.0 : clamp(length(c - b) / max(lerp(i.jb.w, i.more.x, t), 1e-3), 0.0, 4.0);
            at[m] = poseAt(b, c, t == 0.0 ? s.u0 : t == 1.0 ? s.u1 : way(b, c, s.um), lerp(e.arc0, e.arc1, t) * as_, lerp(e.len0, e.len1, t) * as_, e);
        }
        put(j == 0u ? k : first + j - 1u, k, i, s, e, at[0], at[1], cuts[j].x, cuts[j].y, round ? float2(0.0) : bends, round, first, j);
    }
}

// Which tiles the pieces touch: first how many do (csCount), and then they write themselves into each (csFill), which answers for the same ones. One
// piece may touch two tiles and the next a hundred, so a group shares out what all of its pieces do: first the rows of tiles, one to a lane, and then
// those rows' tiles.
groupshared LineRoom room[64];
groupshared uint upTo[64], tilesTo[64];                // of the rooms' rows and of the rows' tiles: how many till the end of each
groupshared uint rowRoom[64], rowY[64], rowX[64];
// The first of the 64 that ends past `i`.
uint after(uint i, bool rows) {
    uint at = 0u;
    [ForceUnroll] for (uint half = 32u; half != 0u; half /= 2u) at += (rows ? upTo[at + half - 1u] : tilesTo[at + half - 1u]) <= i ? half : 0u;
    return at;
}
void sum64(uint lane, bool rows) {
    GroupMemoryBarrierWithGroupSync();
    [ForceUnroll] for (uint reach = 1u; reach < 64u; reach *= 2u) {
        const uint before = lane >= reach ? rows ? upTo[lane - reach] : tilesTo[lane - reach] : 0u;
        GroupMemoryBarrierWithGroupSync();
        if (rows) upTo[lane] += before;
        else tilesTo[lane] += before;
        GroupMemoryBarrierWithGroupSync();
    }
}
int2 rowsOf(LineRoom r, int2 all) {
    if (r.x1 < r.x0) return int2(0, -1);
    const float2 n = across(r.u);
    const float mid = r.at.y + r.u.y * (0.5 * (r.x0 + r.x1)), half = abs(r.u.y) * (0.5 * (r.x1 - r.x0)) + abs(n.y) * r.va;
    return int2(max(int(floor(max((mid - half) / float(kSide), -1.0))), 0), min(int(floor(min((mid + half) / float(kSide), float(all.y)))), all.y - 1));
}
// Between the lines that bound it, from the row's top to its bottom.
int2 columnsOf(LineRoom r, int y, int2 all) {
    const float2 n = across(r.u), rows = float2(y, y + 1) * float(kSide) - r.at.y, sn = n.y * rows, su = r.u.y * rows;
    const float mid = r.u.x * (0.5 * (r.x0 + r.x1)), half = abs(r.u.x) * (0.5 * (r.x1 - r.x0)) + abs(n.x) * r.va;
    float a = mid - half, b = mid + half;
    if (abs(n.x) > 1e-3) {
        const float2 e = float2(-r.va - max(sn.x, sn.y), r.va - min(sn.x, sn.y)) / n.x;
        a = max(a, min(e.x, e.y)), b = min(b, max(e.x, e.y));
    }
    if (abs(r.u.x) > 1e-3) {
        const float2 e = float2(r.x0 - max(su.x, su.y), r.x1 - min(su.x, su.y)) / r.u.x;
        a = max(a, min(e.x, e.y)), b = min(b, max(e.x, e.y));
    }
    return int2(max(int(floor(max((a + r.at.x) / float(kSide), -1.0))), 0), min(int(floor(min((b + r.at.x) / float(kSide), float(all.x)))), all.x - 1));
}
void intoTile<let FILL : bool>(LineRoom r, uint2 at_, uint across_) {
    const float2 n = across(r.u), corner = float2(at_) * float(kSide), p = corner + float2(4.0, 2.0) - r.at;
    const float2 en = float2(3.5 * abs(n.x) + 1.5 * abs(n.y) + r.va, 3.5 * abs(r.u.x) + 1.5 * abs(r.u.y));
    const float4 ys = 4.0 * float4(0, 1, 2, 3), d = dot(n, p) + n.y * ys, s = dot(r.u, p) + r.u.y * ys, d2 = d + 8.0 * n.x, s2 = s + 8.0 * r.u.x;
    const bool4 on = abs(d) <= en.x && s >= r.x0 - en.y && s <= r.x1 + en.y, on2 = abs(d2) <= en.x && s2 >= r.x0 - en.y && s2 <= r.x1 + en.y;
    const uint4 of = select(on, uint4(1, 2, 4, 8), uint4(0)) + select(on2, uint4(16, 32, 64, 128), uint4(0));
    const uint those = of.x + of.y + of.z + of.w;
    if (those == 0u) return;
    const uint tile = at_.y * across_ + at_.x;
    // How near it is there, at the least and at the most, against what is solid there.
    const SolidTile solid = g.solids[tile];
    const float wide = 8.0 * (abs(r.u.x) + abs(r.u.y)) + r.slides;
    const float2 share = saturate((dot(r.u, corner + 8.0 - r.at) + float2(-wide, wide) - r.b) / max(r.c - r.b, 1e-3));
    const float2 low = lerp(r.near.xx, r.near.zz, share), high = lerp(r.near.yy, r.near.ww, share);
    // The line itself may lie beside the tile, where a floor in it goes on.
    if (max(high.x, high.y) * 1.0001 < solid.least * max(1.0 - solid.lean * r.wide, 0.5)) return;
    uint place;
    InterlockedAdd(g.ends[tile], 1u, place);
    if (!FILL) return;
    const bool hidden = min(low.x, low.y) < solid.most * (1.0001 + solid.lean * r.wide);
    const uint ask = (hidden ? ASKS_SOLID : 0u) | (solid.veiled != 0u ? ASKS_VEIL : 0u);
    if ((g.asked[tile] & ask) != ask) InterlockedOr(g.asked[tile], ask);
    place += g.bases[tile / 256u];
    if (place < g.lists->entriesRoom) g.entries[place] = r.whose | (hidden ? ENTRY_HIDDEN : 0u) | those << ENTRY_BLOCKS;
}
void intoTiles<let FILL : bool>(uint group, uint lane) {
    const uint i = 64u * group + lane, points = g.head->points;
    const int2 all = int2(tilesOf(uint2(g.width, g.height)));
    LineRoom own = (LineRoom)0;
    own.x0 = 1.0, own.x1 = -1.0;
    if (i < points + min(g.lists->times, g.lists->timesRoom)) own = g.rooms[i];
    const int2 its = rowsOf(own, all);
    room[lane] = own, upTo[lane] = uint(max(its.y - its.x + 1, 0));
    sum64(lane, true);
    const uint rows = upTo[63];
    [loop] for (uint batch = 0u; batch < rows; batch += 64u) {
        const uint j = batch + lane;
        uint tiles = 0u;
        if (j < rows) {
            const uint of = after(j, true);
            const LineRoom r = room[of];
            const int y = rowsOf(r, all).x + int(j - (of != 0u ? upTo[of - 1u] : 0u));
            const int2 x = columnsOf(r, y, all);
            rowRoom[lane] = of, rowY[lane] = uint(y), rowX[lane] = uint(x.x), tiles = uint(max(x.y - x.x + 1, 0));
        }
        tilesTo[lane] = tiles;
        sum64(lane, false);
        const uint count = tilesTo[63];
        [loop] for (uint t = lane; t < count; t += 64u) {
            const uint row = after(t, false);
            intoTile<FILL>(room[rowRoom[row]], uint2(rowX[row] + t - (row != 0u ? tilesTo[row - 1u] : 0u), rowY[row]), uint(all.x));
        }
        GroupMemoryBarrierWithGroupSync();
    }
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csCount(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) { intoTiles<false>(gid.y * 32768u + gid.x, lane); }
[shader("compute")]
[numthreads(64, 1, 1)]
void csFill(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) { intoTiles<true>(gid.y * 32768u + gid.x, lane); }

// Each block of 256 tiles: what of the block lies before each; and then what lies before each block. csFill leaves for each tile where its own end.
groupshared uint sums[256], tooMany;
static const uint kMostOfBlock = (1u << 24u) - 1u;  // so that all blocks' sum is a word; of more no frame is made
void sumUp(uint lane) {
    uint own = sums[lane];
    [ForceUnroll] for (uint reach = 1u; reach < 256u; reach *= 2u) {
        const uint before = lane >= reach ? sums[lane - reach] : 0u;
        GroupMemoryBarrierWithGroupSync();
        own += before;
        sums[lane] = own;
        GroupMemoryBarrierWithGroupSync();
    }
}
[shader("compute")]
[numthreads(256, 1, 1)]
void csScan(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint2 all = tilesOf(uint2(g.width, g.height));
    const uint tiles = all.x * all.y, i = 256u * gid.x + lane;
    sums[lane] = i < tiles ? g.ends[i] : 0u;
    GroupMemoryBarrierWithGroupSync();
    sumUp(lane);
    if (i < tiles) g.ends[i] = lane != 0u ? sums[lane - 1u] : 0u;
    if (lane == 255u) g.bases[gid.x] = sums[255];
}
[shader("compute")]
[numthreads(256, 1, 1)]
void csBases(uint lane : SV_GroupIndex) {
    const uint2 all = tilesOf(uint2(g.width, g.height));
    const uint blocks = (all.x * all.y + 255u) / 256u;
    if (lane == 0u) tooMany = 0u;
    GroupMemoryBarrierWithGroupSync();
    const uint own = lane < blocks ? g.bases[lane] : 0u;
    if (own > kMostOfBlock) InterlockedOr(tooMany, 1u);
    sums[lane] = min(own, kMostOfBlock);
    GroupMemoryBarrierWithGroupSync();
    sumUp(lane);
    if (lane < blocks) g.bases[lane] = lane != 0u ? sums[lane - 1u] : 0u;
    if (lane == 255u) g.lists->entries = tooMany != 0u ? ~0u : sums[255];
}
// The nearest first: what is laid last. Each entry counts how many come before it, for the lists are short.
uint rankOf(uint entry) { return (entry & ENTRY_PIECE) << 2u | entry >> ENTRY_TIME & 3u; }
// A long list by five bits of that after the other, each lane a part of it: how many of each number come before a lane's own.
groupshared uint those[32u * 64u];
void inTurns(uint2 list, uint lane) {
    const uint n = list.y - list.x, each = (n + 63u) / 64u, from = min(lane * each, n), to = min(from + each, n);
    [loop] for (uint turn = 0u; turn < 5u; ++turn) {
        uint* of = turn % 2u == 0u ? g.entries : g.sorted;
        uint* into = turn % 2u == 0u ? g.sorted : g.entries;
        [ForceUnroll] for (uint c = 0u; c < 32u; ++c) those[c * 64u + lane] = 0u;
        GroupMemoryBarrierWithGroupSync();
        [loop] for (uint i = from; i < to; ++i) those[(~(rankOf(of[list.x + i]) >> 5u * turn) & 31u) * 64u + lane] += 1u;
        GroupMemoryBarrierWithGroupSync();
        // Over the lanes, number by number; then over the numbers.
        [ForceUnroll] for (uint reach = 1u; reach < 2048u; reach *= 2u) {
            uint had[32];
            [ForceUnroll] for (uint c = 0u; c < 32u; ++c) {
                const uint at = c * 64u + lane;
                had[c] = at >= reach ? those[at - reach] : 0u;
            }
            GroupMemoryBarrierWithGroupSync();
            [ForceUnroll] for (uint c = 0u; c < 32u; ++c) those[c * 64u + lane] += had[c];
            GroupMemoryBarrierWithGroupSync();
        }
        uint next[32];
        [ForceUnroll] for (uint c = 0u; c < 32u; ++c) {
            const uint at = c * 64u + lane;
            next[c] = at != 0u ? those[at - 1u] : 0u;
        }
        GroupMemoryBarrierWithGroupSync();
        [loop] for (uint i = from; i < to; ++i) {
            const uint own = of[list.x + i];
            into[list.x + next[~(rankOf(own) >> 5u * turn) & 31u]++] = own;
        }
        AllMemoryBarrierWithGroupSync();
    }
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csOrder(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint2 all = tilesOf(uint2(g.width, g.height));
    const uint tile = gid.y * all.x + gid.x;
    if (gid.x >= all.x || gid.y >= all.y) return;
    const uint2 list = listOf(g.ends, g.bases, g.lists->entriesRoom, tile);
    if (list.y - list.x > 256u) {
        inTurns(list, lane);
        return;
    }
    [loop] for (uint i = list.x + lane; i < list.y; i += 64u) {
        const uint own = g.entries[i], key = rankOf(own);
        uint before = 0u;
        [loop] for (uint j = list.x; j < list.y; ++j) before += rankOf(g.entries[j]) > key ? 1u : 0u;
        g.sorted[list.x + before] = own;
    }
}
