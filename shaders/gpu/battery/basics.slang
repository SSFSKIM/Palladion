//! mutation-safe
// The battery's single-purpose kernels (cpp/gpu/tests/battery): memory of each kind, a target drawn in parts, direct
// and indirect work, timed work; the negative controls run them. Integer and closed-form; every bound and index from
// the thread id and the pushed block (the hang rule).
import common;
import palladion.gpu.push;

struct WritePush {
    uint* dst;
    uint* src;  // csScaleAdd
    uint n;
    uint salt;
    uint scale;
    uint iters;
};
[[vk::push_constant]] ConstantBuffer<WritePush> gWrite;

// dst[i] = pldMix(i, 0, salt, i), after `iters` rounds of work.
[shader("compute")]
[numthreads(64, 1, 1)]
void csWrite(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gWrite.n) return;
    gWrite.dst[t.x] = pldBusy(pldMix(t.x, 0u, gWrite.salt, t.x), gWrite.iters);
}

// Of each kind a pipeline may fix: dst[i] = (kDoubles ? 2 i : i) + kAdds + uint(kScales) - kTakes.
[SpecializationConstant] const bool kDoubles = false;
[SpecializationConstant] const uint kAdds = 5u;
[SpecializationConstant] const float kScales = 1.0;
[SpecializationConstant] const int kTakes = -1;
[shader("compute")]
[numthreads(64, 1, 1)]
void csConstants(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gWrite.n) return;
    gWrite.dst[t.x] = (kDoubles ? 2u * t.x : t.x) + kAdds + uint(kScales) - uint(kTakes);
}

// dst[i] = src[i] * scale + salt.
[shader("compute")]
[numthreads(64, 1, 1)]
void csScaleAdd(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gWrite.n) return;
    gWrite.dst[t.x] = gWrite.src[t.x] * gWrite.scale + gWrite.salt;
}

// dst[i] = src[i] & scale; with a salt, those bits as a float held to 0 to 1.
[shader("compute")]
[numthreads(64, 1, 1)]
void csShow(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gWrite.n) return;
    const uint has = gWrite.src[t.x] & gWrite.scale;
    gWrite.dst[t.x] = gWrite.salt != 0u ? asuint(saturate(asfloat(has))) : has;
}

// A rectangle in a target: a full-target triangle whose fragments write `value` (the render area scissors it), and a
// fragment-stage read of a word to add.
struct DrawPush {
    [MayBeNull] uint* add;  // read at the fragment stage (0 flags: none)
    uint value;
    uint flags;  // 1: read add[0]
};
[[vk::push_constant]] ConstantBuffer<DrawPush> gDraw;

struct VsPos {
    float4 position : SV_Position;
};

[shader("vertex")]
VsPos vsFull(uint vid : SV_VertexID) {
    VsPos o;
    o.position = float4(vid == 1 ? 3.0 : -1.0, vid == 2 ? 3.0 : -1.0, 0.5, 1.0);
    return o;
}

[shader("fragment")]
uint fsValue(VsPos i) : SV_Target0 {
    return gDraw.value + ((gDraw.flags & 1u) != 0 ? gDraw.add[0] : 0u) + uint(i.position.y) * 0u;
}
