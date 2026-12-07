// Capability probes (app/caps.cpp runs them; tools/build_shaders.py compiles them like the renderer's shaders).
// Shared declarations: the probe parameter block (group 0: two storage buffers) and the full-screen vertex output.
// Files with their own parameter block (atomic64, half_storage, interlock*) do not include this one, so that
// each entry point sees exactly one block at group 0.
#pragma once
#include "vout.slang"

struct ProbeParams {
    RWStructuredBuffer<uint> out;   // binding 0: per-thread / per-pixel results
    RWStructuredBuffer<uint> io;    // binding 1: inputs and shared counters
};
ParameterBlock<ProbeParams> gP;
