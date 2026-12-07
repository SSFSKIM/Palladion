// The table of view transforms (C1 FD10): the preset names one, and the composite applies it to
// pre-exposed scene radiance (radiance in nits times 1 / (1.2 x 2^EV100)), giving display-linear
// colour. An entry is a formula or a lookup table baked from OpenColorIO's CPU processor; K6.a
// holds the one formula entry, K6.b adds the baked AgX and ACES 2.1 tables.
#pragma once
#include <cstdint>
#include <span>
#include <string_view>

namespace palladion::render::frame {

enum class ViewTransformKind : std::uint8_t { Formula, Table };

struct ViewTransformEntry {
  std::string_view name;      // the preset's settings.view_transform
  ViewTransformKind kind;
  std::uint32_t shader_id;    // composite_common.slang's kView* constant
  std::string_view definition;
};

// Every entry, in table order.
std::span<const ViewTransformEntry> view_transforms();
// The entry of that name, or null.
const ViewTransformEntry* find_view_transform(std::string_view name);

// `test:reinhard-w4`, S3's stand-in that the closed-form fixtures name: per channel
// clamp(x (1 + x/16) / (1 + x), 0, 1), so TM(4) = 1 and TM(2) = 0.75 exactly.
double reinhard_w4(double x);

}  // namespace palladion::render::frame
