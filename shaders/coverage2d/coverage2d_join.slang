// What is even in a lean tile (coverage2d_lean.slang), laid before the tile is: between two of its rough layers (images, forms,
// edges) lie gradients, glows, grades and washes, however many, and all of them together are as even as each alone. So one group of
// 25 points goes through the tile's list once and lays them. What is left for a pixel is a short program: its rough layers, and
// between them what the even ones come to, as a colour or as what it does to the colour below. A further even layer then costs a
// tile 25 points, and a pixel nothing. What isn't even there after all is laid the same way at each of the tile's 256 pixels, once
// for all kernels that read it. Part of coverage2d_levels.slang.
//
//   coverage_join   a tile of the lists that `coverage_few` draws, by 32 lanes: writes its program and puts it on the list of
//                   those (J_LISTS), or, where it has too many layers, on that of `coverage_few`'s own. What all programs
//                   together take is counted whether there is room or not, so that the count is the same in whatever order the
//                   tiles come: the last group sees by it whether they are drawn so at all, or every tile as it is
//   coverage_joined draws the first list, 256 lanes a tile, but for its complex pixels, which coverage_joined_complex draws, a lane
//                   each: groups of 32 that a third list has
static const uint kOps = 32u, kSets = 16u, kMostJoined = 64u;
static const uint OP_WORDS = 8u;  // what and where: P_* | blend << 4 | opaque << 8 | edged << 9 | place << 16; 1 + the set that it is multiplied by; what it lets through; -;
                                  // and four of its own: a colour, an end, a made paint's number, or an image's row, low0, low1, until | first << 8 | rows << 16
static const uint EVEN_ROOM = 85u, kPoints = 25u;  // five values a row of the tile, and a seventeenth row; the points are at pixels 0, 4, 8, 12 and 16
static const uint P_LINE = 8u, P_BENT = 9u;
//   P_SOFT   a set; P_LINE and P_BENT are laid onto what is opaque
//   P_LINE   sets a, b: a colour c below comes to a + b c
//   P_BENT   of an overlay and what follows it, which bends at a half: a, b / 2 and u / 4 + 1/2, for a + b c + u max(c - 1/2, 0)
static const float kJoinedOff = 0.002f;
static const uint kNowhere = 0xFFFFFFFFu;
static const uint kMostGroups = 65535u;  // that every device takes in one dispatch

uint* joinedAt(uint word) { return (uint*)g.products + word; }
uint* programsAt() { return joinedAt(J_LISTS + J_LISTED * g.begin); }
uint2* roughOf(uint n) { return (uint2*)(programsAt() + J_PROGRAMS(g.begin)) + kPixels * n; }  // a set of all a tile's pixels
uint4* programOf(uint slot) { return (uint4*)programsAt() + joinedAt(J_LISTS + 4u * g.begin + slot)[0]; }
uint2* setsOf(uint4* program, uint ops) { return (uint2*)(program + (1u + 2u * ops)); }

groupshared uint sWhat[kMostJoined], sRef[kMostJoined];
groupshared uint4 sImage[kMostJoined];  // low0, low1, until | first << 8 | rows << 16
groupshared uint2 sSets[kSets * kPoints];
groupshared uint4 sProgram[2u * kOps];
groupshared uint2 sFrom[kSets];  // of the sets, the entries that they come from
groupshared uint2 sNeeded;  // the entries that the rough sets come from
groupshared uint sBent[kSets];  // of the sets, whether 25 points say too little
groupshared uint sRounds;
groupshared uint sNot, sMade, sAt, sRough;  // whether the tile has too many layers; ops | sets << 16; where its program goes, or kNowhere; which sets are of pixels | the first << kSets

struct Joined {
    uint k, tile, round;  // 0: point `k`; from 1 on pixel 32 (round - 1) + k, of the rough sets alone
    uint2 from;            // the entries of the present run
    uint ops, sets, room, images;  // written so far; the images' room, and by op which they are
    uint opaque, masks;    // by level, the present one's the lowest bit: whether all it has is opaque; whether it is a mask
    uint run, lone, form;  // even layers since the last op; the entry, where it is one alone; P_SOFT, P_LINE or P_BENT
    float4 a, b;
    float3 u;
    float4 single;            // that entry's colour; and that of the one rough thing of a group

    float4 at(uint j) {
        const uint what = sWhat[j];
        const Row row = rowOf(sRef[j]);
        if ((what & 15u) == P_PLAIN) return float4(row.color) * asfloat(0x33800000u);
        const uint2 corner = pixelOf(tile, 0u);
        float4 c = float4(leanAt(row, corner + (round == 0u ? 4u * uint2(k % 5u, k / 5u) : uint2(k & 15u, 2u * round - 2u + (k >> 4))))) * asfloat(0x33800000u);
        if ((what & 256u) != 0u) c.w = 1.0f;
        return c;
    }
    bool isEven(uint j) { return (sWhat[j] & 512u) == 0u && (sWhat[j] & 15u) <= P_SOFT; }
    [mutating] uint put(float4 c, uint2 of) {
        if (round != 0u) {
            const uint below = sRough & ((1u << (sets & 15u)) - 1u);
            if (((sRough >> sets) & 1u) != 0u) roughOf((sRough >> kSets) + countbits(below))[32u * round - 32u + k] = packed16(c);
        } else if (sets < kSets) {
            sSets[sets * kPoints + k] = packed16(c);
            if (k == 0u) sFrom[sets] = of;
        }
        return sets++;
    }
    [mutating] void op(uint what, uint by, float keep, uint4 own) {
        if (k == 0u && round == 0u && ops < kOps) sProgram[2u * ops] = uint4(what, by, asuint(keep), 0u), sProgram[2u * ops + 1u] = own;
        ++ops;
    }
    // An entry as it is, of the colour `c` where it has points.
    [mutating] void drawn(uint j, uint what, uint by, float4 c, uint2 of) {
        const uint kind = what & 15u, ref = sRef[j];
        if (kind == P_SOFT) {
            const uint set = put(c, of);
            op(what | set << 16, by, 0.0f, uint4(0u));
        } else if (kind == P_IMAGE) {
            if (ops < 32u) images |= 1u << ops;
            op(what | room << 16, by, 0.0f, uint4(ref, sImage[j].xyz));
            room += IMAGE_HEAD + 16u * (sImage[j].z >> 16);
        } else if (kind == P_PLAIN) {
            const Row row = rowOf(ref);
            op(what, by, solidOf(row.color, row.keep(), row.what()).keep.x, asuint(float4(row.color) * asfloat(0x33800000u)));
        } else if (kind == P_CLOSE) op(what, by, 0.0f, ((uint4*)(g.paints + g.ends))[ref]);
        else op(what, by, 0.0f, uint4(ref, 0u, 0u, 0u));
    }
    [mutating] void end() {
        if (run == 0u) return;
        if (run == 1u && lone < kMostJoined) drawn(lone, sWhat[lone], 0u, single, from);
        else {
            const uint set = put(a, from);
            if (form != P_SOFT) put(form == P_BENT ? 0.5f * b : b, from);
            if (form == P_BENT) put(float4(0.25f * u + 0.5f, 0.0f), from);
            op(form | set << 16, 0u, 0.0f, uint4(0u));
        }
        run = 0u;
    }
    // Whether an even layer can join others. (An overlay begins a run, whose bend then lies where the colour below is a half.)
    bool takes(uint mode) { return mode == BLEND_NORMAL || ((opaque & 1u) != 0u && (mode == BLEND_SCREEN || mode == BLEND_MULTIPLY || mode == BLEND_OVERLAY || mode == BLEND_ATOP)); }
    [mutating] void lay(uint mode, float4 c, uint j, uint2 of) {
        if (mode == BLEND_OVERLAY) end();
        if (run == 0u) a = float4(0.0f), b = float4(1.0f), u = float3(0.0f), form = P_SOFT, from = uint2(0u);
        lone = run == 0u ? j : kMostJoined;
        single = c;
        from |= of;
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
    // Its end, or 0; and that thing, or 0.
    uint whole(uint j, uint count, out uint thing) {
        uint things = 0u, last = 0u;
        bool beside = false, masked = false;
        thing = 0u;
        [loop] for (uint i = j + 1u; i < count; ++i) {
            const uint kind = sWhat[i] & 15u;
            if (kind == P_CLOSE) last = i;
            if (kind == P_CLOSE || kind == P_OPEN) break;
            if (kind == P_MASK) masked = true;
            else if (!isEven(i)) things += masked ? 2u : 1u, thing = i;
            else if (!masked) beside = true;
        }
        if (last == 0u || things > 1u) return 0u;
        if (things == 1u) return beside || ((sWhat[thing] >> 4) & 15u) != BLEND_NORMAL ? 0u : last;
        return takes(endOfEntry(last).blend) ? last : 0u;
    }
    End endOfEntry(uint j) { return endBy(((uint4*)(g.paints + g.ends))[sRef[j]]); }
    // `at` stands here once: it is most of the kernel's code.
    [mutating] void go(uint count) {
        ops = sets = room = images = run = masks = 0u;
        from = uint2(0u);
        opaque = uint(based());
        uint last = 0u, thing = 0u;  // of the group that is taken whole
        uint2 inside_ = uint2(0u);
        bool masked = false;
        float4 on = float4(0.0f), child = on;
        [loop] for (uint i = 0u; i < count; ++i) {
            const uint j = min(i, count - 1u);  // for lavapipe, as in paintsOf
            const uint what = sWhat[j], kind = what & 15u, mode = (what >> 4) & 15u;
            float4 c = float4(0.0f);
            const uint2 own = j < 32u ? uint2(1u << j, 0u) : uint2(0u, 1u << (j - 32u));
            if (kind <= P_SOFT && (round == 0u || any((sNeeded & own) != 0u))) c = at(j);
            if (last != 0u) {
                inside_ |= own;
                if (kind == P_MASK) child = on, on = float4(0.0f), masked = true;
                else if (j == thing) single = c;
                else if (j != last) on = blendUnits(mode, on, c);
                else {
                    const End e = endOfEntry(last);
                    const float seen = (!masked ? 1.0f : e.luminance ? (on.x * (13933.0f / 65536.0f) + on.y * (46871.0f / 65536.0f)) + on.z * (4732.0f / 65536.0f) : on.w) * e.opacity;
                    if (thing == 0u) lay(e.blend, (masked ? child : on) * seen, kMostJoined, inside_);
                    else {
                        const uint by = put(float4(seen), inside_);
                        drawn(thing, (sWhat[thing] & ~0xF0u) | e.blend << 4, by + 1u, single, inside_);
                        if (e.blend == BLEND_SCALE) opaque &= ~1u;
                    }
                    last = 0u;
                }
                continue;
            }
            if (kind == P_OPEN) {
                last = whole(j, count, thing);
                if (last != 0u) {
                    if (thing != 0u) end();
                    on = child = float4(0.0f), masked = false, inside_ = uint2(0u);
                    continue;
                }
            }
            if (kind <= P_SOFT && isEven(j) && takes(mode)) lay(mode, c, j, own);
            else {
                end();
                drawn(j, what, 0u, c, own);
                if (kind == P_OPEN || kind == P_MASK) opaque <<= 1u, masks = masks << 1u | uint(kind == P_MASK);
                else if (kind == P_CLOSE) {
                    const uint levels = 1u + (masks & 1u);
                    opaque >>= levels, masks >>= levels;
                    if (endOfEntry(j).blend == BLEND_SCALE) opaque &= ~1u;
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
    [ForceUnroll] for (uint i = 0u; i < J_LISTS; ++i) joinedAt(i)[0] = i < J_ROUGH && i % 3u != 0u ? 1u : 0u;
}

uint countOf(uint word) {
    uint v;
    InterlockedAdd(joinedAt(word)[0], 0u, v);
    return v;
}
// By the last group: who draws the first list.
void joinedArgs() {
    const uint tiles = countOf(0u), parts = countOf(J_PARTS);
    const bool room = countOf(J_ROUGH) <= J_MOST_ROUGH(g.begin) && countOf(J_TAKEN) <= J_PROGRAMS(g.begin) / 4u && parts <= kMostGroups;
    joinedAt(0u)[0] = room ? tiles : 0u;
    joinedAt(6u)[0] = room ? parts : 0u;
    joinedAt(9u)[0] = countOf(3u);
    joinedAt(12u)[0] = joinedAt(15u)[0] = room ? 0u : tiles;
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
            } else if (what == P_SOFT && !mayBeSoft(row, corner)) what |= 1024u;
            what |= PAINT_BLEND(paint) << 4 | ((paint & PAINT_OPAQUE) != 0u ? 256u : 0u) | (entry >> 31) << 9;
        }
        sWhat[i] = what;
        sRef[i] = ref;
    }
    GroupMemoryBarrierWithGroupSync();
    uint images = 0u, room = 0u, holds = 0u, rounds = sNot == 0u ? 1u : 0u;
    bool stays = sNot != 0u;  // the tile, as it is: lane 0 finds that out, and says so once (lavapipe goes on with what it read before the loop)
    if (lane == 0u) sMade = 0u, sRounds = 1u;
    if (lane < kSets) sBent[lane] = 0u;
    // `go` stands here once too.
    [loop] for (uint round = 0u; round < rounds; ++round) {
        if (round != 0u || lane < kPoints) {
            Joined all;
            all.k = lane, all.tile = tile, all.round = round;
            all.go(count);
            if (round == 0u) images = all.images, room = all.room;
            if (round == 0u && lane == 0u) {
                sMade = min(all.ops, kOps) | min(all.sets, kSets) << 16;
                if (all.ops > kOps || all.sets > kSets || all.room > kPool) stays = true;
            }
        }
        GroupMemoryBarrierWithGroupSync();
        [loop] for (uint i = lane; i < (round == 0u ? 20u * (sMade >> 16) : 0u); i += 32u) {  // the third differences along the points' lines, which a quadratic has none of
            const uint l = i / 20u, m = i - 20u * l, line = (m >> 1) % 5u, begin = m & 1u, along = m < 10u ? 1u : 5u;
            const uint at = kPoints * l + line * (6u - along) + begin * along;
            const float4 d = (unpacked16(sSets[at]) - unpacked16(sSets[at + 3u * along])) - 3.0f * (unpacked16(sSets[at + along]) - unpacked16(sSets[at + 2u * along]));
            if (any(abs(d) > kJoinedOff * 65535.0f)) InterlockedOr(sBent[l], 1u);
        }
        GroupMemoryBarrierWithGroupSync();
        if (round == 0u && lane == 0u && !stays) {
            const uint sets = sMade >> 16;
            holds = min(sets, (kPool - room) / EVEN_ROOM);  // that a group which draws the tile has room for: of the others a pixel reads the points
            uint rough = 0u;
            uint2 wild = uint2(0u), needed = uint2(0u);
            [loop] for (uint i = 0u; i < count; ++i)
                if ((sWhat[i] & 1024u) != 0u) wild |= i < 32u ? uint2(1u << i, 0u) : uint2(0u, 1u << (i - 32u));
            [loop] for (uint l = 0u; l < sets; ++l) {
                if (sBent[l] != 0u || any((sFrom[l] & wild) != 0u)) rough |= 1u << l;
                if (((rough >> l) & 1u) != 0u) needed |= sFrom[l];
            }
            sNeeded = needed;
            const uint n = countbits(rough);
            uint at = 0u;
            if (n != 0u) InterlockedAdd(joinedAt(J_ROUGH)[0], n, at);
            sRough = rough | at << kSets;
            if (n != 0u && at + n <= J_MOST_ROUGH(g.begin)) sRounds = 9u;
        }
        GroupMemoryBarrierWithGroupSync();
        rounds = sRounds;
    }
    const uint ops = sMade & 0xFFFFu, sets = sMade >> 16;
    GroupMemoryBarrierWithGroupSync();
    if (lane == 0u) {
        uint parts = 0u, at = 0u;  // of 32 of its complex pixels, a group each
        if (first != 2u) [ForceUnroll] for (uint k = 0u; k < 8u; ++k) parts += countbits(record[2u + k]);
        parts = (parts + 31u) / 32u;
        const uint list = stays ? 1u : 0u;
        uint slot, from = kNowhere;
        InterlockedAdd(joinedAt(3u * list)[0], 1u, slot);
        uint* to = joinedAt(J_LISTS + 2u * (list * g.begin + slot));
        to[0] = tile;
        to[1] = pair[1];
        InterlockedMax(joinedAt(stays ? 11u : 17u)[0], parts);
        if (!stays) {
            const uint size = 1u + 2u * ops + (kPoints * sets + 1u) / 2u;  // in fours of words
            InterlockedAdd(joinedAt(J_TAKEN)[0], size, from);
            InterlockedAdd(joinedAt(J_PARTS)[0], parts, at);
            if (4u * (from + size) > J_PROGRAMS(g.begin) || at + parts > kMostGroups) from = kNowhere;
        }
        if (from != kNowhere) {
            joinedAt(J_LISTS + 4u * g.begin + slot)[0] = from;
            ((uint4*)programsAt())[from] = uint4(ops, sets | holds << 16, images, sRough);
            [loop] for (uint k = 0u; k < parts; ++k) joinedAt(J_LISTS + 5u * g.begin + at + k)[0] = slot | k << 24;
        }
        sAt = from;
        AllMemoryBarrier();
        uint before;
        InterlockedAdd(joinedAt(J_DONE)[0], 1u, before);
        AllMemoryBarrier();
        if (before + 1u == g.tiles[3u * J_LEAN] + g.tiles[3u * J_LEAN_MADE]) joinedArgs();
    }
    GroupMemoryBarrierWithGroupSync();
    if (sAt == kNowhere) return;
    uint4* program = (uint4*)programsAt() + sAt;
    [loop] for (uint i = lane; i < 2u * ops; i += 32u) program[1u + i] = sProgram[i];
    uint2* values = setsOf(program, ops);
    [loop] for (uint i = lane; i < kPoints * sets; i += 32u) values[i] = sSets[i];
}

// The pixels' side.
groupshared uint4 sOps[2u * kOps];
static uint rough_, held_;  // of the tile: sRough, and how many sets the group holds
static uint2* sets_;
// A set at a pixel, of 65535ths: by the tile's program,
float4 evenThere(uint set, uint q) {
    if (((rough_ >> set) & 1u) != 0u) return unpacked16(roughOf((rough_ >> kSets) + countbits(rough_ & ((1u << set) - 1u)))[q]);
    const uint2 at = uint2(q & 15u, q >> 4);
    const float3 across = softWeights(at.x & 7u), down = softWeights(at.y & 7u);
    uint2* from = sets_ + (kPoints * set + 10u * (at.y >> 3) + 2u * (at.x >> 3));
    float4 sum = float4(0.0f);
    [ForceUnroll] for (uint y = 0u; y < 3u; ++y)
        sum += down[y] * ((across.x * unpacked16(from[5u * y]) + across.y * unpacked16(from[5u * y + 1u])) + across.z * unpacked16(from[5u * y + 2u]));
    return sum;
}
// and by what the group holds of it.
float4 evenRaw(uint set, uint q) {
    if (set >= held_ || ((rough_ >> set) & 1u) != 0u) return evenThere(set, q);
    const uint at = EVEN_ROOM * set + 5u * (q >> 4) + 2u * ((q >> 3) & 1u);
    const float3 along = softWeights(q & 7u);
    return (along.x * heldRaw(at) + along.y * heldRaw(at + 1u)) + along.z * heldRaw(at + 2u);
}
float4 evenOf(float4 raw, bool opaque) {
    float4 c = raw * kHeld;
    if (opaque) c.w = 1.0f;
    c = clamp(c, float4(0.0f), float4(1.0f));
    return float4(min(c.xyz, float3(c.w)), c.w);
}
void joinedTile<let FLAT : bool>(uint3 group, uint q) {
    if (elsewhere(group)) return;
    const uint slot = slotOf(group);
    let pair = joinedAt(J_LISTS + 2u * slot);
    const uint tile = pair[0];
    const uint2 corner = pixelOf(tile, 0u), p = pixelOf(tile, q);
    uint4* program = programOf(slot);
    const uint3 head = program[0].xyz;
    rough_ = program[0].w;
    const uint ops = head.x, sets = head.y >> 16, images = head.z, beyond = EVEN_ROOM * sets;  // `sets`: that are held
    held_ = sets;
    sets_ = setsOf(program, ops);
    ++program;
    if (q < 2u * ops) sOps[q] = program[q];
    [loop] for (uint n = q; n < kPoints * sets; n += 256u) {
        const uint k = n % kPoints;
        sPool[EVEN_ROOM * (n / kPoints) + 20u * (k / 5u) + k % 5u] = sets_[n];
    }
    [loop] for (uint n = q; n < 32u * countbits(images); n += 256u) {  // along each image's two axes
        const uint j = nthSetBit(images, n >> 5), at = beyond + placeIn(program[2u * j].x), axis = 1u - ((n >> 4) & 1u), i = n & 15u;
        const uint4 own = program[2u * j + 1u];
        const Row row = rowOf(own.x);
        uint4* place = g.places + row.at();
        const ImageLine line = ImageLine(place, axis);
        const uint begin = axis == 0u ? corner.x : corner.y;
        const ImageAxis a = line.at(int(begin + i) << 8);
        holdWhole(at + IMAGE_ACROSS * (1u - axis) + 2u * i, asuint(a.weights));
        if ((i & 1u) == 0u) {  // one lane writes both of a pair, as in coverage2d_lean.slang's paintsOf: Metal reads and writes back the whole of it
            uint2 cells;
            [unroll] for (uint c = 0u; c < 2u; ++c) {
                const uint cell = c == 0u ? uint(a.cell) : uint(line.at(int(begin + i + c) << 8).cell);
                cells[c] = axis == 0u ? cell : i + c < (own.w & 255u) ? cell - own.y : ((own.w >> 8) & 255u) + (cell - own.z);
            }
            sPool[at + IMAGE_FIRSTS + 8u * (1u - axis) + (i >> 1)] = cells;
        }
        if ((n & 31u) == 0u) holdWhole(at + IMAGE_TINT, row.color), holdWhole(at + IMAGE_MORE, place[0]);
    }
    GroupMemoryBarrierWithGroupSync();
    [loop] for (uint n = q; n < 60u * sets; n += 256u) {  // the rows between the points'
        const uint l = n / 60u, m = n - 60u * l, y = 4u * (m / 15u) + (m / 5u) % 3u + 1u, at = EVEN_ROOM * l, of = at + 40u * (y >> 3) + m % 5u;
        const float3 w = softWeights(y & 7u);
        sPool[at + 5u * y + m % 5u] = packed16(((w.x * heldRaw(of) + w.y * heldRaw(of + 20u)) + w.z * heldRaw(of + 40u)) * kHeld);
    }
    [loop] for (uint m = images; m != 0u; m &= m - 1u) {
        const uint j = firstbitlow(m) & 31u, at = min(beyond + placeIn(sOps[2u * j].x), kPool - IMAGE_HEAD), i = q & 15u;
        const uint4 own = sOps[2u * j + 1u], more = heldWhole(at + IMAGE_MORE);
        const float4 weights = asfloat(heldWhole(at + IMAGE_ACROSS + 2u * i));
        uint* copy = addressOf(more.xy) + sPool[at + IMAGE_FIRSTS + 8u + (i >> 1)][i & 1u];
        [loop] for (uint r = q >> 4; r < (own.w >> 16); r += 16u) {
            const uint first = (own.w >> 8) & 255u, of = r < first ? own.y + r : own.z + (r - first);
            holdAlong(at + IMAGE_HEAD + 16u * r + i, imageAlong(copy + of * more.z, weights));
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
            if (kind == P_SOFT) c = evenOf(evenRaw(set, q), (word.x & 256u) != 0u);
            else if (kind == P_IMAGE) c = imageIn(beyond + set, q);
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

// The same of an image's texels.
float4 imageThere(Row row, uint2 p) {
    uint4* place = g.places + row.at();
    const uint4 head = place[0];
    const ImageAxis x = ImageLine(place, 0u).at(int(p.x) << 8), y = ImageLine(place, 1u).at(int(p.y) << 8);
    uint* copy = addressOf(head.xy) + x.cell;
    float4 sum = float4(0.0f);
    [loop] for (uint k = 0u; k < 4u; ++k) sum += y.weights[k] * imageAlong(copy + (uint(y.cell) + k) * head.z, x.weights);
    return imageUnits(sum, head[IMAGE_FLAGS], asfloat(row.color));
}

// Fragments (coverage2d_paint.slang), in binary32, of a level.
struct Pieces {
    uint2 mask[kFragments];
    float4 color[kFragments];
    float4 keep;
    [mutating] void reset(float4 c, float let) {
        [ForceUnroll] for (uint f = 0u; f < kFragments; ++f) mask[f] = uint2(f == 0u ? 0xFFFFFFFFu : 0u), color[f] = f == 0u ? c : float4(0.0f);
        keep = float4(let);
    }
    [mutating] void whole(uint2 m, float4 c) {
        uint used = 0u, same = 0u, best = 0u;
        float least = 1.0e9f;
        [ForceUnroll] for (uint f = 0u; f < kFragments; ++f) {
            mask[f] &= ~m;
            if (!any2(mask[f])) continue;
            const float4 e = color[f] - c;
            const float d = dot(e, e);
            used |= 1u << f;
            if (d < least) least = d, best = f;
        }
        const uint spare = ~used & ((1u << kFragments) - 1u);
        const bool fresh = least != 0.0f && spare != 0u;
        const uint to = fresh ? firstbitlow(spare) : best;
        const float n = float(bitsOf(m));
        [ForceUnroll] for (uint f = 0u; f < kFragments; ++f)
            if (f == to) {
                if (fresh) color[f] = c;
                else if (least != 0.0f) {
                    const float of = float(bitsOf(mask[f]));
                    color[f] = (color[f] * of + c * n) / (of + n);
                }
                mask[f] |= m;
            }
    }
    [mutating] void lay(uint2 m, uint mode, float4 c) {
        if (mode == BLEND_NORMAL && c.w >= 1.0f) {
            whole(m, c);
            return;
        }
        uint taken = 0u;
        [ForceUnroll] for (uint f = 0u; f < kFragments; ++f)
            if (any2(mask[f])) taken |= 1u << f;
        [loop] for (uint left = taken; left != 0u; left &= left - 1u) {
            const uint i = firstbitlow(left);
            uint2 of = uint2(0u);
            float4 below = float4(0.0f);
            [ForceUnroll] for (uint f = 0u; f < kFragments; ++f)
                if (f == i) of = mask[f], below = color[f];
            const uint2 in_ = of & m, out_ = of & ~m;
            if (!any2(in_)) continue;
            float4 laid = blendUnits(mode, below, c);
            uint to = i;
            if (any2(out_)) {
                const uint spare = ~taken & ((1u << kFragments) - 1u);
                if (spare != 0u) {
                    to = firstbitlow(spare);
                    taken |= 1u << to;
                    of = in_;
                } else {
                    const float n = float(bitsOf(in_)), rest = float(bitsOf(out_));
                    laid = (below * rest + laid * n) / (rest + n);
                }
            }
            [ForceUnroll] for (uint f = 0u; f < kFragments; ++f) {
                if (f == to) mask[f] = of, color[f] = laid;
                else if (f == i) mask[f] = out_;
            }
        }
    }
    float4 mean() {
        float4 sum = float4(0.0f);
        [ForceUnroll] for (uint f = 0u; f < kFragments; ++f) {
            const uint n = bitsOf(mask[f]);
            if (n == 64u) return color[f];
#ifdef LIGHT
            if (n != 0u) sum += float(n) * lightOf(color[f]);
        }
        return clamp(unlightOf(sum * (1.0f / 64.0f)), float4(0.0f), float4(1.0f));
#else
            sum += float(n) * color[f];
        }
        return sum * (1.0f / 64.0f);
#endif
    }
};
float4 lets(uint bits, float4 let) { return select(bool4((bits & 1u) != 0u, (bits & 2u) != 0u, (bits & 4u) != 0u, (bits & 8u) != 0u), let, float4(1.0f)); }

void joinedPieces<let FLAT : bool>(uint3 group, uint lane) {
    const uint word_ = joinedAt(g.list)[group.x], slot = word_ & 0xFFFFFFu;
    let pair = joinedAt(J_LISTS + 2u * slot);
    const uint tile = pair[0];
    const ComplexPixels pixels = ComplexPixels(g.words + pair[1]);
    const uint n = 32u * (word_ >> 24) + lane;
    if (n >= pixels.total) return;
    const uint q = pixels.at(n);
    const uint2 p = pixelOf(tile, q);
    if (!inside(p)) return;
    Walk w = Walk(pair[1], q);
    uint4* program = programOf(slot);
    const uint ops = program[0].x;
    rough_ = program[0].w;
    sets_ = setsOf(program, ops);
    ++program;
    Pieces top, below[kMostBelow + 1u];  // the last that ended stands above the present one
    top.reset(unitOf(baseColor()), based() ? 0.0f : 1.0f);
    uint depth = 0u, masks = 0u;
    [loop] for (uint i = 0u; i < ops; ++i) {
        const uint4 word = program[2u * i], own = program[2u * i + 1u];
        const uint kind = word.x & 15u, set = word.x >> 16;
        if (kind == P_OPEN || kind == P_MASK) {
            below[depth++] = top;
            masks = masks << 1u | uint(kind == P_MASK);
            top.reset(float4(0.0f), 1.0f);
            continue;
        }
        if (kind == P_LINE || kind == P_BENT) {
            const float3 a = kHeld * evenThere(set, q).xyz, b = (kind == P_BENT ? 2.0f * kHeld : kHeld) * evenThere(set + 1u, q).xyz;
            const float3 u = kind == P_BENT ? 4.0f * kHeld * evenThere(set + 2u, q).xyz - 2.0f : float3(0.0f);
            [ForceUnroll] for (uint f = 0u; f < kFragments; ++f)
                top.color[f] = float4(clamp((a + b * top.color[f].xyz) + u * max(top.color[f].xyz - 0.5f, float3(0.0f)), float3(0.0f), float3(1.0f)), 1.0f);
            top.keep = float4(0.0f);
            continue;
        }
        // Steps 0 to 5 are a mask's fragments, 6 to 11 those of the level that ends; a draw is the last alone.
        uint step = 11u, mode = (word.x >> 4) & 15u;
        uint2 m = uint2(0xFFFFFFFFu);
        float4 c = float4(0.0f), let = float4(1.0f);
        End e;
        if (kind == P_CLOSE) e = endBy(own), step = (masks & 1u) != 0u ? 0u : 6u;
        else {
            const uint hit = w.next((word.x & 512u) << 22);
            if (hit == 0u) continue;
            if (hit != 1u) m = uint2(w.record[hit], w.record[hit + 1u]);
            if (kind == P_SOFT) c = evenOf(evenThere(set, q), (word.x & 256u) != 0u);
            else if (kind == P_IMAGE) c = imageThere(rowOf(own.x), p);
            else if (kind == P_MADE) c = madeAt(own.x, q, (word.x & 256u) != 0u);
            else c = asfloat(own);
            if (word.y != 0u) c *= kHeld * evenThere(word.y - 1u, q).x;
            if (!any2(m) || (kind != P_PLAIN && all(c == 0.0f))) continue;
            if (!FLAT) top.keep *= lets(hit != 1u ? pointBits(m) : 15u, float4(kind == P_PLAIN && word.y == 0u ? asfloat(word.z) : BLEND_KEEPS(mode) ? 1.0f : 1.0f - c.w));
        }
        [loop] for (; step < 12u; ++step) {
            if (kind == P_CLOSE) {
                if (step == 0u || step == 6u) {
                    if (!FLAT && step == 0u && !e.luminance) let = 1.0f - top.keep;
                    const float4 kept = top.keep;
                    below[depth] = top;
                    top = below[--depth];
                    masks >>= 1u;
                    if (step == 6u) {
                        mode = e.blend;
                        if (!FLAT && !BLEND_KEEPS(mode)) top.keep *= 1.0f - (1.0f - kept) * let * e.opacity;
                    } else mode = BLEND_SCALE;
                }
                m = below[depth + 1u].mask[step % 6u];
                c = below[depth + 1u].color[step % 6u];
                if (step < 6u) {
                    const float seen = e.luminance ? (c.x * (13933.0f / 65536.0f) + c.y * (46871.0f / 65536.0f)) + c.z * (4732.0f / 65536.0f) : c.w;
                    if (!FLAT && e.luminance) let *= lets(pointBits(m), float4(seen));
                    if (seen >= 1.0f) continue;
                    c = float4(seen);
                } else {
                    c *= e.opacity;
                    if (all(c == 0.0f)) continue;
                }
                if (!any2(m)) continue;
            }
            top.lay(m, mode, c);
        }
    }
    store<false>(tile, q, p, recordOf(uint4(top.mean() * 16777216.0f + 0.5f), FLAT ? float4(0.0f) : top.keep), 0u, opaqueTile(w.record));
}

[shader("compute")]
[numthreads(32, 1, 1)]
void coverage_joined_complex(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) { joinedPieces<false>(group, lane); }

[shader("compute")]
[numthreads(32, 1, 1)]
void coverage_joined_complex_flat(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) { joinedPieces<true>(group, lane); }
