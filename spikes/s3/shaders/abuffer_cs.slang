// s3-samples: 4 (the follow-up variants assume four samples: 4-bit masks, 4 lanes per pixel; not built for other counts)
// Follow-up round (gen-transp): the A-buffer resolve as a compute pass, fused with the per-step 3D resolve ("cs").
//
// Why compute: under sample-rate shading the 4 invocations of a pixel never share a subgroup (measured on the L4 and
// the M1 Max), so the fragment resolve walks every per-pixel list from 4 warps, and fragment warps leave ~40% of the
// warp slots unallocated (nsys GPU metrics on the L4). Here a 32-wide workgroup is one subgroup holding 8 pixels x 4
// samples: lane = 4 * pixel + sample. The 4 lanes of a pixel walk its list in lockstep (same addresses, so one request
// per node instead of four), each sorts and composites its own sample exactly as abuffer_resolve.slang does, and the
// quad combines them into the 3D resolve (resolve.slang's arithmetic, same order) written to storage textures.
// Assumes 32-wide subgroups with lanes in local-invocation order (NVIDIA, Apple GPUs); renderer checks the backend.
//
// "cs+sg" sorts with the quad instead of per lane: the walk stores the pixel's nodes in groupshared memory, each lane
// ranks a quarter of them at all four samples (rank = number of covering nodes in front, ties by walk position), scatters
// node numbers to their rank, and each lane composites its sample in rank order: no data-dependent shifting.
#include "abuffer_sort.slang"

struct CsParams {
    Texture2DMS<float4> opaque;
    Texture2DMS<uint2> opaqueEntity;
    Texture2DMS<float> opaqueDepth;
    RWStructuredBuffer<Atomic<uint>> edgeCounter;   // [0] unresolved pixels, [1] max layers at a sample (atomic max)
    RWStructuredBuffer<uint> edgeSamples;
    [format("rgba16f")] RWTexture2D<float4> outOW;
    [format("rgba16f")] RWTexture2D<float4> outS;
    [format("r32ui")] RWTexture2D<uint> outEdge;
    [format("r32ui")] RWTexture2D<uint> outEntity;
    [format("r32f")] RWTexture2D<float> outDepth;
};
ParameterBlock<CsParams> gCs;

struct CsBand { ConstantBuffer<uint4> rows; };   // x = first row of the band
ParameterBlock<CsBand> gCsBand;

uint packHalf2Cs(float a, float b) { return f32tof16(a) | (f32tof16(b) << 16); }

// Combines the quad's samples (lane b + s holds sample s) into the 3D resolve of pixel p and writes it.
void writeResolve(int2 p, uint lane, AOut a, uint layers) {
    const uint s = lane & 3u, b = lane & ~3u;
    float4 d = roundHalf(a.display), sc = roundHalf(a.scene);
    float3 op = loadMS(gCs.opaque, p, int(s)).rgb;
    float3 L = sc.rgb + (1.0 - sc.a) * op;
    float4 d0 = WaveReadLaneAt(d, b);
    float3 L0 = WaveReadLaneAt(L, b);
    float4 sumO = float4(0);
    float3 sumS = float3(0);
    bool differ = false;
    for (uint j = 0; j < 4; ++j) {
        float4 dj = WaveReadLaneAt(d, b + j);
        float3 Lj = WaveReadLaneAt(L, b + j);
        sumO += float4(dj.rgb, 1.0 - dj.a);
        sumS += (1.0 - dj.a) * Lj;
        if (j > 0 && (any(dj != d0) || any(Lj != L0))) differ = true;
    }
    uint fk = WaveReadLaneAt(a.frontKey.x, b);
    uint edge = 0;
    if (differ) {
        uint idx = 0;
        if (s == 0) idx = gCs.edgeCounter[0].add(1);
        idx = WaveReadLaneAt(idx, b);
        if (idx < gScene.step.limits.y) {
            uint e = idx * 16 + s * 4;
            gCs.edgeSamples[e + 0] = packHalf2Cs(d.r, d.g);
            gCs.edgeSamples[e + 1] = packHalf2Cs(d.b, d.a);
            gCs.edgeSamples[e + 2] = packHalf2Cs(L.r, L.g);
            gCs.edgeSamples[e + 3] = packHalf2Cs(L.b, 0.0);
            edge = idx + 1;
        }
    }
    uint maxLayers = WaveActiveMax(layers);
    if (WaveIsFirstLane() && maxLayers > 0) gCs.edgeCounter[1].max(maxLayers);
    if (s == 0) {
        gCs.outOW[p] = sumO * 0.25;
        gCs.outS[p] = float4(sumS * 0.25, 1.0);
        gCs.outEdge[p] = edge;
        uint2 oe = loadMS(gCs.opaqueEntity, p, 0);
        gCs.outEntity[p] = fk != 0xFFFFu ? gScene.draws[fk].meta.z : (oe.x | (oe.y << 16));
        gCs.outDepth[p] = loadMS(gCs.opaqueDepth, p, 0);
    }
}

int2 csPixel(uint3 gid, uint lane) { return int2(gid.x * 8 + (lane >> 2), gid.y + gCsBand.rows.x); }

[shader("compute")]
[numthreads(32, 1, 1)]
void csAResolvePixel(uint3 gid : SV_GroupID) {
    uint lane = WaveGetLaneIndex();
    int2 p = csPixel(gid, lane);
    if (p.x >= int(gScene.step.size.x)) return;   // a quad is wholly inside or outside
    uint layers;
    AOut a = resolveListCounted(p, lane & 3u, true, layers);
    writeResolve(p, lane, a, layers);
}

[shader("compute")]
[numthreads(32, 1, 1)]
void csAResolveSample(uint3 gid : SV_GroupID) {
    uint lane = WaveGetLaneIndex();
    int2 p = csPixel(gid, lane);
    if (p.x >= int(gScene.step.size.x)) return;
    uint layers;
    AOut a = resolveListCounted(p, lane & 3u, false, layers);
    writeResolve(p, lane, a, layers);
}

// ---- quad rank sort ("sg") ----------------------------------------------------------------------------------------
static const int kSG = 16;   // nodes per pixel held in groupshared memory; longer lists take the per-lane path
struct SGNode { float zc; float dzx; float dzy; uint id; uint rg; uint ba; uint m; };
groupshared SGNode gsNode[8][kSG];
groupshared uint gsOrder[8][4][kSG];

Frag sgFrag(uint px, uint t, uint s) {
    SGNode c = gsNode[px][t];
    Frag f;
    f.z = planeSample(c.zc, float2(c.dzx, c.dzy), int(s));
    f.id = c.id; f.rg = c.rg; f.ba = c.ba;
    return f;
}

[shader("compute")]
[numthreads(32, 1, 1)]
void csAResolvePixelSG(uint3 gid : SV_GroupID) {
    uint lane = WaveGetLaneIndex();
    const uint s = lane & 3u, px = lane >> 2;
    int2 p = csPixel(gid, lane);
    bool inside = p.x < int(gScene.step.size.x);
    // Walk: the quad follows the list together; lane (t & 3) stores node t.
    uint n = 0;
    bool longList = false;
    if (inside) {
        uint cur = gARes.heads[uint(p.y) * gScene.step.size.x + uint(p.x)];
        for (uint guard = 0; cur != 0 && guard < kMaxWalk; ++guard) {
            if (n == kSG) { longList = true; break; }
            uint b = cur * 8;
            uint next = gARes.nodes[b];
            if ((n & 3u) == s) {
                SGNode c;
                c.zc = asfloat(gARes.nodes[b + 1]); c.dzx = asfloat(gARes.nodes[b + 2]); c.dzy = asfloat(gARes.nodes[b + 3]);
                c.id = gARes.nodes[b + 4]; c.rg = gARes.nodes[b + 5]; c.ba = gARes.nodes[b + 6]; c.m = gARes.nodes[b + 7];
                gsNode[px][n] = c;
            }
            cur = next;
            ++n;
        }
    }
    GroupMemoryBarrierWithGroupSync();
    // Rank: lane s ranks nodes t = s, s+4, ... at every sample and scatters t to its rank in that sample's order.
    if (inside && !longList) {
        for (uint t = s; t < n; t += 4) {
            uint mt = gsNode[px][t].m;
            for (uint q = 0; q < 4; ++q) {
                if (((mt >> q) & 1u) == 0) continue;
                Frag ft = sgFrag(px, t, q);
                uint rank = 0;
                for (uint u = 0; u < n; ++u) {
                    if (u == t || ((gsNode[px][u].m >> q) & 1u) == 0) continue;
                    Frag fu = sgFrag(px, u, q);
                    if (inFront(fu, ft) || (u < t && !inFront(ft, fu))) ++rank;
                }
                gsOrder[px][q][rank] = t;
            }
        }
    }
    GroupMemoryBarrierWithGroupSync();
    if (!inside) return;
    AOut a;
    uint layers = 0;
    if (longList) {
        a = resolveListCounted(p, s, true, layers);
    } else {
        a.scene = float4(0); a.display = float4(0); a.frontKey = uint2(0xFFFFu, 0);
        uint ns = 0;
        for (uint t = 0; t < n; ++t) ns += (gsNode[px][t].m >> s) & 1u;
        Frag prev;
        for (uint r = 0; r < ns; ++r) {
            Frag f = sgFrag(px, gsOrder[px][s][r], s);
            if (r == 0 || !sameKey(f, prev)) { under(a, f); ++layers; }
            prev = f;
        }
    }
    writeResolve(p, lane, a, layers);
}
