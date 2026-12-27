// Paints by a package's own shaders (package.fbs Shader of point Paint) for the 2D part, which lies below what runs such code: the
// definition page, "Paints". The code is asked at every place and told of a step that is a 1024th of a pixel's.
#pragma once
#include <memory>

#include "palladion/ir/container.h"

namespace palladion::reference::scene {

/// While there is one, the 2D part draws such paints. `threads`: for the textures that shaders make.
class ShaderPaints {
 public:
  explicit ShaderPaints(int threads);
  ~ShaderPaints();
  ShaderPaints(const ShaderPaints&) = delete;
  ShaderPaints& operator=(const ShaderPaints&) = delete;
};

}  // namespace palladion::reference::scene
