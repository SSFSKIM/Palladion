// Synthetic experiment only. Inputs and per-lane bounds certified on the host.
// Word: low byte a lane's count/cursor, high 24 bits its contiguous base.
struct Trial {
    uint4* spans;
    Atomic<uint>* heads;
    uint* refs;
    Atomic<uint>* oldHeads;
    uint* oldRefs;
    Atomic<uint>* demand;
    uint* result;
    uint pixels;
    uint prefixSize;
    uint start;
    uint count;
    uint phase;
    uint capacity;
    uint prefixCap;
    uint reuse;
};
[[vk::push_constant]] ConstantBuffer<Trial> g;

void visit(uint index, bool deposit) {
    if (index >= g.count) return;
    uint id = index < g.prefixSize ? index : g.start + (index - g.prefixSize);
    uint packed = g.spans[id].x;
    uint first = packed & 0xfffffu;
    uint n = min(packed >> 20, 320u);
    for (uint j = 0u; j < n; ++j) {
        uint old = g.heads[first + 4*j].add(1u, MemoryOrder.Relaxed);
        if (deposit) {
            uint at = (old >> 8) + (old & 255u);
            if (at < g.capacity) g.refs[at] = id;
        }
    }
}

[shader("compute")]
[numthreads(64,1,1)]
void csCount(uint3 t : SV_DispatchThreadID) {
    visit(t.x, false);
}

[shader("compute")]
[numthreads(64,1,1)]
void csReserve(uint3 t : SV_DispatchThreadID) {
    if (t.x >= 4*g.pixels) return;
    uint n = g.heads[t.x].load(MemoryOrder.Relaxed);
    if (n == 0u) return;
    uint base = g.demand[g.phase].add(n, MemoryOrder.Relaxed);
    if (n > 96u || base + n >= 0x1000000u) g.demand[9].exchange(1u);
    g.heads[t.x].exchange(base << 8);
}

bool failed() {
    return g.demand[9].load(MemoryOrder.Relaxed) != 0u ||
        g.demand[g.phase].load(MemoryOrder.Relaxed) > g.capacity;
}

[shader("compute")]
[numthreads(64,1,1)]
void csScatter(uint3 t : SV_DispatchThreadID) {
    if (!failed()) visit(t.x, true);
}

// Depth from the two quantized endpoints; at most 320 pixels.
uint2 keyAt(uint lane, uint refId) {
    uint4 s = g.spans[refId];
    uint n = (s.x >> 20) - 1u;
    uint x = (lane - (s.x & 0xfffffu)) >> 2;
    uint z = ((n-x)*s.y + x*s.z) / max(n, 1u);
    return uint2(n == 0u ? s.y : z, s.w);
}
bool earlier(uint2 a, uint2 b) {
    return a.x != b.x ? a.x > b.x : (a.y & 0xfffffu) < (b.y & 0xfffffu);
}
void orderLane(uint lane, uint head) {
    uint base = head >> 8;
    uint n = min(head & 255u, 96u);
    for (uint k = 1; k < n; ++k) {
        uint id = g.refs[base+k];
        uint2 v = keyAt(lane, id);
        uint p = k;
        while (p > 0u) {
            uint prev = g.refs[base+p-1u];
            if (!earlier(v, keyAt(lane, prev))) break;
            g.refs[base+p] = prev;
            --p;
        }
        g.refs[base+p] = id;
    }
}

[shader("compute")]
[numthreads(64,1,1)]
void csResolve(uint3 t : SV_DispatchThreadID) {
    if (t.x >= g.pixels || failed()) return;
    if (g.reuse != 0u && g.demand[8].load(MemoryOrder.Relaxed) > g.prefixCap) return;
    uint outAt = t.x*8;
    uint4 sum = uint4(0);
    uint pick = 0, digest = 0, total = 0;
    if (g.phase > 0u && g.phase < 8u) {
        sum = uint4(g.result[outAt],g.result[outAt+1],g.result[outAt+2],g.result[outAt+3]);
        pick = g.result[outAt+5];
        digest = g.result[outAt+6];
        total = g.result[outAt+7];
    }
    for (uint k = 0u; k < 4u; ++k) {
        uint lane = t.x*4 + k;
        uint head = g.heads[lane].load(MemoryOrder.Relaxed);
        orderLane(lane, head);
        if (g.phase == 8u) continue;
        uint old = 0;
        if (g.reuse != 0u) old = g.oldHeads[lane].load(MemoryOrder.Relaxed);
        uint n = old & 255u, m = head & 255u;
        uint x = 0, y = 0, w = 65535;
        digest = digest*16777619u + (4*g.phase+k+1);
        for (uint i = 0; i < min(n+m,96u); ++i) {
            uint2 a = 0, b = 0;
            if (x < n) a = keyAt(lane,g.oldRefs[(old>>8)+x]);
            if (y < m) b = keyAt(lane,g.refs[(head>>8)+y]);
            uint2 v;
            if (y == m || (x < n && earlier(a,b))) { v = a; x++; }
            else { v = b; y++; }
            uint ent = v.y >> 20;
            if (g.phase == 0 && k == 0 && i == 0) pick = ent;
            digest = (digest*16777619u + v.x)*16777619u + v.y;
            total++;
            uint weight = ent <= 5u ? w : (w+1u)/2u;
            sum += weight*uint4((ent*43u)&255u,(ent*23u)&255u,(v.x>>3)&255u,1u);
            w -= weight;
        }
    }
    if (g.phase == 8u) return;
    uint3 code = (sum.xyz + 16u*65535u)/(32u*65535u);
    g.result[outAt] = sum.x;
    g.result[outAt+1] = sum.y;
    g.result[outAt+2] = sum.z;
    g.result[outAt+3] = sum.w;
    g.result[outAt+4] = code.x | (code.y<<8) | (code.z<<16) | 0xff000000u;
    g.result[outAt+5] = pick;
    g.result[outAt+6] = digest;
    g.result[outAt+7] = total;
}
