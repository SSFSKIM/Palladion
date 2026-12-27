// What a build's shaders say, by the code that the compiler kept for its checks (eval/shader_says.h, shaderc/asked.h).
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string_view>

#include "palladion/eval/shader_says.h"
#include "palladion/ir/hash.h"
#include "palladion/ir/schema.h"

namespace palladion::scene {

/// The code that is run at one place (wire.fbs Compiled.examined), of a source by its hash in the package, a type of it and the
/// formulas that it was built with (Shader.formula_key), and of a DataTexel whether for texels of 32 bits (`full`) or fewer; empty where there is none.
using ExaminedCode = std::function<std::span<const std::uint8_t>(const ir::Hash& source, std::string_view type, const ir::Hash& formulas, schema::ShaderPoint point, bool full)>;
std::unique_ptr<const eval::OpensShaderSays> shader_says(ExaminedCode examined);

}  // namespace palladion::scene
