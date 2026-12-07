// s3-samples: 4 (the follow-up variants assume four samples: 4-bit masks, 4 lanes per pixel; not built for other counts)
// Follow-up round (gen-transp): the A-buffer resolve fused with the per-step 3D resolve ("fr").
// One single-sample full-screen pass per pixel: each sample's list is sorted and composited exactly as in
// abuffer_resolve.slang, and the result goes straight into the 3D resolve (resolve.slang) instead of through the three
// 4x accumulation targets. The accumulated colours are rounded to half where the two-pass path stores them in RGBA16F
// targets, so both paths compute the same 3D resolve from the same values. The number of layers composited at a
// sample is reported through edgeCounter[1] (atomic max), which replaces the layer-count pass under "nc".
#include "abuffer_sort.slang"
#include "abuffer_slots_resolve.slang"
#include "resolve.slang"

ResolveOut fusedResolve(int2 p, bool perPixel, uint layout) {
    float4 o[4];
    float3 L[4];
    float4 sumO = float4(0);
    float3 sumS = float3(0);
    bool differ = false;
    uint fk = 0xFFFFu, maxLayers = 0;
    for (int s = 0; s < 4; ++s) {
        uint layers;
        AOut a = layout == 2 ? resolveSlots(p, uint(s), layers) : layout == 1 ? resolveListRS(p, uint(s), perPixel, layers) : resolveListCounted(p, uint(s), perPixel, layers);
        maxLayers = max(maxLayers, layers);
        float4 d = roundHalf(a.display), sc = roundHalf(a.scene);
        float3 op = loadMS(gRes.opaque, p, s).rgb;
        o[s] = d;
        L[s] = sc.rgb + (1.0 - sc.a) * op;
        sumO += float4(d.rgb, 1.0 - d.a);
        sumS += (1.0 - d.a) * L[s];
        if (s > 0 && (any(o[s] != o[0]) || any(L[s] != L[0]))) differ = true;
        if (s == 0) fk = a.frontKey.x;
    }
    ResolveOut r;
    r.ow = sumO * 0.25;
    r.s = float4(sumS * 0.25, 1.0);
    r.edge = 0;
    if (differ) {
        uint idx = gRes.edgeCounter[0].add(1);
        if (idx < gScene.step.limits.y) {
            for (int s = 0; s < 4; ++s) {
                uint b = idx * 16 + uint(s) * 4;
                gRes.edgeSamples[b + 0] = packHalf2(o[s].r, o[s].g);
                gRes.edgeSamples[b + 1] = packHalf2(o[s].b, o[s].a);
                gRes.edgeSamples[b + 2] = packHalf2(L[s].r, L[s].g);
                gRes.edgeSamples[b + 3] = packHalf2(L[s].b, 0.0);
            }
            r.edge = idx + 1;
        }
    }
    uint2 oe = loadMS(gRes.opaqueEntity, p, 0);
    r.entity = fk != 0xFFFFu ? gScene.draws[fk].meta.z : (oe.x | (oe.y << 16));
    r.depth = loadMS(gRes.opaqueDepth, p, 0);
    if (maxLayers > 0) gRes.edgeCounter[1].max(maxLayers);
    return r;
}

[shader("fragment")]
ResolveOut fsAFusedSample(FSQOut i) { return fusedResolve(int2(i.pos.xy), false, 0); }

[shader("fragment")]
ResolveOut fsAFusedPixel(FSQOut i) { return fusedResolve(int2(i.pos.xy), true, 0); }

[shader("fragment")]
ResolveOut fsAFusedSampleRS(FSQOut i) { return fusedResolve(int2(i.pos.xy), false, 1); }

[shader("fragment")]
ResolveOut fsAFusedPixelRS(FSQOut i) { return fusedResolve(int2(i.pos.xy), true, 1); }

[shader("fragment")]
ResolveOut fsAFusedSlots(FSQOut i) { return fusedResolve(int2(i.pos.xy), true, 2); }

// ---- one walk per pixel ("fr+so") ---------------------------------------------------------------------------------
// The 4 sample invocations of a pixel never share a subgroup under sample-rate shading (measured on the L4 and the
// M1 Max), so the sample-rate resolve walks every per-pixel list 4 times from 4 warps; walking is ~1.0 of its 1.4 ms
// on the L4. Here one invocation walks the list once, insertion-sorts it by the key at the pixel centre, and for each
// sample filters the covered nodes and checks that they are in order at that sample (they are in all but 0.4% of
// W-3d's pixels; planes that cross inside a pixel break it). A sample whose order differs, or a list longer than kOnce,
// takes the per-sample path. The composite visits the same fragments in the same order as the per-sample sort.
static const int kOnce = 24;
struct NodeC { float zc; float2 dz; uint id; uint rg; uint ba; uint m; };

Frag fragAt(NodeC c, uint s) {
    Frag f;
    f.z = planeSample(c.zc, c.dz, int(s));
    f.id = c.id; f.rg = c.rg; f.ba = c.ba;
    return f;
}
bool inFrontCentre(NodeC a, NodeC b) {
    if (a.zc != b.zc) return a.zc > b.zc;
    if (a.id != b.id) return a.id > b.id;
    if (a.ba != b.ba) return a.ba > b.ba;
    return a.rg > b.rg;
}

ResolveOut fusedOnce(int2 p) {
    uint cell = uint(p.y) * gScene.step.size.x + uint(p.x);
    uint head = gARes.heads[cell];
    NodeC a[kOnce];
    int n = 0;
    bool longList = false;
    for (uint cur = head, guard = 0; cur != 0 && guard < kMaxWalk; ++guard) {
        uint b = cur * 8;
        NodeC c;
        cur = gARes.nodes[b];
        c.zc = asfloat(gARes.nodes[b + 1]);
        c.dz = float2(asfloat(gARes.nodes[b + 2]), asfloat(gARes.nodes[b + 3]));
        c.id = gARes.nodes[b + 4]; c.rg = gARes.nodes[b + 5]; c.ba = gARes.nodes[b + 6]; c.m = gARes.nodes[b + 7];
        if (n == kOnce) { longList = true; break; }
        int j = n;
        while (j > 0 && inFrontCentre(c, a[j - 1])) { a[j] = a[j - 1]; --j; }
        a[j] = c;
        ++n;
    }
    float4 o[4];
    float3 L[4];
    float4 sumO = float4(0);
    float3 sumS = float3(0);
    bool differ = false;
    uint fk = 0xFFFFu, maxLayers = 0;
    for (int s = 0; s < 4; ++s) {
        AOut r;
        r.scene = float4(0); r.display = float4(0); r.frontKey = uint2(0xFFFFu, 0);
        uint layers = 0;
        bool sorted = !longList;
        Frag prev;
        bool have = false;
        for (int k = 0; k < n && sorted; ++k) {
            if (((a[k].m >> uint(s)) & 1u) == 0) continue;
            Frag f = fragAt(a[k], uint(s));
            if (have && inFront(f, prev)) sorted = false;
            prev = f;
            have = true;
        }
        if (sorted) {
            have = false;
            for (int k = 0; k < n; ++k) {
                if (((a[k].m >> uint(s)) & 1u) == 0) continue;
                Frag f = fragAt(a[k], uint(s));
                if (!have || !sameKey(f, prev)) { under(r, f); ++layers; }
                prev = f;
                have = true;
            }
        } else {
            r = resolveListCounted(p, uint(s), true, layers);
        }
        maxLayers = max(maxLayers, layers);
        float4 d = roundHalf(r.display), sc = roundHalf(r.scene);
        float3 op = loadMS(gRes.opaque, p, s).rgb;
        o[s] = d;
        L[s] = sc.rgb + (1.0 - sc.a) * op;
        sumO += float4(d.rgb, 1.0 - d.a);
        sumS += (1.0 - d.a) * L[s];
        if (s > 0 && (any(o[s] != o[0]) || any(L[s] != L[0]))) differ = true;
        if (s == 0) fk = r.frontKey.x;
    }
    ResolveOut res;
    res.ow = sumO * 0.25;
    res.s = float4(sumS * 0.25, 1.0);
    res.edge = 0;
    if (differ) {
        uint idx = gRes.edgeCounter[0].add(1);
        if (idx < gScene.step.limits.y) {
            for (int s = 0; s < 4; ++s) {
                uint b = idx * 16 + uint(s) * 4;
                gRes.edgeSamples[b + 0] = packHalf2(o[s].r, o[s].g);
                gRes.edgeSamples[b + 1] = packHalf2(o[s].b, o[s].a);
                gRes.edgeSamples[b + 2] = packHalf2(L[s].r, L[s].g);
                gRes.edgeSamples[b + 3] = packHalf2(L[s].b, 0.0);
            }
            res.edge = idx + 1;
        }
    }
    uint2 oe = loadMS(gRes.opaqueEntity, p, 0);
    res.entity = fk != 0xFFFFu ? gScene.draws[fk].meta.z : (oe.x | (oe.y << 16));
    res.depth = loadMS(gRes.opaqueDepth, p, 0);
    if (maxLayers > 0) gRes.edgeCounter[1].max(maxLayers);
    return res;
}

[shader("fragment")]
ResolveOut fsAFusedPixelOnce(FSQOut i) { return fusedOnce(int2(i.pos.xy)); }
