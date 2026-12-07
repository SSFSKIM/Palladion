// 64-bit atomics on a storage buffer.
struct Atomic64Params {
    RWStructuredBuffer<uint> out;
    RWStructuredBuffer<uint64_t> io;
};
ParameterBlock<Atomic64Params> g64;

// io[0] = 0, io[1] = ~0 before the dispatch.
[shader("compute")]
[numthreads(64, 1, 1)]
void csAtomic64MinMax(uint3 tid : SV_DispatchThreadID) {
    uint64_t v = (uint64_t(tid.x) << 32) | uint64_t(0xFFFFFFFFu - tid.x);
    InterlockedMax(g64.io[0], v);
    InterlockedMin(g64.io[1], v);
}

// io[0] = io[1] = 0 before the dispatch: a 64-bit add that carries across the halves, and a compare-exchange
// exactly one thread wins.
[shader("compute")]
[numthreads(64, 1, 1)]
void csAtomic64Cas(uint3 tid : SV_DispatchThreadID) {
    InterlockedAdd(g64.io[0], (uint64_t(1) << 32) | uint64_t(0xFFFFFFFFu));
    uint64_t orig;
    InterlockedCompareExchange(g64.io[1], uint64_t(0), uint64_t(tid.x + 1) << 32, orig);
    if (orig == 0) InterlockedAdd(g64.out[0], 1u);
}

// The same through MSL's own spelling: Slang 2026.17 emits atomic_fetch_max_explicit / atomic_fetch_min_explicit on
// atomic_ulong, which MSL does not define (MSL 4.1 section 6.16.4.6: only the void atomic_max_explicit and
// atomic_min_explicit exist for atomic_ulong), so the metal target needs an intrinsic.
void atomicMax64(RWStructuredBuffer<uint64_t> buf, uint i, uint64_t v) {
    __target_switch {
    case metal: __intrinsic_asm "atomic_max_explicit((atomic_ulong device*)($0 + $1), $2, memory_order_relaxed)";
    default: InterlockedMax(buf[i], v);
    }
}
void atomicMin64(RWStructuredBuffer<uint64_t> buf, uint i, uint64_t v) {
    __target_switch {
    case metal: __intrinsic_asm "atomic_min_explicit((atomic_ulong device*)($0 + $1), $2, memory_order_relaxed)";
    default: InterlockedMin(buf[i], v);
    }
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csAtomic64MinMaxMsl(uint3 tid : SV_DispatchThreadID) {
    uint64_t v = (uint64_t(tid.x) << 32) | uint64_t(0xFFFFFFFFu - tid.x);
    atomicMax64(g64.io, 0, v);
    atomicMin64(g64.io, 1, v);
}
