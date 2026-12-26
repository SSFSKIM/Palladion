// How often a shader that runs in several passes does so, and how large each pass's picture is (C12 N6, M5): the author's
// own `passes` and `size`, which the engine runs here on the values and the size of what is made, where a frame is planned
// and where the shader is tried. There is no compiler in it.
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "palladion/shaderc/spirv.h"

namespace palladion::shaderc {

/// shader.slang's kMostPasses and kMostSizedPasses, and the largest texture every device takes.
constexpr std::uint32_t kMostPasses = 4096, kMostSizedPasses = 64, kLargestExtent = 16384;

/// The block its module reads: these words, the shader's numbers, and the handle it writes to.
enum PassesLeaf : std::uint32_t { kPassesWidth, kPassesHeight, kPassesStep, kPassesIndex, kPassesWords };

struct PassExtents {
  std::vector<std::array<std::uint32_t, 2>> each;  // a pass's own; the last is that of the result
  bool sized = false;                              // the type gives them (IPassSize)
};

class PassRule {
 public:
  /// Of the words the compiler gave (wire.fbs Compiled.passes), for a shader with `numbers` words of numbers. Null with
  /// `why` for what is no such module.
  static std::unique_ptr<PassRule> open(std::span<const std::uint32_t> module, std::uint32_t numbers, Given given, Fault& why);
  /// `step`: a pixel's side in the frame's units; a texture has none. Null with `why`, a sentence's end after the shader's
  /// name, where the type asks for what is not made. Not for two threads at once.
  std::optional<PassExtents> run(std::span<const std::uint32_t> numbers, std::uint32_t width, std::uint32_t height, float step, Fault& why, std::uint64_t* left = nullptr);

 private:
  explicit PassRule(Module m) : module_(std::move(m)) {}
  Module module_;
  std::uint32_t numbers_ = 0;
  Given given_;
  std::unique_ptr<Runner> runner_;
};

}  // namespace palladion::shaderc
