// pack_draw: one source index per 64-triangle block. A shortened final block
// needs no padding because the vertex count is the exact sum of the runs.
uint originalIndex(uint* blocks, uint base, uint vertex) {
    return blocks[base + vertex / 192u] + vertex % 192u;
}
