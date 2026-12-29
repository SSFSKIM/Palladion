// The build's work on the shaders a scene brings with it (C12 N6; package.fbs Shader): it has each compiled by the shader
// compiler's process (cpp/shaderc), writes Baked.shaders and Baked.shader_build, and tries each on what the scene gives it.
#pragma once
#include <cstdint>
#include <future>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "palladion/eval/shader_says.h"
#include "palladion/eval/surface_answers.h"
#include "palladion/ir/build.h"
#include "palladion/ir/diagnostics.h"
#include "palladion/ir/hash.h"
#include "palladion/shaderc/client.h"

namespace palladion::scene {
struct ShaderCall;
}

namespace palladion::daemon::jobs::detail {

class ShaderStage {
 public:
  /// Asks for the compile of every shader of a validated scene, and goes on. An answer is kept by all that went into it, so
  /// a build whose shaders stand as they were asks nothing.
  /// Metal's text is asked for beside the SPIR-V, in a request of its own. `drawn_here`: on Linux write() doesn't wait for it, and the
  /// package lacks it (BuildOptions).
  explicit ShaderStage(ir::PackageBuild& build, bool drawn_here = false);
  ~ShaderStage();

  /// Waits for them, and writes what they made; and into each Shader node what its type decides: whether an effect is a
  /// filter, the form of a texture's texels, and a sampler (smooth, held at the edge) for each the scene does not state.
  /// SHADER_SOURCE at the shader's own line; SHADER_COMPILER where a shader ended the compiler or none could be asked.
  bool write(ir::PackageBuild& build, ir::Diagnostics& diagnostics);

  /// Then: what they say at a place, for the stages that ask. Each holds what this one does, and goes before it. What the materials among
  /// them answer at points of their surfaces, worked out in this process (shader_answers.cpp); empty where there is none.
  eval::OpenSurfaceAnswers answers() const;
  /// And what the bodies made of one send from inside.
  std::unique_ptr<const eval::OpensShaderSays> says() const;

  /// Each shader run on what the built scene gives it at moments of it, and over its fields' ranges (cpp/shaderc check.h).
  bool check(const ir::BuiltPackage& built, ir::Diagnostics& diagnostics) const;

  /// The requests the compiler has answered, for tests: what is kept is not counted.
  static std::uint64_t asked();

 private:
  struct Source {
    std::uint32_t source = 0;  // the resource, in the build
    ir::Hash hash;             // and in the package
    std::string file;          // the one that holds the type
    std::set<std::string> quiet;  // those that want no advice: they hold a line `// advice: off`
    std::string type;
    ir::Hash formulas;  // Shader.formula_key
    std::string fault;  // of a formula that no code can be written for
    bool texel = false, full = false, material = false, paint = false, space = false, matter = false;
    std::uint32_t node = 0;  // the first that names it
    std::future<std::shared_ptr<const shaderc::wire::ReplyT>> reply;
    std::shared_ptr<const shaderc::wire::ReplyT> got, metal_got;  // the SPIR-V with all that is known of the shader; and Metal's text
    std::shared_future<std::shared_ptr<const shaderc::wire::ReplyT>> metal;
  };
  class Answers;
  /// The source that a call in the built package is of, or null.
  const Source* source_of(const ir::Container& package, const scene::ShaderCall& call) const;

  const bool waits_for_metal_;
  std::vector<Source> sources_;
  std::vector<ir::Hash> keys_;  // Shader.formula_key, by node
};

}  // namespace palladion::daemon::jobs::detail
