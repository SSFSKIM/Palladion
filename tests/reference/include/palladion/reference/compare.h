// The comparison measures of C1 FD15 (K4.a): code differences and PSNR, coverage error,
// conflation bleed, CIEDE2000, entity-buffer difference, and decode-and-compare over YUV
// planes; and FD15's tolerances as named profiles. `pld-compare` is the command over them.
#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "palladion/reference/image.h"

namespace palladion::reference {

// ---- code differences ---------------------------------------------------------------------

// Both images must have the same size and channel count, an image without alpha being read
// as opaque RGBA: S1 calibrated PSNR over RGBA, and an opaque frame's redundant alpha must not
// move a verdict.
struct CodeDiff {
  int width = 0, height = 0, channels = 0;  // channels compared
  double mse = 0;                           // mean squared code difference over every compared sample
  std::optional<double> psnr_db;            // 10 log10(255^2 / mse); empty when the images are equal
  int max_abs_code = 0;
  int worst_x = -1, worst_y = -1;           // a pixel holding max_abs_code
  // For each threshold t: pixels whose largest channel difference exceeds t.
  std::vector<std::pair<int, size_t>> pixels_over;
  size_t over(int t) const;  // pixels_over for t (it must be one of the thresholds)
};
CodeDiff diff_codes(const ImageU8& ref, const ImageU8& cand, const std::vector<int>& thresholds = {0, 1, 3, 8});

// ---- isolated pixels (xbackend-3d) ---------------------------------------------------------

// The pixels beyond 8 codes, each with whether it is isolated: no in-image neighbour (its eight,
// or the five or three it has at the image's edge or corner) is beyond 8 codes too. xbackend-3d excepts an isolated pixel from "none
// beyond 8 codes" (K6.i): two rasterisers snap a vertex to their 1/256-pixel grids from positions
// a few ulps apart, so one 3D sample of a pixel at an edge can be covered on one backend only. The same edge can turn a
// sample of the pixel beside it, by a few codes where the two colours are close.
//
// What it gives up (FD15): a single isolated pixel that is wrong on one backend (a one-sample
// firefly, a one-sample crack) is not caught. In resolved pixels it cannot be told from a tie;
// one that matters clusters or multiplies, where the isolation test or the first clause catches
// it. A pixel that recurs at one place from frame to frame is listed in the member's report and
// is not failed: on a still scene a true tie recurs the same way. A still closed surface with a
// crack shows as such a recurring pixel, and `K8.s` closes it in the mesh, where a crack is
// exact: its mesh test is the check for it.
struct IsolatedPixel {
  int x = 0, y = 0;
  int code = 0;                      // the pixel's largest channel difference
  std::array<int, 4> ref{}, cand{};  // its value on each image
  bool isolated = false;
};
std::vector<IsolatedPixel> pixels_beyond(const ImageU8& ref, const ImageU8& cand);  // the profile's 8, fixed

// Per-pixel largest channel difference, black at 0, a ramp saturating at 8 codes, and any
// pixel at 1 code or more never black (S1's heatmap).
ImageU8 diff_heatmap(const ImageU8& ref, const ImageU8& cand);

// ---- conflation bleed ---------------------------------------------------------------------

// Interior: pixels whose exact union coverage is at least 1 - 1e-6, then eroded by `erode`
// pixels (8-neighbourhood), so a candidate's coarser flattening of the union's outer curve is
// not counted. Bleed per colour channel is the largest shortfall of the candidate below the
// reference there (S1 section 3); zero bleed means none.
struct Bleed {
  int erode = 1;
  size_t interior_pixels = 0, interior_pixels_uneroded = 0;
  std::array<int, 3> bleed_code{0, 0, 0}, bleed_code_uneroded{0, 0, 0};
  int interior_max_abs_code = 0;
  bool zero_bleed() const { return interior_pixels > 0 && bleed_code == std::array<int, 3>{0, 0, 0}; }
};
Bleed bleed(const ImageU8& ref, const ImageU8& cand, const ImageF32& union_coverage, int erode = 1);

// ---- coverage error -----------------------------------------------------------------------

// `cand` channel `channel` against the exact coverage (one channel) of a white-on-black
// fixture; edge pixels are those whose exact coverage is strictly between 0 and 1.
struct CoverageError {
  double max = 0, rms_edge = 0, p999_edge = 0;
  size_t edge_pixels = 0;
  int worst_x = -1, worst_y = -1;
};
CoverageError coverage_error(const ImageF32& ref_coverage, const ImageF32& cand, int channel = 0);

// ---- colour difference --------------------------------------------------------------------

struct Lab {
  double L, a, b;
};
Lab srgb8_to_lab(uint8_t r, uint8_t g, uint8_t b);  // sRGB-encoded codes, D65
double ciede2000(const Lab& x, const Lab& y);       // Sharma, Wu and Dalal (2005)
struct DeltaE {
  double threshold = 0, mean = 0, max = 0, p99 = 0;
  size_t over = 0;  // pixels with dE00 > threshold
};
// Colour channels only (the first three); both images opaque display-encoded RGB(A).
DeltaE delta_e2000(const ImageU8& ref, const ImageU8& cand, double threshold = 1.0);

// ---- entity buffers -----------------------------------------------------------------------

struct EntityDiff {
  size_t pixels = 0, differing = 0;
  double fraction() const { return pixels ? double(differing) / double(pixels) : 0.0; }
};
EntityDiff entity_diff(const ImageU32& ref, const ImageU32& cand);

// ---- decode and compare -------------------------------------------------------------------

enum class YuvLayout { NV12, YUV420P, P010 };
struct YuvFrame {  // planes as the encoder sees them; NV12's and P010's interleaved chroma is split into u and v
  std::vector<uint8_t> y, u, v;
  int sample_bytes = 1;  // 2: P010's samples, ten bits at the top of sixteen, low byte first
};
std::vector<YuvFrame> read_yuv_frames(const std::string& path, int width, int height, YuvLayout layout);

struct DecodeCompare {
  size_t source_frames = 0, decoded_frames = 0;
  struct Frame {
    std::array<std::optional<double>, 3> plane_psnr_db;  // empty: plane identical
    // With the nearest-source search: per plane, the source frame whose plane is nearest the
    // decoded plane by MSE (its own index when it is strictly nearest), and the margin.
    std::array<size_t, 3> nearest_source{0, 0, 0};
    std::array<double, 3> own_mse{0, 0, 0}, best_other_mse{0, 0, 0};  // infinity when no other source
  };
  std::vector<Frame> frames;  // one per decoded frame present in both
  std::optional<double> min_plane_psnr_db;  // empty when every plane of every frame is identical
  bool bit_exact = false;                   // equal counts, at least one frame, every plane identical
  bool searched = false;                    // the nearest-source search ran
  int window = 0;                           // and over sources within +-window only (0: all of them)
  bool all_nearest_own = false;             // every plane of every decoded frame strictly nearest its own source
  // Presentation times, when given: exact rationals in seconds, one per frame.
  std::optional<bool> timestamps_equal;
  // Optional diagnostics, never part of a verdict. Plane order Y, U, V; sample index is
  // zero-based within that plane, first in a tie. Adjacent-pair measures start at frame 1.
  struct Quality {
    std::array<int, 3> peak_code{};
    std::array<size_t, 3> peak_sample{};
    std::array<std::optional<double>, 3> residual_delta_rms;  // RMS of change in (decoded - source)
    std::optional<bool> source_held;                         // all three source planes unchanged
  };
  std::vector<Quality> quality;  // parallel to frames when quality_detail is requested
};
// `search`: compare each decoded plane with every other source's (FD15's "nearer its own source
// than any other frame's"); `window` > 0 restricts that to nearby sources, a diagnostic only.
// Errors are in codes of 8 bits whatever the samples have; `quality_detail` is for samples of 8.
DecodeCompare decode_compare(const std::vector<YuvFrame>& sources, const std::vector<YuvFrame>& decoded, bool search,
                             int window = 0, int threads = 0, bool quality_detail = false);
// One presentation time per line as `PTS TB_NUM/TB_DEN` (ffprobe's pts and time_base) or a
// rational `NUM/DEN` in seconds; returned reduced, as (num, den).
std::vector<std::pair<long long, long long>> read_timestamps(const std::string& path);

// ---- FD15 tolerances as profiles ----------------------------------------------------------

struct Check {
  std::string name;
  bool pass = false;
  std::string detail;
};
struct Verdict {
  std::vector<Check> checks;
  bool pass() const;
};

// Image profiles: "within-1" (every pixel within 1 code), "xbackend-3d" (at least 99.99% of
// pixels within 1 code, none beyond 8 except an isolated pixel, entity indices differ on at most
// 0.001%; needs the entity measure, and `beyond8` (pixels_beyond of the same images) to except
// anything: without it every pixel beyond 8 fails), "psnr-48", "f-abut-white" (zero bleed on the interior eroded by
// exactly one pixel and PSNR at least 48 dB; needs the bleed measure). Returns false for an
// unknown name; throws when a needed measure is missing.
bool apply_image_profile(const std::string& profile, const CodeDiff& d, const std::optional<Bleed>& b,
                         const std::optional<EntityDiff>& e, Verdict& out,
                         const std::vector<IsolatedPixel>* beyond8 = nullptr);
// "f-coverage": coverage error at most 0.12 per pixel and RMS over edge pixels at most 0.025.
bool apply_coverage_profile(const std::string& profile, const CoverageError& c, Verdict& out);
// "decode" (the hand-off sequence: equal frame counts, every plane at least 35 dB, every plane
// nearest its own source over all sources), "decode-scene" (equal counts, exact timestamps,
// every plane at least 35 dB), "lossless" (bit for bit). Every profile needs at least one frame.
bool apply_decode_profile(const std::string& profile, const DecodeCompare& d, Verdict& out);
std::vector<std::string> image_profiles();
std::vector<std::string> coverage_profiles();
std::vector<std::string> decode_profiles();

}  // namespace palladion::reference
