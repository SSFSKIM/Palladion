// What a scene asks of the shaders its package brings, without drawing a frame (C12 N6): for the build, which tries each
// shader on it.
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "palladion/eval/scene.h"
#include "palladion/ir/diagnostics.h"
#include "palladion/scene/description.h"

namespace palladion::scene {

/// Every different call the scene's effects and its surfaces' materials make, of themselves and of the shaders whose textures they read (which a call
/// also holds), at frames spread over it: its first, its last and the middle, and five between where those differ. In the
/// order they are met. SHADER_FIELD, and nothing, where a frame gives a shader what is no finite number.
std::optional<std::vector<std::shared_ptr<const ShaderCall>>> shader_calls(const eval::SceneEvaluator& scene, ir::Diagnostics& diagnostics);

/// How far a filter may read in a frame of `height` pixels, in pixels: its reach there, a part of one counted whole.
std::uint32_t reach_pixels(const ShaderCall& call, std::uint32_t height, double frame_height);

/// The least and the greatest value of each component of a field's sample; `resource` gives a resource's bytes by its hash.
std::vector<std::array<double, 2>> bounds(const FieldSample& sample, const std::function<std::span<const std::uint8_t>(const Hash&)>& resource);

/// The words a kernel is given for a call's `values`: those of a [Color] field made linear light, as the frame's colours
/// are; the rest as they are.
std::vector<std::uint32_t> params_words(const schema::BakedShader& shader, const ShaderCall& call);

}  // namespace palladion::scene
