// S1 strip-buffer format: what the CPU strip stage hands the GPU resolve.
// The same layout is read by shaders/resolve.slang and by cpu_resolve.cpp.
#pragma once
#include <cstdint>

namespace s1 {

// Wide tile = one GPU workgroup: W x 4 pixels, one thread per pixel. W is FrameBuffers::wide_w
// (8..64); kWideW is the frame alignment (every W divides it).
constexpr int kWideW = 64, kWideH = 4;
// Sparse tile (CPU binning unit): 4 x 4 pixels.
constexpr int kTile = 4;

// Command = 2 words. Word 0: op (bits 0-3) | x0 (4-9) | x1 inclusive (10-15) | paint (16-31).
// x0..x1 are pixel columns inside the wide tile; every command covers all 4 rows.
// Mask/alpha data of a command is column-major over its columns.
enum Op : uint32_t {
  OP_FILL = 1,        // [w0]                 full coverage on columns x0..x1
  OP_MASK = 2,        // [w0][data_off]       per-pixel sample masks, column-major: ((c*4 + r) * MW32 + w)
  OP_ALPHA = 3,       // [w0][data_off]       per column 2 words: alpha bytes (row r = byte r), point bits (row r = bits 4r..4r+3)
  OP_CLIP_PUSH = 4,   // [w0]                 clip := empty on the whole wide tile
  OP_CLIP_FILL = 5,   // [w0]                 clip := full on x0..x1
  OP_CLIP_MASK = 6,   // [w0][data_off]       clip := masks on x0..x1
  OP_CLIP_ALPHA = 7,  // [w0][data_off]       clip := analytic alpha on x0..x1
  OP_CLIP_POP = 8,    // [w0]                 clip := full everywhere
};
inline uint32_t cmd_word(uint32_t op, uint32_t x0, uint32_t x1, uint32_t paint) {
  return op | (x0 << 4) | (x1 << 10) | (paint << 16);
}
// Every command is 2 words (word 1 = data offset, 0 when unused), so the GPU can stage a chunk of
// commands and their paints in workgroup memory without parsing.
inline int op_words(uint32_t) { return 2; }

// Paint kinds (Paint.kind low 8 bits); bit 8 = opaque (every covered sample becomes exactly this colour).
enum PaintKind : uint32_t { PK_SOLID = 0, PK_LINEAR = 1, PK_RADIAL = 2, PK_IMAGE = 3 };
constexpr uint32_t PK_OPAQUE = 1u << 8;

// 96 bytes, std430-compatible.
struct GpuPaint {
  uint32_t kind;      // PaintKind | flags | spread << 16
  uint32_t ramp;      // gradient: offset of its 256-entry rgba8 ramp in `ramps`; image: layer image offset (u32 words)
  float opacity;      // multiplies gradient/image alpha (already folded into `color` for solids)
  uint32_t image_b4;  // image: 1 if the layer record carries per-sample alpha (unfiltered), else 0
  float color[4];     // solid: premultiplied, sRGB-encoded, opacity applied
  float g0[4];        // linear: t = g0.x*x + g0.y*y + g0.z (device pixel centre); radial: device->gradient row 0
                      // image: (x0, y0, w, h) of the layer rect in device pixels, as floats
  float g1[4];        // radial: device->gradient row 1
  float g2[4];        // radial: cx, cy, r
  float g3[4];        // radial: fx, fy, fr
};
static_assert(sizeof(GpuPaint) == 96, "GpuPaint layout");

// Per-dispatch parameters (uniform buffer, 64 bytes).
struct GpuUniforms {
  uint32_t tiles_x, tiles_y;   // wide tiles in this target's rect
  uint32_t px_x0, px_y0;       // target rect origin in device pixels (multiple of 64 / 4)
  uint32_t tile_base;          // index (in u32 words) of this target's tile table inside `cmds`; 3 words per tile
  uint32_t out_offset;         // first u32 word of this target's output region
  uint32_t out_format;         // 0: [rgba8 premul, b4 unorm8x4] per pixel; 1: [half4 premul (2 words), b4]
  uint32_t msaa_bits;          // bit indices of the 4 standard 4x MSAA positions, 8 bits each
  float init_color[4];         // premultiplied starting colour (background for root, 0 for layers)
  uint32_t frame_w, frame_h;   // full frame size (pixels outside are not written)
  uint32_t list_base;          // u32 index in cmds of this dispatch's wide-tile list; 0xFFFFFFFF = 2D grid over the rect
  uint32_t pad1;
};
static_assert(sizeof(GpuUniforms) == 64, "GpuUniforms layout");

}  // namespace s1
