// The production encodes over every input (C1 FD10, Rounding): HalfEncode
// (cpp/render/tier1/tests/half_encode_test.cpp) runs them in the gate's gpu-smoke on each GPU host and
// compares the results with the CPU's integer encodes, reporting what differs. No pass uses this
// module. csHalfEncode is Tier 1's f2h (half16.slang); csHalfEncodeY5 is Tier 0's (tier0/half.slang),
// renamed on inclusion so the two encodes can share a module.
#include "half16.slang"
#define f2h f2hY5
#define h2f h2fY5
#include "../tier0/half.slang"
#undef f2h
#undef h2f

struct HalfEncodeCheck {
    RWStructuredBuffer<uint> out;
    StructuredBuffer<uint> base;  // base[0]: the first float bit pattern of this dispatch
};
ParameterBlock<HalfEncodeCheck> gEncode;

static const uint kRowThreads = 4096u * 64u;  // threads in one row of the dispatch (groupsX = 4096)

// Thread t encodes the bit patterns base + 2t and base + 2t + 1 through packHalf2 (f2h, the encode
// every pass stores with): out[t] = the first's half | the second's << 16.
[shader("compute")]
[numthreads(64, 1, 1)]
void csHalfEncode(uint3 id : SV_DispatchThreadID) {
    uint t = id.x + id.y * kRowThreads;
    uint x = gEncode.base[0] + 2u * t;
    gEncode.out[t] = packHalf2(asfloat(x), asfloat(x + 1u));
}

// The same over Tier 0's encode, as tier0_resolve_common.slang packs Y5's words.
[shader("compute")]
[numthreads(64, 1, 1)]
void csHalfEncodeY5(uint3 id : SV_DispatchThreadID) {
    uint t = id.x + id.y * kRowThreads;
    uint x = gEncode.base[0] + 2u * t;
    gEncode.out[t] = f2hY5(asfloat(x)) | (f2hY5(asfloat(x + 1u)) << 16);
}
