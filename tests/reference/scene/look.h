// How scene light becomes a picture's colours: display-linear light over sRGB's primaries.
#pragma once
#include <memory>
#include <string>

#include "vec.h"

namespace palladion::reference::scene {

class Look {
 public:
  /// "film", "vivid", "soft", or "none", which leaves light as it is (for closed forms). `config`: the OpenColorIO
  /// configuration that defines film and soft. Throws on another name.
  Look(const std::string& name, const std::string& config);
  ~Look();
  Look(Look&&) noexcept;
  const std::string& name() const { return name_; }
  Vec operator()(const Vec& radiance) const;

 private:
  struct View;
  std::string name_;
  std::unique_ptr<View> view_;
};

/// Khronos PBR Neutral, from its specification.
Vec pbr_neutral(Vec c);

}  // namespace palladion::reference::scene
