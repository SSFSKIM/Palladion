// The blurs of a file as perf/tools/softeffects/blurs.py exports them, each as a draw of its whole picture.
#pragma once
#include <array>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include "palladion/scene/pictures.h"

namespace palladion::render::coverage2d::testing {

struct Blur {
  scene::SoftPaint paint;
  scene::Affine2d place;  // to a frame of 1080 rows, y down
  scene::Draw2 draw(const scene::Affine2d& to) const {
    scene::Draw2 d;
    d.geometry = scene::GeometryRef::whole();
    d.transform = {1, 0, 0, 1, 0, 0};
    d.opacity = 1;
    scene::paint_with(d, paint, to, paint.picture->alpha ? std::optional(scene::Vec4{0, 0, 0, 1}) : std::nullopt);
    return d;
  }
};
inline std::vector<Blur> read_blurs(const std::string& file) {
  std::ifstream in(file);
  std::vector<Blur> out;
  std::string w, light, kind;
  while (in >> w) {
    double sx, sy;
    scene::Affine2d m;
    int shapes;
    in >> w >> sx >> sy;
    for (double& v : m) in >> v;
    in >> light >> kind >> shapes;
    std::vector<scene::Draw2> draws;
    for (int i = 0; i < shapes; ++i) {
      int rule, stops = 1, verbs;
      in >> w >> rule >> w;
      const bool graded = w != "solid";
      if (graded) {
        double unused;
        for (int k = 0, n = w == "linear" ? 3 : 11; k < n; ++k) in >> unused;
        in >> stops;
      }
      scene::Draw2 d;
      float t = 0;
      scene::Vec4 c{};
      for (int k = 0; k < stops; ++k) {  // the last colour stands for the gradient
        if (graded) in >> t;
        for (float& v : c) in >> v;
      }
      d.color = c;
      d.opacity = 1;
      d.transform = {1, 0, 0, -1, 0, 0};
      d.fill_rule = rule ? schema::FillRule::EvenOdd : schema::FillRule::NonZero;
      in >> verbs;
      std::vector<uint8_t> v;
      std::vector<scene::Vec2> p;
      const auto point = [&] { auto& q = p.emplace_back(); in >> q[0] >> q[1]; };
      for (int k = 0; k < verbs; ++k) {
        in >> w;
        const size_t kinds = std::string("MLQCZ").find(w);
        v.push_back(uint8_t(kinds));
        for (size_t n = 0; n < std::array<size_t, 5>{1, 1, 2, 3, 0}[kinds]; ++n) point();
      }
      d.geometry = scene::GeometryRef::generated(scene::make_path32(std::move(v), std::move(p)));
      draws.push_back(std::move(d));
    }
    if (!in) throw std::runtime_error(file + ": cut short");
    out.push_back({scene::make_soft_picture(scene::make_picture_content(std::move(draws)), {sx, sy}, light == "srgb" ? schema::Interpolation::Encoded : schema::Interpolation::Linear, kind != "colour"),
                   {m[0], m[1], -m[2], -m[3], m[4], m[5]}});
  }
  return out;
}

// All of them alone in a frame, shifted along by a part of a pixel.
inline std::shared_ptr<const scene::FrameDescription> blurs_frame(const std::vector<Blur>& blurs, int width, int height, double shift = 0) {
  const double k = height / 1080.;
  std::vector<scene::Draw2> draws;
  for (const Blur& b : blurs) {
    const auto& m = b.place;
    draws.push_back(b.draw({k * m[0], -k * m[1], k * m[2], -k * m[3], k * m[4] + shift - .5 * width, .5 * height - k * m[5]}));
    draws.back().entity = uint32_t(draws.size());
  }
  scene::DescriptionBuilder db;
  scene::View view;
  view.frame_size = {float(width), float(height)};
  db.view(view);
  db.overlay_step(std::move(draws));
  return db.finish();
}

}  // namespace palladion::render::coverage2d::testing
