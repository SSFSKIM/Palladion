// The OpenColorIO CPU comparison of C1 FD15 (K4.a): a configuration's display view evaluated
// by OpenColorIO's CPU processor, at full precision, on a registered set of scene-linear
// patches and ramps, giving the 8-bit codes a GPU view transform must reproduce within one
// code. The harness evaluates the view; it never bakes a lookup table, which is what it judges.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "palladion/reference/image.h"

namespace palladion::reference::ocio {

// The registered patch set, "palladion.ocio-patches/1": scene-linear RGB with sRGB (Rec.709)
// primaries, one patch per pixel, row-major in an image kPatchWidth wide, padded with black.
// Its content is fixed: a change is a new set with a new name, never an edit of this one.
inline constexpr const char* kPatchSet = "palladion.ocio-patches/1";
inline constexpr int kPatchWidth = 64;
struct Patch {
  float rgb[3];
  std::string group;  // grey-ramp, channel-ramp, hue-sweep, colorchecker, edge, pad
};
std::vector<Patch> patches();
ImageF32 patch_image();  // RGBA float32, alpha 1

struct View {
  std::string config;       // a file path or an ocio:// built-in URI
  std::string input_space;  // the colour space of the patches (scene-linear, Rec.709 primaries)
  std::string display, view;
};
// Codes of each patch through the view: OCIO's CPU processor with lossless optimisation and
// float32 in and out, then floor(clamp(v, 0, 1) * 255 + 0.5). RGB, kPatchWidth wide. Patches
// whose output is not finite are listed and carry code 0; `compare` skips them, and
// `pld-ocio-check compare` fails when there are any.
struct Expected {
  ImageU8 codes;
  std::vector<int> non_finite;  // patch indices
};
Expected expected_codes(const View& v);

// The candidate's codes (RGB or opaque RGBA, the patch image's size) against the expectation.
struct Comparison {
  int max_abs_code = 0, worst_patch = -1;
  size_t patches_compared = 0, patches_beyond_1 = 0;
};
Comparison compare(const Expected& e, const ImageU8& candidate);
// What the report names: the OCIO version and the configuration's and processor's cache ids.
struct Provenance {
  std::string ocio_version, config_cache_id, processor_cache_id;
};
Provenance provenance(const View& v);

// Displays, views per display and colour spaces of a configuration, as lines of text.
std::string describe(const std::string& config);

}  // namespace palladion::reference::ocio
