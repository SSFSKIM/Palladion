// What the folds over several passes share: the running sums they hand from one pass to the next. The including kernel
// declares its push block `g` with runs, tables, extent and flags.
#include "compose_step.slang"

struct Run {
    float4 ow;
    float4 s;             // xyz: scene radiance, w: length of open run
    float4 closed;
    uint4 overlay;
};

// One fixed overlay implies no closed prefix and no previous record to compare.
struct OpenRun { float4 ow; float4 s; };

static const uint IDS = 4u, LOCAL = 8u, FIRST = 16u, LAST = 32u, EMPTY = 64u, COMPACT = 128u;
uint steps() { return g.flags >> 16; }

void storeRun<let single : bool>(uint slot, Run run) {
    if (single) {
        OpenRun r;
        r.ow = run.ow;
        r.s = run.s;
        ((OpenRun*)g.runs)[slot] = r;
    } else {
        g.runs[slot] = run;
    }
}
