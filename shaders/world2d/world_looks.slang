// What a pixel's looks do, for as many things as kMost says: world2d_looks.slang includes this twice, for few and for many.

// The lanes of a group are the looks of one pixel. What they are told of each thing, and what they add up of it for all to read.
groupshared uint4 sTold[kMost * kItemRows];
groupshared uint sAdds[kMost * kSummed];
uint4 told(uint i, uint row) { return sTold[kItemRows * i + row]; }
uint summed(uint i, uint word) { return sAdds[kSummed * i + word]; }
void sums(uint i, uint word, uint v) { InterlockedAdd(sAdds[kSummed * i + word], v); }  // whole numbers: the same in any order

// What a lane keeps of each of a pixel's things as one of its looks: how much it covers there, how near it is, what it has of
// its own; where the cover grows, halves; its light, halves; and what of it those before it leave. Not in a struct,
// which a compiler copies into each method and back.
static float tCovers[kMost], tNear[kMost], tOwn[kMost];
static uint tEdge[kMost], tLeft[kMost];
static uint2 tLit[kMost];

// What a look sees of a pixel's things, of which it is told.
struct AtLook {
    uint many;
    PixelLook look;
    bool wide;     // a lens or the shutter spreads them, and not the pixel alone
    uint2 orders;  // four bits each: its things from the front
    uint order(uint at) { return (orders[at >> 3u] >> (4u * (at & 7u))) & 15u; }
    [mutating] void place(uint at, uint i) {
        const uint by = 4u * (at & 7u);
        orders[at >> 3u] = (orders[at >> 3u] & ~(15u << by)) | (i << by);
    }

    static bool layer(uint i) { return (told(i, 0u).x & kLayer) != 0u; }
    static float whole(uint i) { return abs(asfloat(told(i, 1u).w)); }  // what it covers of them all
    static float3 lightOf(uint i) {
        const uint4 row = told(i, 1u);
        return float3(unpackHalf2(row.x), unpackHalf2(row.y).x);
    }
    static float3 hue(uint i) {
        const uint4 row = told(i, 1u);
        const float is = asfloat(row.w);
        return is < 0.0f ? float3(unpackHalf2(row.y).y, unpackHalf2(row.z)) / -is : float3(1.0f);
    }
    static void shines(uint i, float3 light) { tLit[i] = uint2(packHalf2(light.x, light.y), packHalf2(light.z, 0.0f)); }

    // Between four cells of a plane's picture: how much it covers, where that grows, and its light.
    static float between(uint4 row, float2 at, out float2 grows, out float3 light) {
        const uint2 size = uint2(row.z & 0xFFFFu, row.z >> 16u);
        const float2 low = floor(at), f = at - low;
        uint2* cells = (uint2*)((uint64_t(row.y & 0xFFFFFFu) << 32u) | uint64_t(row.x));
        // All four are asked for at once, those past the picture's edge as the nearest ones, which count for nothing.
        const int2 from = int2(low), last = int2(size) - 1, a = clamp(from, int2(0), last), b = clamp(from + 1, int2(0), last);
        const uint4 at_ = uint4(uint(a.y) * size.x + uint2(a.x, b.x), uint(b.y) * size.x + uint2(a.x, b.x));
        const bool2 x = bool2(a.x == from.x, b.x == from.x + 1), y = bool2(a.y == from.y, b.y == from.y + 1);
        const float4 there = float4(x.x && y.x, x.y && y.x, x.x && y.y, x.y && y.y);
        const float4 c0 = halves4(cells[at_.x]) * there.x, c1 = halves4(cells[at_.y]) * there.y, c2 = halves4(cells[at_.z]) * there.z, c3 = halves4(cells[at_.w]) * there.w;
        light = lerp(lerp(c0.xyz, c1.xyz, f.x), lerp(c2.xyz, c3.xyz, f.x), f.y);
        float4 v = float4(c0.w, c1.w, c2.w, c3.w);
        if (row.w != 0u) {
            const float3 grey = float3(1.0f / 3.0f);
            v = there * float4(dot(halves4(cells[row.w + at_.x]).xyz, grey), dot(halves4(cells[row.w + at_.y]).xyz, grey), dot(halves4(cells[row.w + at_.z]).xyz, grey), dot(halves4(cells[row.w + at_.w]).xyz, grey));
        }
        const float2 down = lerp(v.xz, v.yw, f.x), across = v.yw - v.xz;
        grows = float2(lerp(across.x, across.y, f.y), down.y - down.x);
        return lerp(down.x, down.y, f.y);
    }
    // What a pixel covers that holds an edge, at `to` from its middle: how much it covers and how much those beside it do say
    // where in it the edge lies, taken as straight, and a look sees of that the small square about it. Between the pixels'
    // means, as a picture is read elsewhere, the same edge would lie over two pixels: a wall that ends on a floor would reach
    // under it there, and lose what the floor hides of that.
    static float edgeAt(float all, float4 beside, float2 to, out float2 grows) {
        const float low = min(all, min(min(beside.x, beside.y), min(beside.z, beside.w))), high = max(all, max(max(beside.x, beside.y), max(beside.z, beside.w)));
        grows = 0.5f * float2(beside.y - beside.x, beside.w - beside.z);
        const float sum = abs(grows.x) + abs(grows.y);
        if (!(high - low > 1e-3f) || !(sum > 1e-4f)) return all;
        const float2 n = grows * (1.0f / sum);  // over the pixel dot(to, n) goes from -1/2 to 1/2
        const float less = min(abs(n.x), abs(n.y)), more = 1.0f - less, share = (all - low) / (high - low), corner = 0.5f * less / more;
        const float deep = share < corner ? sqrt(2.0f * less * more * share) : share > 1.0f - corner ? 1.0f - sqrt(2.0f * less * more * (1.0f - share)) : share * more + 0.5f * less;
        return low + (high - low) * saturate(0.5f + 4.0f * (dot(to, n) - 0.5f + deep));
    }
    // How much of a plane's own cell it covers.
    static float coverOf(uint4 row, int2 one) {
        const int2 size = int2(int(row.z & 0xFFFFu), int(row.z >> 16u));
        if (any(one < 0) || any(one >= size)) return 0.0f;
        uint2* cells = (uint2*)((uint64_t(row.y & 0xFFFFFFu) << 32u) | uint64_t(row.x));
        const uint cell = uint(one.y) * uint(size.x) + uint(one.x);
        return row.w != 0u ? (1.0f / 3.0f) * dot(halves4(cells[row.w + cell]).xyz, float3(1.0f)) : halves4(cells[cell]).w;
    }
    // Tells what one covers here, and where that grows.
    static void tells(uint i, float v, float2 grows) {
        // An edge covers all or nothing within a cell or two; what is half clear changes slowly.
        const float steep = length(grows), room = max(min(v, 1.0f - v), 1e-3f);
        const float2 n = steep > 1e-4f ? grows * (saturate(steep / room) / steep) : float2(0.0f);
        tEdge[i] = packHalf2(n.x, n.y);
        const uint one = two(saturate(v), saturate(v * (1.0f - v)));
        if (one != 0u) sums(i, 0u, one);
        sums(i, 1u, two(saturate(0.5f + 0.5f * n.x), saturate(0.5f + 0.5f * n.y)));
        sums(i, 2u, uint(round(kPart * length(n))));
    }
    // Reads all of them, and tells what each covers here.
    void read() {
        const float2 to = look.pixel - 0.5f;
        for (uint i = 0u; i < many; ++i) {
            const uint4 is = told(i, 2u);
            const float4 near = asfloat(told(i, 4u));
            const float all = whole(i);
            const bool edge = all > 0.0f && all < 0.9995f;
            tEdge[i] = 0u, tNear[i] = near.x + near.w * (look.moment - 0.5f), tCovers[i] = all;
            if (layer(i)) {
                if (is.x != kNone || is.z == 0u) continue;
                // From the pixel's middle towards its neighbours', as between a plane's cells.
                const float4 beside = asfloat(told(i, 3u));
                if (!wide) {
                    float2 grows;
                    tCovers[i] = edgeAt(all, beside, to, grows);
                    tells(i, tCovers[i], grows);
                    continue;
                }
                const float2 there = float2(to.x < 0.0f ? beside.x : beside.y, to.y < 0.0f ? beside.z : beside.w);
                tCovers[i] = saturate(all + abs(to.x) * (there.x - all) + abs(to.y) * (there.y - all));
                tells(i, tCovers[i], 0.5f * float2(beside.y - beside.x, beside.w - beside.z));
                continue;
            }
            const uint4 row = told(i, 3u);
            const float4 disc = float4(unpackHalf2(row.x), unpackHalf2(row.y)), ways = float4(unpackHalf2(row.z), unpackHalf2(row.w));
            const float2 p = along(to, ways.xy, ways.zw, look.moment);  // from the pixel on, as all here
            const float r = (disc.x + dot(disc.yz, p)) / (1.0f + dot(look.lens, disc.yz));
            const float2 off = look.lens * clamp(r, -disc.w, disc.w);
            tNear[i] += dot(near.yz, to - off);
            const uint corner = told(i, 0u).w;
            const float2 from = float2(float(int(corner << 16) >> 16), float(int(corner) >> 16));
            float2 grows;
            float3 light;
            if (edge && !wide) {  // by the pixel's own cells
                const int2 one = -int2(from);
                const float4 beside = float4(coverOf(is, one - int2(1, 0)), coverOf(is, one + int2(1, 0)), coverOf(is, one - int2(0, 1)), coverOf(is, one + int2(0, 1)));
                tCovers[i] = edgeAt(all, beside, to, grows);
                shines(i, lightOf(i) * (tCovers[i] / all));
                tells(i, tCovers[i], grows);
                continue;
            }
            const float v = between(is, (p - off - from + 0.5f) * (1.0f / float(1u << (is.y >> 24u))) - 0.5f, grows, light);
            shines(i, light);
            if (edge) tCovers[i] = v, tells(i, v, grows);
        }
        // A blurred layer through which a plane goes: in what part of the look that is before it.
        for (uint i = 0u; i < many; ++i) {
            const uint4 is = told(i, 2u);
            if (!layer(i) || is.x == kNone) continue;
            float2 toward;
            const float part = before(is.x, i, toward);
            const float2 side = unpackHalf2(is.y);
            tCovers[i] = part;
            if (part > 0.0f && part < 1.0f) tEdge[i] = packHalf2((side.y - side.x) * toward.x, (side.y - side.x) * toward.y);
            sums(i, 0u, two(part, 0.0f));
        }
    }
    // So many looks are a few hundredths off of what all rays would find covered, which would stand as bars in a wide soft edge over
    // another. So the odds of each cover grow by one factor, for all looks of a plane to have its smooth cover together. Edges
    // that lie over one another then hide just as much as they should. Those that close are told by the covers as they were read.
    void fit(float looks) {
        // What is narrower than the looks reach has edges that face away from one another, whose errors no one factor mends. It
        // and what it shares them with stay as they were read, and so closed.
        float one = 1.0f;
        for (uint i = 0u; i < many; ++i) {
            const float all = float(summed(i, 2u)) / kPart;
            if (all > 1.0f) one = min(one, smoothstep(0.7f, 0.95f, length(2.0f * twoOf(summed(i, 1u)) - looks) / all));
        }
        for (uint i = 0u; i < many; ++i) {
            const uint4 is = told(i, 2u);
            const bool stands = layer(i);
            const float all = whole(i), v = tCovers[i];
            const float3 light = lightOf(i);
            if (stands && is.x != kNone) {
                // So that all looks together have what it covers, however many of them lie on either side.
                const float2 side = unpackHalf2(is.y);
                const float part = twoOf(summed(i, 0u)).x / looks;
                tCovers[i] = min(lerp(side.x, side.y, tCovers[i]) * (all / max(lerp(side.x, side.y, part), 1e-4f)), 1.0f);
            } else if (all >= 0.9995f) tCovers[i] = 1.0f;
            else if (all > 0.0f && !(stands && is.z == 0u)) {
                const float2 found = twoOf(summed(i, 0u));
                const float odds = exp(one * clamp((looks * all - found.x) / max(found.y, 1e-3f), -2.0f, 2.0f));
                tCovers[i] = v * odds / (1.0f + v * (odds - 1.0f));
                if (found.x == 0.0f) {  // so little of it is there that no look has met it
                    tCovers[i] = all, shines(i, light);
                    continue;
                }
            }
            if (stands) shines(i, light * (all > 0.0f ? tCovers[i] / all : 1.0f));
            else if (all > 0.0f && all < 0.9995f && v > 0.0f) shines(i, halves4(tLit[i]).xyz * (tCovers[i] / v));
        }
    }
    // Whether i lies before j.
    static bool nearer(uint i, uint j) {
        const uint4 a = told(i, 0u), b = told(j, 0u);
        const bool la = (a.x & kLayer) != 0u, lb = (b.x & kLayer) != 0u;
        const uint x = a.x & 0xFFFFu, y = b.x & 0xFFFFu;
        if (la && lb) return x > y;
        if (la != lb) {
            const uint word = la ? b.y : a.y, k = la ? x : y;
            const bool before = lowOf(word) > k || (highOf(word) > k && tNear[la ? j : i] > tNear[la ? i : j]);
            return before != la;
        }
        if (a.z == b.z) return x > y;
        return tNear[i] != tNear[j] ? tNear[i] > tNear[j] : a.z > b.z;
    }
    // In what part of a look j lies before i. Two that go through one another do so along a line, and a look stands for a small
    // square of the pixel about it, for as much of the lens and for a while: so near that line it sees some of each. With one or
    // the other alone the line would be known to a sixteenth of the pixel, where nothing is blurred that could hide it.
    float before(uint j, uint i, out float2 grows) {
        grows = float2(0.0f);
        const uint4 a = told(j, 0u), b = told(i, 0u);
        const bool la = (a.x & kLayer) != 0u, lb = (b.x & kLayer) != 0u;
        const uint x = a.x & 0xFFFFu, y = b.x & 0xFFFFu;
        if (la && lb) return x > y ? 1.0f : 0.0f;
        if (la != lb) {
            const uint word = la ? b.y : a.y, k = la ? x : y;
            if (lowOf(word) > k) return la ? 0.0f : 1.0f;
            if (highOf(word) <= k) return la ? 1.0f : 0.0f;
        } else if (a.z == b.z) return x > y ? 1.0f : 0.0f;
        const float4 p = asfloat(told(j, 4u)), q = asfloat(told(i, 4u));
        const float2 slope = p.yz - q.yz;
        const float d = tNear[j] - tNear[i], steep = length(slope);
        float reach = (0.25f * 0.25f) * steep * steep;
        if (wide) {
            const float disc = max(la ? 0.0f : abs(unpackHalf2(told(j, 3u).x).x), lb ? 0.0f : abs(unpackHalf2(told(i, 3u).x).x)), lens = 0.25f * looksApart() * disc * steep, gains = (1.0f / 16.0f) * (p.w - q.w);
            reach += lens * lens + gains * gains;
        }
        reach = sqrt(reach);
        if (steep > 0.0f) grows = slope * (1.0f / steep);
        return reach > 1e-6f * abs(d) ? saturate(0.5f + d / reach) : d > 0.0f || (d == 0.0f && a.z > b.z) ? 1.0f : 0.0f;
    }
    // How much of what each covers there is seen.
    [mutating] void meet() {
        uint count = 0u;
        for (uint i = 0u; i < many; ++i) {
            if (!(tCovers[i] > 0.0f) && whole(i) > 0.0f) {
                tOwn[i] = 0.0f, tLeft[i] = 0u, tLit[i] = uint2(0u);
                continue;
            }
            uint at = count++;
            while (at > 0u && nearer(i, order(at - 1u))) place(at, order(at - 1u)), --at;
            place(at, i);
        }
        float3 taken = float3(0.0f);
        for (uint b = 0u; b < count; ++b) {
            const uint i = order(b);
            const uint4 is = told(i, 0u);
            const uint waits = (is.x >> 16u) & kNoWait;
            const bool bare = !(whole(i) > 0.0f), stands = (is.x & kLayer) != 0u;
            float own = bare ? 1.0f : tCovers[i], stays = 1.0f;
            // A figure is not hidden by the ground on which he stands: where he covers, that lies behind him.
            if (!stands && waits != kNoWait)
                for (uint c = b + 1u; c < count; ++c) {
                    const uint j = order(c);
                    if (layer(j) && told(j, 0u).z == is.z && whole(j) > 0.0f) stays *= 1.0f - tCovers[j];
                }
            float3 v = float3(1.0f), each = float3(1.0f), free = 1.0f - taken;
            const float2 faces = unpackHalf2(tEdge[i]);
            for (uint c = 0u; c < count; ++c) {
                const uint j = order(c);
                if (c == b || !(whole(j) > 0.0f)) continue;
                const float3 of = hue(j);
                const bool ground = told(j, 0u).z == is.z && layer(j) != stands;  // of i, or the other way round
                if (ground && stands) {
                    if (c < b) free += of * (tOwn[j] * (1.0f / 3.0f) * dot(shareOf(tLeft[j]), float3(1.0f)));
                    continue;
                }
                float2 toward = float2(0.0f);
                const float part = ground ? (c < b ? 1.0f : 0.0f) : before(j, i, toward);
                if (!(part > 0.0f) && c > b) continue;
                // What both cover, and of that where j is before: an edge that ends at the line where they meet lies along it.
                const float2 edge = unpackHalf2(tEdge[j]);
                const float both = bare ? tCovers[j] : overlap(tCovers[j], own, edge, faces);
                float hides = both;
                if (part < 1.0f) {
                    const float there = overlap(tCovers[j], part, edge, toward);
                    hides = bare ? there : min(overlap(there, own, tCovers[j] < part ? edge : toward, faces), both);
                }
                v *= saturate(1.0f - of * (hides / max(own, 1e-9f)));
                if (c < b) each *= saturate(1.0f - of * (tCovers[j] - (both - hides)));
            }
            // Those before it close among themselves, or leave less free than the product of what each does.
            v = stays * saturate(select(each > 1e-4f, v * saturate(free) / max(each, 1e-4f), v));
            if (!bare) taken += hue(i) * own * v;
            tOwn[i] = own, tLeft[i] = packedShare(v);
            tCovers[i] = own * stays;  // of a ground, for what lies between it and those who stand on it
            if (!stands) continue;
            for (uint c = 0u; c < b; ++c) {  // from here on, for what is behind one of them, it lies before them all but the next
                const uint j = order(c);
                if (layer(j) || told(j, 0u).z != is.z || !(whole(j) > 0.0f)) continue;
                float without = 1.0f;
                for (uint e = b + 1u; e < count; ++e)
                    if (layer(order(e)) && told(order(e), 0u).z == is.z && whole(order(e)) > 0.0f) without *= 1.0f - tCovers[order(e)];
                tCovers[j] = tOwn[j] * without;
            }
        }
        for (uint i = 0u; i < many; ++i) {
            const float own = tOwn[i];
            const float3 light = lightOf(i), left = shareOf(tLeft[i]), part = min(halves4(tLit[i]).xyz * (kPartLight / max(light, 1e-9f)), kPartLight * kMostLight);
            sums(i, 3u, two(own, own * left.x));
            if (asfloat(told(i, 1u).w) < 0.0f) sums(i, 4u, two(own * left.y, own * left.z));
            [ForceUnroll] for (uint k = 0u; k < 3u; ++k) {
                if (!(light[k] > 0.0f)) continue;
                sums(i, 5u + k, uint(round(part[k] * left[k]))), sums(i, 8u + k, uint(round(part[k])));
            }
        }
    }
    // What is seen of them all as the looks saw them: their light, and how much of what lies behind they hide.
    static void collect(uint many, out float3 light, out float3 shown) {
        light = shown = float3(0.0f);
        for (uint i = 0u; i < many; ++i) {
            const float2 own = twoOf(summed(i, 3u));
            const bool grey = !(asfloat(told(i, 1u).w) < 0.0f);
            float3 is = float3(1.0f), shone, all;
            if (own.x > 0.0f) is = float3(own.y, grey ? float2(own.y) : twoOf(summed(i, 4u))) / own.x;
            [ForceUnroll] for (uint k = 0u; k < 3u; ++k) shone[k] = float(summed(i, 5u + k)), all[k] = float(summed(i, 8u + k));
            // Its light where it is seen, which may be of another colour than where it isn't.
            light += lightOf(i) * select(all > 0.0f, shone / max(all, 1.0f), is), shown += whole(i) * hue(i) * is;
        }
    }
};

// Lays it by as many lanes as it has looks: each of its records, from the front, with what lies between them.
void layByLooks<let LIST : uint>(uint3 group, uint lane) {
    const bool ALL = LIST != LOOKS_FEW;
    const uint at = g.begin * g.part + group.y * kLooksColumns + group.x, lanes = ALL ? kLooks : kFewLooks;
    if (at >= g.asked[ASKED_MANY + LIST]) return;
    const uint first = askedLooks(LIST)[at];
    uint next = first + 1u;
    float3 light = float3(0.0f), left = float3(1.0f);  // the first lane's alone
    while (next != 0u) {
        uint* R = askedRecords() + (next - 1u);
        const uint4 head = *(uint4*)R;
        const uint many = head.y & 255u;
        const bool wide = (head.y & RECORD_WIDE) != 0u, looks = lane < (ALL && wide ? kLooks : kFewLooks);
        for (uint r = lane; r < kItemRows * many; r += lanes) sTold[r] = ((uint4*)(R + RECORD_ITEMS))[r];
        for (uint k = lane; k < kSummed * many; k += lanes) sAdds[k] = 0u;
        GroupMemoryBarrierWithGroupSync();
        AtLook of;
        of.many = many, of.orders = uint2(0u);
        of.look = PixelLook((float*)planeOf(g.planes), lane);  // behind the planes' records
        of.wide = wide;
        if (!wide) of.look.lens = float2(0.0f), of.look.moment = 0.5f;
        if (looks) of.read();
        GroupMemoryBarrierWithGroupSync();
        if (looks) of.fit(float(ALL && wide ? kLooks : kFewLooks)), of.meet();
        GroupMemoryBarrierWithGroupSync();
        next = R[RECORD_BEHIND];
        if (lane == 0u) {
            float3 before, through, rest, means, seen, shown;
            for (uint i = 0u; i < 3u; ++i)
                before[i] = asfloat(R[RECORD_LIGHT + i]), through[i] = asfloat(R[RECORD_LEFT + i]), rest[i] = asfloat(R[RECORD_REST + i]), means[i] = asfloat(askedRecords()[first + RECORD_MEANS + i]);
            AtLook::collect(many, seen, shown);
            light += left * before, left *= through;
            light += left * seen, left *= saturate(1.0f - shown);
            if (next == 0u) g.picture[uint2(head.x & 0xFFFFu, head.x >> 16u)] = roundHalf4(float4(lerp(means, light + left * rest, looksCount()), 1.0f));
        }
        GroupMemoryBarrierWithGroupSync();  // before the next record takes the place of what the first lane has read
    }
}
