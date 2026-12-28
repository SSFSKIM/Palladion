// Where the points of a view's lines are (engine.lines, lines.h.slang), at each step of the shutter. A step stands for its
// part of the shutter, and a line goes straight on between two steps' middles. One step may stand for all of it (`given`).
//
// linesHead copies what the processor says. linesPoints works out each point's three places. linesScan, on points, on blocks
// of 256 and on blocks of those, sums how far along its line each is and finds the line's ends; linesFinish puts the three
// together. linesSlide: a line that runs along itself shows at one place of the picture one stretch of itself after another,
// so each point looks where its line stands on the point's cross-section at the opening and at the close (linesAlong finds how far along).
//
// linesLying and linesOver: how near each piece counts as, where it lies on an earlier line. linesCount, linesTotal and
// linesPlace, twice: the pieces in the order that they are drawn in, what is farther first.
import palladion.gpu.push;
#include "../tier1/half16.slang"
#include "lines.h.slang"
struct Sum { uint arc[2], first, last; };  // `first`: one more than the last point so far that begins a line; `last`: the next that ends one
struct Push {
    LinesHead* head;  // of the product
    LineDraw* draws;  // of this recording, with addresses
    uint* from;       // linesHead's
    Sum* sums;        // of blocks, and then of blocks of blocks
    uint base, end;   // of groups
    uint level, words;
};
// A piece in the picture, and which line it is of; LINE_NONE where there is none.
struct Lying { float a[2], b[2]; float za, zb, half; uint line; };
struct SortPush {
    LinesHead* head;
    uint2* from;      // a key and a point of its step
    uint2* to;
    uint* counts;     // of each step, of each digit, of each block of keys; and the sums of blocks of those
    [MayBeNull] Lying* lying;     // of each step; and then twice how near they count as; null where no line lies on another
    uint base, end;
    uint level;       // linesTotal's; and how often linesOver has looked
    uint round;
};
[[vk::push_constant]] ConstantBuffer<Push> gPush;
[[vk::push_constant]] ConstantBuffer<SortPush> gSort;
static const uint kFold = 32768;  // workgroups along x
static const uint kBlock = 256;
bool finite(float x) { return (asuint(x) & 0x7F800000u) != 0x7F800000u; }

[shader("compute")]
[numthreads(64, 1, 1)]
void linesHead(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint group = gPush.base + gid.y * kFold + gid.x, i = 64u * group + lane;
    if (group < gPush.end && i < gPush.words) ((uint*)gPush.head)[i] = gPush.from[i];
}

// ---- one point
uint drawOf(uint point) {
    uint d = 0;
    for (uint n = gPush.head->draws; n > 1;) {
        const uint half = n / 2;
        if (gPush.draws[d + half].first <= point) d += half, n -= half;
        else n = half;
    }
    return d;
}
struct Made { float4 color; float width; };
float3 decoded(float3 c) { return select(c <= 0.04045, c / 12.92, pow((max(c, 0.04045) + 0.055) / 1.055, 2.4)); }
float3 encodedOf(float3 c) { return select(c <= 0.0031308, c * 12.92, 1.055 * pow(max(c, 0.0031308), 1.0 / 2.4) - 0.055); }
struct Drawn {
    LinesHead* head;
    LineDraw* d;
    uint index;
    bool made(uint field) { return (d->madeFields & (1u << field)) != 0u; }
    // All columns a maker writes have the same step count, including held answers reused across steps.
    uint madeRow(uint row, uint step) { return d->stride[LINE_PLACE] == 0u ? row : row + step * d->rows; }
    // Whether row `row` of its copy is there at a step, wherever that may be.
    bool stands(uint copy, uint row, uint step) {
        if (d->at[LINE_SHOWN] != LINE_NONE) {
            float* shown = made(LINE_SHOWN) ? d->made : d->places;
            const float s = shown[d->at[LINE_SHOWN] + step * d->stride[LINE_SHOWN] + row];
            if (!finite(s) || s == 0.0) return false;
        }
        return d->matrices == nullptr || d->which[step * d->whichStride + copy] == d->child;
    }
    // Where the camera sees it; false where that is nowhere.
    bool placed(uint copy, uint row, uint step, out float3 p) {
        float* at = (d->made != nullptr ? d->made : d->places) + d->at[LINE_PLACE] + step * d->stride[LINE_PLACE] + 3u * row;
        p = float3(at[0], at[1], at[2]);
        bool there = finite(p.x) && finite(p.y) && finite(p.z);
        if (d->matrices != nullptr) {
            float* m = d->matrices + step * d->matrixStride + 12u * copy;
            p = mapped(lineSteps(head)[index * head->given + step].below, p);
            p = float3(dot(float3(m[0], m[1], m[2]), p) + m[3], dot(float3(m[4], m[5], m[6]), p) + m[7], dot(float3(m[8], m[9], m[10]), p) + m[11]);
            there = there && finite(p.x) && finite(p.y) && finite(p.z);
        }
        p = mapped(lineSteps(head)[index * head->given + step].space, p);
        p.xy *= lineCameras(head)[step].focal;
        return there;
    }
    // Where one picture has the whole shutter and rows come and go, a row is there at some of its steps: `there` says at which, and `at` where it would be
    // between and past them, straight on through the two that are next.
    bool parts() { return (d->flags & LINE_COMES) != 0u; }
    uint2 about(uint copy, uint row, float x) {  // LINE_NONE: never; of one that is there at one step both are that
        uint2 before = uint2(LINE_NONE), after = uint2(LINE_NONE);
        float3 p;
        for (uint k = 0; k < head->given; ++k) {
            if (!stands(copy, row, k) || !placed(copy, row, k, p)) continue;
            if (float(k) <= x) before = uint2(k, before.x);
            else if (after.x == LINE_NONE) after = uint2(k, LINE_NONE);
            else if (after.y == LINE_NONE) after.y = k;
        }
        if (before.x != LINE_NONE && after.x != LINE_NONE) return uint2(before.x, after.x);
        if (before.x != LINE_NONE) return uint2(before.y != LINE_NONE ? before.y : before.x, before.x);
        return uint2(after.x, after.y != LINE_NONE ? after.y : after.x);
    }
    bool seen(uint copy, uint row, uint step, out float3 p) {
        const bool is = placed(copy, row, step, p);
        return is && stands(copy, row, step);
    }
    uint there(uint copy, uint row) {  // lines.h.slang's LinePoint: of the time that the line is seen for
        if (!parts()) return LINE_ALWAYS;
        uint is = 0u;
        float3 p;
        for (uint k = 0; k < head->given; ++k) {
            const float2 when = seenFor(float2(k, k + 1u) / float(head->given), d->blur);
            if (when.y > when.x && stands(copy, row, k) && placed(copy, row, k, p)) is |= 1u << bitOf(head, k);
        }
        return is;
    }
    // At a time of the shutter, 0 to 1: straight on through the two steps next to it.
    bool at(uint copy, uint row, float time, out float3 p) {
        const uint steps = head->given;
        if (steps == 1u) return seen(copy, row, 0u, p);
        const float x = time * float(steps) - 0.5;
        float3 q;
        bool is = true;
        if (!parts()) {
            const uint k = uint(clamp(floor(x), 0.0, float(steps - 2u)));
            const bool a = seen(copy, row, k, p), b = seen(copy, row, k + 1u, q);
            is = x - float(k) < 0.5 ? a : b;
            if (a && b) p += (q - p) * (x - float(k));
            if (a == b) return is;
        }
        const uint2 two = about(copy, row, x);  // where it comes or goes it is on its way
        p = float3(0.0);
        if (two.x == LINE_NONE) return false;
        placed(copy, row, two.x, p), placed(copy, row, two.y, q);
        if (two.y != two.x) p += (q - p) * ((x - float(two.x)) / float(two.y - two.x));
        return is;
    }
    float look(uint of, uint row, float none) { return d->at[of] != LINE_NONE ? d->looks[d->at[of] + row] : none; }
    // What a shader says of a row at a step: its width, and its colour and cover. One picture of the whole shutter shows their means over the steps at
    // which the row is there, the colour's of the light that comes of it.
    Made madeAt(uint row, uint step) {
        Made m = { float4(0.0), 0.0 };
        if (made(LINE_WIDTH)) m.width = d->made[d->at[LINE_WIDTH] + madeRow(row, step)];
        if (made(LINE_COLOR)) {
            const uint wide = (d->flags & LINE_ALPHA) != 0u ? 4u : 3u;
            float* c = d->made + d->at[LINE_COLOR] + wide * madeRow(row, step);
            m.color = float4(c[0], c[1], c[2], wide == 4u ? c[3] : 1.0);
        }
        return m;
    }
    Made madeOf(uint copy, uint row, uint step) {
        if (head->steps != 1u || head->given == 1u || d->stride[LINE_PLACE] == 0u) return madeAt(row, step);
        const bool encoded = (d->flags & LINE_ENCODED) != 0u;
        Made sum = { float4(0.0), 0.0 };
        float n = 0.0;
        float3 p;
        for (uint k = 0; k < head->given; ++k) {
            const float2 when = seenFor(float2(k, k + 1u) / float(head->given), d->blur);
            if (when.y <= when.x || !seen(copy, row, k, p)) continue;
            const Made m = madeAt(row, k);
            const float cover = saturate(m.color.a), part = when.y - when.x;
            sum.color += part * float4(cover * (encoded ? decoded(saturate(m.color.rgb)) : m.color.rgb), cover), sum.width += part * m.width, n += part;
        }
        if (n <= 0.0) return madeAt(row, step);
        const float3 light = sum.color.rgb / max(sum.color.a, 1e-20);
        return { float4(encoded ? encodedOf(light) : light, sum.color.a / n), sum.width / n };
    }
    // Its width at a distance, px.
    float width(uint copy, uint row, uint step, float z) {
        const float w = d->width * (made(LINE_WIDTH) ? madeOf(copy, row, step).width : look(LINE_WIDTH, row, 1.0));
        if ((d->flags & LINE_SPACE) == 0u) return finite(w) ? max(w, 0.0) : 0.0;
        if (parts() && d->matrices != nullptr) {  // a copy that is not there has no size
            const uint2 two = about(copy, row, float(step));
            if (two.x != LINE_NONE) step = two.y <= step ? two.y : two.x >= step || step - two.x < two.y - step ? two.x : two.y;
        }
        const LineCamera camera = lineCameras(head)[step];
        float scale = lineSteps(head)[index * head->given + step].scale * camera.focal / (head->perspective != 0u ? max(z, camera.near) : 1.0);
        if (d->matrices != nullptr) {
            float* m = d->matrices + step * d->matrixStride + 12u * copy;
            scale *= pow(abs(dot(float3(m[0], m[1], m[2]), cross(float3(m[4], m[5], m[6]), float3(m[8], m[9], m[10])))), 1.0 / 3.0);
        }
        return finite(w * scale) ? max(w * scale, 0.0) : 0.0;
    }
    bool follows(uint row) { return row != 0u && row < d->rows && look(LINE_LINE, row, 0.0) == look(LINE_LINE, row - 1u, 0.0); }  // the row before it on its line
    bool joined(uint row) { return (d->flags & LINE_DOTS) == 0u && follows(row); }  // to the row before it, where both are there
    bool whole(uint first, uint last) { return !follows(first) && !follows(last + 1u); }  // these are all rows of their line
};
float squared(float2 v) { return dot(v, v); }

[shader("compute")]
[numthreads(64, 1, 1)]
void linesPoints(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    LinesHead* h = gPush.head;
    const uint group = gPush.base + gid.y * kFold + gid.x, i = 64u * group + lane;
    if (group >= gPush.end || i >= h->points * h->steps) return;
    const uint step = i / h->points, point = i % h->points, index = drawOf(point);
    Drawn l = {h, gPush.draws + index, index};
    LineDraw* d = l.d;
    const uint copy = (point - d->first) / d->rows, row = (point - d->first) % d->rows;
    const LineCamera camera = lineCamera(h, step);
    const float part = 1.0 / float(h->steps), middle = (float(step) + 0.5) * part;
    float blur = d->blur;
    LinePoint o;
    float3 p, q;
    bool there = l.at(copy, row, 0.5 + blur * (middle - 0.5), p);
    const bool moving = h->given > 1u;
    if (moving && d->most > 0.0 && blur > 0.0 && there) {  // no farther across itself than so many of its widths
        float3 a, b, before, after;
        const bool most = l.at(copy, row, 0.5 - 0.5 * blur, a) && l.at(copy, row, 0.5 + 0.5 * blur, b);
        const bool back = row > 0u && l.at(copy, row - 1u, 0.5, before), on = row + 1u < d->rows && l.at(copy, row + 1u, 0.5, after);
        const float near = camera.near;
        if (most && a.z > near && b.z > near) {
            const float2 way = pixelOf(h, b) - pixelOf(h, a);
            float2 u = float2(0);
            if ((d->flags & LINE_DOTS) == 0u) u = (on && after.z > near ? pixelOf(h, after) : pixelOf(h, p)) - (back && before.z > near ? pixelOf(h, before) : pixelOf(h, p));
            const float n = length(u), across = n > 1e-3 ? abs(dot(way, float2(-u.y, u.x))) / n : length(way);
            const float reach = d->most * max(l.width(copy, row, givenAt(h, middle), p.z), 1.0);
            if (across > reach) {
                blur *= reach / across;
                there = l.at(copy, row, 0.5 + blur * (middle - 0.5), p);
            }
        }
    }
    o.there = l.there(copy, row);
    there = there && o.there != 0u;
    o.pm = {p.x, p.y, p.z};
    o.p0 = o.pm, o.p1 = o.pm;
    if (moving && blur > 0.0) {
        if (l.at(copy, row, 0.5 + blur * (middle - 0.5 * part - 0.5), q)) o.p0 = {q.x, q.y, q.z};
        if (l.at(copy, row, 0.5 + blur * (middle + 0.5 * part - 0.5), q)) o.p1 = {q.x, q.y, q.z};
    }
    const uint now = givenAt(h, 0.5 + blur * (middle - 0.5));
    float4 c = float4(1.0);
    if (d->at[LINE_COLOR] != LINE_NONE) {
        const uint wide = (d->flags & LINE_ALPHA) != 0u ? 4u : 3u;
        float* at = d->looks + d->at[LINE_COLOR] + wide * row;
        if (l.made(LINE_COLOR)) c = l.madeOf(copy, row, now).color;
        else c = float4(at[0], at[1], at[2], wide == 4u ? at[3] : 1.0);
    }
    o.light = l.look(LINE_LIGHT, row, 1.0);
    if (!(finite(c.r) && finite(c.g) && finite(c.b) && finite(c.a) && finite(o.light))) c = float4(0.0), o.light = 0.0;  // no light and no cover
    o.width = there ? l.width(copy, row, l.made(LINE_WIDTH) ? now : givenAt(h, middle), p.z) : -1.0;
    c = clamp(c, 0.0, 65504.0), o.light = max(o.light, 0.0);
    o.color = {packHalf2(c.r, c.g), packHalf2(c.b, min(c.a, 1.0))};
    o.blur = blur;
    // Whether its neighbours are there they say themselves (linesScan): each is seen at moments of its own.
    o.first = !there || !l.joined(row) ? i + 1u : 0u, o.last = !there || !l.joined(row + 1u) ? i : LINE_NONE;
    o.arc = {0u, 0u};
    linePoints(h)[i] = o;
}

// ---- how far along its line each point is
uint in256ths(float length) { return uint(length * 256.0 + 0.5); }
groupshared Sum held[2][256];
Sum* blocks() { return gPush.sums; }
Sum* superblocks() { return gPush.sums + (gPush.head->points * gPush.head->steps + kBlock - 1u) / kBlock; }

[shader("compute")]
[numthreads(256, 1, 1)]
void linesScan(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    LinesHead* h = gPush.head;
    const uint group = gPush.base + gid.y * kFold + gid.x, i = kBlock * group + lane, points = h->points * h->steps;
    if (group >= gPush.end) return;
    const uint level = gPush.level, all = level == 0u ? points : level == 1u ? (points + kBlock - 1u) / kBlock : (points + kBlock * kBlock - 1u) / (kBlock * kBlock);
    Sum s;
    s.arc = {0u, 0u}, s.first = 0u, s.last = LINE_NONE;
    if (i < all) {
        if (level == 0u) {
            const LinePoint p = linePoints(h)[i];
            s.first = p.first, s.last = p.last;
            if (p.last == LINE_NONE && linePoints(h)[i + 1u].width < 0.0) s.last = i;
            if (p.first == 0u && linePoints(h)[i - 1u].width < 0.0) s.first = i + 1u;
            if (s.first == 0u) {
                const LinePoint before = linePoints(h)[i - 1u];
                const float near = lineCamera(h, i / h->points).near;
                s.arc = {in256ths(pieceLength(h, v3(before.p0), v3(p.p0), near)), in256ths(pieceLength(h, v3(before.p1), v3(p.p1), near))};
            }
        } else {
            s = (level == 1u ? blocks() : superblocks())[i];
        }
    }
    held[0][lane] = s;
    uint from = 0u;
    for (uint reach = 1u; reach < kBlock; reach *= 2u) {
        GroupMemoryBarrierWithGroupSync();
        Sum a = held[from][lane];
        if (lane >= reach) {
            const Sum b = held[from][lane - reach];
            a.arc[0] += b.arc[0], a.arc[1] += b.arc[1], a.first = max(a.first, b.first);
        }
        if (lane + reach < kBlock) a.last = min(a.last, held[from][lane + reach].last);
        from = 1u - from;
        held[from][lane] = a;
    }
    GroupMemoryBarrierWithGroupSync();
    if (i < all) {
        const Sum a = held[from][lane];
        if (level == 0u) linePoints(h)[i].arc = a.arc, linePoints(h)[i].first = a.first, linePoints(h)[i].last = a.last;
        else if (level == 1u) blocks()[i] = a;
        else superblocks()[i] = a;
    }
    if (lane == 0u && level < 2u) {
        Sum whole = held[from][kBlock - 1u];
        whole.last = held[from][0].last;
        (level == 0u ? blocks() : superblocks())[group] = whole;
    }
}

[shader("compute")]
[numthreads(64, 1, 1)]
void linesFinish(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    LinesHead* h = gPush.head;
    const uint group = gPush.base + gid.y * kFold + gid.x, i = 64u * group + lane, points = h->points * h->steps;
    if (group >= gPush.end || i >= points) return;
    LinePoint* p = linePoints(h) + i;
    const uint b = i / kBlock, s = b / kBlock, last = (points - 1u) / kBlock;
    uint2 arc = uint2(p->arc[0], p->arc[1]);
    uint first = p->first, end = p->last;
    if (b % kBlock != 0u) {
        const Sum a = blocks()[b - 1u];
        arc += uint2(a.arc[0], a.arc[1]);
        if (first == 0u) first = a.first;
    }
    if (s != 0u) {
        const Sum a = superblocks()[s - 1u];
        arc += uint2(a.arc[0], a.arc[1]);
        if (first == 0u) first = a.first;
    }
    if (end == LINE_NONE && b < last && (b + 1u) % kBlock != 0u) end = blocks()[b + 1u].last;
    if (end == LINE_NONE && s < last / kBlock) end = superblocks()[s + 1u].last;
    p->arc = {arc.x, arc.y}, p->first = first - 1u, p->last = end;
}

// ---- where a line stands on a point's cross-section
struct Line {
    LinesHead* h;
    uint first, last, pose;  // 0: the opening, 1: the close
    bool closed;
    float whole;  // px, all round where it is closed
    float near;
    float2 at(uint i) {
        LinePoint* p = linePoints(h) + i;
        float3 v = pose == 0u ? v3(p->p0) : v3(p->p1);
        v.z = max(v.z, near);
        return pixelOf(h, v);
    }
    float nearness(uint i) {
        LinePoint* p = linePoints(h) + i;
        const float z = max(pose == 0u ? p->p0[2] : p->p1[2], near);
        return h->perspective != 0u ? 1.0 / z : z;
    }
    float arc(uint i) { return float(linePoints(h)[i].arc[pose] - linePoints(h)[first].arc[pose]) / 256.0; }
    __init(LinesHead* head, uint i, uint of, bool round, float nearest) {
        h = head, pose = of, closed = round, near = nearest;
        first = linePoints(h)[i].first, last = linePoints(h)[i].last;
        whole = arc(last);
        if (closed) whole += distance(at(last), at(first));
    }
    float2 along(float s) { return placeAlong(s).xy; }
    float3 placeAlong(float s) {  // and how near that is
        if (closed && whole > 0.0) s -= floor(s / whole) * whole;
        const float to = arc(last);
        uint p, q;
        float a, b;
        if (s >= to && closed) {
            p = last, q = first, a = to, b = whole;
        } else {
            uint lo = first, hi = max(last, first);
            for (uint k = 0; k < 24u && hi - lo > 1u; ++k) {
                const uint m = (lo + hi) / 2u;
                if (arc(m) <= s) lo = m;
                else hi = m;
            }
            p = lo, q = hi, a = arc(lo), b = arc(hi);
        }
        return lerp(float3(at(p), nearness(p)), float3(at(q), nearness(q)), b - a > 1e-3 ? (s - a) / (b - a) : 0.0);
    }
    // How much it turns at s, which is at p, over a stretch `far`: the angle of the way there to the way on.
    float turns(float s, float2 p, float far) {
        const float2 u = p - along(s - far), v = along(s + far) - p;
        const float l = length(u) * length(v);
        return l > 1e-3 ? acos(clamp(dot(u, v) / l, -1.0, 1.0)) : 0.0;
    }
    // How far along a share of it is, by its rows or by their own numbers, and evenly in space between two of them.
    float reached(Drawn l, float share) {
        const uint pieces = last - first + (closed ? 1u : 0u);
        uint k;
        float f;
        if (l.d->at[LINE_ALONG] != LINE_NONE && pieces > 0u) {
            float* along = l.d->looks + l.d->at[LINE_ALONG] + (first % h->points - l.d->first) % l.d->rows;
            uint lo = 0u, hi = last - first;
            for (uint n = 0; n < 24u && hi - lo > 1u; ++n) {
                const uint m = (lo + hi) / 2u;
                if (along[m] <= share) lo = m;
                else hi = m;
            }
            k = lo;
            f = along[hi] > along[lo] ? (share - along[lo]) / (along[hi] - along[lo]) : 0.0;
        } else {
            const float x = share * float(pieces);
            k = min(uint(x), max(pieces, 1u) - 1u), f = x - float(k);
        }
        const uint i = first + k, n = i < last ? i + 1u : first;
        const float a = arc(i), b = i >= last ? whole : arc(n);
        float za = pose == 0u ? linePoints(h)[i].p0[2] : linePoints(h)[i].p1[2], zb = pose == 0u ? linePoints(h)[n].p0[2] : linePoints(h)[n].p1[2];
        if (za < near && zb >= near) f = saturate((lerp(za, zb, f) - near) / (zb - near)), za = near;  // of what lies before the camera
        else if (zb < near && za >= near) f = saturate((lerp(za, zb, f) - za) / (near - za)), zb = near;
        return a + (b - a) * (min(za, zb) >= near ? inPicture(h, f, za, zb) : f);
    }
};

// Which way a point's line stands on its cross-section: `closed`: its last row is joined to its first.
bool closedAt(Drawn l, LinePoint p, out uint row) {
    row = (p.first % l.head->points - l.d->first) % l.d->rows;  // of its first point
    return (l.d->flags & LINE_CLOSED) != 0u && p.last > p.first + 1u && l.whole(row, row + (p.last - p.first));
}

// How far along itself a line has gone where it stands on each point's cross-section at the opening and at the close.
[shader("compute")]
[numthreads(64, 1, 1)]
void linesAlong(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    LinesHead* h = gPush.head;
    const uint group = gPush.base + gid.y * kFold + gid.x, i = 64u * group + lane;
    if (group >= gPush.end || i >= h->points * h->steps) return;
    const uint step = i / h->points, index = drawOf(i % h->points);
    Drawn l = {h, gPush.draws + index, index};
    const LinePoint p = linePoints(h)[i];
    float2 to = float2(0.0);
    const float near = lineCamera(h, step).near;
    uint row;
    const bool closed = p.width >= 0.0 && closedAt(l, p, row);
    const uint before = i > p.first ? i - 1u : closed ? p.last : i, after = i < p.last ? i + 1u : closed ? p.first : i;
    const LinePoint pb = linePoints(h)[before], pa = linePoints(h)[after];
    if (p.width >= 0.0 && min(p.pm[2], min(pb.pm[2], pa.pm[2])) > near && min(p.p0[2], p.p1[2]) > near) {
        const Line L0 = Line(h, i, 0u, closed, near), L1 = Line(h, i, 1u, closed, near);
        float2 a0 = L0.at(i), a1 = L1.at(i);
        const float own0 = L0.arc(i), own1 = L1.arc(i);
        const float2 d = pixelOf(h, v3(pa.pm)) - pixelOf(h, v3(pb.pm)), m = pixelOf(h, v3(p.pm));
        const float reach = length(d);
        if (reach > 1e-2 && max(L0.whole, L1.whole) >= 1.0 && max(squared(a0 - m), squared(a1 - m)) > 1e-6) {
            const float2 u = d / reach;
            float s0 = own0, s1 = own1;
            for (uint k = 0; k < 2u; ++k) {  // twice, since the way across turns with the line
                s0 += dot(m - a0, u), s1 += dot(m - a1, u);
                a0 = L0.along(s0), a1 = L1.along(s1);
            }
            const float2 w0 = L0.along(s0 + 1.0) - L0.along(s0 - 1.0), w1 = L1.along(s1 + 1.0) - L1.along(s1 - 1.0);
            const float c0 = dot(w0, u) / max(length(w0), 0.5), c1 = dot(w1, u) / max(length(w1), 0.5);
            const float miss = max(abs(dot(m - a0, u)), abs(dot(m - a1, u)));
            // Where it turns too much on the way the point keeps to its own place; so it does where the line goes about as far as its turns are wide,
            // for there is nothing on the other side of them.
            float stay = max(1.0 - smoothstep(0.45, 0.75, min(c0, c1)), smoothstep(0.5, 1.5, miss));
            // At a corner of its own, too: what is past that is no part of the piece that ends there.
            const float2 comes = m - pixelOf(h, v3(pb.pm)), on = pixelOf(h, v3(pa.pm)) - m;
            const float both = length(comes) * length(on);
            if (both > 0.25) stay = max(stay, smoothstep(0.35, 0.6, acos(clamp(dot(comes, on) / both, -1.0, 1.0))));
            const float goes = 0.5 * distance(a0, a1);
            if (stay < 1.0 && goes > 0.25) stay = max(stay, smoothstep(0.35, 0.6, max(L0.turns(s0, a0, goes), L1.turns(s1, a1, goes))));
            to = (1.0 - stay) * float2(s0 - own0, s1 - own1);
        }
    }
    to = clamp(to, -60000.0, 60000.0);
    lineSlid(h)[i].slides = packHalf2(to.x, to.y);
}
// All of it but `slides`, which others may still read.
void put(LinesHead* h, uint i, LineSlid o) {
    LineSlid* to = lineSlid(h) + i;
    to->a0 = o.a0, to->a1 = o.a1, to->arc = o.arc, to->near = o.near, to->whole = o.whole, to->draw = o.draw;
}
// From one point to the next that may grow or shrink by no more than half of the way between them, or a piece's ends would come too near to one
// another or change their places. So each point is held to what those about it have.
static const float kSlidesOn = 0.5;
static const uint kHeldBy = 160u;  // so many on each side are asked at most, which are some 4,700 rows
float2 heldTo(LinesHead* h, uint i, LinePoint p, bool closed, Line L0, Line L1) {
    float2 to = unpackHalf2(lineSlid(h)[i].slides);
    [loop] for (uint side = 0; side < 2u; ++side) {
        uint j = i;
        float2 far = float2(0.0), here = float2(L0.arc(i), L1.arc(i));
        uint rows = 0u;
        bool over = false;  // past the end of a closed one
        [loop] for (uint n = 0; n < kHeldBy; ++n) {
            // Each of the next ones, and from those that lie farther off one in so many: the farther, the wider is what may hold it.
            const uint by = 1u + rows / 32u;
            uint k = j;
            if (side == 0u) k = j > p.first ? (j - p.first > by ? j - by : p.first) : closed ? p.last : j;
            else k = j < p.last ? (p.last - j > by ? j + by : p.last) : closed ? p.first : j;
            if (k == j) break;
            const bool round = (k > j) == (side == 0u);
            over = over || round;
            if (over && (side == 0u ? k <= i : k >= i)) break;
            const float2 there = float2(L0.arc(k), L1.arc(k));
            far += abs(there - here - (round ? (side == 0u ? 1.0 : -1.0) * float2(L0.whole, L1.whole) : float2(0.0)));
            const float2 more = kSlidesOn * far;
            if (all(abs(to) <= more)) break;
            const float2 its = unpackHalf2(lineSlid(h)[k].slides);
            to = clamp(to, min(its, 0.0) - more, max(its, 0.0) + more);
            j = k, here = there, rows += by;
        }
    }
    return to;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void linesSlide(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    LinesHead* h = gPush.head;
    const uint group = gPush.base + gid.y * kFold + gid.x, i = 64u * group + lane;
    if (group >= gPush.end || i >= h->points * h->steps) return;
    const uint step = i / h->points, index = drawOf(i % h->points);
    Drawn l = {h, gPush.draws + index, index};
    const LinePoint p = linePoints(h)[i];
    LineSlid o;
    o.draw = index, o.slides = 0u, o.a0 = {0.0, 0.0}, o.a1 = o.a0, o.arc = o.a0, o.near = o.a0, o.whole = o.a0;
    if (p.width < 0.0) {
        put(h, i, o);
        return;
    }
    const float near = lineCamera(h, step).near;
    uint row;
    const bool closed = closedAt(l, p, row);
    if (closed) o.draw |= LINE_ROUND;
    const Line L0 = Line(h, i, 0u, closed, near), L1 = Line(h, i, 1u, closed, near);
    const float2 to = heldTo(h, i, p, closed, L0, L1);
    const float s0 = L0.arc(i) + to.x, s1 = L1.arc(i) + to.y;
    const float3 a0 = to.x == 0.0 ? float3(L0.at(i), L0.nearness(i)) : L0.placeAlong(s0), a1 = to.y == 0.0 ? float3(L1.at(i), L1.nearness(i)) : L1.placeAlong(s1);
    o.a0 = {a0.x, a0.y}, o.a1 = {a1.x, a1.y}, o.near = {a0.z, a1.z};
    // Which part of the line is there, as the step opens and closes.
    float2 part0, part1;
    {
        const float half = 0.5 / float(h->steps), middle = (float(step) + 0.5) / float(h->steps);
        const float2 x = clamp((0.5 + p.blur * (float2(middle - half, middle + half) - 0.5)) * float(h->given) - 0.5, -0.5, float(h->given) - 0.5);
        [ForceUnroll] for (uint j = 0; j < 2u; ++j) {
            const uint k = uint(clamp(floor(x[j]), 0.0, float(max(h->given, 2u) - 2u))), n = min(k + 1u, h->given - 1u);
            float2 a = lineSteps(h)[index * h->given + k].part, b = lineSteps(h)[index * h->given + n].part;
            [ForceUnroll] for (uint e = 0; e < 2u; ++e) {
                const uint of = e == 0u ? LINE_START : LINE_END;
                if (l.d->at[of] == LINE_NONE) continue;
                a[e] = l.d->places[l.d->at[of] + k * l.d->stride[of] + row], b[e] = l.d->places[l.d->at[of] + n * l.d->stride[of] + row];
            }
            const float2 s = clamp(a + (b - a) * (x[j] - float(k)), 0.0, 1.0);
            if (j == 0u) part0 = s;
            else part1 = s;
        }
    }
    const bool cut = any(part0 != float2(0.0, 1.0)) || any(part1 != float2(0.0, 1.0));
    if (!cut) {
        const float from = closed ? 65536.0 : 0.0, on = closed ? kEndless : 0.0;  // far from any end
        o.arc = {s0 + from, s1 + from};
        o.whole = {L0.whole + on, L1.whole + on};
    } else {
        const float lo0 = L0.reached(l, part0.x), hi0 = L0.reached(l, part0.y), lo1 = L1.reached(l, part1.x), hi1 = L1.reached(l, part1.y);
        o.arc = {s0 - lo0, s1 - lo1};
        const bool some = part0.y > part0.x || part1.y > part1.x;
        o.whole = {some ? max(hi0 - lo0, 0.0) : -1.0, some ? max(hi1 - lo1, 0.0) : -1.0};
    }
    put(h, i, o);
}

// ---- the piece from a point on
bool starts(LinesHead* h, uint i, out uint next) {
    const LinePoint p = linePoints(h)[i];
    const LineSlid s = lineSlid(h)[i];
    next = p.last == p.first ? i : i < p.last ? i + 1u : p.first;
    return !(p.width < 0.0 || s.whole[0] < 0.0 || (i == p.last && !lineRound(s) && p.last != p.first));
}
float middle(LinesHead* h, uint i, uint next) { return 0.5 * (linePoints(h)[i].pm[2] + linePoints(h)[next].pm[2]); }

// ---- of two lines at one depth the later in the scene lies over the earlier
// A piece that lies on an earlier line, or crosses it where both are as far away, counts as no farther than the piece of that
// one: with the same key the later comes after it. Each time linesOver looks, it sees one more line that lies on another.
// Lines of one node that has one colour look the same whichever lies over the other, so they are one line here: a grid's, each of which crosses many of the others,
// would else hand one another ever nearer ones on, past the axis that lies on them.
float* counted(uint which) { return (float*)(gSort.lying + gSort.head->lies * gSort.head->steps) + which * gSort.head->lies * gSort.head->steps; }

[shader("compute")]
[numthreads(64, 1, 1)]
void linesLying(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    LinesHead* h = gSort.head;
    const uint group = gSort.base + gid.y * kFold + gid.x, k = 64u * group + lane;
    if (group >= gSort.end || k >= h->lies * h->steps) return;
    const uint step = k / h->lies, i = step * h->points + ((uint*)h)[h->liesAt + k % h->lies];
    Lying o = {{0.0, 0.0}, {0.0, 0.0}, 0.0, 0.0, 0.0, LINE_NONE};
    float z = 1e30;
    uint next;
    if (starts(h, i, next)) {
        const LinePoint p = linePoints(h)[i], q = linePoints(h)[next];
        const float from = lineCamera(h, step).near;
        float3 a = v3(p.pm), b = v3(q.pm);
        z = middle(h, i, next);
        if (max(a.z, b.z) > from) {
            if (a.z < from) a = lerp(b, a, (b.z - from) / (b.z - a.z));
            if (b.z < from) b = lerp(a, b, (a.z - from) / (a.z - b.z));
            const float2 A = pixelOf(h, a), B = pixelOf(h, b);
            const uint draw = lineSlid(h)[i].draw & ~LINE_ROUND;
            LineDraw* d = lineDraws(h) + draw;
            const bool alike = d->at[LINE_COLOR] == LINE_NONE && d->at[LINE_LIGHT] == LINE_NONE;
            o = {{A.x, A.y}, {B.x, B.y}, a.z, b.z, 0.5 * max(max(p.width, q.width), 1.0), alike ? 1u << 31 | draw : p.first};
        }
    }
    gSort.lying[k] = o, counted(0u)[k] = z;
}

// Whether two pieces touch in space where they do in the picture: at the crossing, or where one of them ends.
bool touch(LinesHead* h, Lying a, Lying b) {
    const float reach = a.half + b.half + 0.5;
    const float2 a0 = v2(a.a), a1 = v2(a.b), b0 = v2(b.a), b1 = v2(b.b);
    if (any(max(a0, a1) + reach < min(b0, b1)) || any(max(b0, b1) + reach < min(a0, a1))) return false;
    const float2 u = a1 - a0, v = b1 - b0, w = b0 - a0;
    const float uu = max(dot(u, u), 1e-12), vv = max(dot(v, v), 1e-12), c = u.x * v.y - u.y * v.x;
    const float slope = max(abs(a.zb - a.za) / max(sqrt(uu), 1.0), abs(b.zb - b.za) / max(sqrt(vv), 1.0));  // so much is told by a pixel
    const float2 at[5] = {
        abs(c) > 1e-6 * sqrt(uu * vv) ? saturate(float2(w.x * v.y - w.y * v.x, w.x * u.y - w.y * u.x) / c) : float2(0.0),
        float2(0.0, saturate(dot(a0 - b0, v) / vv)), float2(1.0, saturate(dot(a1 - b0, v) / vv)),
        float2(saturate(dot(b0 - a0, u) / uu), 0.0), float2(saturate(dot(b1 - a0, u) / uu), 1.0),
    };
    [ForceUnroll] for (uint k = 0; k < 5u; ++k) {
        const float far = distance(a0 + at[k].x * u, b0 + at[k].y * v);
        const float za = lerp(a.za, a.zb, inSpace(h, at[k].x, a.za, a.zb)), zb = lerp(b.za, b.zb, inSpace(h, at[k].y, b.za, b.zb));
        if (far < reach && abs(za - zb) <= 1e-4 * za + far * slope) return true;
    }
    return false;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void linesOver(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    LinesHead* h = gSort.head;
    const uint group = gSort.base + gid.y * kFold + gid.x, k = 64u * group + lane, n = h->lies;
    if (group >= gSort.end || k >= n * h->steps) return;
    const uint own = k % n, from = k - own;
    float* was = counted(gSort.level & 1u);
    const Lying b = gSort.lying[k];
    float z = was[k];
    if (b.line != LINE_NONE)
        for (uint j = from; j < k; ++j) {
            if (was[j] >= z) continue;  // it is drawn before this one already
            const Lying a = gSort.lying[j];
            if (a.line != LINE_NONE && a.line != b.line && touch(h, a, b)) z = was[j];
        }
    counted(1u - (gSort.level & 1u))[k] = z;
}

// ---- what is nearer lies over what is farther
// Each step's pieces by how far away their middles are, those as far by their place, and what isn't there last: digits of 8 bits
// from the lowest on, of which each block of keys counts its own, all counts are added up, and each key goes to its place.
static const uint kKeys = 512;  // of a block
uint keyBlocks() { return (gSort.head->points + kKeys - 1u) / kKeys; }
uint keyOf(uint i) {
    LinesHead* h = gSort.head;
    uint next;
    if (!starts(h, i, next)) return 0xFFFFu;
    const uint step = i / h->points, d = lineSlid(h)[i].draw & ~LINE_ROUND, lies = lineDraws(h)[d].lies;
    const float from = lineCamera(h, step).near;
    const float z = lies == LINE_NONE ? middle(h, i, next) : counted(1u)[step * h->lies + lies + i % h->points - lineDraws(h)[d].first];
    return 0xFFFEu - min(z > from ? (asuint(z) - asuint(from)) >> 12 : 0u, 0xFFFEu);  // 2048 of them each time it is twice as far, up to 2^32 times the nearest
}
groupshared uint digits[256];

[shader("compute")]
[numthreads(256, 1, 1)]
void linesCount(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint group = gSort.base + gid.y * kFold + gid.x, blocks = keyBlocks(), step = group / blocks, block = group % blocks, points = gSort.head->points;
    if (group >= gSort.end) return;
    digits[lane] = 0u;
    GroupMemoryBarrierWithGroupSync();
    for (uint k = 0; k < kKeys; k += 256u) {
        const uint i = kKeys * block + k + lane;
        if (i >= points) continue;
        uint key;
        if (gSort.round == 0u) key = keyOf(step * points + i), gSort.from[step * points + i] = uint2(key, i);
        else key = gSort.from[step * points + i].x;
        InterlockedAdd(digits[key >> 8u * gSort.round & 0xFFu], 1u);
    }
    GroupMemoryBarrierWithGroupSync();
    gSort.counts[(256u * step + lane) * blocks + block] = digits[lane];
}

uint countsOf(uint level) {  // how many there are at a level
    const uint all = 256u * gSort.head->steps * keyBlocks();
    return level == 0u ? all : level == 1u ? all / 256u : (all / 256u + 255u) / 256u;
}
uint* countsAt(uint level) { return gSort.counts + (level > 0u ? countsOf(0u) : 0u) + (level > 1u ? countsOf(1u) : 0u); }
groupshared uint total[2][256];

[shader("compute")]
[numthreads(256, 1, 1)]
void linesTotal(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint group = gSort.base + gid.y * kFold + gid.x, i = 256u * group + lane, level = gSort.level;
    if (group >= gSort.end) return;
    const bool is = i < countsOf(level);
    uint* at = countsAt(level) + i;
    total[0][lane] = is ? *at : 0u;
    uint from = 0u;
    for (uint reach = 1u; reach < 256u; reach *= 2u) {
        GroupMemoryBarrierWithGroupSync();
        total[1u - from][lane] = total[from][lane] + (lane >= reach ? total[from][lane - reach] : 0u);
        from = 1u - from;
    }
    GroupMemoryBarrierWithGroupSync();
    if (is) *at = total[from][lane];
    if (lane == 255u && level < 2u) countsAt(level + 1u)[group] = total[from][255];
}

groupshared uint same[256 * kKeys / 32];  // of each digit, which keys of the block have it

[shader("compute")]
[numthreads(256, 1, 1)]
void linesPlace(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    LinesHead* h = gSort.head;
    const uint group = gSort.base + gid.y * kFold + gid.x, blocks = keyBlocks(), step = group / blocks, block = group % blocks, points = h->points;
    if (group >= gSort.end) return;
    for (uint k = 0; k < kKeys / 32u; ++k) same[256u * k + lane] = 0u;
    GroupMemoryBarrierWithGroupSync();
    uint2 key[2];
    [ForceUnroll] for (uint k = 0; k < 2u; ++k) {
        const uint own = 256u * k + lane, i = kKeys * block + own;
        if (i >= points) continue;
        key[k] = gSort.from[step * points + i];
        InterlockedOr(same[(key[k].x >> 8u * gSort.round & 0xFFu) * (kKeys / 32u) + own / 32u], 1u << (own & 31u));
    }
    GroupMemoryBarrierWithGroupSync();
    [ForceUnroll] for (uint k = 0; k < 2u; ++k) {
        const uint own = 256u * k + lane, i = kKeys * block + own;
        if (i >= points) continue;
        const uint digit = key[k].x >> 8u * gSort.round & 0xFFu;
        uint to = countbits(same[digit * (kKeys / 32u) + own / 32u] & ((1u << (own & 31u)) - 1u));
        for (uint w = 0; w < own / 32u; ++w) to += countbits(same[digit * (kKeys / 32u) + w]);
        const uint t = (256u * step + digit) * blocks + block, b = t / 256u, s = b / 256u;
        if (t % 256u != 0u) to += countsAt(0u)[t - 1u];
        if (b % 256u != 0u) to += countsAt(1u)[b - 1u];
        if (s != 0u) to += countsAt(2u)[s - 1u];
        if (gSort.round == 0u) gSort.to[to] = key[k];
        else ((uint*)h)[h->orderAt + to] = key[k].y;
    }
}
