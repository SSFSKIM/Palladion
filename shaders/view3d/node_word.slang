// The two layouts share the same logical node. Retained links and
// depths are immutable; only the packed half4 is regenerated per edit.
// 'word' is a literal at every call site.
uint nodeWord(uint node, uint word) {
#ifdef VIEW_REPLAY
#ifdef VIEW_FACTORS
    uint base = (node - 1u) * 9u;
#else
    uint base = (node - 1u) * 11u;
#endif
    if (word < 4u) return gRes.hits[base + word];
    if (word == 4u) return gRes.hits[base + 4u] & 0xffff0000u;
    if (word == 7u) return gRes.hits[base + 4u] & 15u;
    return gRes.nodes[(node - 1u) * 2u + (word - 5u)];
#else
    return gRes.nodes[(node - 1u) * 8u + word];
#endif
}
