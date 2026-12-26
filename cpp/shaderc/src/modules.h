// The Slang modules a package's shader is compiled with, by the path an import finds them at (embed.py).
#pragma once
#include <array>
#include <span>
#include <string_view>

namespace palladion::shaderc {

struct EngineModule {
  std::string_view path, text;
};
/// palladion.shader first, which authors import; then the engine's own.
std::span<const EngineModule> modules();
extern const std::array<unsigned char, 32> kGenerator;

}  // namespace palladion::shaderc
