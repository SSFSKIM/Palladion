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

// Both images must have the same size. Channel counts must match, except that RGB against
// RGBA compares the three colour channels when the RGBA image is opaque everywhere.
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

enum class YuvLayout { NV12, YUV420P };
struct YuvFrame {  // planes as the encoder sees them; NV12's interleaved chroma is split into u and v
  std::vector<uint8_t> y, u, v;
};
std::vector<YuvFrame> read_yuv_frames(const std::string& path, int width, int height, YuvLayout layout);

struct DecodeCompare {
  size_t source_frames = 0, decoded_frames = 0;
  struct Frame {
    std::array<std::optional<double>, 3> plane_psnr_db;  // empty: plane identical
    size_t nearest_source = 0;                           // the source nearest by MSE over all planes
    double own_mse = 0, best_other_mse = 0;              // best_other_mse: infinity when no other source is compared
  };
  std::vector<Frame> frames;  // one per decoded frame present in both
  std::optional<double> min_plane_psnr_db;  // empty when every plane of every frame is identical
  bool bit_exact = false;                   // equal counts and every plane identical
  bool all_nearest_own = false;             // every decoded frame is strictly nearest its own source
};
// `window`: compare each decoded frame with sources within +-window of its index (0: all).
DecodeCompare decode_compare(const std::vector<YuvFrame>& sources, const std::vector<YuvFrame>& decoded, int window = 0,
                             int threads = 0);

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
// pixels within 1 code, none beyond 8, entity indices differ on at most 0.001% when entity
// buffers are compared), "psnr-48", "f-abut-white" (zero bleed and PSNR at least 48 dB;
// needs the bleed measure). Returns false for an unknown name.
bool apply_image_profile(const std::string& profile, const CodeDiff& d, const std::optional<Bleed>& b,
                         const std::optional<EntityDiff>& e, Verdict& out);
// "f-coverage": coverage error at most 0.12 per pixel and RMS over edge pixels at most 0.025.
bool apply_coverage_profile(const std::string& profile, const CoverageError& c, Verdict& out);
// "decode" (the hand-off sequence: equal frame counts, every plane at least 35 dB, every frame
// nearest its own source), "decode-scene" (equal counts, every plane at least 35 dB),
// "lossless" (bit for bit).
bool apply_decode_profile(const std::string& profile, const DecodeCompare& d, Verdict& out);
std::vector<std::string> image_profiles();
std::vector<std::string> coverage_profiles();
std::vector<std::string> decode_profiles();

}  // namespace palladion::reference
