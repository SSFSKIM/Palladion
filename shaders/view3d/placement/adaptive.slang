// Always transport to a singleton sample, never to pixel centre.
// A raw mask, not the current survivors, selects the evaluation rule.
bool singleBit(uint raw) { return (raw & (raw - 1u)) == 0u; }

void countGroup(uint raw, uint stored, uint off) {
    charge(off, 1);
    charge(off + 1, countbits(stored));
    if (singleBit(raw)) charge(off + 2, 1);
    if (stored != raw) charge(off + 3, 1);
}

VSOut atBit(VSOut i, Plane t, uint bit, uint off) {
    return transport(i, t, kSamplePos4[firstbitlow(bit)], off);
}

#ifndef ADAPT_BUILD
// Only classify a multi-sample, narrow-lobe opaque fragment. This
// threshold on the mean is a work heuristic, not a miss bound.
bool nearLobe(DrawRec d, VSOut i, bool front) {
    float r = d.emission.w;
    if (r >= .2 || (d.meta.x & kFlagDisplay)) return false;
    float3 n = normalize(i.nrm);
    if (front == (d.meta.y != 0u)) n = -n;
    float3 v = gScene.step[0].camPos.w > .5 ? normalize(gScene.step[0].camPos.xyz - i.world)
                                           : gScene.step[0].camBack.xyz;
    float a = max(r*r, .002);
    for (uint k = 0; k < gScene.step[0].band.y; ++k) {
        float nh = saturate(dot(n, normalize(v + gScene.step[0].lightDir[k].xyz)));
        if (1 - nh*nh < 64*a*a) return true;
    }
    return false;
}

float3 opaqueLight<let NL : int>(VSOut i, Plane t, DrawRec d, bool front, uint raw) {
    countGroup(raw, raw, 0);
    float2 target;
    if (singleBit(raw)) target = kSamplePos4[firstbitlow(raw)];
    else if (raw == 15) target = float2(.5);
    else {
        float2 sum = float2(0);
        [ForceUnroll] for (uint s = 0; s < 4; ++s)
            if (raw & (1u << s)) sum += kSamplePos4[s];
        target = sum / float(countbits(raw));
    }
    VSOut q = transport(i,t,target,0);
    if (!singleBit(raw) && nearLobe(d, q, front)) {
        charge(5, 1);
        charge(4, countbits(raw));
        float3 sum = float3(0);
        for (uint m = raw; m != 0; m &= m-1u) {
            VSOut lane = atBit(i,t,m,0);
            sum += sceneRadiance<NL>(d, lane.world, lane.nrm, front);
        }
        return sum / float(countbits(raw));
    }
    charge(4, 1);
    return sceneRadiance<NL>(d, q.world, q.nrm, front);
}
#else
void writeLit<let NL : int>(VSOut i, Plane t, bool front, int2 p, DepthPlane dp, uint raw, uint m) {
    countGroup(raw, m, 8);
    uint key = i.draw << 16;
    if (singleBit(raw)) {
        charge(12, 1);
        buildWrite(p, key, shade<NL>(atBit(i,t,raw,8), front), dp, m);
        return;
    }
    charge(13, 1);
#ifndef SEPARATE
    // One link, no side store. Average premultiplied lighting before
    // packing. Alpha is constant and must not be re-rounded here.
    charge(12, countbits(raw));
    float3 sum = float3(0);
    float3 lo = float3(0), hi = float3(0);
    for (uint bits = raw; bits != 0; bits &= bits-1u) {
        float3 c = shade<NL>(atBit(i,t,bits,8), front).rgb;
        sum += c;
        lo = bits == raw ? c : min(lo, c);
        hi = bits == raw ? c : max(hi, c);
    }
#ifdef SPARSE_LINKS
    // Bound a single node's pre-pack absolute channel loss. Re-evaluate
    // only on a large spread instead of keeping four colours live.
    if (all(hi - lo <= 1.0/256.0))
#endif
    {
        buildWrite(p, key, float4(sum / float(countbits(raw)), viewDraws()[i.draw].base.a), dp, m);
        return;
    }
#endif
#if defined(SEPARATE) || defined(SPARSE_LINKS)
    // Each emitted bit is charged by the real pool and walk guards.
    // Only emission sees the stored mask; classification always uses raw.
    charge(12, countbits(m));
    for (uint bits = m; bits != 0; bits &= bits-1u) {
        uint bit = bits & (0u - bits);
        buildWrite(p, key, shade<NL>(atBit(i,t,bit,8), front), dp, bit);
    }
#endif
}
#endif
