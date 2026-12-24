// The Slang the engine writes round an author's type: the pushed block, what fills Params from plain words, and the entry.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "palladion/shaderc/wire/shaderc_generated.h"

namespace palladion::shaderc {

/// The values of schema::ShaderFieldType, ShaderPoint and TexelFormat (cpp/ir/schema/package.fbs), which the build job
/// asserts are these.
enum FieldType : std::uint8_t { kFloat, kInt, kUint, kBool, kTexture, kTextureUint, kSampler };
enum Point : std::uint8_t { kDataTexel, kFrameEffect, kFrameFilter };
enum Format : std::uint8_t { kHalf, kHalf2, kHalf4, kFloat1, kFloat2, kFloat4, kUint1, kUint2, kUint4 };

/// What the engine pushes to a shader that runs once beside the shader's values: 8 words (the region's origin and extent, the
/// product's extent, the seed, the reach), and after the values and the shader's own handles, the handle of the output
/// and that of the frame, which only an effect and a filter read. A pushed block has 128 bytes. Where the values and
/// handles of a shader pass the 80 left, the values and then the samplers' handles are in memory, and their address is
/// pushed before the handles of its textures: a frame knows those of the textures it makes only as it is recorded.
///
/// One that runs in several passes has 10 words: the region's origin and extent, then three extents of 16 bits a side,
/// that of what this pass writes, the result's and that of what the pass before wrote, with the seed between, and the pass and
/// their count (RepeatWord). The third of its handles is what the pass before wrote. So 64 bytes are left.
constexpr std::uint32_t kPushedWords = 32;
enum RepeatWord : std::uint32_t { kOwnExtent = 4, kResultExtent, kRepeatSeed, kBeforeExtent, kPassIndex, kPassCount, kRepeatWords };
struct Block {
  bool repeats = false;
  std::uint32_t words = 0;    // of numbers, with one unused where their count is odd
  std::uint32_t handles = 0, textures = 0;  // the textures among them
  bool far = false;
  std::uint32_t wrapper_words() const { return repeats ? kRepeatWords : 8; }
  std::uint32_t wrapper_handles() const { return repeats ? 3 : 2; }
  std::uint32_t most_bytes() const { return 4 * (kPushedWords - wrapper_words() - 2 * wrapper_handles()); }
  std::uint32_t most_textures() const { return most_bytes() / 8 - 1; }  // beside an address
  std::uint32_t handles_from() const { return wrapper_words() + words; }  // in the block that pushes everything
  std::uint32_t handles_to() const { return handles_from() + 2 * handles; }
  std::uint32_t leaves() const { return handles_to() + 2 * wrapper_handles(); }
};
Block block_of(const std::vector<std::unique_ptr<wire::FieldT>>& fields, bool repeats);

struct Kernel {
  Point point;
  Format format;  // a DataTexel's
  std::string module_path, type_name;
  double frame_height = 0;
  bool repeats = false, sized = false;  // it is an IFramePasses or an IDataPasses; and an IPassSize
};
const char* kernel_name(Point point, Format format, bool repeats);
constexpr const char* kEntry = "csPackage";

/// `far`: read the values through their address.
std::string wrapper(const Kernel& kernel, const std::vector<std::unique_ptr<wire::FieldT>>& fields, bool far);
/// What passes.h runs: the count of passes, the size of one, and whether the type gives sizes.
std::string passes_wrapper(const Kernel& kernel, const std::vector<std::unique_ptr<wire::FieldT>>& fields);

}  // namespace palladion::shaderc
