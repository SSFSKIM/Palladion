// A frame with no 3D, resolved straight to NV12 in one dispatch (spike B; the design's 4.12, "Fuse": resolve, composite
// and conversion with no stage 2 to 4 node between them). Production's resolve (t0_common.slang) runs as in fused2d.slang:
// each pixel's store makes Y5's colour words with f2h (Y5's binary16 rounding, the elided product's storage rounding),
// decodes them with the composite's unpackHalf2 and runs the composite's closeRun and writeFinal (c2d_funcs.slang). The
// target store is replaced by the texel the conversion would read back from the rgba8unorm target: either code / 255.0
// computed here, or the device's own unorm-to-float value for the code (a table the harness measures once from a
// texture, conv->mode.x = 1). Each thread keeps its texel in group memory; once resolveTile has returned, every thread
// meets the group barrier, and one thread per 4x2 block runs convert.slang's csBuffer body (cvt_funcs.slang, verbatim)
// over the block's texels. A 4x2 block never straddles a wide tile (4 rows, a width that is a multiple of 8).
#define PGL_CVT_U gR.conv->u
#define PGL_NV12_WORDS gR.target
struct PglNv12Params {
    ConvertUniforms u;  // convert.slang's uniforms (cpp/media/src/convert.cpp's rows), size.z the NV12 pitch
    uint4 mode;         // x: 1 to take texels from `lut`, 0 to compute code / 255.0
    float lut[256];     // the device's rgba8unorm read of each code
};
#include "cvt_funcs.slang"
#include "t0_common.slang"
#define PGL_TARGET gR.target
#define PGL_WIDTH gR.u.width
#include "c2d_funcs.slang"

groupshared float3 sh_tex[kGroup];
static uint gLid;       // this thread's index in its group
static uint gBlockBase; // the group-memory index of the block's wide tile's pixel (0, 0)
static uint gTileX, gTileY, gTileW;

void pglKeepTexel(int2 p, float3 code) {
    if (gR.conv->mode.x != 0u) {
        uint3 c = uint3(code);
        sh_tex[gLid] = float3(gR.conv->lut[c.x], gR.conv->lut[c.y], gR.conv->lut[c.z]);
    } else {
        sh_tex[gLid] = code / 255.0;
    }
}

float3 texel(uint x, uint y) { return sh_tex[gBlockBase + (y - gTileY) * gTileW + (x - gTileX)]; }

void pglStore<E : IEntitySink>(Site s, float4 c, Points p) {
    Uniforms U = gR.u;
    if (s.px >= U.width || s.py >= U.height) return;
    uint4 raw = uint4(f2h(c.x) | (f2h(c.y) << 16), f2h(c.z) | (f2h(c.w) << 16), 0u, 0u);
    OverlayRec ov;
    ov.raw = raw;
    float2 rg = unpackHalf2(raw.x), ba = unpackHalf2(raw.y);
    ov.o = float3(rg, ba.x);
    ov.a = ba.y;
    ov.b = float4(0.0);
    writeFinal(int2(int(s.px), int(s.py)), closeRun(float4(gR.background.rgb, 0.0), float4(float3(0), 1.0), ov));
}

void convertTile(uint3 gid, uint lid, uint listBase, uint listN) {
    GroupMemoryBarrierWithGroupSync();
    Site s = site(gid, lid, listBase, listN);
    if (s.tile == ~0u || (s.lx & 3u) != 0u || (s.ly & 1u) != 0u) return;
    gTileW = gR.u.wide_w;
    gTileX = s.px - s.lx;
    gTileY = s.py - s.ly;
    gBlockBase = lid - s.ly * gTileW - s.lx;
    pglConvertBlock(uint3(s.px / 4u, s.py / 2u, 0u));
}

[shader("compute")]
[numthreads(256, 1, 1)]
void fused_nv12_simple(uint3 gid : SV_GroupID, uint lid : SV_GroupIndex) {
    gLid = lid;
    resolveTile<false, NoEntity>(gid, lid, gR.u.simple_base, gR.u.simple_n);
    convertTile(gid, lid, gR.u.simple_base, gR.u.simple_n);
}

[shader("compute")]
[numthreads(256, 1, 1)]
void fused_nv12_complex(uint3 gid : SV_GroupID, uint lid : SV_GroupIndex) {
    gLid = lid;
    resolveTile<true, NoEntity>(gid, lid, gR.u.complex_base, gR.u.complex_n);
    convertTile(gid, lid, gR.u.complex_base, gR.u.complex_n);
}
