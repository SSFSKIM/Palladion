// The finish (C4's M3; docs/doperpowers/specs/2026-12-23-c4-one-camera-design.md, "The finish"): the engine's own effects over
// a whole frame. In this order: bloom, halation and the veil, darker corners, the grade, an author's effects, the bend of light above white towards the
// screen's peak, grain, what is fixed to the frame, the output's codes. Light is not clamped before the bend.
//
// It reads the composed light: display-linear, sRGB's primaries, white at 1, without what is fixed to the frame, and multiplies it
// by the exposure first. What is said of light below is of that light. (The look of 3D has seen its light by the exposure, and
// divided what it made of it again: graph::look_param.)
// Bloom, halation and the veil read a small picture beside it, one record for each 4x4 pixels (shaders/common/palladion/
// glow_source.slang), which the frame's last drawing step writes, or engine.finish.source makes of the light.
//
//   engine.finish.source  that small picture, of a frame whose drawing step has none
//   engine.finish         the finish, or the half of it before or after an author's effects
//
// The spread. A width is a Gaussian's, in the frame's height, so a small preview glows like the film. A light smaller than a
// pixel, moved by any part of one, moves its glow with it. The light that is spread is missing where it came from, as in a
// lens: of the picture's own light, what is above the level. Past the frame's edge there is no light, and what would have come
// from there is taken as bright as the widest spread is near it, as far as the narrower ones find that much there.
//
// The veil (`glare`) is what light many times brighter than white lays over the whole picture, in an eye and in a lens. At `a`
// degrees from light of `E`, in multiples of white times steradians, it is 10 E / (a^2 + 0.25^2): Stiles and Holladay's rule. That
// is a sum of Gaussians, each twice as wide as the one before and with the same share of the light, 1.3%, down to where the 0.25
// ends them; and so it is drawn, the two narrowest on a grid of the finish's own and the others by the angle in the lens on one of a
// few thousand cells. It starts from the light itself: not from the look's, which ends at 100 times white, for an arc is a
// thousand times. Only what is shown brighter than white gives any. Where it comes from it isn't missing, as it is a tenth in all.
// The look that 3D has is taken of the veil by itself. Light past the frame's edge gives none.
//
// The bend is a part of the output's conversion, and a picture that can hold light above white has it whether or not a finish is
// asked for (FinishFrame::above_white). One that can't, and asks for none, has none of these nodes: its bytes and its time are
// what they were. A picture with one is finished where the output codes it: a fused form for each output kind, whose bytes are
// those of the finish stored and then coded.
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "palladion/graph/graph.h"
#include "palladion/graph/registry.h"
#include "palladion/ir/output_transform.h"

namespace palladion::render::loop {

/// What is asked of a frame's finish. Every number may move during a shot, from any value to any other without a jump.
struct Finish {
  float exposure = 1;        // what all light is multiplied by, over 0
  float bloom = 0;           // how much of the light a lens scatters, 0 to 1
  float bloom_from = 0;      // 0: of all light, which veils the darks, as a lens does; above: of what is brighter than this alone
  float halation = 0;        // how much of the light above white comes back red through the film
  /// How steep the picture is at `pivot`, light that keeps its place. Above 1 each channel goes along a curve in codes that ends where the
  /// screen does, so white stays the brightest and nothing is taken to it (finish_picture.slang, `steeper`); below 1 all light nears the pivot.
  float contrast = 1;
  float pivot = 0.18f;       // near 1 keeps white paper white and deepens every colour below it
  float saturation = 1;
  std::array<float, 3> shadows{};  // added to the dark part, encoded
  std::array<float, 3> lights{};   // added to the light part, encoded
  float grain = 0;           // the film's, in encoded values
  float glare = 0;           // the veil: 1, an eye's
  float vignette = 0;        // darker corners, as a lens has them: how much of the light is gone in the very corner

  bool spreads() const { return bloom > 0 || halation > 0; }
  bool veils() const { return glare > 0; }
  /// Of a pixel's own light: the corners and the grade.
  bool grades() const { return vignette > 0 || contrast != 1 || saturation != 1 || shadows != std::array<float, 3>{} || lights != std::array<float, 3>{}; }
  /// Whether it changes nothing.
  bool none() const { return exposure == 1 && !spreads() && !veils() && !grades() && !(grain > 0); }
  bool operator==(const Finish&) const = default;
};

/// What else a frame's finish depends on.
struct FinishFrame {
  std::uint64_t grain_seed = 0;  // of the frame's own time (finish_seed)
  ir::OutputTransform output = ir::OutputTransform::Srgb;
  bool above_white = false;      // whether the picture itself can hold light above white: layers in the world, lights, glows
  std::uint32_t bits = 8;        // of the output's samples: what is too fine for them is spread among neighbours, or it shows as bands
  /// Half the frame's height one unit ahead of the camera, by which the veil's angles go. A flat picture is seen as by a camera
  /// whose lens nobody chose.
  float half_height = 0.2f;
  std::uint32_t look = 0;  // that the frame's 3D has: 1 more than its schema::Look; 0, none
};
/// The grain of a frame at `time` (Flicks) of a film whose author chose `seed`.
std::uint64_t finish_seed(std::int64_t time, std::uint64_t seed = 0);

inline constexpr char kFinishSource[] = "engine.finish.source", kFinish[] = "engine.finish";
/// The composed light and its small picture in one product, for a drawing step that writes both: RGBA16Float, then
/// glow_source.slang's records, ceil(width / 4) a row, glow_source_bytes in all.
inline constexpr char kFinishLight[] = "finish.light.v1";
/// The composed light beside pictures of what lines there are in 3D, for engine.finish.source3d, which begins the lines' glow from them: a frame
/// whose shutter is looked up in few views has its lines in none of those (view3d's lines_step.h). Of the lines that are light, their light with the
/// cover over the whole shutter, and its shares; and the same of those that are shown as they are. The finish reads the light.
inline constexpr char kLinedPicture[] = "picture.lines.v1";
inline constexpr std::uint32_t kLinedPictures = 4;
/// The small picture alone.
inline constexpr char kGlowSource[] = "finish.glow-source.v1";
/// With a veil, as many records for that lie after them.
std::uint64_t glow_source_bytes(std::uint32_t width, std::uint32_t height, bool veils = false);

/// The kinds, the forms, their implementations and, after register_output_kinds, the fused forms with each output kind. For a
/// package that has a finish: its pipelines are not warmed for others. `fit`, for a registry whose output kinds are not the
/// production ones: what it needs changed of a fused form, or false to leave it out.
void register_finish(graph::Registry& r, const std::function<bool(graph::FusedForm&)>& fit = {});

/// A picture's finish added to a frame's graph: the node that holds it, `light`'s own where there is nothing to do.
/// `source`: the node of the small picture, where it is a product of its own; none where `light` holds it (kFinishLight) or
/// nothing is spread. `fixed`: an overlay (engine.overlay2d) of what is fixed to the frame. `effects` adds an author's, over the
/// picture it is given. The outputs then read what this returns.
graph::NodeRef add_finish(graph::GraphBuilder& b, graph::NodeRef light, std::optional<graph::NodeRef> source, std::optional<graph::NodeRef> fixed,
                          const Finish& finish, const FinishFrame& frame,
                          const std::function<graph::NodeRef(graph::NodeRef)>& effects = {});
/// The small picture of `light`, for `finish`. `overlay`: what lies over it all, where that may be brighter than white; a lamp in it
/// then gives light by how much of a pixel it covers (shaders/regions/overlay_lamp.slang).
graph::NodeRef add_finish_source(graph::GraphBuilder& b, graph::NodeRef light, const Finish& finish, graph::Input overlay = graph::Input::absent());

// ---- The spread's design ----

/// Bloom's widths at 1080 lines (the standard deviation, px) and what each has of the light; halation's.
struct SpreadWidth {
  double width, share;
};
inline constexpr std::array<SpreadWidth, 3> kBloomWidths{{{5, 0.40}, {22, 0.33}, {95, 0.27}}};
inline constexpr std::array<SpreadWidth, 2> kHalationWidths{{{7, 0.7}, {20, 0.3}}};
/// The veil's rule: its height, and the angle within which it no longer grows (degrees).
inline constexpr double kVeil = 10, kVeilCore = 0.25;

namespace abi {
inline constexpr std::uint32_t kSpreadReach = 12, kGlowPad = 2, kGrainTile = 256, kShoulder = 64;
/// finish_grids.slang's Kernel and Spread.
struct SpreadKernel {
  std::uint32_t reach, pad;
  float at[kSpreadReach + 1][2];
};
struct alignas(8) SpreadBlock {
  std::uint32_t extent[2], cells[2];
  std::int32_t grid[3][2];
  std::uint32_t cell;
  float bloom, halation;
  std::uint32_t pad;
  float across[5][2];
  SpreadKernel narrow, middle, wide;
};
static_assert(sizeof(SpreadKernel) == 112 && sizeof(SpreadBlock) == 432);
inline constexpr std::uint32_t kVeilWide = 8;
/// finish_grids.slang's Veil.
struct alignas(8) VeilBlock {
  std::uint32_t extent[2], cells[2];
  std::int32_t grid[3][2];
  std::uint32_t cell;
  float amount;
  std::uint32_t look;
  float per_pixel, rest;
  std::uint32_t pad;
  float wide[kVeilWide][2];
  SpreadKernel narrow;
};
static_assert(sizeof(VeilBlock) == 240);
/// finish_picture.slang's Finish.
struct alignas(16) FinishRow {
  std::uint64_t picture, glow, smooth, grain, overlay, overlay_tiles;
  float glow_texel[2];
  std::uint32_t glow_shift;
  std::uint32_t flags;
  float bloom, level, contrast, pivot, saturation, grain_amount, dither, peak;
  float shadows[4], lights[4];  // the exposure after the shadows, halation after the lights
  std::uint32_t width, seed;
  std::uint64_t glow_read_at;  // of glow_read, which the shader's struct ends before
  float to_output[3][4], from_output[3][4];
  float middle[2], corners[2];  // half of the picture's sides, and by what a squared way from there, px, is 1 at its edge (finish_picture.slang)
  float vignette, top;
  std::uint64_t shoulder;  // of design_shoulder
  float shows, video_rows[8], pad[3];  // an output kind's fused_rows, for a kernel that composes the picture too
  float glow_read[16][4];
  float shoulder_at[2][kShoulder];
};
static_assert(sizeof(FinishRow) == 1088);
}  // namespace abi

/// The spread of a picture of this extent.
abi::SpreadBlock design_spread(std::uint32_t width, std::uint32_t height, float bloom, float halation);
/// For 3D with this look (FinishFrame's number) on an output whose brightest is `peak`: what a grey that it shows is on a screen 100
/// times as bright, whose light the spread takes, and back (finish_picture.slang, shoulderUp and shoulderDown, which say the nodes).
const std::array<std::array<float, abi::kShoulder>, 2>& design_shoulder(std::uint32_t look, float peak);
/// The veil's over one, seen as FinishFrame says.
abi::VeilBlock design_veil(std::uint32_t width, std::uint32_t height, float half_height);
/// What the four cells about a place count for in it, the place `t` past the second of them. A cubic spline's weights shake a
/// little as a light moves over the cells: they keep its light, its place and its width the same wherever the place lies, but
/// not the next even moment. These do, but for t^4: the four that also have the variance 5/12, a twelfth more than the spline's.
inline constexpr double kGlowReadVariance = 5.0 / 12;
std::array<double, 4> glow_read(double t);
/// How the pixels of a cell of `px` px (2, 4, 8 or 16) read the glow's grid along an axis, in two of the sampler's reads: where each lies, in cells from the first of the pixel's own cell, and what the second counts for. A sampler places a
/// read in 256ths of a cell, which alone would shake the glow of a light that moves: so both lie on one, and are chosen with their
/// weight so that together they have the place exactly and read a glow as nearly as glow_read does as can be.
const std::array<std::array<float, 4>, 16>& design_glow_read(std::uint32_t px);
/// The gain that makes the grain as strong at every size of the picture, and the cells of its noise in a pixel.
struct GrainScale {
  float cells, gain;
};
GrainScale design_grain(std::uint32_t height);

}  // namespace palladion::render::loop
