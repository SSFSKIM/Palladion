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
  Look(const Look&);
  const std::string& name() const { return name_; }
  /// Which definition it is by, so that pictures by two of one name are not taken for the same.
  const std::string& definition() const { return definition_; }
  Vec operator()(const Vec& radiance) const;
  /// The same look for a screen whose brightest is `peak` times white (its colours sRGB's still), and with an exposure before it that
  /// is taken off again after: look(exposure x light) / exposure. A peak but 1 is defined for film-2 and none alone; throws.
  Look with(double peak, double exposure) const;
  bool has_peaks() const { return name_ == "film-2" || name_ == "none"; }

 private:
  struct View;
  std::string name_, definition_;
  Primaries of_light_;
  std::shared_ptr<const View> view_;
  double peak_ = 1, exposure_ = 1;
};

/// Khronos PBR Neutral, from its specification.
Vec pbr_neutral(Vec c);

}  // namespace palladion::reference::scene
