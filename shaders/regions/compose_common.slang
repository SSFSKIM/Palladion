// What the folds over several passes share: the running sums they hand from one pass to the next. The including kernel
// declares its push block `g` with runs, tables, extent and flags.
#include "compose_step.slang"
#include "beside.slang"

// A pixel's open run, and what its closed ones have given. The sums of its first place; those of the others lie in a slot of
// their own, `rest` times 256 bytes from `runs` on, once a step's samples there differed: then the sign of C says so.
struct Run {
    float4 ow;
    float4 s;
    float4 closed;        // w: length of open run
    uint4 overlay;
};

// One fixed overlay implies no closed prefix and no previous record to compare, and that every step so far is in the run.
struct OpenRun { float4 ow; float4 s; };

static const uint IDS = 4u, LOCAL = 8u, FIRST = 16u, LAST = 32u, EMPTY = 64u, COMPACT = 128u;
uint steps() { return g.flags >> 16; }
Parts* restOf(uint slot) { return (Parts*)beside(uint64_t(g.runs), g.rest) + 3u * slot; }

struct Open {
    Places sums;
    float length;
    float3 closed;
    uint4 overlay;
};
// A step's own.
Open opened(Places step, uint4 overlay) {
    Open o;
    o.sums = step;
    o.length = 1.0;
    o.closed = float3(0);
    o.overlay = overlay;
    return o;
}
float3 closeOpen(Open o) { return closeRun(o.sums, o.length, unpackOverlay(o.overlay)); }
// The next step: another run where its overlay is another one.
void next(inout Open o, Places step, uint4 overlay, bool single) {
    if (!single && any(o.overlay != overlay)) {
        o.closed += (o.length / float(steps())) * closeOpen(o);
        o.sums = step;
        o.length = 1.0;
        o.overlay = overlay;
        return;
    }
    gather(o.sums, step);
    o.length += 1.0;
}
float3 finished(Open o) { return o.closed + (o.length / float(steps())) * closeOpen(o); }

void storeRun<let single : bool>(uint slot, Open o) {
    Parts first = o.sums.at[0];
    if (o.sums.apart) {
        first.s.w = asfloat(asuint(first.s.w) | 0x80000000u);
        [ForceUnroll] for (uint j = 0; j < 3; ++j) restOf(slot)[j] = o.sums.at[j + 1];
    }
    if (single) {
        OpenRun r;
        r.ow = first.ow;
        r.s = first.s;
        ((OpenRun*)g.runs)[slot] = r;
    } else {
        Run r;
        r.ow = first.ow;
        r.s = first.s;
        r.closed = float4(o.closed, o.length);
        r.overlay = o.overlay;
        g.runs[slot] = r;
    }
}
// `adds`: how many steps this pass adds. A single run's length is asked for in the last pass alone.
Open loadRun<let single : bool>(uint slot, uint4 overlay, uint adds) {
    Open o;
    Parts first;
    if (single) {
        const OpenRun r = ((OpenRun*)g.runs)[slot];
        first = { r.ow, r.s };
        o.length = float(steps() - adds);
        o.closed = float3(0);
        o.overlay = overlay;
    } else {
        const Run r = g.runs[slot];
        first = { r.ow, r.s };
        o.length = r.closed.w;
        o.closed = r.closed.xyz;
        o.overlay = r.overlay;
    }
    o.sums = everywhere(first);
    o.sums.apart = (asuint(first.s.w) >> 31) != 0u;
    if (o.sums.apart) {
        o.sums.at[0].s.w = asfloat(asuint(first.s.w) & 0x7fffffffu);
        [ForceUnroll] for (uint j = 0; j < 3; ++j) o.sums.at[j + 1] = restOf(slot)[j];
    }
    return o;
}
Open noRun() { return opened(everywhere({ float4(0), float4(0) }), uint4(0u)); }
