// Numbers on a grid, for the shaders that read them (package.fbs SampledField): one sample of a column as a texture, kept in
// the loop's one store as a picture is, by its own values' hash, so that a film's samples come and go one at a time.
#pragma once
#include <memory>
#include <vector>

#include "palladion/render/package/package.h"
#include "palladion/render/loop/residency.h"
#include "palladion/scene/description.h"

namespace palladion::render::package {

/// The store's request for these, one content each, in their order. Floats of 16 bits stay so; any other number is one of 32.
loop::ResidentRequest field_samples(const std::vector<std::shared_ptr<const scene::FieldSample>>& samples, ResourceFn resources);

}  // namespace palladion::render::package
