// What the compiler says, in the words an author's shader is written in.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace palladion::shaderc {

/// A message with the compiler's names of types as an author writes them: float3 for vector<float,3>, Tex2D for the handle of one.
std::string spelled(std::string text);

/// After a message that names types of the engine's modules: what each of them has, and what makes one that was wanted.
/// "; a SpreadNormal has float3 direction, float spread". Empty where it names none.
std::string offered(const std::string& text);

/// What is declared at a line of a module or a file, up to its body and on one line. Empty where nothing is.
std::string declared_at(std::string_view text, std::uint32_t line);

}  // namespace palladion::shaderc
