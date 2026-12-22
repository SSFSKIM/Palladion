// Build-only experiments. B changes allocation order, not a node's
// content. The remaining variants MUST be used with the empty-list reader.
#if defined(BUILD_BATCH)
// Input BuiltIn HelperInvocation, not OpIsHelperInvocationEXT (the
// production Vulkan device does not enable shaderDemoteToHelperInvocation).
uint batchNode(BumpCounter* counter) {
#ifndef BUILD_PROBE
    bool helper = spirv_asm {
        result:$$bool = OpLoad builtin(HelperInvocation:bool);
    };
    if (helper) return 0;
#endif
    // A fragment with no live sample must not enter the allocation. Slang's
    // wave ballot maps to the active invocations in this dynamic instance.
    uint lane = WaveGetLaneIndex();
    uint bits = WaveActiveBallot(true).x;
    uint participants = bits & (0xffffu << (lane & 16u));
    uint leader = firstbitlow(participants);
    uint base = 0xffffffffu;
    if (lane == leader)
        base = bumpTakeGuarded(counter, countbits(participants) * 8u);
    // No writer takes a link through a lane which did not reconverge.
    // A missing reservation is terminal, not a shorter accepted list.
    uint present = WaveActiveBallot(true).x;
    if ((participants & present) != participants) {
        // The truncated flag is word 9 of the report (after two headers).
        ((Atomic<uint>*)counter)[9].max(1u);
        return 0;
    }
    base = WaveReadLaneAt(base, leader);
    if (bumpRefused(base)) return 0;
    if (base > counter->capacity || 8u * countbits(participants) > counter->capacity - base || (base & 7u)) {
        ((Atomic<uint>*)counter)[9].max(1u);
        return 0;
    }
    uint rank = countbits(participants & ((1u << lane) - 1u));
    return 1u + base / 8u + rank;
}
#else
// Keep shading, depth and coverage alive in C and D. A sparse sink
// selected by the value itself prevents moving the shading under a
// sampling branch. Nobody dereferences this atomic as a list head.
void buildWrite(int2 p, uint key, float4 c, DepthPlane dp, uint m) {
    uint cell = uint(p.y) * gScene.step[0].size.x + uint(p.x);
    uint z = asuint(depthAt(dp, float2(p) + 0.5));
    uint x = asuint(dp.slope.x), y = asuint(dp.slope.y);
    uint rg = packHalf2(c.r, c.g), ba = packHalf2(c.b, c.a);
#if defined(BUILD_FLOOR) || defined(BUILD_COUNTER)
    uint hash = ((rg ^ x) * 0x9e3779b9u + (ba ^ y)) ^ (z + cell + key + m);
    if ((hash >> 20) == 1u) gBuild.heads[cell].exchange(hash);
#ifdef BUILD_COUNTER
    takeNode();
#endif
#else
    uint idx = takeNode();
    if (!idx) return;
#ifdef BUILD_COMPACT
    uint prev = gBuild.heads[cell].exchange(idx);
    gBuild.heads[gScene.step[0].size.x * gScene.step[0].size.y + cell].add(1u);
    uint b = (idx - 1u) * 4u;
    gBuild.nodes[b] = prev ^ key ^ m;
    gBuild.nodes[b + 1] = z ^ x ^ y;
    gBuild.nodes[b + 2] = rg;
    gBuild.nodes[b + 3] = ba;
#else
    // F: no per-pixel atomics. G/H/I/J store the same 32-byte record
    // as A, consuming the returned link, not just issuing a store.
    uint link = cell;
#if defined(BUILD_ADJACENT) || defined(BUILD_QUAD)
    uint slot = cell;
#ifdef BUILD_QUAD
    // One 2x2 quad per 32-byte sector. Pack a lone right column
    // after the complete quads; leave a lone last row linear.
    uint2 extent = gScene.step[0].size.xy;
    uint2 q = uint2(p);
    if ((q.y | 1u) < extent.y)
        slot = (q.y & ~1u) * extent.x + 2u * (q.x & ~1u)
             + ((q.x | 1u) < extent.x ? 2u * (q.y & 1u) + (q.x & 1u) : (q.y & 1u));
#endif
    link = gBuild.heads[2u * slot].exchange(idx);
    gBuild.heads[2u * slot + 1u].add(1u);
#elif defined(BUILD_IMAGE)
    HeadImage heads = gBuild.headImage;
    InterlockedExchange(heads[uint2(p)], idx, link);
    gBuild.heads[gScene.step[0].size.x * gScene.step[0].size.y + cell].add(1u);
#elif defined(BUILD_EXCHANGE)
    link = gBuild.heads[cell].exchange(idx);
#endif
    uint b = (idx - 1u) * 8u;
    gBuild.nodes[b] = link;
    gBuild.nodes[b + 1] = z;
    gBuild.nodes[b + 2] = x;
    gBuild.nodes[b + 3] = y;
    gBuild.nodes[b + 4] = key;
    gBuild.nodes[b + 5] = rg;
    gBuild.nodes[b + 6] = ba;
    gBuild.nodes[b + 7] = m;
#endif
#endif
}
#endif
