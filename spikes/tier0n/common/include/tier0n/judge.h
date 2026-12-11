// The judge for Tier 0 candidates whose output is not byte-identical to production's (spikes/tier0n, round of
// 2026-12-11: byte identity lifted). A ranked candidate must meet the visual properties (zero bleed, FD15,
// b_s as exact point tests, nonzero and even-odd, the deep-zoom anchor rule), be identical to itself on one
// machine across runs, frame order, threads and batch size, and write every pixel every frame. The judge gives
// each of those a figure from a candidate's final output:
//
//   compare()       the distribution against an oracle (production's builder, or FXP's, resolved by production's
//                   CPU mirror and composited by the rule below): pixels differing, a histogram by codes, the
//                   largest difference, the same for b_s, and pixels left unwritten;
//   bleed()         on F-abut-*, the registered bleed rule against the exact-area reference (tests/reference);
//   anchor_band()   the deep-zoom fixture (tools/gen_anchor.py) on the candidate's output;
//   frame_hash()    a stable hash of a frame's output, for run-to-run identity;
//   write_fd15_frame() / fd15_line()   what `perf/tools/pdl/judge_fixtures.py` reads from `pld-tier0 render`.
//
// Everything here runs on the host where the candidate ran; only figures leave it (W-math is the owner's
// capture: no image, no per-draw data, no pixel position unless asked for).
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "palladion/perf/pdl.h"
#include "palladion/render/tier0/resolve.h"
#include "palladion/render/tier0/strips.h"

namespace tier0n::judge {

namespace t0 = palladion::render::tier0;

// ------------------------------------------------------------------ a candidate's frame

// The form of b_s a candidate hands over: four values a pixel, in the device's sample order (gpu_resolve.h: i = 0
// (0.375, 0.125), 1 (0.875, 0.375), 2 (0.125, 0.625), 3 (0.625, 0.875)).
//   F32  four float32
//   F16  four IEEE binary16, little-endian (Y5's words 2 and 3: b0 | b1 << 16, b2 | b3 << 16)
//   U8   four unorm8, q(b) by the rule below
enum class BsFormat : uint8_t { None = 0, F32 = 1, F16 = 2, U8 = 3 };
size_t bs_bytes_per_pixel(BsFormat f);  // 0, 16, 8, 4
BsFormat parse_bs_format(const std::string& s);  // "none", "f32", "f16", "u8"; throws otherwise

// One frame of a candidate's output, rows top to bottom, tightly packed. The pointers are borrowed.
struct Frame {
  int width = 0, height = 0;
  // The final colour: the overlay composited over the frame's opaque background (the composite rule below), RGBA8,
  // sRGB-encoded codes. Over an opaque background every written pixel's alpha byte is 255, so a candidate that
  // fills its target with an alpha byte other than 255 before the frame lets the judge count pixels it never wrote.
  const uint8_t* rgba8 = nullptr;
  const void* bs = nullptr;  // optional: b_s per pixel in `bs_format`
  BsFormat bs_format = BsFormat::None;
};

// ------------------------------------------------------------------ the oracle

// q(x) = floor(clamp(x, 0, 1) * 255 + 0.5), computed in float32 (H1's comparison rule; the M2 Pro's RGBA8Unorm
// store rounds this way, and so does the reference harness's to_code).
uint8_t q(float x);
// The composite rule: per channel q(c + (1 - c.a) * bg), c the premultiplied sRGB-encoded overlay, bg the opaque
// background in [0, 1], float32 with no contraction (the repository compiles without it, root I3).
void composite(const t0::Overlay& overlay, const std::array<float, 4>& background, std::vector<uint8_t>& rgba8);
// IEEE binary16 of f, nearest, ties to even, subnormals kept (Y5's rule, gpu_resolve.h to_half).
uint16_t to_half(float f);

enum class Oracle : uint8_t {
  Production = 0,  // production's StripBuilder (binary64 canonical-edge rule)
  Fxp = 1,         // FXP's builder, float32 piece setup (spikes/tier0n/fxp; the rule G1's Metal kernels and G2 use), on
                   // a 2^-F px grid: reference()'s fxp_bits, 8 by default (G1's); G2's tools pass its own (model.h)
};
Oracle parse_oracle(const std::string& s);  // "prod" | "production", "fxp"
const char* oracle_name(Oracle o);

struct Reference {
  int width = 0, height = 0;
  std::array<float, 4> background{};
  t0::Overlay overlay;        // production's CPU mirror of the oracle's strips (premultiplied, b_s as float)
  std::vector<uint8_t> rgba8;  // composite(overlay, background)
};

// Builds frame `frame` of `file` at `scale` with the oracle's builder in `mode` (hybrid64 unless a candidate
// computes another mode's function), resolves it with production's CPU mirror and composites it. fxp_bits: the FXP
// oracle's grid, 2^-F px (3..10; production's oracle ignores it).
Reference reference(const palladion::perf::pdl::File& file, uint32_t frame, float scale, Oracle oracle,
                    t0::ThreadPool& pool, t0::Mode mode = t0::Mode::Hybrid64, int fxp_bits = 8);

// ------------------------------------------------------------------ the distribution

struct Histogram {
  uint64_t pixels = 0;     // pixels compared
  uint64_t identical = 0;  // equal in the candidate's own form (colour: all four bytes; b_s: F32 bits, F16 halves
                           // against to_half of the oracle, U8 codes against q of the oracle)
  uint64_t by_code[256] = {};  // pixels by their largest channel difference in 8-bit codes (b_s: |q(cand) - q(ref)|)
  int max_code = 0;
  double max_abs = 0;  // b_s only: the largest |cand - ref| as a value in [0, 1]
  uint64_t differing() const { return pixels - by_code[0]; }  // differing by at least one code
};

struct Result {
  Histogram colour, bs;    // bs.pixels == 0 when the candidate gave no b_s
  uint64_t unwritten = 0;  // pixels whose alpha byte is not 255
  int worst_x = -1, worst_y = -1;  // the first pixel with the largest colour difference (reported only on request)
};

Result compare(const Reference& ref, const Frame& cand);
void accumulate(Result& into, const Result& r);
// One JSON object (no newline): shares, histograms (non-zero buckets), maxima, unwritten; `where` adds the worst
// pixel's position.
std::string to_json(const Result& r, bool where = false);

// ------------------------------------------------------------------ bleed on F-abut-* (the registered rule)

// FD15's rule as pld-compare applies it (tests/reference/src/compare.cpp, bleed): the pixels whose exact union
// coverage (pld-exact's) is 1, eroded by one pixel; on each, the candidate's shortfall in codes below the exact
// reference's colour (to_code of pld-exact's image), per channel r, g, b. Zero bleed: every shortfall 0.
struct Bleed {
  uint64_t interior = 0;   // eroded interior pixels
  uint64_t short_px = 0;   // of those, pixels with a shortfall of at least one code in some channel
  uint64_t short_px_beyond_1 = 0;  // ... of more than one code
  std::array<int, 3> max_code{0, 0, 0};  // the largest shortfall per channel (pld-compare's bleed_code)
  bool zero() const { return max_code[0] == 0 && max_code[1] == 0 && max_code[2] == 0; }
};
// `pdl_path`: the fixture as the reference harness reads it (its own PDL reader); `threads` for the exact renderer.
Bleed bleed(const std::string& pdl_path, uint32_t frame, double scale, const Frame& cand, int threads = 0);
std::string to_json(const Bleed& b);

// ------------------------------------------------------------------ deep zoom (tools/gen_anchor.py)

// The band of the Z-<form> fixture: pixels within 16 px of the shared edge (Z-truth.txt) and 150 px or more from
// its ends, where both draws' own colour composited once is expected; a gap or an overlap of one sample moves a
// pixel by about two codes.
struct Anchor {
  std::string form;
  long band = 0, off = 0, off_beyond_1 = 0;  // band pixels; differing from the expected code; by more than one
  int worst_code = 0;
  std::array<uint8_t, 4> expected{};  // the code of a pixel covered exactly once
};
// `dir` holds Z-<form>.pdl and Z-truth.txt; the candidate rendered Z-<form>.pdl frame 0 at scale 1.
Anchor anchor_band(const std::string& dir, const std::string& form, const Frame& cand);
std::string to_json(const Anchor& a);

// ------------------------------------------------------------------ identity

// BLAKE3 of a frame's output (hex, 64 characters): a fixed header ("tier0n.frame/1", width, height, b_s format),
// the RGBA8 bytes, then the b_s bytes in the candidate's form. Equal hashes for one (workload, frame, scale) over
// runs, shuffled order, thread counts and batch sizes are the same-machine identity property.
std::string frame_hash(const Frame& f);

// ------------------------------------------------------------------ the FD15 adapter

// What perf/tools/pdl/judge_fixtures.py reads from `pld-tier0 render PDL --out PREFIX --frames F --scales S
// --mode M --threads T`: the file PREFIX_f<F>_s<S>.f32, width * height * 4 float32 (premultiplied RGBA in
// sRGB-encoded values, the frame composited over its background, rows top to bottom: pld-exact's format), and
// a last stdout line that is a JSON object with at least "overflows" and "complex_tiles". write_fd15_frame writes
// the image from a candidate's RGBA8 (each code / 255: over an opaque background the composite is opaque, so the
// premultiplied form is the colour itself) and returns its path; `scale_text` is the scale as the script passed
// it ("1", "2"), which names the file.
std::string write_fd15_frame(const std::string& prefix, uint32_t frame, const std::string& scale_text,
                             const Frame& cand);
std::string fd15_line(const std::string& candidate, uint32_t frame, const std::string& scale_text, const Frame& cand,
                      uint64_t overflows = 0, uint64_t complex_tiles = 0);

}  // namespace tier0n::judge
