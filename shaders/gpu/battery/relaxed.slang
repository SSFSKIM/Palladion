// Metal's math modes in one module (cpp/gpu/tests/battery/relaxed_test.cpp): an entry that says nothing, one marked
// [RelaxedMath] with the same arithmetic, and the helpers between them. relaxed_other.slang is this file with the marks
// exchanged.
import palladion.gpu.push;

struct QuotientPush {
    float2* pairs;  // of a dividend and a divisor
    uint* found;    // five a pair: own*'s two of the pair turned round, sharedQuotient, exact*'s two
    uint n;
    uint pad;
};
[[vk::push_constant]] ConstantBuffer<QuotientPush> gQuotient;

#ifdef RELAXED_OTHER
#define FIRST [RelaxedMath]
#define SECOND
#else
#define FIRST
#define SECOND [RelaxedMath]
#endif

// Reached by one entry each. The second number is what a sum's rounding left out: 0 where a compiler reorders it.
#define OWN(NAME) \
    float2 NAME(float a, float b) { const float s = a + b, back = s - a; return float2(a / b, (a - (s - back)) + (b - back)); }
OWN(ownFirst)
OWN(ownSecond)
// Reached by both: safe, for one of them is.
float sharedQuotient(float a, float b) { return a / b; }
// A quotient and what its rounding left out, and what a sum's rounding left out: exact wherever it is called from. One for
// each entry, or being shared would be what keeps it safe.
#define EXACT(NAME)                                                                        \
    float2 NAME(float a, float b) {                                                        \
        precise float q = a / b;                                                           \
        precise float left = fma(-q, b, a) / b;                                            \
        precise float s = q + a, back = s - q, lost = (q - (s - back)) + (a - back);       \
        precise float all = left + lost;                                                   \
        return float2(q, all);                                                             \
    }
EXACT(exactFirst)
EXACT(exactSecond)

#define ENTRY(NAME, OWN_OF, EXACT_OF)                                                      \
    void NAME(uint3 t : SV_DispatchThreadID) {                                             \
        if (t.x >= gQuotient.n) return;                                                    \
        const float2 p = gQuotient.pairs[t.x];                                             \
        const float2 own = OWN_OF(p.y, p.x), exact = EXACT_OF(p.x, p.y);                   \
        const float words[5] = {own.x, own.y, sharedQuotient(p.x, p.y), exact.x, exact.y}; \
        for (uint i = 0; i < 5; ++i) gQuotient.found[t.x * 5 + i] = asuint(words[i]);      \
    }
FIRST [shader("compute")] [numthreads(64, 1, 1)]
ENTRY(csFirst, ownFirst, exactFirst)
SECOND [shader("compute")] [numthreads(64, 1, 1)]
ENTRY(csSecond, ownSecond, exactSecond)
