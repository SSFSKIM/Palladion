// A-buffer resolve: per sample, sorts the list by (depth, draw id), drops coinciding fragments of one draw,
// and composites front to back. Runs at sample rate over a fullscreen triangle and writes the same
// accumulation targets the peeling techniques produce, so everything downstream is shared.
#include "scene.slang"

struct AResolveParams {
    StructuredBuffer<uint> heads;
    StructuredBuffer<uint> nodes;
};
ParameterBlock<AResolveParams> gARes;

static const float2 kSampleOffset[4] = { float2(-0.125, -0.375), float2(0.375, -0.125), float2(-0.375, 0.125), float2(0.125, 0.375) };
static const int kLocal = 16;      // lists up to this length are sorted in registers; longer ones by repeated selection
static const int kMaxWalk = 4096;  // bound on list length (a WGSL loop must be provably finite to the author, not the compiler)

struct AOut {
    float4 scene : SV_Target0;      // accumulated scene-referred layers, premultiplied, alpha = their opacity
    float4 display : SV_Target1;    // accumulated display-referred layers
    uint2 frontKey : SV_Target2;    // draw id of the frontmost layer, 0xFFFF if none
};

struct Frag { float z; uint id; uint rg; uint ba; };

// "a is in front of b": nearer depth (reversed Z: greater), then higher draw id, then (for coinciding fragments
// of one draw, which collapse to one layer) the larger colour words, so the survivor does not depend on the
// order in which the fragment shaders happened to insert their nodes.
bool inFront(Frag a, Frag b) {
    if (a.z != b.z) return a.z > b.z;
    if (a.id != b.id) return a.id > b.id;
    if (a.ba != b.ba) return a.ba > b.ba;
    return a.rg > b.rg;
}
bool sameKey(Frag a, Frag b) { return a.z == b.z && (a.id & 0xFFFFu) == (b.id & 0xFFFFu); }

void under(inout AOut o, Frag f) {
    float4 c = float4(f16tof32(f.rg & 0xFFFFu), f16tof32(f.rg >> 16), f16tof32(f.ba & 0xFFFFu), f16tof32(f.ba >> 16));
    if ((f.id & 0x10000u) != 0) o.display += (1.0 - o.display.a) * c;
    else o.scene += (1.0 - o.scene.a) * c;
    if (o.frontKey.x == 0xFFFFu) o.frontKey.x = f.id & 0xFFFFu;
}

// Reads node n as seen from sample s. perPixel lists carry a coverage mask and a depth plane.
bool readNode(uint n, uint s, bool perPixel, out Frag f, out uint next) {
    if (perPixel) {
        uint b = n * 7;
        next = gARes.nodes[b];
        uint w = gARes.nodes[b + 4];
        f.z = asfloat(gARes.nodes[b + 1]) + asfloat(gARes.nodes[b + 2]) * kSampleOffset[s].x + asfloat(gARes.nodes[b + 3]) * kSampleOffset[s].y;
        f.id = w & 0x1FFFFu;
        f.rg = gARes.nodes[b + 5];
        f.ba = gARes.nodes[b + 6];
        return ((w >> (20 + s)) & 1u) != 0;
    }
    uint b = n * 5;
    next = gARes.nodes[b];
    f.z = asfloat(gARes.nodes[b + 1]);
    f.id = gARes.nodes[b + 2];
    f.rg = gARes.nodes[b + 3];
    f.ba = gARes.nodes[b + 4];
    return true;
}

AOut resolveList(int2 p, uint s, bool perPixel) {
    AOut o;
    o.scene = float4(0);
    o.display = float4(0);
    o.frontKey = uint2(0xFFFFu, 0);
    uint cell = uint(p.y) * gScene.step.size.x + uint(p.x);
    uint head = perPixel ? gARes.heads[cell] : gARes.heads[cell * 4 + s];
    if (head == 0) return o;

    // Pass 1: gather up to kLocal fragments, insertion-sorted front to back.
    Frag local[kLocal];
    int n = 0;
    bool overflow = false;
    uint cur = head;
    for (int guard = 0; guard < kMaxWalk && cur != 0; ++guard) {
        Frag f;
        uint next;
        bool mine = readNode(cur, s, perPixel, f, next);
        cur = next;
        if (!mine) continue;
        if (n == kLocal) { overflow = true; break; }
        int j = n;
        while (j > 0 && inFront(f, local[j - 1])) { local[j] = local[j - 1]; --j; }
        local[j] = f;
        ++n;
    }
    if (!overflow) {
        for (int k = 0; k < n; ++k) {
            if (k > 0 && sameKey(local[k], local[k - 1])) continue;   // coinciding fragments of one draw: one layer
            under(o, local[k]);
        }
        return o;
    }

    // Long list: repeated selection of the frontmost fragment behind the last one composited. Exact for any length.
    Frag last;
    last.z = 2.0; last.id = 0xFFFFFFFFu; last.rg = 0xFFFFFFFFu; last.ba = 0xFFFFFFFFu;
    for (int layer = 0; layer < kMaxWalk; ++layer) {
        Frag best;
        bool found = false;
        cur = head;
        for (int guard = 0; guard < kMaxWalk && cur != 0; ++guard) {
            Frag f;
            uint next;
            bool mine = readNode(cur, s, perPixel, f, next);
            cur = next;
            if (!mine) continue;
            if (!inFront(last, f) || (layer > 0 && sameKey(f, last))) continue;
            if (!found || inFront(f, best)) { best = f; found = true; }
        }
        if (!found) break;
        under(o, best);
        last = best;
    }
    return o;
}

[shader("fragment")]
AOut fsAResolveSample(FSQOut i, uint s : SV_SampleIndex) { return resolveList(int2(i.pos.xy), s, false); }

[shader("fragment")]
AOut fsAResolvePixel(FSQOut i, uint s : SV_SampleIndex) { return resolveList(int2(i.pos.xy), s, true); }
