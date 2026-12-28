// What is even in a lean tile (coverage2d_lean.slang), laid before the tile is: between two of its rough layers (images, forms,
// edges) lie gradients, glows, grades and washes, however many, and all of them together are as even as each alone. So one group of
// 25 points goes through the tile's list once and lays them. What is left for a pixel is a short program: its rough layers, and
// between them what the even ones come to, as a colour or as what it does to the colour below. A further even layer then costs a
// tile 25 points, and a pixel nothing. Part of coverage2d_levels.slang.
//
//   joinTile        a tile of the lists that `coverage_few` draws, by 32 lanes: writes its program and puts it on the list of
//                   those (J_LISTS), or, where that has no room or isn't even after all, on that of `coverage_few`'s own
//   coverage_joined draws the first list, 256 lanes a tile
static const uint kOps = 24u, kSets = 10u, kMostJoined = 64u, kHeldRoom = 2100u;
static const uint OP_WORDS = 8u;  // what and where: P_* | blend << 4 | opaque << 8 | edged << 9 | place << 16; 1 + the set that it is multiplied by; what it lets through; -;
                                  // and four of its own: a colour, an end, a made paint's number, or an image's row, low0, low1, until | first << 8 | rows << 16
static const uint EVEN_ROOM = 85u, kPoints = 25u;  // five values a row of the tile, and a seventeenth row; the points are at pixels 0, 4, 8, 12 and 16
static const uint P_LINE = 8u, P_BENT = 9u;
//   P_SOFT   a set; P_LINE and P_BENT are laid onto what is opaque
//   P_LINE   sets a, b: a colour c below comes to a + b c
//   P_BENT   of an overlay and what follows it, which bends at a half: a, b / 2 and u / 4 + 1/2, for a + b c + u max(c - 1/2, 0)
static const uint HEAD_ROOM = 84u;  // an image's: as IMAGE_*, in halves
static const uint HEAD_ACROSS = 32u, HEAD_FIRSTS = 64u, HEAD_TINT = 80u, HEAD_MORE = 82u;
static const float kHeld = 1.0f / 65535.0f, kJoinedOff = 0.002f;
static const float kAlongFrom = 64.0f, kAlongUnit = 65535.0f / 384.0f;  // what an image's four texels along a row come to, of 255ths, which a sharp filter takes a little beyond them

uint2 packed16(float4 c) {
    const uint4 v = uint4(clamp(c, float4(0.0f), float4(1.0f)) * 65535.0f + 0.5f);
    return uint2(v.x | v.y << 16, v.z | v.w << 16);
}
float4 unpacked16(uint2 v) { return float4(uint4(v.x & 0xFFFFu, v.x >> 16, v.y & 0xFFFFu, v.y >> 16)); }  // of 65535ths
uint* joinedAt(uint word) { return (uint*)g.products + word; }
uint* programOf(uint slot) { return joinedAt(J_LISTS + 4u * g.begin + JOINED_WORDS * slot); }

groupshared uint sWhat[kMostJoined], sRef[kMostJoined];
groupshared uint4 sImage[kMostJoined];  // low0, low1, until | first << 8 | rows << 16
groupshared uint2 sSets[kSets * kPoints];
groupshared uint4 sProgram[2u * kOps];
groupshared uint sNot, sMade, sSlot;  // whether the tile stays as it is; ops | sets << 16

struct Joined {
    uint k, tile;
    uint ops, sets, room, images;  // written so far; the images' room, and by op which they are
    uint opaque, masks;    // by level, the present one's the lowest bit: whether all it has is opaque; whether it is a mask
    uint run, lone, form;  // even layers since the last op; the entry, where it is one alone; P_SOFT, P_LINE or P_BENT
    float4 a, b;
    float3 u;

    float4 at(uint j) {
        const uint what = sWhat[j];
        const Row row = rowOf(sRef[j]);
        if ((what & 15u) == P_PLAIN) return float4(row.color) * asfloat(0x33800000u);
        const uint2 corner = pixelOf(tile, 0u);
        float4 c = float4(leanAt(row, corner + 4u * uint2(k % 5u, k / 5u))) * asfloat(0x33800000u);
        if ((what & 256u) != 0u) c.w = 1.0f;
        return c;
    }
    bool isEven(uint j) { return (sWhat[j] & 512u) == 0u && (sWhat[j] & 15u) <= P_SOFT; }
    [mutating] uint put(float4 c) {
        if (sets < kSets) sSets[sets * kPoints + k] = packed16(c);
        return sets++;
    }
    [mutating] void op(uint what, uint by, float keep, uint4 own) {
        if (k == 0u && ops < kOps) sProgram[2u * ops] = uint4(what, by, asuint(keep), 0u), sProgram[2u * ops + 1u] = own;
        ++ops;
    }
    // An entry as it is.
    [mutating] void drawn(uint j, uint what, uint by) {
        const uint kind = what & 15u, ref = sRef[j];
        if (kind == P_SOFT) {
            const uint set = put(at(j));
            op(what | set << 16, by, 0.0f, uint4(0u));
        } else if (kind == P_IMAGE) {
            if (ops < 32u) images |= 1u << ops;
            op(what | room << 16, by, 0.0f, uint4(ref, sImage[j].xyz));
            room += HEAD_ROOM + 16u * (sImage[j].z >> 16);
        } else if (kind == P_PLAIN) {
            const Row row = rowOf(ref);
            op(what, by, solidOf(row.color, row.keep(), row.what()).keep.x, asuint(float4(row.color) * asfloat(0x33800000u)));
        } else if (kind == P_CLOSE) op(what, by, 0.0f, ((uint4*)(g.paints + g.ends))[ref]);
        else op(what, by, 0.0f, uint4(ref, 0u, 0u, 0u));
    }
    [mutating] void end() {
        if (run == 0u) return;
        if (run == 1u && lone < kMostJoined) drawn(lone, sWhat[lone], 0u);
        else {
            const uint set = put(a);
            if (form != P_SOFT) put(form == P_BENT ? 0.5f * b : b);
            if (form == P_BENT) put(float4(0.25f * u + 0.5f, 0.0f));
            op(form | set << 16, 0u, 0.0f, uint4(0u));
        }
        run = 0u;
    }
    // Whether an even layer can join others. (An overlay begins a run, whose bend then lies where the colour below is a half.)
    bool takes(uint mode) { return mode == BLEND_NORMAL || ((opaque & 1u) != 0u && (mode == BLEND_SCREEN || mode == BLEND_MULTIPLY || mode == BLEND_OVERLAY || mode == BLEND_ATOP)); }
    [mutating] void lay(uint mode, float4 c, uint j) {
        if (mode == BLEND_OVERLAY) end();
        if (run == 0u) a = float4(0.0f), b = float4(1.0f), u = float3(0.0f), form = P_SOFT;
        lone = run == 0u ? j : kMostJoined;
        ++run;
        const float under = 1.0f - c.w;
        if (mode == BLEND_OVERLAY) {
            b.xyz = 2.0f * c.xyz + under;
            u = 2.0f * (c.w - 2.0f * c.xyz);
            form = P_BENT;
        } else if (mode == BLEND_SCREEN || mode == BLEND_MULTIPLY) {
            const float3 by = mode == BLEND_SCREEN ? 1.0f - c.xyz : c.xyz + under;
            a.xyz = (mode == BLEND_SCREEN ? c.xyz : float3(0.0f)) + a.xyz * by;
            b.xyz *= by, u *= by;
            form = max(form, P_LINE);
        } else a = c + a * under, b *= under, u *= under;
    }
    // A group that a run can take whole, or that holds one rough thing under a mask that is even: the pixels then go into no level.
    // Its end; or 0.
    [mutating] uint whole(uint j, uint count) {
        uint things = 0u, thing = 0u, last = 0u;
        bool beside = false, masked = false;
        [loop] for (uint i = j + 1u; i < count; ++i) {
            const uint kind = sWhat[i] & 15u;
            if (kind == P_CLOSE) last = i;
            if (kind == P_CLOSE || kind == P_OPEN) break;
            if (kind == P_MASK) masked = true;
            else if (!isEven(i)) things += masked ? 2u : 1u, thing = i;
            else if (!masked) beside = true;
        }
        if (last == 0u || things > 1u || (things == 1u && (beside || ((sWhat[thing] >> 4) & 15u) != BLEND_NORMAL))) return 0u;
        const End e = endBy(((uint4*)(g.paints + g.ends))[sRef[last]]);
        if (things == 0u && !takes(e.blend)) return 0u;
        float4 on = float4(0.0f), child = on;
        [loop] for (uint i = j + 1u; i < last; ++i) {
            if (i == thing) continue;
            if ((sWhat[i] & 15u) == P_MASK) child = on, on = float4(0.0f);
            else on = blendUnits((sWhat[i] >> 4) & 15u, on, at(i));
        }
        const float seen = !masked ? 1.0f : e.luminance ? (on.x * (13933.0f / 65536.0f) + on.y * (46871.0f / 65536.0f)) + on.z * (4732.0f / 65536.0f) : on.w;
        if (things == 0u) {
            lay(e.blend, (masked ? child : on) * (seen * e.opacity), kMostJoined);
            return last;
        }
        end();
        const uint by = put(float4(seen * e.opacity));
        drawn(thing, (sWhat[thing] & ~0xF0u) | e.blend << 4, by + 1u);
        if (e.blend == BLEND_SCALE) opaque &= ~1u;
        return last;
    }
    [mutating] void go(uint count) {
        ops = sets = room = images = run = masks = 0u;
        opaque = uint(based());
        [loop] for (uint j = 0u; j < count; ++j) {
            const uint what = sWhat[j], kind = what & 15u, mode = (what >> 4) & 15u;
            if (kind == P_OPEN) {
                const uint last = whole(j, count);
                if (last != 0u) {
                    j = last;
                    continue;
                }
            }
            if (kind <= P_SOFT && isEven(j) && takes(mode)) lay(mode, at(j), j);
            else {
                end();
                drawn(j, what, 0u);
                if (kind == P_OPEN || kind == P_MASK) opaque <<= 1u, masks = masks << 1u | uint(kind == P_MASK);
                else if (kind == P_CLOSE) {
                    const uint levels = 1u + (masks & 1u);
                    opaque >>= levels, masks >>= levels;
                    if (endBy(((uint4*)(g.paints + g.ends))[sRef[j]]).blend == BLEND_SCALE) opaque &= ~1u;
                } else if (mode == BLEND_SCALE) opaque &= ~1u;
            }
            if ((kind < P_OPEN || kind == P_MADE) && (what & (256u | 512u | 0xF0u)) == 256u) opaque |= 1u;
        }
        end();
    }
};

[shader("compute")]
[numthreads(1, 1, 1)]
void coverage_join_start() {
    [ForceUnroll] for (uint i = 0u; i < J_LISTS; ++i) joinedAt(i)[0] = i % 3u != 0u ? 1u : 0u;
}

[shader("compute")]
[numthreads(32, 1, 1)]
void coverage_join(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    if (elsewhere(group)) return;
    let pair = g.tiles + g.list + 2u * slotOf(group);
    const uint tile = pair[0];
    uint* record = g.words + pair[1];
    const uint n = record[0], first = (record[1] & 1u) != 0u ? 10u : 2u, count = min(n, kMostJoined);
    const uint2 corner = pixelOf(tile, 0u);
    if (lane == 0u) sNot = n > kMostJoined ? 1u : 0u;
    GroupMemoryBarrierWithGroupSync();
    [loop] for (uint i = lane; i < count; i += 32u) {
        const uint entry = record[first + i];
        uint what, ref = entry & 0x0FFFFFFFu;
        if ((entry >> 30) == 3u) {
            const uint kind = (entry >> 28) & 3u;
            what = kind == 0u ? P_OPEN : kind == 1u ? P_MASK : P_CLOSE;
        } else {
            const bool made = isMade(entry);
            const Row row = made ? madeRow(entry) : rowOf(entry);
            const uint paint = row.what(), kind = paint & 15u;
            ref = made ? numberOf(entry) : entry & 0x1FFFFFFFu;
            what = made ? P_MADE : kind == PAINT_SOLID ? P_PLAIN : kind == PAINT_IMAGE ? P_IMAGE : P_SOFT;
            if (what == P_IMAGE) {
                const ImageRows rows = ImageRows(ImageLine(g.places + row.at(), 1u), corner.y);
                sImage[i] = uint4(uint(rows.low0), uint(rows.low1), rows.until | rows.first << 8 | rows.rows << 16, 0u);
            } else if (what == P_SOFT && !mayBeSoft(row, corner)) sNot = 1u;
            what |= PAINT_BLEND(paint) << 4 | ((paint & PAINT_OPAQUE) != 0u ? 256u : 0u) | (entry >> 31) << 9;
        }
        sWhat[i] = what;
        sRef[i] = ref;
    }
    GroupMemoryBarrierWithGroupSync();
    uint images = 0u;
    if (sNot == 0u && lane < kPoints) {
        Joined all;
        all.k = lane, all.tile = tile;
        all.go(count);
        images = all.images;
        if (lane == 0u) {
            sMade = min(all.ops, kOps) | min(all.sets, kSets) << 16;
            if (all.ops > kOps || all.sets > kSets || EVEN_ROOM * all.sets + all.room > kHeldRoom) sNot = 1u;
        }
    } else if (lane == 0u) sMade = 0u;
    GroupMemoryBarrierWithGroupSync();
    const uint ops = sMade & 0xFFFFu, sets = sMade >> 16;
    [loop] for (uint i = lane; i < 20u * sets; i += 32u) {  // the third differences along the points' lines, which a quadratic has none of
        const uint l = i / 20u, m = i - 20u * l, line = (m >> 1) % 5u, begin = m & 1u, along = m < 10u ? 1u : 5u;
        const uint at = kPoints * l + line * (6u - along) + begin * along;
        const float4 d = (unpacked16(sSets[at]) - unpacked16(sSets[at + 3u * along])) - 3.0f * (unpacked16(sSets[at + along]) - unpacked16(sSets[at + 2u * along]));
        if (any(abs(d) > kJoinedOff * 65535.0f)) sNot = 1u;
    }
    GroupMemoryBarrierWithGroupSync();
    const bool joined = sNot == 0u;
    if (lane == 0u) {
        const uint list = joined ? 0u : 1u;
        uint slot;
        InterlockedAdd(joinedAt(3u * list)[0], 1u, slot);
        uint* to = joinedAt(J_LISTS + 2u * (list * g.begin + slot));
        to[0] = tile;
        to[1] = pair[1];
        sSlot = slot;
        if (joined) {
            uint4* head = (uint4*)programOf(slot);
            head[0] = uint4(ops, sets, images, 0u);
        }
    }
    GroupMemoryBarrierWithGroupSync();
    if (!joined) return;
    uint4* program = (uint4*)programOf(sSlot) + 1;
    [loop] for (uint i = lane; i < 2u * ops; i += 32u) program[i] = sProgram[i];
    uint2* values = (uint2*)(program + 2u * kOps);
    [loop] for (uint i = lane; i < kPoints * sets; i += 32u) values[i] = sSets[i];
}

// The pixels' side.
groupshared uint2 sHeld[kHeldRoom];  // a colour by sixteen bits a channel, or half of what is held whole
groupshared uint4 sOps[2u * kOps];
void holdWhole(uint at, uint4 v) { sHeld[at] = v.xy, sHeld[at + 1u] = v.zw; }
uint4 heldWhole(uint at) { return uint4(sHeld[at], sHeld[at + 1u]); }
float4 evenRaw(uint set, uint q) {  // of 65535ths
    const uint at = EVEN_ROOM * set + 5u * (q >> 4) + 2u * ((q >> 3) & 1u);
    const float3 along = softWeights(q & 7u);
    return (along.x * unpacked16(sHeld[at]) + along.y * unpacked16(sHeld[at + 1u])) + along.z * unpacked16(sHeld[at + 2u]);
}
float4 evenAt(uint set, uint q, bool opaque) {
    float4 c = evenRaw(set, q) * kHeld;
    if (opaque) c.w = 1.0f;
    c = clamp(c, float4(0.0f), float4(1.0f));
    return float4(min(c.xyz, float3(c.w)), c.w);
}
float4 imageHeld(uint at, uint q) {
    const uint y = q >> 4;
    const float4 by = asfloat(heldWhole(at + 2u * y)), tint = asfloat(heldWhole(at + HEAD_TINT));
    const uint row = at + HEAD_ROOM + 16u * sHeld[at + HEAD_FIRSTS + (y >> 1)][y & 1u] + (q & 15u);
    float4 sum = by.x * unpacked16(sHeld[row]);
    sum = sum + by.y * unpacked16(sHeld[row + 16u]);
    sum = sum + by.z * unpacked16(sHeld[row + 32u]);
    sum = sum + by.w * unpacked16(sHeld[row + 48u]);
    return imageUnits(sum * (1.0f / kAlongUnit) - kAlongFrom * ((by.x + by.y) + (by.z + by.w)), sHeld[at + HEAD_MORE + IMAGE_FLAGS / 2u][IMAGE_FLAGS % 2u], tint);
}

void joinedTile<let FLAT : bool>(uint3 group, uint q) {
    if (elsewhere(group)) return;
    const uint slot = slotOf(group);
    let pair = joinedAt(J_LISTS + 2u * slot);
    const uint tile = pair[0];
    const uint2 corner = pixelOf(tile, 0u), p = pixelOf(tile, q);
    uint4* program = (uint4*)programOf(slot);
    const uint3 head = program[0].xyz;
    const uint ops = head.x, sets = head.y, images = head.z, beyond = EVEN_ROOM * sets;
    ++program;
    if (q < 2u * ops) sOps[q] = program[q];
    if (q < kPoints * sets) {
        const uint k = q % kPoints;
        sHeld[EVEN_ROOM * (q / kPoints) + 20u * (k / 5u) + k % 5u] = ((uint2*)(program + 2u * kOps))[q];
    }
    [loop] for (uint n = q; n < 32u * countbits(images); n += 256u) {  // along each image's two axes
        const uint j = nthSetBit(images, n >> 5), at = beyond + placeIn(program[2u * j].x), axis = 1u - ((n >> 4) & 1u), i = n & 15u;
        const uint4 own = program[2u * j + 1u];
        const Row row = rowOf(own.x);
        uint4* place = g.places + row.at();
        const ImageAxis a = ImageLine(place, axis).at(int((axis == 0u ? corner.x : corner.y) + i) << 8);
        holdWhole(at + HEAD_ACROSS * (1u - axis) + 2u * i, asuint(a.weights));
        uint cell = uint(a.cell);
        if (axis != 0u) cell = i < (own.w & 255u) ? cell - own.y : ((own.w >> 8) & 255u) + (cell - own.z);
        sHeld[at + HEAD_FIRSTS + 8u * (1u - axis) + (i >> 1)][i & 1u] = cell;
        if ((n & 31u) == 0u) holdWhole(at + HEAD_TINT, row.color), holdWhole(at + HEAD_MORE, place[0]);
    }
    GroupMemoryBarrierWithGroupSync();
    [loop] for (uint n = q; n < 60u * sets; n += 256u) {  // the rows between the points'
        const uint l = n / 60u, m = n - 60u * l, y = 4u * (m / 15u) + (m / 5u) % 3u + 1u, at = EVEN_ROOM * l, of = at + 40u * (y >> 3) + m % 5u;
        const float3 w = softWeights(y & 7u);
        sHeld[at + 5u * y + m % 5u] = packed16(((w.x * unpacked16(sHeld[of]) + w.y * unpacked16(sHeld[of + 20u])) + w.z * unpacked16(sHeld[of + 40u])) * kHeld);
    }
    [loop] for (uint m = images; m != 0u; m &= m - 1u) {
        const uint j = firstbitlow(m) & 31u, at = min(beyond + placeIn(sOps[2u * j].x), kHeldRoom - HEAD_ROOM), i = q & 15u;
        const uint4 own = sOps[2u * j + 1u], more = heldWhole(at + HEAD_MORE);
        const float4 weights = asfloat(heldWhole(at + HEAD_ACROSS + 2u * i));
        uint* copy = addressOf(more.xy) + sHeld[at + HEAD_FIRSTS + 8u + (i >> 1)][i & 1u];
        [loop] for (uint r = q >> 4; r < (own.w >> 16); r += 16u) {
            const uint first = (own.w >> 8) & 255u, of = r < first ? own.y + r : own.z + (r - first);
            sHeld[at + HEAD_ROOM + 16u * r + i] = packed16((imageAlong(copy + of * more.z, weights) + kAlongFrom) * (1.0f / 384.0f));
        }
    }
    GroupMemoryBarrierWithGroupSync();
    Walk w = Walk(pair[1], q);
    if (w.isComplex() || !inside(p)) return;
    LeanLevels<FLAT> on;
    on.start();
    [loop] for (uint i = 0u; i < ops; ++i) {
        const uint4 word = sOps[2u * i];
        const uint kind = word.x & 15u, set = word.x >> 16;
        uint mode = (word.x >> 4) & 15u;
        float4 c;
        float cover = 1.0f;
        if (kind == P_OPEN || kind == P_MASK) {
            on.open(kind == P_MASK);
            continue;
        }
        if (kind == P_LINE || kind == P_BENT) {
            float3 to = kHeld * evenRaw(set, q).xyz + ((kind == P_BENT ? 2.0f * kHeld : kHeld) * evenRaw(set + 1u, q).xyz) * on.top.xyz;
            if (kind == P_BENT) to += (4.0f * kHeld * evenRaw(set + 2u, q).xyz - 2.0f) * max(on.top.xyz - 0.5f, float3(0.0f));
            on.top = float4(clamp(to, float3(0.0f), float3(1.0f)), 1.0f);
            if (!FLAT) on.at.keep = float4(0.0f);
            continue;
        }
        if (kind == P_CLOSE) {
            const End e = endBy(sOps[2u * i + 1u]);
            c = on.close(e);
            mode = e.blend;
        } else {
            const uint hit = w.next((word.x & 512u) << 22);
            if (hit == 0u) continue;
            if (kind == P_SOFT) c = evenAt(set, q, (word.x & 256u) != 0u);
            else if (kind == P_IMAGE) c = imageHeld(beyond + set, q);
            else if (kind == P_MADE) c = madeAt(sOps[2u * i + 1u].x, q, (word.x & 256u) != 0u);
            else c = asfloat(sOps[2u * i + 1u]);
            if (hit != 1u) cover = float(w.record[hit] & 0x1FFFFu) * (1.0f / 65536.0f);
            if (word.y != 0u) c *= kHeld * evenRaw(word.y - 1u, q).x;
            if (!FLAT) {
                const float keep = kind == P_PLAIN && word.y == 0u ? asfloat(word.z) : BLEND_KEEPS(mode) ? 1.0f : 1.0f - c.w;
                const uint bits = hit != 1u ? w.record[hit] >> 17 : 15u;
                if (kind == P_PLAIN || any(c != 0.0f))
                    on.at.keep *= select(bool4((bits & 1u) != 0u, (bits & 2u) != 0u, (bits & 4u) != 0u, (bits & 8u) != 0u), float4(keep), float4(1.0f));
            }
#ifdef LIGHT
            if (word.y != 0u && cover < 1.0f) c = mixedUnits(float4(0.0f), c, cover), cover = 1.0f;  // a group's one thing, which lay on nothing
#endif
        }
#ifdef LIGHT
        if (cover > 0.0f) on.top = mixedUnits(on.top, blendUnits(mode, on.top, c), cover);
#else
        on.top = blendUnits(mode, on.top, cover * c);
#endif
    }
    store<false>(tile, q, p, recordOf(uint4(on.top * 16777216.0f + 0.5f), FLAT ? float4(0.0f) : on.at.keep), 0u, opaqueTile(w.record));
}

[shader("compute")]
[numthreads(256, 1, 1)]
void coverage_joined(uint3 group : SV_GroupID, uint q : SV_GroupIndex) { joinedTile<false>(group, q); }

[shader("compute")]
[numthreads(256, 1, 1)]
void coverage_joined_flat(uint3 group : SV_GroupID, uint q : SV_GroupIndex) { joinedTile<true>(group, q); }
