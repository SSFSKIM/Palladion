// pld-n5-svg OUT FILE.draws...: each list of draws (dump/main.rs has its form) as the function's CPU executor draws it,
// as OUT/<name>.pam with premultiplied RGBA.
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>

#include "palladion/render/coverage2d/cpu.h"
#include "palladion/render/coverage2d/transfer.h"
#include "palladion/scene/description.h"

namespace {
using namespace palladion;
using namespace palladion::render::coverage2d;

struct Reader {
  std::ifstream in;
  std::string file;
  template <class T>
  T get() {
    T v;
    if (!(in >> v)) throw std::runtime_error(file + ": cut short or not a number");
    return v;
  }
  double number() { return get<double>(); }
  template <class E>
  E one_of(const std::map<std::string, E>& names) {
    const auto word = get<std::string>();
    const auto at = names.find(word);
    if (at == names.end()) throw std::runtime_error(file + ": " + word);
    return at->second;
  }
  scene::Affine2d affine() {
    scene::Affine2d m;
    for (double& v : m) v = number();
    return m;
  }
};

scene::GeometryRef path(Reader& r) {
  std::vector<uint8_t> verbs;
  std::vector<scene::Vec2> points;
  for (int n = r.get<int>(); n > 0; --n) {
    const auto verb = r.one_of<schema::PathVerb>({{"M", schema::PathVerb::MoveTo}, {"L", schema::PathVerb::LineTo},
                                                 {"Q", schema::PathVerb::QuadTo}, {"C", schema::PathVerb::CubicTo}, {"Z", schema::PathVerb::Close}});
    verbs.push_back(uint8_t(verb));
    constexpr int count[] = {1, 1, 2, 3, 0};
    for (int k = 0; k < count[size_t(verb)]; ++k) {
      const float x = float(r.number());
      points.push_back({x, float(r.number())});
    }
  }
  return scene::GeometryRef::generated(scene::make_path32(std::move(verbs), std::move(points)));
}

std::shared_ptr<const scene::Gradient> gradient(Reader& r) {
  auto g = std::make_shared<scene::Gradient>();
  g->spread = r.one_of<schema::Spread>({{"pad", schema::Spread::Pad}, {"reflect", schema::Spread::Reflect}, {"repeat", schema::Spread::Repeat}});
  const auto space = r.one_of<schema::Interpolation>({{"encoded", schema::Interpolation::Encoded}, {"linear", schema::Interpolation::Linear}});
  g->place = r.affine();
  g->from[0] = r.number(), g->from[1] = r.number(), g->from_radius = r.number();
  g->to[0] = r.number(), g->to[1] = r.number(), g->to_radius = r.number();
  std::vector<scene::GradientStop> stops(r.get<size_t>());
  for (auto& s : stops) {
    s.place = float(r.number());
    for (float& c : s.color) c = float(r.number());
  }
  g->stops = scene::make_stop_list(std::move(stops), space, false);
  return g;
}

void draw(const std::string& file, const std::filesystem::path& to) {
  Reader r{std::ifstream(file), file};
  int width = 0, height = 0;
  std::vector<scene::Draw2> draws;
  std::vector<scene::DrawGroup> groups;
  std::vector<size_t> open;
  for (std::string word; (word = r.get<std::string>()) != "end";) {
    if (word == "size") width = r.get<int>(), height = r.get<int>();
    else if (word == "note") std::getline(r.in, word);
    else if (word == "draw") {
      draws.emplace_back();
      draws.back().entity = uint32_t(draws.size());
    }
    else if (word == "group") {
      auto& g = groups.emplace_back();
      open.push_back(groups.size() - 1);
      g.first = uint32_t(draws.size());
      g.opacity = float(r.number());
      using B = schema::BlendMode;
      g.blend = r.one_of<B>({{"normal", B::Normal}, {"multiply", B::Multiply}, {"screen", B::Screen}, {"darken", B::Darken},
                             {"lighten", B::Lighten}, {"overlay", B::Overlay}, {"soft-light", B::SoftLight},
                             {"hard-light", B::HardLight}, {"color-dodge", B::ColorDodge},
                             {"color-burn", B::ColorBurn}, {"difference", B::Difference}, {"exclusion", B::Exclusion}, {"hue", B::Hue},
                             {"saturation", B::Saturation}, {"color", B::Color}, {"luminosity", B::Luminosity}, {"plus-lighter", B::PlusLighter}});
      g.isolate = r.one_of<bool>({{"plain", false}, {"isolated", true}});
      g.clipped = r.one_of<bool>({{"open", false}, {"clipped", true}});
      g.mask = r.one_of<scene::MaskKind>({{"none", scene::MaskKind::None}, {"alpha", scene::MaskKind::Alpha}, {"luminance", scene::MaskKind::Luminance}});
    } else if (word == "mask" && !open.empty()) groups[open.back()].mask_first = uint32_t(draws.size());
    else if (word == "close" && !open.empty()) groups[open.back()].last = uint32_t(draws.size()), open.pop_back();
    else if (draws.empty()) throw std::runtime_error(file + ": " + word);
    else {
      auto& d = draws.back();
      if (word == "path") d.geometry = path(r);
      else if (word == "to") {
        // Pixels, y down, to units of a pixel about the centre, y up.
        const auto m = r.affine();
        d.transform = {float(m[0]), float(-m[1]), float(m[2]), float(-m[3]), float(m[4] - .5 * width), float(.5 * height - m[5])};
      } else if (word == "rule") d.fill_rule = r.one_of<schema::FillRule>({{"nonzero", schema::FillRule::NonZero}, {"evenodd", schema::FillRule::EvenOdd}});
      else if (word == "stroke") {
        scene::Stroke s;
        s.width = float(r.number());
        s.join = r.one_of<schema::LineJoin>({{"miter", schema::LineJoin::Miter}, {"round", schema::LineJoin::Round}, {"bevel", schema::LineJoin::Bevel}});
        s.cap = r.one_of<schema::LineCap>({{"butt", schema::LineCap::Butt}, {"round", schema::LineCap::Round}, {"square", schema::LineCap::Square}});
        s.miter_limit = float(r.number());
        d.stroke = s;
      } else if (word == "color") {
        for (size_t k = 0; k < 3; ++k) d.color[k] = float(r.number());
        d.color[3] = 1;
      } else if (word == "linear" || word == "radial") {
        d.paint = word == "linear" ? scene::PaintKind::Linear : scene::PaintKind::Radial;
        d.gradient = gradient(r);
        d.color = {0, 0, 0, 1};
      } else if (word == "opacity") d.opacity = float(r.number());
      else throw std::runtime_error(file + ": " + word);
    }
  }

  scene::DescriptionBuilder db;
  scene::View view;
  view.frame_size = {float(width), float(height)};
  db.view(view);
  db.overlay_step(std::move(draws), std::nullopt, std::nullopt, std::move(groups));
  CpuFrame frame(db.finish(), width, height);
  CpuExecutor worker;
  const auto pixels = frame.sizes(0, worker).finish().pixels;

  std::string out = "P7\nWIDTH " + std::to_string(width) + "\nHEIGHT " + std::to_string(height) + "\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n";
  for (const auto& p : pixels)
    for (const uint32_t half : {p[0] & 0xffff, p[0] >> 16, p[1] & 0xffff, p[1] >> 16})
      out.push_back(char(uint8_t(std::lround(255 * from_half(uint16_t(half))))));
  std::ofstream(to, std::ios::binary) << out;
}
}  // namespace

int main(int argc, char** argv) try {
  if (argc < 2) throw std::runtime_error("usage: pld-n5-svg OUT FILE.draws...");
  int failed = 0;
  for (int i = 2; i < argc; ++i) try {
    draw(argv[i], std::filesystem::path(argv[1]) / (std::filesystem::path(argv[i]).stem().string() + ".pam"));
  } catch (const std::exception& e) {
    std::fprintf(stderr, "%s\n", e.what()), failed = 1;
  }
  return failed;
} catch (const std::exception& e) {
  std::fprintf(stderr, "%s\n", e.what());
  return 1;
}
