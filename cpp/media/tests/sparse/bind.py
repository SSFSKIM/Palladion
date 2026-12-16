"""Private probe: port the existing converter's bindings and source selection only."""
from pathlib import Path
import sys


def change(s, old, new, n=1):
    if s.count(old) != n:
        raise ValueError(f"conversion changed at {old!r}")
    return s.replace(old, new)


text = Path(sys.argv[1]).read_text()
text = change(text, text[text.index("struct SourceParams"):text.index("uint code(")], """
struct Reader {
    ConvertUniforms u;
    uint* nv12;
    uint2* directory;
    DescriptorHandle<Texture2D<float4>> base;
    DescriptorHandle<Texture2D<float4>> strip;
    DescriptorHandle<WTexture2D<float>> luma;
    DescriptorHandle<WTexture2D<float2>> chroma;
};
[[vk::push_constant]] ConstantBuffer<Reader> g;

""")
text = change(text, "gSource.u.", "g.u.", 11)
text = change(text, "gBuffer.nv12", "g.nv12", 3)
text = change(text, "gPlanes.luma[uint2(bx + i, by + j)] = float(lumaCode(c)) / 255.0;",
              "g.luma.Store(uint2(bx + i, by + j), float(lumaCode(c)) / 255.0);")
text = change(text, "gPlanes.chroma[t.xy] = float2(chromaCode(sum)) / 255.0;",
              "g.chroma.Store(t.xy, float2(chromaCode(sum)) / 255.0);")
text = change(text, "texel(", "texel(cell, ", 4)
text = change(text, "if (bx >= g.u.size.x || by >= g.u.size.y) return;",
              "if (bx >= g.u.size.x || by >= g.u.size.y) return;\n    uint cell = locate(bx, by);")
text = change(text, "if (bx >= w || by >= h) return;",
              "if (bx >= w || by >= h) return;\n    uint cell = locate(bx, by);")
text = change(text, "float3 texel(cell, uint x, uint y) { return gSource.src.Load(int3(int(x), int(y), 0)).rgb; }", """
// A cell never straddles a tile: both native grids divide 64x4.
// Zero selects the base; k+1 identifies the four strip rows.
uint locate(uint x, uint y) {
    if (g.u.size.w == 0) return 0;
    uint tile = (y >> 2) * ((g.u.size.x + 63) >> 6) + (x >> 6);
    uint2 rank = g.directory[tile >> 5];
    uint bit = 1u << (tile & 31);
    if ((rank.x & bit) == 0) return 0;
    return 1 + rank.y + countbits(rank.x & (bit - 1u));
}
float3 texel(uint cell, uint x, uint y) {
    if (cell != 0) return g.strip.Load(int3(x % 64, 4 * (cell - 1) + (y & 3), 0)).rgb;
    return g.base.Load(int3(int(x), int(y), 0)).rgb;
}""")
Path(sys.argv[2]).write_text(text)

# The second arm has no directory and no base texture: one group writes
# the replacement words of one tile after the full NV12 base copy.
scatter = text[:text.index("// A cell never")] + """
float3 texel(uint cell, uint x, uint y) {
    return g.strip.Load(int3(x % 64, 4 * cell + (y & 3), 0)).rgb;
}

""" + text[text.index("// One thread per 4x2 block:"):]
scatter = change(scatter, "uint2* directory;", "uint* ids;")
scatter = change(scatter, "[numthreads(16, 8, 1)]", "[numthreads(16, 2, 1)]")
scatter = change(scatter, "void csBuffer", "void csScatter")
scatter = change(scatter, "    uint bx = t.x * 4, by = t.y * 2;", """
    uint cell = t.y >> 1;
    uint tile = g.ids[cell];
    uint cols = (w + 63) >> 6;
    uint bx = (tile % cols) * 64 + t.x * 4;
    uint by = (tile / cols) * 4 + (t.y & 1u) * 2;""")
scatter = change(scatter, "    uint cell = locate(bx, by);", "")
Path(sys.argv[3]).write_text(scatter)
