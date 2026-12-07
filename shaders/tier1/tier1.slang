// Tier 1's shared path (C1 FD10, gate K6.a): the opaque forward pass at 4x with reversed Z, the
// per-pixel A-buffer build, and its list resolve fused with the per-step 3D resolve in one compute
// pass (the variant `abuf_px_cs`: S3's `abufpix+cs+nc`, spike/s3 at 516e22b, findings F3). The
// output is contract Y10 (palladion/render/tier1/tier1.h).
//
// A 3D sample s of a pixel resolves front to back with one transmittance T over every layer (root
// I4): a DisplayReferred layer adds T x its premultiplied display-linear colour to O; a
// SceneReferred layer adds T x its premultiplied radiance to S and T x its alpha to W; the opaque
// surface ends the stack the same way with alpha 1; where nothing opaque is drawn the background,
// display-referred, adds T x its colour to O. So o_s = O, a_s = 1 - W and (1 - a_s) L_s = S in root
// I4's terms: the background is never light, and scene content over it is tone-mapped on its own
// coverage (FD10's reading). Radiance is pre-exposed: every scene-referred value here is radiance
// in nits times 1 / (1.2 x 2^EV100), scaled on the CPU, so halves hold it and the composite's view
// transform takes it as is.
//
// Every value a target or the unresolved-sample store keeps is rounded to half here (half16.slang,
// nearest even), so no store rounds it again and the arithmetic is the same on every device and
// in any later variant that keeps the values in registers.
#include "palladion/msaa.slang"
#include "half16.slang"

static const uint kFlagTranslucent = 1u;
static const uint kFlagDisplay = 2u;    // DisplayReferred: base colour as display-linear, unlit
static const uint kNoDraw = 0xFFFFFFFFu;
static const float kPi = 3.14159265358979;
static const uint kMaxLights = 8u;

// One step of the 3D pass (and one band of its resolve); 512 bytes apart in the slot's uniforms.
// Matches tier1.cpp's StepUniforms.
struct StepUniforms {
    float4 camPos;               // xyz: the camera position (view-relative world); w: 1 perspective, 0 orthographic
    float4 camBack;              // xyz: unit vector from the scene towards an orthographic camera
    float4 env;                  // rgb: the constant environment's radiance, pre-exposed; w: unused
    float4 lightDir[kMaxLights]; // xyz: unit vector towards the light
    float4 lightE[kMaxLights];   // rgb: colour x illuminance (lux), pre-exposed
    float4 background;           // rgb: the background, display-linear, half-representable
    uint4 size;                  // x width, y height, z node capacity, w unresolved-store capacity (pixels)
    uint4 band;                  // x: first row of the band; y: lights
};

// One draw at one step; 240 bytes (tier1.cpp's DrawRecord). Matrices as columns: M v = sum c_i v_i.
struct DrawRec {
    float4 mvp[4];      // object -> clip
    float4 model[4];    // object -> view-relative world
    float4 normal[3];   // the inverse transpose of model's upper 3x3
    float4 base;        // straight base colour: scene-linear (lit) or display-linear (DisplayReferred); alpha
    float4 emission;    // rgb: emitted radiance, pre-exposed; w: roughness
    float4 params;      // x: metalness
    uint4 meta;         // x: flags; y: 1 when the model mirrors (its front faces wind clockwise on screen)
};

struct SceneParams {
    ConstantBuffer<StepUniforms> step;
    StructuredBuffer<DrawRec> draws;
};
ParameterBlock<SceneParams> gScene;

// The A-buffer build: per-pixel nodes of 8 words (next, depth at the pixel centre, its two slopes,
// key = draw << 16 | sub-element, colour as four halves, coverage mask). Node 0 is never allocated;
// a head of 0 is an empty list. counter[0] counts every allocation asked for, also past the
// capacity, so the CPU sees an overflow and renders the step again (tier1.h).
struct BuildParams {
    Texture2DMS<float> opaqueDepth;
    RWStructuredBuffer<Atomic<uint>> heads;
    RWStructuredBuffer<Atomic<uint>> counter;
    RWStructuredBuffer<uint> nodes;
};
ParameterBlock<BuildParams> gBuild;

// The fused resolve: the lists and the opaque pass in, Y10 out.
struct ResolveParams {
    Texture2DMS<float4> opaqueColor;   // rgb: radiance or display colour; a: 1 SceneReferred, 0 DisplayReferred
    Texture2DMS<uint> opaqueDraw;      // draw index + 1, 0 where nothing opaque is drawn
    Texture2DMS<float> opaqueDepth;
    StructuredBuffer<uint> heads;
    StructuredBuffer<uint> nodes;
    StructuredBuffer<uint> entities;   // per draw: its entity index (read for the entity output only)
    RWStructuredBuffer<Atomic<uint>> counters;  // [0] unresolved pixels asked for, [1] most layers at a sample
    RWStructuredBuffer<uint> store;    // per unresolved pixel, per sample: O.rg, O.b | W, S.rg, S.b (halves)
    RWTexture2D<float4> outOW;         // rgba16f: O3, W3
    RWTexture2D<float4> outS;          // rgba16f: S3, 0
    RWTexture2D<uint> outEdge;         // r32uint: 0 samples equal, else 1 + the pixel's index in the store
    RWTexture2D<uint> outEntity;       // r32uint: FD5 at sample 0, 0 for none
    RWTexture2D<float> outDepth;       // r32f: the opaque depth at sample 0 (reversed: 0 far)
};
ParameterBlock<ResolveParams> gRes;

float4 mulCols(float4 c[4], float3 p, float w) { return c[0] * p.x + c[1] * p.y + c[2] * p.z + c[3] * w; }

struct VSIn {
    float3 pos : POSITION;
    float3 nrm : NORMAL;
};
struct VSOut {
    float4 pos : SV_Position;
    float4 clip : CLIPPOS;  // the clip position as an ordinary varying: the depth plane's source (msaa.slang)
    float3 world : WORLDPOS;
    float3 nrm : NORMAL;
    nointerpolation uint draw : DRAWIDX;
};

// One instance per draw, firstInstance = the draw's index (raw instance index, rhi.h).
[shader("vertex")]
VSOut vsMesh(VSIn i, uint draw : SV_VulkanInstanceID) {
    DrawRec d = gScene.draws[draw];
    VSOut o;
    o.pos = mulCols(d.mvp, i.pos, 1.0);
    o.clip = o.pos;
    o.world = mulCols(d.model, i.pos, 1.0).xyz;
    o.nrm = (d.normal[0] * i.nrm.x + d.normal[1] * i.nrm.y + d.normal[2] * i.nrm.z).xyz;
    o.draw = draw;
    return o;
}

// ---- shading (palladion/render/tier1/tier1.h states the model) ---------------------------------

float ggxD(float nh, float a) {
    float a2 = a * a;
    float d = nh * nh * (a2 - 1.0) + 1.0;
    return a2 / (kPi * d * d);
}
// Height-correlated Smith visibility, 1 / (4 nl nv) folded in.
float smithV(float nv, float nl, float a) {
    float a2 = a * a;
    float gv = nl * sqrt(nv * nv * (1.0 - a2) + a2);
    float gl = nv * sqrt(nl * nl * (1.0 - a2) + a2);
    return 0.5 / max(gv + gl, 1e-7);
}

// A SceneReferred surface's radiance, pre-exposed, straight (not times alpha).
float3 sceneRadiance(DrawRec d, float3 world, float3 nIn, bool front) {
    float3 n = normalize(nIn);
    if (front == (d.meta.y != 0u)) n = -n;  // seen from behind (a mirroring model winds its front faces clockwise)
    float3 v = gScene.step.camPos.w > 0.5 ? normalize(gScene.step.camPos.xyz - world) : gScene.step.camBack.xyz;
    float metal = d.params.x;
    float r = d.emission.w;
    float a = max(r * r, 0.002);
    float3 cDiff = d.base.rgb * (1.0 - metal);
    float3 f0 = lerp(float3(0.04), d.base.rgb, metal);
    float nv = max(dot(n, v), 1e-4);
    float3 L = d.emission.rgb + gScene.step.env.rgb * (cDiff * (1.0 - f0) + f0);
    for (uint k = 0; k < gScene.step.band.y; ++k) {
        float3 l = gScene.step.lightDir[k].xyz;
        float nl = dot(n, l);
        if (nl <= 0.0) continue;
        float3 h = normalize(v + l);
        float nh = saturate(dot(n, h));
        float vh = saturate(dot(v, h));
        float3 F = f0 + (1.0 - f0) * pow(1.0 - vh, 5.0);
        float3 brdf = (1.0 - F) * cDiff / kPi + F * (ggxD(nh, a) * smithV(nv, nl, a));
        L += brdf * gScene.step.lightE[k].rgb * nl;
    }
    return L;
}

// A fragment's premultiplied colour: display-linear for DisplayReferred, else pre-exposed radiance.
float4 shade(VSOut i, bool front) {
    DrawRec d = gScene.draws[i.draw];
    float alpha = d.base.a;
    if ((d.meta.x & kFlagDisplay) != 0) return float4(d.base.rgb * alpha, alpha);
    return float4(sceneRadiance(d, i.world, i.nrm, front) * alpha, alpha);
}

// ---- opaque pass ------------------------------------------------------------------------------

struct OpaqueOut {
    float4 color : SV_Target0;  // rgba16f
    uint draw : SV_Target1;     // r32uint
};

[shader("fragment")]
OpaqueOut fsOpaque(VSOut i, bool front : SV_IsFrontFace) {
    DrawRec d = gScene.draws[i.draw];
    OpaqueOut o;
    if ((d.meta.x & kFlagDisplay) != 0) o.color = float4(roundHalf3(d.base.rgb), 0.0);
    else o.color = float4(roundHalf3(sceneRadiance(d, i.world, i.nrm, front)), 1.0);
    o.draw = i.draw + 1u;
    return o;
}

// ---- A-buffer build ---------------------------------------------------------------------------

// Leaves by `return`, never `discard` (rhi.h: no storage write after discard).
void buildNode(VSOut i, bool front, uint coverage, DepthPlane dp) {
    int2 p = int2(i.pos.xy);
    float zc = depthAt(dp, float2(p) + 0.5);
    uint m = 0;
    for (int s = 0; s < 4; ++s) {
        float zs = saturate(zc + dp.slope.x * (kSamplePos4[s].x - 0.5) + dp.slope.y * (kSamplePos4[s].y - 0.5));
        if (((coverage >> uint(s)) & 1u) != 0 && zs >= loadMS(gBuild.opaqueDepth, p, s)) m |= 1u << uint(s);
    }
    if (m == 0) return;
    float4 c = shade(i, front);
    uint idx = gBuild.counter[0].add(1) + 1;
    if (idx >= gScene.step.size.z) return;  // out of nodes: the counter shows the overflow
    uint cell = uint(p.y) * gScene.step.size.x + uint(p.x);
    uint prev = gBuild.heads[cell].exchange(idx);
    uint b = idx * 8;
    gBuild.nodes[b + 0] = prev;
    gBuild.nodes[b + 1] = asuint(zc);
    gBuild.nodes[b + 2] = asuint(dp.slope.x);
    gBuild.nodes[b + 3] = asuint(dp.slope.y);
    gBuild.nodes[b + 4] = i.draw << 16;  // sub-element 0: no draw of K6.a has sub-elements
    gBuild.nodes[b + 5] = packHalf2(c.r, c.g);
    gBuild.nodes[b + 6] = packHalf2(c.b, c.a);
    gBuild.nodes[b + 7] = m;
}

// Vulkan: pixel-rate, once per fragment.
[shader("fragment")]
void fsBuild(VSOut i, bool front : SV_IsFrontFace, uint coverage : SV_Coverage) {
    DepthPlane dp = depthPlane(i.clip, float2(gScene.step.size.xy));
    buildNode(i, front, coverage, dp);
}

// Metal: Apple GPUs run a multisampled fragment function once per covered sample from its first
// device atomic on (S3 F3), so the node is written by the first covered sample only (rhi.h).
[shader("fragment")]
void fsBuildGated(VSOut i, bool front : SV_IsFrontFace, uint coverage : SV_Coverage, uint sid : SV_SampleIndex) {
    DepthPlane dp = depthPlane(i.clip, float2(gScene.step.size.xy));
    if (sid != firstCoveredSample(coverage)) return;
    buildNode(i, front, coverage, dp);
}

// ---- the fused resolve ------------------------------------------------------------------------

struct Frag { float z; uint id; uint rg; uint ba; };

// "a is in front of b": nearer (reversed Z: greater), then the later draw (and sub-element), then,
// for coinciding fragments of one key, which count as one layer, the larger colour words, so the
// survivor does not depend on the order the fragments were inserted in (S3 abuffer_resolve.slang).
bool inFront(Frag a, Frag b) {
    if (a.z != b.z) return a.z > b.z;
    if (a.id != b.id) return a.id > b.id;
    if (a.ba != b.ba) return a.ba > b.ba;
    return a.rg > b.rg;
}
bool sameKey(Frag a, Frag b) { return a.z == b.z && a.id == b.id; }

struct Acc {
    float3 O;
    float W;
    float3 S;
    float T;
    uint front;  // the frontmost layer with alpha > 0: its draw, or kNoDraw
};

void under(inout Acc acc, Frag f) {
    float2 rg = unpackHalf2(f.rg), ba = unpackHalf2(f.ba);
    float3 c = float3(rg, ba.x);
    float alpha = ba.y;
    uint draw = f.id >> 16;
    if ((gScene.draws[draw].meta.x & kFlagDisplay) != 0) {
        acc.O += acc.T * c;
    } else {
        acc.S += acc.T * c;
        acc.W += acc.T * alpha;
    }
    if (acc.front == kNoDraw && alpha > 0.0) acc.front = draw;
    acc.T *= 1.0 - alpha;
}

static const int kMaxWalk = 4096;  // a list longer than this at one pixel is cut (S3); the layer count is reported
static const int kReg = 8;         // lists up to this length sort in registers; longer ones by repeated selection

bool readNode(uint n, uint s, out Frag f, out uint next) {
    uint b = n * 8;
    next = gRes.nodes[b];
    float zc = asfloat(gRes.nodes[b + 1]);
    float2 dz = float2(asfloat(gRes.nodes[b + 2]), asfloat(gRes.nodes[b + 3]));
    f.z = saturate(zc + dz.x * (kSamplePos4[s].x - 0.5) + dz.y * (kSamplePos4[s].y - 0.5));
    f.id = gRes.nodes[b + 4];
    f.rg = gRes.nodes[b + 5];
    f.ba = gRes.nodes[b + 6];
    return ((gRes.nodes[b + 7] >> s) & 1u) != 0;
}

// Composites sample s of the list at `head` front to back into acc; returns the layers composited.
// Sorted in registers (every index constant after unrolling) up to kReg fragments, else by repeated
// selection of the frontmost fragment behind the last one, exact for any length (S3 abuffer_sort.slang).
uint compositeList(uint head, uint s, inout Acc acc) {
    uint layers = 0;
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
        [ForceUnroll] for (int k = 0; k < kReg; ++k) {
            if (k < n && (k == 0 || !sameKey(a[k], a[k - 1]))) { under(acc, a[k]); ++layers; }
        }
        return layers;
    }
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
        if (!found) break;
        under(acc, best);
        ++layers;
        last = best;
    }
    return layers;
}

// A 32-lane group is one subgroup holding 8 pixels x 4 samples (lane = 4 x pixel + sample): the 4
// lanes of a pixel walk its list together and combine their samples by shuffles (S3 F3). Needs
// 32-wide subgroups with lanes in invocation order (Tier1Pass checks Caps::subgroupSize).
[shader("compute")]
[numthreads(32, 1, 1)]
void csResolve(uint3 gid : SV_GroupID) {
    uint lane = WaveGetLaneIndex();
    uint s = lane & 3u, b = lane & ~3u;
    int2 p = int2(gid.x * 8 + (lane >> 2), gid.y + gScene.step.band.x);
    if (p.x >= int(gScene.step.size.x)) return;  // a pixel's four lanes leave together

    Acc acc;
    acc.O = float3(0); acc.W = 0; acc.S = float3(0); acc.T = 1.0; acc.front = kNoDraw;
    uint layers = compositeList(gRes.heads[uint(p.y) * gScene.step.size.x + uint(p.x)], s, acc);
    uint od = loadMS(gRes.opaqueDraw, p, int(s));
    if (od != 0u) {
        float4 oc = loadMS(gRes.opaqueColor, p, int(s));
        if (oc.a > 0.5) { acc.S += acc.T * oc.rgb; acc.W += acc.T; }
        else acc.O += acc.T * oc.rgb;
        if (acc.front == kNoDraw) acc.front = od - 1u;
    } else {
        acc.O += acc.T * gScene.step.background.rgb;
    }
    uint4 w = uint4(packHalf2(acc.O.r, acc.O.g), packHalf2(acc.O.b, acc.W), packHalf2(acc.S.r, acc.S.g), packHalf2(acc.S.b, 0.0));

    uint4 w0 = WaveReadLaneAt(w, b);
    bool differ = false;
    float4 sumOW = float4(0);
    float3 sumS = float3(0);
    for (uint j = 0; j < 4; ++j) {
        uint4 wj = WaveReadLaneAt(w, b + j);
        if (any(wj != w0)) differ = true;
        float2 a0 = unpackHalf2(wj.x), a1 = unpackHalf2(wj.y), a2 = unpackHalf2(wj.z), a3 = unpackHalf2(wj.w);
        sumOW += float4(a0, a1);
        sumS += float3(a2, a3.x);
    }
    uint front0 = WaveReadLaneAt(acc.front, b);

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
    uint most = WaveActiveMax(layers);
    if (WaveIsFirstLane() && most > 0) gRes.counters[1].max(most);
    if (s == 0) {
        if (differ) {
            gRes.outOW[p] = roundHalf4(sumOW * 0.25);
            gRes.outS[p] = float4(roundHalf3(sumS * 0.25), 0.0);
        } else {
            gRes.outOW[p] = float4(unpackHalf2(w.x), unpackHalf2(w.y));
            gRes.outS[p] = float4(unpackHalf2(w.z), unpackHalf2(w.w).x, 0.0);
        }
        gRes.outEdge[p] = edge;
        gRes.outEntity[p] = front0 != kNoDraw ? gRes.entities[front0] : 0u;
        gRes.outDepth[p] = loadMS(gRes.opaqueDepth, p, 0);
    }
}
