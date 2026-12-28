// The code that reads the images on surfaces is in modules of its own, one beside each that shades (shaders/view3d/images.slang),
// and so is the code that asks what the air holds (shaders/view3d/air.slang).
#pragma once
#include <array>
#include <memory>
#include <span>

#include "palladion/graph/exec.h"
#include "palladion/render/view3d/raster_step.h"

namespace palladion::render::view3d::images_step {

/// After all of an executable's pipelines, each of them once more: from the module with images where there is one.
/// `more`: those of another library, each with its own.
void with_images(graph::Executable&, std::span<const std::array<std::shared_ptr<const gpu::ShaderModule>, 2>> more = {});
/// The same with the modules that ask the air, where there is one, and after those each once more for air with bodies in it;
/// before with_images.
void with_air(graph::Executable&, std::span<const std::array<std::shared_ptr<const gpu::ShaderModule>, 2>> more = {});
/// The same with the modules that draw whole_lamps.slang's lamps, where there is one; before with_images.
void with_lamps(graph::Executable&);
/// Without what with_images added of this library's.
void without_images(graph::Executable&);

using Pipelines = std::span<gpu::Pipeline* const>;
/// Those for a kernel that shades a frame's surfaces: with images where any has one.
Pipelines of_frame(const graph::RecordContext&, bool images);
/// A raster's three, by their places among the executable's own; and touching() of them, whose first lies at `again` and the
/// second after it.
raster_step::Pipelines of_draws(Pipelines all, std::size_t whole, std::size_t cut, std::size_t again = 0);
inline raster_step::Pipelines of_draws(Pipelines all, std::size_t whole) { return of_draws(all, whole, whole); }
/// The same after with_lamps, for a frame with lamps such as those or without; and the pipeline of draws whose faces the pass
/// leaves out, with touching() of that at `again_facing`.
raster_step::Pipelines of_draws(Pipelines all, bool lamps, std::size_t whole, std::size_t cut, std::size_t facing, std::size_t again = 0, std::size_t again_facing = 0);

}  // namespace palladion::render::view3d::images_step
