// The closed-form fixture runner (C1 K4.b, gate G5): fixtures whose expected frame is
// computed on the CPU in float64 from root I4's resolve as C1 FD10 states it, independently
// of the renderer it judges. This library links K1's schema and snapshot validator and
// nothing of cpp/render/.
//
// A fixture is a hand-built FrameSnapshot, a Preset, the resources the snapshot names by
// hash, and an Expectation. The runner validates the snapshot (validate_snapshot, with the
// preset's shutter steps) and the preset, hands the inputs to a renderer, and compares its
// 8-bit frame with the expectation.
//
// Adding fixtures (another child): define them in a source file in your own path holding a
// namespace-scope `const Registrar` per fixture, compile it into an OBJECT library that links
// pld_closedform, and link that object library into the runner binary that should carry them
// (a static library would drop a translation unit nothing refers to). Names are unique across
// the registry; prefix yours with your child ("k6-grey-card"). This harness's own fixtures
// (S3's) are the OBJECT library pld_closedform_s3: a renderer's runner links it, and
// pld_closedform alone carries no fixture. Asking run() for a name that is not linked in is an
// error result, never an empty pass.
//
// Attaching a renderer: in process, a renderer's own test links pld_closedform and calls
// run() with a RenderFn; out of process, `pld-closedform export` writes the inputs and
// `pld-closedform check` judges frames a renderer wrote (cli_main, below).
//
// Conventions every expectation here assumes; a renderer passes these fixtures only if it
// renders to them.
//  - Tone map TM(L), display-linear, of scene radiance L, by the preset's view transform
//    (tone_map() below): `test:reinhard-w4` is per channel clamp(x (1 + x/16) / (1 + x), 0, 1)
//    with x = L * exposure, in float64, so TM(4) = 1 and TM(2) = 0.75 at unit exposure; it
//    is the analytic stand-in S3 used, and the expectations of S3's fixtures stay float64
//    end to end under it. `ACES 2.1` is dec(view(L * exposure)) through OpenColorIO's CPU
//    processor (float32; built-in config cg-config-v5.0.0_aces-v2.1_ocio-v2.6, display
//    `sRGB - Display`, view `ACES 2.0 - SDR 100 nits (Rec.709)`, input `Linear Rec.709
//    (sRGB)`). `film 2` is film2() below. `AgX` is the same through the config K6 writes, cpp/render/frame/colour/agx.ocio
//    (display `sRGB - Display`, view `AgX`). Another name is refused until it is added to tone_map().
//  - Output transform `sRGB`: enc/dec are the piecewise sRGB functions; the expected 8-bit
//    code is 255 * enc(clamp(display-linear, 0, 1)) rounded half up, and the tolerance counts
//    whole codes from it, as pld-compare's profiles do (swap-pixel-a's 127.5 is code 128).
//  - Exposure: scene radiance L, in nits, reaches the tone map as L * 1 / (1.2 * 2^EV100)
//    (the photometric convention for EV at ISO 100), EV100 the stored float32 value. S3's
//    fixtures store exposure_ev100 = float(-log2(1.2)), under which radiance passes within
//    1e-7 of unscaled; expectations apply the scale of the stored value exactly.
//  - With no lights and a zero environment a scene-referred surface's radiance is its
//    emission; a translucent draw composites with straight alpha base_color.a:
//    L = a E + (1 - a) L_behind. A DisplayReferred Tier-1 draw shows base_color.rgb as
//    display-linear colour with alpha base_color.a, unlit.
//  - The background is display-referred and behind everything: a 3D sample nothing covers
//    has o = dec(background), a = 1, L = 0; under scene-referred content of coverage c and
//    premultiplied radiance R it shows as c TM(R / c) + (1 - c) dec(background) (FD10; root
//    I4's Background bullet, 30ba356).
//  - Ties at equal depth: the later draw in tier1.draws is in front.
//  - Orthographic camera: ortho_height is the full vertical extent; the horizontal extent is
//    ortho_height times the output's aspect; pixel row 0 is at the top. Overlay frame units
//    (origin at the centre, +Y up) scale to output pixels by output_width / frame_size.x.
//  - Entity (FD5): the frontmost drawing of the overlay with an alpha above 0 at any of the four 3D
//    sample positions, and where there is none the frontmost 3D contributor at position 0, 0 for
//    none (kit::pixel_entity); sample 0 of the standard 4x pattern
//    lies at (0.375, 0.125) in the pixel. The buffer is taken at the frame's time, the first
//    shutter step (FD5, FD6).
//  - A fixture's preset fixes the settings (what is rendered) and leaves `preferences` empty;
//    the renderer under test supplies the preference lists (how): in process the variant its
//    test judges, through export/check the renderer's command line, from a named built-in
//    preset or flags. An exported preset is therefore not resolvable on its own (FD8), by
//    design: every variant is judged by the same fixtures (K6.b).
//  - Overlay states are compared as the expectation gives them when the resolve forms runs:
//    a fixture keeps distinct states apart by more than the renderer's storage precision
//    (FD9 delivers them as half floats).
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "palladion/ir/hash.h"

namespace palladion::reference::closedform {

using Bytes = std::vector<std::uint8_t>;
using Rgb = std::array<double, 3>;

/// An entity expectation that accepts any value.
inline constexpr std::uint32_t kAnyEntity = 0xFFFFFFFFu;

struct Expectation {
  std::uint32_t width = 0, height = 0;
  /// Display-linear RGB per pixel, row-major from the top row.
  std::vector<Rgb> linear;
  /// Expected entity per pixel (kAnyEntity: not checked); empty: entities not checked.
  std::vector<std::uint32_t> entity;
  /// The largest allowed difference, in 8-bit codes, between a rendered channel and the
  /// expectation's code rounded to the nearest (half up; FD15: 1).
  double tolerance_codes = 1.0;
  /// Pixels that must show the expectation's code itself, whatever the tolerance (1 per pixel; 0: the
  /// tolerance); empty: none.
  std::vector<std::uint8_t> exact;
  /// The same for a renderer that takes solids by the area they have of a pixel and not by its samples: other than `linear` only
  /// where no drawing covers the pixel in part, for what one hides there the samples tell. Empty: not stated.
  std::vector<Rgb> by_area;
};

/// What a fixture's build returns: the renderer's inputs and the expectation.
struct Built {
  Bytes snapshot;  // root FrameSnapshot
  Bytes preset;    // root Preset (unresolved; resolution is K2's)
  std::map<ir::Hash, Bytes> resources;  // every resource the snapshot names, by hash
  Expectation expect;
};

struct Fixture {
  std::string name;
  std::string summary;
  std::function<Built()> build;
};

/// Every fixture linked into this binary, sorted by name.
const std::vector<Fixture>& fixtures();

/// Adds a fixture at static initialisation; a duplicate name aborts the program.
struct Registrar {
  explicit Registrar(Fixture f);
};

/// The inputs a renderer receives (views into the Built, valid during the call).
struct RenderInput {
  const std::string& name;
  const Bytes& snapshot;
  const Bytes& preset;
  const std::map<ir::Hash, Bytes>& resources;
};

/// A rendered frame: RGBA8, sRGB-encoded, row-major from the top row; entity ids per pixel
/// when the renderer has them.
struct Rendered {
  std::uint32_t width = 0, height = 0;
  Bytes rgba8;
  std::optional<std::vector<std::uint32_t>> entity;
};

/// Renders one fixture; throws std::exception to report a failure.
using RenderFn = std::function<Rendered(const RenderInput&)>;

struct WorstPixel {
  std::uint32_t x, y;
  int channel;
  double expected_code;  // unrounded, for diagnosis
  int expected;          // the rounded code the tolerance counts from
  int got;
};

struct Result {
  std::string name;
  bool pass = false;
  std::string error;                      // why the fixture did not run, when it did not
  std::vector<std::string> snapshot_diagnostics;
  std::uint32_t width = 0, height = 0;
  double tolerance_codes = 0;
  double max_code_diff = 0;               // over RGB channels
  std::uint64_t pixels_beyond_tolerance = 0;
  std::uint64_t entity_checked = 0, entity_mismatches = 0;
  bool entity_missing = false;            // the expectation states entities, the render had none
  std::vector<WorstPixel> worst;          // up to 16, largest difference first
  std::vector<std::pair<Rgb, std::uint64_t>> expected_values;  // distinct expected codes, up to 16
};

/// The checks that need no renderer: the preset parses and names a view transform tone_map()
/// knows and sRGB output, the snapshot passes validate_snapshot with the preset's
/// shutter steps, every hash-named mesh is among the resources, the expectation matches the
/// preset's output size. A non-empty `error` means the fixture cannot be judged.
Result prepare(const Fixture& f, const Built& b);

/// Compares a rendered frame with the expectation (after prepare passed).
Result judge(Result prepared, const Expectation& e, const Rendered& r);

/// Builds, prepares, renders and judges every registered fixture whose name passes
/// `filter` (all when empty).
std::vector<Result> run(const RenderFn& render, const std::vector<std::string>& filter = {});

/// JSON of a run: {"fixtures", "passed", "failed", "results": [...]}.
std::string to_json(const std::vector<Result>& results);

/// The command line: `list`, `export DIR [NAME...]`, `check DIR --rendered RDIR [--json OUT]
/// [NAME...]`. Exit 0 when every fixture passes, 1 when one fails, 2 on an error.
int cli_main(int argc, char** argv);

// ---- The resolve of FD10 in float64, for expectations ------------------------------------

double srgb_encode(double linear);  // piecewise sRGB, odd-extended below 0
double srgb_decode(double encoded);
/// clamp(x (1 + x/16) / (1 + x), 0, 1).
double reinhard_w4(double x);
/// 1 / (1.2 * 2^ev100).
double exposure_scale(double ev100);

/// Scene radiance -> display-linear colour, exposure included.
using ToneMap = std::function<Rgb(const Rgb&)>;
/// The tone map of a view transform at an exposure (header); throws for an unknown name.
ToneMap tone_map(const std::string& view_transform, float exposure_ev100);
/// The look film, version 2, as its page defines it (docs/doperpowers/specs/2026-12-25-c4-film-look.md): of light over Rec. 2020's
/// primaries, exposed, on a display of `peak` times white; `p3`: whose picture may use Display P3's primaries.
Rgb film2(const Rgb& light, double peak, bool p3);
/// Whether tone_map() knows the name.
bool known_view_transform(const std::string& view_transform);

/// One 3D sample of one step: display-referred premultiplied colour o and alpha a in front,
/// and the scene-referred radiance L behind them (not yet exposed).
struct Sample {
  Rgb o{};
  double a = 0;
  Rgb L{};
};

/// The overlay at one pixel and step: encoded premultiplied colour, alpha from its full 2D
/// coverage, and its alpha at each 3D sample's position.
struct Overlay {
  Rgb o_hat{};
  double a = 0;
  std::vector<double> b;  // one per sample; empty: zero at every sample
  bool operator==(const Overlay&) const = default;
};

struct Step {
  std::vector<Sample> samples;
  Overlay overlay;
};

/// One 3D sample's means over the instants of a run (root I4, "The picture at a place of the pixel"): what shows there
/// without a look, the scene's light as it arrives, how much of the sample the scene covers, and cover times luminance.
struct Exposure {
  Rgb O{}, S{};
  double W = 0, C = 0;
  void add(const Sample&, double share);
};
/// The picture there: O + (1 - k) o TM(S / o) + k W TM(S / W), with o = C / luminance(S), or W where there is no light, and
/// per channel k = clamp(O / (1 - W), 0, 1).
Rgb place_picture(const Exposure&, const ToneMap& tm);

/// A pixel's display-linear colour by FD10 and root I4: consecutive steps with equal overlay state form a run; each 3D
/// sample has its own means over the run and its own picture, the backdrop B is their sum with the weights
/// q_s = (1 - b_s) / sum(1 - b_s), and it meets the overlay as dec(o_hat + (1 - a) enc(B)) (B itself when a = 0,
/// dec(o_hat) when a = 1); runs are weighted by their share of the steps.
Rgb resolve(const std::vector<Step>& steps, const ToneMap& tm);

}  // namespace palladion::reference::closedform
