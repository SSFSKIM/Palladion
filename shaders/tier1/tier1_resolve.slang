// Tier 1's fused resolve (variant abuf_px_cs; tier1_opaque.slang states the whole path): the lists and
// the opaque pass in, Y10 out.
#include "tier1_list.slang"

// The fused resolve: the lists and the opaque pass in, Y10 out.
struct ResolveParams {
    Texture2DMS<float4> opaqueColor;   // rgb: radiance or display colour; a: 1 SceneReferred, 0 DisplayReferred
    Texture2DMS<uint> opaqueDraw;      // draw index + 1, 0 where nothing opaque is drawn
    Texture2DMS<float> opaqueDepth;
    StructuredBuffer<uint> heads;
    StructuredBuffer<uint> nodes;
    StructuredBuffer<uint> entities;   // the entity table, by entitySlot (read for the entity output only)
    RWStructuredBuffer<Atomic<uint>> counters;  // [0] unresolved pixels asked for, [1] most layers at a sample,
                                                // [2] non-zero when some pixel's list is longer than kMaxWalk
    RWStructuredBuffer<uint> store;    // per unresolved pixel, per sample: O.rg, O.b | W, S.rg, S.b (halves)
    // Y10's textures, write-only: slangc 2026.23 fences every write to a read-write texture on Metal
    // (twice per store), which cost the resolve about 6 ms at 8 steps on W-3d (K6.d, K6.f).
    WTexture2D<float4> outOW;          // rgba16f: O3, W3
    WTexture2D<float4> outS;           // rgba16f: S3, 0
    WTexture2D<uint> outEdge;          // r32uint: 0 samples equal, else 1 + the pixel's index in the store
    WTexture2D<uint> outEntity;        // r32uint: FD5 at sample 0, 0 for none
    WTexture2D<float> outDepth;        // r32f: the opaque depth at sample 0 (reversed: 0 far)
#ifdef DIRECT
    StructuredBuffer<uint4> tiles;
    RWStructuredBuffer<float4> runOW;
    RWStructuredBuffer<float4> runS;
#endif
};
ParameterBlock<ResolveParams> gRes;

// ---- the fused resolve ------------------------------------------------------------------------

static const int kReg = 8;         // lists up to this length sort in registers; longer ones by repeated selection

bool readNode(uint n, uint s, out Frag f, out uint next) {
    uint b = n * 8;
    next = gRes.nodes[b];
    float zc = asfloat(gRes.nodes[b + 1]);
    float2 dz = float2(asfloat(gRes.nodes[b + 2]), asfloat(gRes.nodes[b + 3]));
    f.z = sampleDepthAt(zc, dz, s);
    f.id = gRes.nodes[b + 4];
    f.rg = gRes.nodes[b + 5];
    f.ba = gRes.nodes[b + 6];
    return ((gRes.nodes[b + 7] >> s) & 1u) != 0;
}

// Composites sample s of the list at `head` front to back into acc; returns the layers composited.
// Sorted in registers (every index constant after unrolling) up to kReg fragments, else by repeated
// selection of the frontmost fragment behind the last one, exact for any length up to kMaxWalk
// (S3 abuffer_sort.slang). `cut`: the list is longer than kMaxWalk (acc is then not the sample's).
uint compositeList(uint head, uint s, inout Acc acc, out bool cut, out bool spilled) {
    spilled=false;
    uint layers = 0;
    cut = false;
    if (head == 0) return 0;
    Frag a[kReg];
    [ForceUnroll] for (int k = 0; k < kReg; ++k) { a[k].z = 0; a[k].id = 0; a[k].rg = 0; a[k].ba = 0; }
    int n = 0;
    bool overflow = false;
    uint cur = head;
    for (int guard = 0; guard < kMaxWalk && cur != 0; ++guard) {
        Frag f;
        uint next;
        bool mine = readNode(cur, s, f, next);
        cur = next;
        if (!mine) continue;
        if (n == kReg) { overflow = true; break; }
        int pos = 0;
        [ForceUnroll] for (int k = 0; k < kReg; ++k) if (k < n && inFront(a[k], f)) ++pos;
        [ForceUnroll] for (int j = kReg - 1; j > 0; --j) if (j > pos && j <= n) a[j] = a[j - 1];
        [ForceUnroll] for (int j = 0; j < kReg; ++j) if (j == pos) a[j] = f;
        ++n;
    }
    if (!overflow) {
        if (cur != 0) { cut = true; return 0; }
        [ForceUnroll] for (int k = 0; k < kReg; ++k) {
            if (k < n && (k == 0 || !sameKey(a[k], a[k - 1]))) { under(acc, a[k]); ++layers; }
        }
        return layers;
    }
    spilled=true;
#if defined(SPLIT) || defined(ROLL)
    // Let all four samples of this pixel retire together. Nothing is stored from a partial result.
    return 0;
#else
    Frag last;
    last.z = 2.0; last.id = 0xFFFFFFFFu; last.rg = 0xFFFFFFFFu; last.ba = 0xFFFFFFFFu;
    for (int layer = 0; layer < kMaxWalk; ++layer) {
        Frag best;
        best.z = 0; best.id = 0; best.rg = 0; best.ba = 0;
        bool found = false;
        cur = head;
        for (int guard = 0; guard < kMaxWalk && cur != 0; ++guard) {
            Frag f;
            uint next;
            bool mine = readNode(cur, s, f, next);
            cur = next;
            if (!mine) continue;
            if (!inFront(last, f) || (layer > 0 && sameKey(f, last))) continue;
            if (!found || inFront(f, best)) { best = f; found = true; }
        }
        if (cur != 0) { cut = true; return layers; }
        if (!found) break;
        under(acc, best);
        ++layers;
        last = best;
    }
    return layers;
#endif
}

#if defined(SPLIT) || defined(ROLL)
// Each lane owns its ordered page. Fill the closest 16 remaining fragments in one walk.
// Continue only if this page overflowed. Entries at the same depth and key as the last
// accepted fragment of the previous page have already contributed, even across pages.
uint more(uint head,uint s,inout Acc acc,out bool cut) {
    cut=false;
    if(head==0)return 0;
    uint layers=0;
    Frag last;
    last.z=2.0; last.id=0xffffffffu; last.rg=0xffffffffu; last.ba=0xffffffffu;
#ifdef ROLL
    static const int N=8;
#else
    static const int N=16;
#endif
    for(int page=0;page<kMaxWalk/N;++page) {
        Frag a[N];
        [ForceUnroll] for(int k=0;k<N;++k) a[k]=last;
        int count=0;
        uint cur=head;
        for(int guard=0;guard<kMaxWalk && cur!=0;++guard){
            Frag f; uint next;
            bool mine=readNode(cur,s,f,next);
            cur=next;
            if(!mine || (page>0 && (!inFront(last,f) || sameKey(last,f))))continue;
            int pos=0;
            [ForceUnroll] for(int k=0;k<N;++k) if(k<count && inFront(a[k],f)) ++pos;
            [ForceUnroll] for(int k=N-1;k>0;--k) if(k>pos && k<=count) a[k]=a[k-1];
            [ForceUnroll] for(int k=0;k<N;++k) if(k==pos) a[k]=f;
            ++count;
        }
        if(cur!=0){cut=true;return 0;}
        [ForceUnroll] for(int k=0;k<N;++k) if(k<count && (k==0 || !sameKey(a[k],a[k-1]))) {under(acc,a[k]); ++layers;}
        if(count<=N)break;
        last=a[N-1];
    }
    return layers;
}
#endif

// A 32-lane group is one subgroup holding 8 pixels x 4 samples (lane = 4 x pixel + sample): the 4
// lanes of a pixel walk its list together and combine their samples by shuffles (S3 F3). Needs
// 32-wide subgroups with lanes in invocation order (Tier1Pass checks Caps::subgroupSize).
void onePixel<let Slow : bool>(int2 p) {
    uint lane = WaveGetLaneIndex();
    uint s = lane & 3u, b = lane & ~3u;

    if (p.x >= int(gScene.step.size.x)) return;  // a pixel's four lanes leave together

    Acc acc = emptyAcc();
    bool cut, spilled;
    uint pix=uint(p.y)*gScene.step.size.x+uint(p.x);
    uint layers;
#ifdef SPLIT
    if(Slow) {
        layers=more(gRes.heads[pix],s,acc,cut);
    } else {
        layers=compositeList(gRes.heads[pix],s,acc,cut,spilled);
        uint mask=WaveActiveBallot(spilled).x;
        if(((mask >> b)&15u)!=0u){
            if(s==0u){
                uint idx=gRes.counters[3].add(1u);
                gRes.counters[4u+idx].store(pix,MemoryOrder.Relaxed);
            }
            return;
        }
    }
#else
#ifdef ROLL
    layers=more(gRes.heads[pix],s,acc,cut);
#else
    layers=compositeList(gRes.heads[pix],s,acc,cut,spilled);
#endif
#endif
#ifdef CENSUS
    uint mask = WaveActiveBallot(spilled).x;
    if (s == 0 && ((mask >> b) & 15u) != 0u) gRes.counters[3].add(1u);
#endif
    if (cut) gRes.counters[2].max(1u);
    uint od = loadMS(gRes.opaqueDraw, p, int(s));
    float4 oc = od != 0u ? loadMS(gRes.opaqueColor, p, int(s)) : float4(0);
    uint4 w = endStack(acc, od, oc.rgb, oc.a > 0.5, gScene.step.background.rgb);

    float4 ow;
    float3 sm;
    bool differ;
    combineSamples(WaveReadLaneAt(w, b), WaveReadLaneAt(w, b + 1), WaveReadLaneAt(w, b + 2), WaveReadLaneAt(w, b + 3), ow, sm, differ);
    uint front0 = WaveReadLaneAt(acc.front, b);

#ifdef DIRECT
    // Zero overlay throughout the exposure: the unrounded average of the four stored
    // sample words, NOT the rounded half used for Y10's summary on mixed pixels.
    uint width = gScene.step.size.x;
    bool direct = (gScene.step.band.w & 1u) != 0u && gRes.tiles[(uint(p.y)/4u)*((width+63u)/64u)+uint(p.x)/64u].x==0u;
    uint mostDirect = WaveActiveMax(layers);
    if (WaveIsFirstLane() && mostDirect > 0) gRes.counters[1].max(mostDirect);
    if(direct) {
        if(differ) {
            ow=float4(0);
            sm=float3(0);
            [ForceUnroll] for(uint j=0;j<4;++j) {
                uint4 v=WaveReadLaneAt(w,b+j);
                ow+=0.25*float4(unpackHalf2(v.x),unpackHalf2(v.y));
                sm+=0.25*float3(unpackHalf2(v.z),unpackHalf2(v.w).x);
            }
        }
        if(s==0u) {
            uint i=uint(p.y)*width+uint(p.x);
            gRes.runOW[i]+=ow;
            gRes.runS[i]+=float4(sm,1.0);
        }
        return;
    }
#endif
    uint edge = 0;
    if (differ) {
        uint idx = 0;
        if (s == 0) idx = gRes.counters[0].add(1);
        idx = WaveReadLaneAt(idx, b);
        if (idx < gScene.step.size.w) {
            uint e = (idx * 4 + s) * 4;
            gRes.store[e + 0] = w.x;
            gRes.store[e + 1] = w.y;
            gRes.store[e + 2] = w.z;
            gRes.store[e + 3] = w.w;
            edge = idx + 1;
        }
    }
#ifndef DIRECT
    uint most = WaveActiveMax(layers);
    if (WaveIsFirstLane() && most > 0) gRes.counters[1].max(most);
#endif
    if (s == 0) {
        gRes.outOW.Store(p, ow);
        gRes.outS.Store(p, float4(sm, 0.0));
        gRes.outEdge.Store(p, edge);
        gRes.outEntity.Store(p, front0 != kNoDraw ? gRes.entities[entitySlot(front0)] : 0u);
        gRes.outDepth.Store(p, loadMS(gRes.opaqueDepth, p, 0));
    }
}

[shader("compute")]
[numthreads(32,1,1)]
void csResolve(uint3 gid : SV_GroupID) {
    onePixel<false>(int2(gid.x*8u+(WaveGetLaneIndex()>>2), gid.y+gScene.step.band.x));
}
#ifdef SPLIT
[shader("compute")]
[numthreads(32,1,1)]
void csDeep(uint3 gid : SV_GroupID) {
    uint n=gRes.counters[3].load(MemoryOrder.Relaxed);
    uint width=gScene.step.size.x;
    for(uint i=gid.x*8u+(WaveGetLaneIndex()>>2);i<n;i+=4096u*8u) {
        uint pix=gRes.counters[4u+i].load(MemoryOrder.Relaxed);
        onePixel<true>(int2(pix%width,pix/width));
    }
}
#endif
