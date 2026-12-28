// The outputs of a video: names that a command gives and a preset's settings.output_transform holds. The picture is the
// same one for all of them, in linear light over sRGB's primaries with graphics white at 1; an output is what the last step
// makes of it (palladion/render/loop/outputs.h) and what the file then says of its samples (palladion/media/video.h).
#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

namespace palladion::ir {

enum class OutputTransform : std::uint8_t {
  Srgb,       // sRGB's own samples, of 8 bits or 10
  Rec709,     // gamma 2.4 (BT.1886), how a reference display reads a BT.709 file
  DisplayP3,  // sRGB's curve over P3's primaries
  Pq,         // BT.2100 PQ: graphics white at 203 nits, the peak at 1,000
};

struct OutputName {
  OutputTransform id;
  std::string_view name;
};

inline constexpr std::array kOutputTransforms = {
    OutputName{OutputTransform::Srgb, "sRGB"},
    OutputName{OutputTransform::Rec709, "Rec.709"},
    OutputName{OutputTransform::DisplayP3, "Display P3"},
    OutputName{OutputTransform::Pq, "PQ"},
};

constexpr std::optional<OutputTransform> output_transform_of(std::string_view name) {
  for (const OutputName& o : kOutputTransforms)
    if (o.name == name) return o.id;
  return std::nullopt;
}
constexpr std::string_view name(OutputTransform t) { return kOutputTransforms[std::size_t(t)].name; }

// For a message that refuses another name.
constexpr std::string_view kOutputTransformNames = "sRGB, Rec.709, Display P3, PQ";

// Why no PQ video is made of 3D light by a view transform that is none of the looks (palladion/ir/look.h, shows_on_pq): its
// curve was made for a screen whose peak is white.
constexpr std::string_view kNoPqSceneLight = "its view transform ends at white; on PQ, 3D light is shown by the looks film, vivid and soft";

}  // namespace palladion::ir
