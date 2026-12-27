// The pieces of a surface that gives off light by an author's code, as that code is asked what other things get of it
// (shaders/glow/pieces.slang cuts them and writes these records; docs/doperpowers/plans/2026-12-26-p1-c5-glows-that-light.md).
// The kernel round the author's code reads them and nothing of the meshes, and leaves the light in the piece. A package's code
// holds this layout: what changes it is another version, in the kernel's name (cpp/shaderc/embed.py).
module piece_points;
import palladion.shader;
import palladion.graph.material_points;

// Of one shader's pieces, which lie one after another.
public struct PieceRun {
    public uint first, count;  // among all pieces
    public uint words, at;     // of a record, and where the first one's begin
};
// A record: its look, with the top bit set on the side that the triangle faces; the piece's middle and its two sides from its first
// corner, in the scene and then in the surface's own space; the normal and the triangle's; how many metres of what lies there the picture's height
// covers; and what the shader reads of the mesh, in the order of the bits.
public uint pieceWords(uint reads) {
    return 26u + ((reads & kReadsUv) != 0u ? 10u : 0u) + ((reads & kReadsUv2) != 0u ? 6u : 0u) + ((reads & kReadsColor) != 0u ? 12u : 0u) + ((reads & kReadsValue) != 0u ? 3u : 0u);
}
public void put3(uint* to, float3 v) { to[0] = asuint(v.x), to[1] = asuint(v.y), to[2] = asuint(v.z); }
void put2(uint* to, float2 v) { to[0] = asuint(v.x), to[1] = asuint(v.y); }
void put4(uint* to, float4 v) { put3(to, v.xyz), to[3] = asuint(v.w); }
float2 get2(uint* at) { return asfloat(uint2(at[0], at[1])); }
float3 get3(uint* at) { return asfloat(uint3(at[0], at[1], at[2])); }
float4 get4(uint* at) { return float4(get3(at), asfloat(at[3])); }

// `at`: ...X and ...Y are the sides.
public void writePiecePoint(uint* to, uint reads, uint look, MaterialPoint at) {
    to[0] = look | (at.front ? 1u << 31 : 0u);
    put3(to + 1, at.position), put3(to + 4, at.positionX), put3(to + 7, at.positionY);
    put3(to + 10, at.own), put3(to + 13, at.ownX), put3(to + 16, at.ownY);
    put3(to + 19, at.normal), put3(to + 22, at.flatNormal);
    to[25] = asuint(at.frame);
    uint n = 26u;
    if ((reads & kReadsUv) != 0u) put2(to + n, at.uv), put2(to + n + 2u, at.uvX), put2(to + n + 4u, at.uvY), put4(to + n + 6u, at.tangent), n += 10u;
    if ((reads & kReadsUv2) != 0u) put2(to + n, at.uv2), put2(to + n + 2u, at.uv2X), put2(to + n + 4u, at.uv2Y), n += 6u;
    if ((reads & kReadsColor) != 0u) put4(to + n, at.color), put4(to + n + 4u, at.colorX), put4(to + n + 8u, at.colorY), n += 12u;
    if ((reads & kReadsValue) != 0u) put3(to + n, float3(at.value, at.valueX, at.valueY));
}

// A piece is asked at four places, the middles of the quarters that lines between the middles of its sides cut it into, and the mean
// is its light: an edge that the author drew through it counts for what lies on both sides. Each place stands for a quarter, which has
// the size of a pixel to the author, so that finer patterns fade to their mean. Each is asked from another side, half way from upright to flat on, as light
// leaves the piece on all sides and some code answers by who looks.
public static const uint kPiecePlaces = 4u;
public MaterialPoint readPiecePoint(uint* from, uint reads, MaterialLook look) {
    MaterialPoint at = {};
    at.front = from[0] >> 31 != 0u;
    at.position = get3(from + 1), at.positionX = get3(from + 4), at.positionY = get3(from + 7);
    at.own = get3(from + 10), at.ownX = get3(from + 13), at.ownY = get3(from + 16);
    at.normal = get3(from + 19), at.flatNormal = get3(from + 22);
    at.frame = asfloat(from[25]);
    uint n = 26u;
    if ((reads & kReadsUv) != 0u) at.uv = get2(from + n), at.uvX = get2(from + n + 2u), at.uvY = get2(from + n + 4u), at.tangent = get4(from + n + 6u), n += 10u;
    if ((reads & kReadsUv2) != 0u) at.uv2 = get2(from + n), at.uv2X = get2(from + n + 2u), at.uv2Y = get2(from + n + 4u), n += 6u;
    if ((reads & kReadsColor) != 0u) at.color = get4(from + n), at.colorX = get4(from + n + 4u), at.colorY = get4(from + n + 8u), n += 12u;
    if ((reads & kReadsValue) != 0u) at.value = asfloat(from[n]), at.valueX = asfloat(from[n + 1u]), at.valueY = asfloat(from[n + 2u]);
    at.base = float3(look.own[0].w, look.own[1].w, look.own[2].w);
    at.steps = 1.0;
    return at;
}
public MaterialPoint pieceAside(MaterialPoint at, uint k) {
    const float2 way = (k == 0u ? float2(0.0) : k == 1u ? float2(-1.0, -1.0) : k == 2u ? float2(2.0, -1.0) : float2(-1.0, 2.0)) / 6.0;
    const float finer = 0.35355339;  // a pixel is a parallelogram on the sides, of a quarter's area
    const float3 along = normalize(at.positionX), aside = cross(at.normal, along);
    at.toEye = normalize(at.normal + (k == 0u ? along : k == 1u ? aside : k == 2u ? -along : -aside));
    at.position += at.positionX * way.x + at.positionY * way.y, at.own += at.ownX * way.x + at.ownY * way.y;
    at.uv += at.uvX * way.x + at.uvY * way.y, at.uv2 += at.uv2X * way.x + at.uv2Y * way.y;
    at.color += at.colorX * way.x + at.colorY * way.y, at.value += at.valueX * way.x + at.valueY * way.y;
    at.positionX *= finer, at.positionY *= finer, at.ownX *= finer, at.ownY *= finer;
    at.uvX *= finer, at.uvY *= finer, at.uv2X *= finer, at.uv2Y *= finer;
    at.colorX *= finer, at.colorY *= finer, at.valueX *= finer, at.valueY *= finer;
    return at;
}

// Into the piece (shaders/glow/cell.slang: twelve words, the last three its light, where the share of it that reaches others lies until then),
// and out of the tree where it gives none.
public void writePieceLight(float* pieces, uint2* keys, uint piece, float3 light) {
    float* to = pieces + (12u * piece + 9u);
    light *= float3(to[0], to[1], to[2]);
    if (!(light.x + light.y + light.z < 1e30)) light = 0.0;  // what is no number lights nothing
    to[0] = light.x, to[1] = light.y, to[2] = light.z;
    if (!(light.x + light.y + light.z > 0.0)) keys[piece] = uint2(~0u);
}
