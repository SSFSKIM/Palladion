// What the battery's kernels share: one integer mix, the CPU's twin of which is in cpp/gpu/tests/battery/battery.h.
module common;

public uint pldMix(uint a, uint b, uint salt, uint i) {
    uint x = a * 0x9E3779B1u ^ (b + salt) ^ (i * 0x85EBCA77u);
    x ^= x >> 15;
    x *= 0x2C1B3C6Du;
    x ^= x >> 12;
    return x;
}

// `iters` rounds of an LCG: work whose length the pushed block bounds (the hang rule).
public uint pldBusy(uint v, uint iters) {
    for (uint k = 0; k < iters; ++k) v = v * 1664525u + 1013904223u;
    return v;
}
