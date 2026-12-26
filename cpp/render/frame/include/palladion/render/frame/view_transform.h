// The table of view transforms (C1 FD10): the preset names one, and the composite applies it to
// pre-exposed scene radiance (radiance in nits times 1 / (1.2 x 2^EV100)), giving display-linear
// colour. An entry is a formula or an OpenColorIO view, whose GPU code and tables OpenColorIO
// generates at build time from the config (shaders/frame/CMakeLists.txt): `AgX` from the config
// Palladion writes (cpp/render/frame/colour/), `ACES 2.1` from OpenColorIO's built-in config.
// `Khronos PBR Neutral` and `film 2` are formulas of the build's table, and so are the three looks
// on PQ (shaders/common/palladion/looks.slang). All take light over Rec. 2020's primaries. What an
// author names is a look (palladion/ir/look.h). Each is
// within one 8-bit code of OpenColorIO's CPU processor, or of its formula in float64, on K4's patch
// set (frame_gpu_test).
#pragma once
#include <cstdint>
#include <span>
#include <string_view>

#include "palladion/ir/hash.h"

namespace palladion::render::frame {

enum class ViewTransformKind : std::uint8_t { Formula, OpenColorIO };

struct ViewTransformEntry {
  std::string_view name;      // the preset's settings.view_transform
  ViewTransformKind kind;
  std::uint32_t shader_id;    // composite_common.slang's kView* constant
  std::string_view definition;  // the formula, or the OpenColorIO version, config, display, view and input
};

// Every entry, in table order.
std::span<const ViewTransformEntry> view_transforms();
// The entry of that name, or null.
const ViewTransformEntry* find_view_transform(std::string_view name);

// The colour configuration hash of FD6's render epoch (palladion/ir/keys.h, RenderEpochInputs::
// colour_config): BLAKE3 over each of the build's views: its config as written, the GPU code
// generated from it and its tables, or the file it is written in.
ir::Hash colour_configuration_hash();

// `test:reinhard-w4`, S3's stand-in that the closed-form fixtures name: per channel
// clamp(x (1 + x/16) / (1 + x), 0, 1), so TM(4) = 1 and TM(2) = 0.75 exactly.
double reinhard_w4(double x);

}  // namespace palladion::render::frame
