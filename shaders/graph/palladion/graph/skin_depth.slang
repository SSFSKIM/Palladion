// How deep a place lies in a body at rest (palladion.shader's IMatter, `at.depth`): asked by the kernels round authors' code whose code
// looks at it. The skin is eval::BodyDepth::words' tree of triangles (cpp/eval/src/depth.cpp), in the space before the sizes that
// follow a value; those stretch it along its own axes, so boxes stay boxes, and what is nearest is asked among the stretched ones.
module skin_depth;

struct SkinNode {
    float3 low;
    uint first;  // triangle; with no count the first of two nodes
    float3 high;
    uint count;
};
// What of a draw's look says it (cpp/render/materials/src/materials.cpp, Deep).
public struct SkinOf {
    public float4 rest[3];  // rows: from the body's own space to the one that its skin is in, in metres
    public float3 size;     // what both are multiplied by there
    public uint pad;
    public uint* skin;      // null: the look is a skin itself, or asks nothing
    public uint2 pad2;
    // Of a place in the body's own space, which lies inside, or a part of a pixel past the skin on a face's rim: how far the skin is.
    public float depth(float3 own) {
        if (skin == nullptr) return 0.0;
        const float4 at = float4(own, 1.0);
        // A size below 0 is a mirror of the body, in which every depth is the same.
        return offSkin(skin, float3(dot(rest[0], at), dot(rest[1], at), dot(rest[2], at)), abs(size));
    }
};

float squared(float3 v) { return dot(v, v); }

float offBox(SkinNode n, float3 p, float3 size) {
    return squared(max(max(n.low * size - p, p - n.high * size), 0.0));
}
// All about the place, so that single numbers tell what is near it as finely as they can.
float offEdge(float3 a, float3 b) {
    const float3 along = b - a;
    return squared(a + along * saturate(-dot(a, along) / max(dot(along, along), 1e-30)));
}
float offTriangle(float3 a, float3 b, float3 c) {
    float3 n = cross(b - a, c - a);
    const float size = length(n);
    if (size > 0.0) {
        n /= size;
        if (dot(cross(b - a, n), a) >= 0.0 && dot(cross(c - b, n), b) >= 0.0 && dot(cross(a - c, n), c) >= 0.0) return dot(a, n) * dot(a, n);
    }
    return min(offEdge(a, b), min(offEdge(b, c), offEdge(c, a)));
}

// How far `place` is from the skin.
float offSkin(uint* skin, float3 place, float3 size) {
    if (skin[0] == 0u) return 0.0;
    SkinNode* nodes = (SkinNode*)(skin + 4);
    float* corners = (float*)(skin + 4u + 8u * skin[0]);
    const float3 p = place * size;
    float best = 3.4e38;  // squared
    // Halves of halves, of 2^32 triangles at most, and one at each level waits.
    uint wait[32];
    float off[32];
    uint waiting = 0u, at = 0u;
    for (;;) {
        const SkinNode n = nodes[at];
        if (n.count != 0u) {
            for (uint k = 0u; k < n.count; ++k) {
                float* t = corners + 9u * (n.first + k);
                const float3 a = float3(t[0], t[1], t[2]) * size - p, b = float3(t[3], t[4], t[5]) * size - p, c = float3(t[6], t[7], t[8]) * size - p;
                best = min(best, offTriangle(a, b, c));
            }
        } else {
            const float a = offBox(nodes[n.first], p, size), b = offBox(nodes[n.first + 1u], p, size);
            const float near = min(a, b), far = max(a, b);
            const uint other = b < a ? 1u : 0u;
            if (far < best) wait[waiting] = n.first + 1u - other, off[waiting] = far, ++waiting;
            if (near < best) {
                at = n.first + other;
                continue;
            }
        }
        while (waiting != 0u && off[waiting - 1u] >= best) --waiting;
        if (waiting == 0u) break;
        at = wait[--waiting];
    }
    return sqrt(best);
}
