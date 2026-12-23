// The shaders a package brings, opened once with it (C12 N6): their code as modules of the GPU layer, and what a frame
// needs of each to give it its values. An Owner's work, off every frame's path.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <set>
#include <span>
#include <string>
#include <vector>

#include "palladion/gpu/gpu.h"
#include "palladion/ir/container.h"
#include "palladion/ir/hash.h"
#include "palladion/ir/schema.h"
#include "palladion/scene/description.h"

namespace palladion::render::package {

using ResourceFn = std::function<std::span<const std::uint8_t>(const ir::Hash&)>;

/// One shader's code inside one of the engine's kernels.
struct Shader {
  ir::Hash program;                     // ShaderCall::program of its calls
  schema::ShaderPoint point = schema::ShaderPoint::FrameEffect;
  std::set<schema::TexelFormat> formats;  // a DataTexel's: what the package's nodes store it in
  std::string name;                     // the type's, for people
  std::shared_ptr<const gpu::ShaderModule> module;
  std::shared_ptr<const schema::BakedShader> row;  // a copy: a video's remembered plan holds this, and no opened scene
};

class Package {
 public:
  /// Null where the package has none. Throws std::runtime_error, with the shader's name, where the package holds no code
  /// for a kernel its nodes need. It keeps nothing of the container.
  static std::shared_ptr<const Package> open(const ir::Container& container);
  /// The shaders of all of them, each once: what one registry takes for a job over several packages. Nulls are left out.
  static std::shared_ptr<const Package> join(std::span<const std::shared_ptr<const Package>> packages);

  /// The place among shaders() of a call's, or -1: for a frame's own package. In one joined of several, a call's program
  /// may be there twice, since the code follows the scene's frame height and the engine that built it too.
  std::int64_t find(const scene::ShaderCall& call) const;
  /// The place of a shader of another package that this one was joined from, by its code; or -1.
  std::int64_t find(const Shader& shader) const;
  const std::vector<Shader>& shaders() const { return shaders_; }
  /// What the engines that built them wrote round them (Baked.shader_build): it enters the render epoch, and nothing else
  /// says that a package built again draws other pixels.
  const std::vector<ir::Hash>& generators() const { return generators_; }

 private:
  std::vector<Shader> shaders_;
  std::vector<ir::Hash> generators_;  // sorted, each once
};

/// A render epoch for pictures these shaders draw in; `epoch` itself without any.
ir::Hash render_epoch(const ir::Hash& epoch, const Package* package);

}  // namespace palladion::render::package
