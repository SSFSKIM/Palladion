#!/usr/bin/env python3
"""port_shaders: production's 2D shaders onto the GPU layer's binding, with their arithmetic untouched.

  port_shaders.py --root <checkout> --out <dir>

Reads shaders/tier0/tier0_resolve_common.slang and shaders/frame/composite_common.slang and writes:
  t0_common.slang   the resolve with its ParameterBlock replaced by the layer's pushed block (the same field names, so
                    every `gR.` expression is the production text), and its one store call routed to pglStore<E>,
                    which each wrapper defines (Y5's store, production's own, renamed pglStoreY5; or the fused one);
  c2d_common.slang  the composite with its ParameterBlock replaced the same way and its target store routed to
                    pglWriteTarget (texture: production's expression; buffer: the same code packed as bytes);
  c2d_funcs.slang   the composite's colour functions alone (OverlayRec, srgbEncode1/Decode1, srgbEncode/Decode,
                    closeRun, writeFinal) and half16.slang's unpackHalf2, extracted verbatim, for the fused resolve
                    (which cannot include half16.slang whole: its f2h clamps, unlike Tier 0's).
  composite2d.slang production's composite_2d.slang over c2d_common.slang (one step, no entity buffer).
  convert_nv12.slang production's shaders/media/convert.slang with its ParameterBlocks replaced by the pushed block
                    (the uniforms inline, the source texture's handle, the NV12 words' pointer) and the encoder-plane
                    entry point (csPlanes) left out: csBuffer, the NV12-in-a-buffer form, is the production text.
  cvt_funcs.slang   convert.slang's arithmetic alone (ConvertUniforms, code, lumaCode, chromaCode) and csBuffer's body
                    as pglConvertBlock(t), extracted verbatim with only the binding routed to macros the includer
                    defines (PGL_CVT_U: the uniforms; PGL_NV12_WORDS: the words) and texel() left to the includer: the fused
                    resolve-to-NV12 (fused_nv12.slang) reads its texels from group memory.
Each replacement must match exactly once, so a production change that moves the text fails the build here instead of
drifting silently.
"""
import argparse
import re
from pathlib import Path


def once(text, old, new, what):
    n = text.count(old)
    if n != 1:
        raise SystemExit(f"port_shaders: {what}: expected one match, found {n}")
    return text.replace(old, new)


def extract(text, signature_regex, what):
    """The text of one top-level definition (from its signature to its matching closing brace)."""
    m = re.search(signature_regex, text, re.M)
    if not m:
        raise SystemExit(f"port_shaders: {what}: not found")
    i = text.index("{", m.end() - 1 if text[m.end() - 1] == "{" else m.end())
    depth = 0
    for j in range(i, len(text)):
        if text[j] == "{":
            depth += 1
        elif text[j] == "}":
            depth -= 1
            if depth == 0:
                end = j + 1
                if text[end:end + 1] == ";":
                    end += 1
                return text[m.start():end] + "\n"
    raise SystemExit(f"port_shaders: {what}: unbalanced")


RESOLVE_BLOCK = """struct Resolve {
    ConstantBuffer<Uniforms> u;
    StructuredBuffer<uint> words;  // tiles, commands, data and the two lists of every step
    StructuredBuffer<Paint> paints;
    RWStructuredBuffer<uint4> overlay;
};
ParameterBlock<Resolve> gR;"""

RESOLVE_PUSHED = """#ifndef PGL_NV12
#define PGL_NV12 0
#endif
// Spike B: the pushed block of the GPU layer replaces the ParameterBlock; the field names are production's.
struct Resolve {
    Uniforms u;          // the step's uniforms, inline (64 bytes)
    uint* words;         // tiles, commands, data and the two lists of every step
    Paint* paints;
    uint4* overlay;      // Y5 (the resolve that stores it)
#if PGL_NV12
    PglNv12Params* conv; // the fused resolve-to-NV12: the conversion's uniforms and the unorm table (fused_nv12.slang)
#else
    uint* entity;        // FD5's entity buffer (null when not written)
#endif
    float4 background;   // the fused resolve: the backdrop, display-linear (composite_common's CompositeUniforms)
#if PGL_NV12
    uint* target;        // the fused resolve-to-NV12: NV12 words (convert.slang's csBuffer layout)
#elif PGL_TARGET_BUFFER
    uint* target;        // the fused resolve: RGBA8 codes, row-major, one word a pixel
#else
    DescriptorHandle<WTexture2D<float4>> target;  // the fused resolve: rgba8unorm, sRGB-encoded
#endif
#if PGL_PAINT_FORM == 1
    DescriptorHandle<Texture2D<float4>> paintProduct;  // a package paint, form (i): the package kernel's product
#elif PGL_PAINT_FORM == 2
    PglPaint::Params* paintParams;  // a package paint, form (ii): the paint's parameter block, read by value
#endif
};
[[vk::push_constant]] ConstantBuffer<Resolve> gR;"""

# A package paint (design 4.12), present only when PGL_PAINT_FORM is 1 or 2 (paint_hook.slang): with it 0 the
# generated text is production's apart from preprocessor lines.
PAINT_INCLUDE = """#include "half.slang"
#ifndef PGL_PAINT_FORM
#define PGL_PAINT_FORM 0
#endif
#if PGL_PAINT_FORM
#include "paint_hook.slang"
#endif"""
PIXEL_APPLY = """    Points P;

    [mutating] void apply(uint w0, uint off, Paint p) {
        uint op = w0 & 15u, x0 = (w0 >> 4) & 63u, x1 = (w0 >> 10) & 63u;
        if (lx < x0 || lx > x1) return;
"""
PIXEL_APPLY_HOOKED = """    Points P;
#if PGL_PAINT_FORM
    uint2 pos;      // spike B: the pixel in the frame, for a package paint
#endif

#if PGL_PAINT_FORM
    [mutating] void apply(uint w0, uint off, Paint pIn) {
#else
    [mutating] void apply(uint w0, uint off, Paint p) {
#endif
        uint op = w0 & 15u, x0 = (w0 >> 4) & 63u, x1 = (w0 >> 10) & 63u;
        if (lx < x0 || lx > x1) return;
#if PGL_PAINT_FORM
        Paint p = pglPaint(pIn, pos);
#endif
"""
PIXEL_POS = """    px.ly = s.ly;
"""
PIXEL_POS_SET = """    px.ly = s.ly;
#if PGL_PAINT_FORM
    px.pos = uint2(s.px, s.py);
#endif
"""

COMPOSITE_BLOCK_RE = r"struct CompositeParams \{.*?\};\nParameterBlock<CompositeParams> gC;"

COMPOSITE_PUSHED = """// Spike B: the pushed block of the GPU layer replaces the ParameterBlock; the field names are production's.
struct CompositeParams {
    CompositeUniforms u;
    uint4* overlay;                        // Y5 records, every step (null when the overlay is empty)
#if COMPOSITE_BACKDROP
    float* viewTables;
#endif
#if PGL_TARGET_BUFFER
    uint* target;                          // RGBA8 codes, row-major, one word a pixel
#else
    DescriptorHandle<WTexture2D<float4>> target;  // rgba8unorm, sRGB-encoded
#endif
#if COMPOSITE_STEP != COMPOSITE_ONE
    float4* runOW;
    float4* runS;
    float4* frameOut;
#endif
#if COMPOSITE_ENTITY
    uint* overlayEntity;
    uint* entityOut;
#endif
};
[[vk::push_constant]] ConstantBuffer<CompositeParams> gC;"""

TARGET_STORE = "    gC.target.Store(p, float4(code / 255.0, 1.0));"
TARGET_ROUTED = "    pglWriteTarget(p, code);"

WRITE_TARGET = """#ifndef PGL_NV12
#define PGL_NV12 0
#endif
// Spike B: where writeFinal's code goes. The texture form is production's expression; the buffer form stores the
// same code as a byte, which is what an exact rgba8unorm store of code / 255 holds; the NV12 form (fused_nv12.slang)
// keeps the texel the conversion would read back from that texture, in group memory.
#if PGL_NV12
void pglWriteTarget(int2 p, float3 code) { pglKeepTexel(p, code); }
#elif PGL_TARGET_BUFFER
void pglWriteTarget(int2 p, float3 code) {
    uint3 q = uint3(code);
    PGL_TARGET[uint(p.y) * PGL_WIDTH + uint(p.x)] = q.x | (q.y << 8) | (q.z << 16) | 0xFF000000u;
}
#else
void pglWriteTarget(int2 p, float3 code) { PGL_TARGET.Store(p, float4(code / 255.0, 1.0)); }
#endif
"""


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--root", required=True)
    ap.add_argument("--out", required=True)
    a = ap.parse_args()
    root, out = Path(a.root), Path(a.out)
    out.mkdir(parents=True, exist_ok=True)
    t0 = (root / "shaders/tier0/tier0_resolve_common.slang").read_text()
    t0 = once(t0, RESOLVE_BLOCK, RESOLVE_PUSHED, "the resolve's ParameterBlock")
    t0 = once(t0, '#include "half.slang"', PAINT_INCLUDE, "the resolve's half include")
    t0 = once(t0, PIXEL_APPLY, PIXEL_APPLY_HOOKED, "the pixel's apply")
    t0 = once(t0, PIXEL_POS, PIXEL_POS_SET, "the pixel's position")
    t0 = once(t0, "void store<E : IEntitySink>(Site s, float4 c, Points p) {",
              "void pglStoreY5<E : IEntitySink>(Site s, float4 c, Points p) {", "the resolve's store")
    t0 = once(t0, "    store<E>(s, px.frag ? px.F.mean() : px.fc, px.P);",
              "    pglStore<E>(s, px.frag ? px.F.mean() : px.fc, px.P);", "the resolve's store call")
    (out / "t0_common.slang").write_text("// Generated by spikes/gpulayer/frame/port_shaders.py from shaders/tier0/"
                                         "tier0_resolve_common.slang: do not edit.\n" + t0)

    cc = (root / "shaders/frame/composite_common.slang").read_text()
    cc = once(cc, '#include "../tier1/half16.slang"', '#include "half16.slang"', "the composite's half include")
    m = list(re.finditer(COMPOSITE_BLOCK_RE, cc, re.S))
    if len(m) != 1:
        raise SystemExit(f"port_shaders: the composite's ParameterBlock: expected one match, found {len(m)}")
    cc = cc[:m[0].start()] + COMPOSITE_PUSHED + cc[m[0].end():]
    cc = once(cc, TARGET_STORE, TARGET_ROUTED, "the composite's target store")
    # pglWriteTarget before writeFinal (Slang resolves forward references, but keep it readable).
    cc = once(cc, "#if COMPOSITE_STEP != COMPOSITE_RUN\nvoid writeFinal",
              "#define PGL_TARGET gC.target\n#define PGL_WIDTH gC.u.size.x\n" + WRITE_TARGET +
              "#if COMPOSITE_STEP != COMPOSITE_RUN\nvoid writeFinal", "writeFinal")
    (out / "c2d_common.slang").write_text("// Generated by spikes/gpulayer/frame/port_shaders.py from shaders/frame/"
                                          "composite_common.slang: do not edit.\n" + cc)

    src = (root / "shaders/frame/composite_common.slang").read_text()
    parts = [
        extract(src, r"^struct OverlayRec \{", "OverlayRec"),
        extract(src, r"^float srgbEncode1\(float x\) \{", "srgbEncode1"),
        extract(src, r"^float srgbDecode1\(float x\) \{", "srgbDecode1"),
        extract(src, r"^float3 srgbEncode\(float3 v\) \{", "srgbEncode"),
        extract(src, r"^float3 srgbDecode\(float3 v\) \{", "srgbDecode"),
        extract(src, r"^float3 closeRun\(float4 ow, float4 s, OverlayRec ov\) \{", "closeRun"),
        once(extract(src, r"^void writeFinal\(int2 p, float3 lin\) \{", "writeFinal"), TARGET_STORE, TARGET_ROUTED,
             "writeFinal's store"),
    ]
    h16 = (root / "shaders/tier1/half16.slang").read_text()
    parts.insert(0, "[ForceInline]\n" + extract(h16, r"^float2 unpackHalf2\(uint w\) \{", "unpackHalf2"))
    funcs = ("// Generated by spikes/gpulayer/frame/port_shaders.py: the composite's colour functions, verbatim from\n"
             "// shaders/frame/composite_common.slang, for the fused resolve (a frame with no 3D: COMPOSITE_BACKDROP 0).\n"
             "#pragma once\n"
             "// composite_common.slang's toneMap for COMPOSITE_BACKDROP 0 (closeRun never takes it: W' is 0).\n"
             "float3 toneMap(float3 x) { return float3(0); }\n" + WRITE_TARGET + "\n".join(parts))
    (out / "c2d_funcs.slang").write_text(funcs)

    c2 = (root / "shaders/frame/composite_2d.slang").read_text()
    c2 = once(c2, '#define COMPOSITE_BACKDROP 0\n#include "composite_common.slang"',
              "#define COMPOSITE_STEP 0\n#define COMPOSITE_ENTITY 0\n#define COMPOSITE_BACKDROP 0\n"
              '#include "c2d_common.slang"', "composite_2d's include")
    (out / "composite2d.slang").write_text("// Generated by spikes/gpulayer/frame/port_shaders.py from shaders/frame/"
                                           "composite_2d.slang (one step, no entity buffer): do not edit.\n" + c2)

    cv = (root / "shaders/media/convert.slang").read_text()
    port_convert(cv, out)


SOURCE_BLOCK = """struct SourceParams {
    ConstantBuffer<ConvertUniforms> u;
    Texture2D<float4> src;
};
ParameterBlock<SourceParams> gSource;"""

SOURCE_PUSHED = """// Spike B: the pushed block of the GPU layer replaces the ParameterBlocks; the field names are production's.
struct SourceParams {
    ConvertUniforms u;                         // inline (64 bytes)
    DescriptorHandle<Texture2D<float4>> src;   // the final target, rgba8unorm, sRGB-encoded
    uint* nv12;                                // BufferParams' nv12: luma rows, then interleaved CbCr rows
};
[[vk::push_constant]] ConstantBuffer<SourceParams> gSource;
#define gBuffer gSource"""

PLANES_BLOCK = """struct PlaneParams {
    RWTexture2D<float> luma;     // R8Unorm, full size
    RWTexture2D<float2> chroma;  // RG8Unorm (Cb, Cr), half size
};
ParameterBlock<PlaneParams> gPlanes;
"""

BUFFER_BLOCK = """struct BufferParams {
    RWStructuredBuffer<uint> nv12;  // luma rows, then interleaved CbCr rows, `pitch` bytes apart, four bytes a word
};
ParameterBlock<BufferParams> gBuffer;
"""


def port_convert(cv, out):
    """convert_nv12.slang (the unfused chain's conversion) and cvt_funcs.slang (the fused one's arithmetic)."""
    planes = extract(cv, r"^\[shader\(\"compute\"\)\]\n\[numthreads\(8, 8, 1\)\]\nvoid csPlanes\(", "csPlanes")
    unfused = once(cv, SOURCE_BLOCK, SOURCE_PUSHED, "the conversion's source block")
    unfused = once(unfused, PLANES_BLOCK, "", "the conversion's plane block")
    unfused = once(unfused, BUFFER_BLOCK, "", "the conversion's buffer block")
    unfused = once(unfused, planes, "", "csPlanes")
    (out / "convert_nv12.slang").write_text("// Generated by spikes/gpulayer/frame/port_shaders.py from shaders/media/"
                                            "convert.slang (csBuffer only): do not edit.\n" + unfused)

    def routed(s):
        return s.replace("gSource.u.", "PGL_CVT_U.").replace("gBuffer.nv12", "PGL_NV12_WORDS")

    body = extract(cv, r"^void csBuffer\(uint3 t : SV_DispatchThreadID\) \{", "csBuffer")
    block = once(body, "void csBuffer(uint3 t : SV_DispatchThreadID) {", "void pglConvertBlock(uint3 t) {", "csBuffer's name")
    parts = [
        extract(cv, r"^struct ConvertUniforms \{", "ConvertUniforms"),
        cv[cv.index("uint code(float v)"):cv.index("float3 texel(")],  # code, lumaCode, chromaCode
        block,
    ]
    funcs = ("// Generated by spikes/gpulayer/frame/port_shaders.py: convert.slang's arithmetic, verbatim from\n"
             "// shaders/media/convert.slang, its uniforms at PGL_CVT_U and its words at PGL_NV12_WORDS, texel() the includer's.\n"
             "#pragma once\n" + routed("\n".join(parts)))
    (out / "cvt_funcs.slang").write_text(funcs)


if __name__ == "__main__":
    main()
