// How scene light becomes a picture's colours: display-linear light over sRGB's primaries.
#pragma once
#include <memory>
#include <string>

#include "vec.h"

namespace palladion::reference::scene {

class Look {
 public:
  /// "film", "film-2" (the film that keeps a strong colour, by C4's page), "vivid", "soft", or "none", which leaves light as it is (for closed forms). `config`: the OpenColorIO
  /// configuration that defines film and soft. Throws on another name.
  /// `of_light`: the primaries of the light that it is given; what it gives is over sRGB's.
  Look(const std::string& name, const std::string& config, Primaries of_light = Primaries::Srgb);
  ~Look();
  Look(Look&&) noexcept;
  const std::string& name() const { return name_; }
  /// Which definition it is by, so that pictures by two of one name are not taken for the same.
  const std::string& definition() const { return definition_; }
  Vec operator()(const Vec& radiance) const;

 private:
  struct View;
  std::string name_, definition_;
  Primaries of_light_;
  std::unique_ptr<View> view_;
};

/// Khronos PBR Neutral, from its specification.
Vec pbr_neutral(Vec c);

}  // namespace palladion::reference::scene
