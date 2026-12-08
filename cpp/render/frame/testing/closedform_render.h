// The frame entry point as K4.b's closed-form runner's renderer (closedform.h, "Attaching a
// renderer"), for K6's GPU tests and pld-frame-closedform.
#pragma once
#include <memory>
#include <span>
#include <stdexcept>
#include <string>

#include "palladion/reference/closedform.h"
#include "palladion/render/frame/frame.h"
#include "palladion/rhi/preset.h"

namespace palladion::render::frame::testing {

// The registry the renderer resolves against: Tier 1's variants and preference lines.
const rhi::VariantRegistry& registry();

// A fixture's preset (root Preset, preferences left empty: closedform.h) with the registry's
// preference lines, resolved for `device`; throws std::runtime_error naming why it does not resolve.
// A non-empty `transparency` replaces the lines of tier1.transparency with that one variant, so a
// test or a tool renders with the variant it names (the preset chooses: FD8).
rhi::ResolvedPreset resolve(std::span<const std::uint8_t> preset, const rhi::Caps& device, std::string_view transparency = {});

// Renders a closed-form input through a FrameRenderer made for its preset, with the entity buffer.
reference::closedform::Rendered render(rhi::Device& device, const reference::closedform::RenderInput& in, FrameOptions options = {},
                                       std::string_view transparency = {});

}  // namespace palladion::render::frame::testing
