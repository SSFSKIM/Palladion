// Figures lit from their forms, from a stream of words of 32 bits: `width, height`, the counts of images, numbers, nets,
// forms and draws, and the ground's colour; then each of these as it is read below. Places are from the middle of
// `width x height`, y up.
#pragma once
#include <flatbuffers/flatbuffers.h>

#include <algorithm>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <stdexcept>
#include <string>

#include "palladion/render/coverage2d/cpu.h"
#include "palladion/scene/description.h"
#include "palladion/scene/rest.h"

namespace palladion::render::coverage2d::testing {

struct FormStream {
  uint32_t width = 0, height = 0;
  scene::Vec3 ground{};
  std::map<uint32_t, std::vector<uint8_t>> held;

  explicit FormStream(const std::string& file);
  CpuResources resources() const {
    return [this](const ir::Hash& h) {
      uint32_t n;
      std::memcpy(&n, h.bytes.data(), 4);
      return std::span<const uint8_t>(held.at(n));
    };
  }
  // The figure on its ground in a frame of w x h of its units, once for each place: x, y and size.
  std::shared_ptr<const scene::FrameDescription> frame(float w, float h, std::span<const std::array<float, 3>> places) const {
    std::vector<scene::Draw2> all;
    scene::Draw2 back;
    back.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, {{-w, -h}, {w, -h}, {w, h}, {-w, h}}));
    back.transform = {1, 0, 0, 1, 0, 0}, back.color = {ground[0], ground[1], ground[2], 1}, back.opacity = 1;
    all.push_back(back);
    for (const auto& [x, y, size] : places)
      for (scene::Draw2 d : draws_) d.transform = {size, 0, 0, size, x, y}, all.push_back(std::move(d));
    scene::DescriptionBuilder b;
    scene::View v;
    v.frame_size = {w, h};
    v.steps.emplace_back();
    b.view(std::move(v));
    b.overlay_step(std::move(all));
    return b.finish();
  }

 private:
  std::vector<scene::Draw2> draws_;
};

inline FormStream::FormStream(const std::string& file) {
  std::ifstream from(file, std::ios::binary);
  const std::vector<char> in{std::istreambuf_iterator<char>(from), {}};
  size_t at = 0;
  const auto bytes = [&](void* to, size_t n) {
    if (at + n > in.size()) throw std::runtime_error("the file ends early");
    std::memcpy(to, in.data() + at, n), at += (n + 3) / 4 * 4;
  };
  const auto whole = [&] {
    uint32_t v;
    return bytes(&v, 4), v;
  };
  const auto real = [&] {
    float v;
    return bytes(&v, 4), v;
  };
  const auto reals = [&]<size_t N>(std::array<double, N>& to) {
    for (double& v : to) v = double(real());
  };
  constexpr uint32_t kNone = 0xffffffffu;
  width = whole(), height = whole();
  const uint32_t images = whole(), numbers = whole(), nets = whole(), forms = whole(), count = whole();
  for (float& c : ground) c = real();
  const auto name = [](uint32_t n) {
    ir::Hash h{};
    std::memcpy(h.bytes.data(), &n, 4), h.bytes[31] = 1;
    return h;
  };
  const auto keep = [&](flatbuffers::FlatBufferBuilder& b) {
    const uint32_t n = uint32_t(held.size());
    held[n] = {b.GetBufferPointer(), b.GetBufferPointer() + b.GetSize()};
  };
  for (uint32_t i = 0; i < images; ++i) {
    const uint32_t w = whole(), h = whole();
    std::vector<uint8_t> three(size_t(w) * h * 3), four(size_t(w) * h * 4, 255);
    bytes(three.data(), three.size());
    for (size_t k = 0; k < size_t(w) * h; ++k) std::memcpy(&four[4 * k], &three[3 * k], 3);
    flatbuffers::FlatBufferBuilder b;
    b.Finish(schema::CreateImageData(b, w, h, b.CreateVector(four)));
    keep(b);
  }
  for (uint32_t i = 0; i < numbers; ++i) {
    const uint32_t w = whole(), h = whole();
    std::vector<uint16_t> v(size_t(w) * h);
    bytes(v.data(), v.size() * 2);
    flatbuffers::FlatBufferBuilder b;
    b.Finish(schema::CreateImageData(b, w, h, 0, b.CreateVector(v), 1));
    keep(b);
  }
  std::vector<std::shared_ptr<const scene::Rest>> bent;
  for (uint32_t i = 0; i < nets; ++i) {
    const uint32_t v = whole(), t = whole();
    std::vector<scene::Vec2> rest(v), now(v);
    std::vector<uint32_t> triangles(size_t(t) * 3);
    bytes(rest.data(), v * 8), bytes(now.data(), v * 8), bytes(triangles.data(), triangles.size() * 4);
    bent.push_back(scene::make_rest(scene::make_rest_net(std::move(rest), std::move(triangles)), std::move(now)));
  }
  std::vector<std::shared_ptr<const scene::Form>> bodies;
  for (uint32_t i = 0; i < forms; ++i) {
    const double melt = real();
    std::vector<scene::FormPiece> pieces(whole());
    for (auto& p : pieces) {
      p.shape = scene::FormPiece::Shape(whole()), p.flat = real();
      reals(p.from), reals(p.to);
      const uint32_t picture = whole();
      if (picture != kNone) p.picture = name(images + picture);
      reals(p.place);
      p.width = real(), p.height = real(), p.low = real(), p.high = real();
    }
    bodies.push_back(scene::make_form(melt, std::move(pieces)));
  }
  for (uint32_t i = 0; i < count; ++i) {
    scene::FormUse f;
    f.form = bodies.at(whole());
    for (float& c : f.base) c = real();
    const uint32_t net = whole(), image = whole();
    if (image != kNone) f.strokes = name(image);
    reals(f.strokes_place);
    f.stroke_reach = real(), f.stroke_share = real();
    f.lights.resize(whole());
    for (auto& l : f.lights) {
      l.far = whole(), l.add = whole();
      reals(l.lamp);
      for (double* v : {&l.at, &l.softness, &l.gain, &l.cut, &l.reach, &l.rim_from, &l.rim_to, &l.grain, &l.from, &l.to}) *v = real();
      std::vector<scene::GradientStop> stops(whole());
      for (auto& s : stops) {
        s.place = std::clamp(real(), 0.f, 1.f);
        for (float& c : s.color) c = real();
      }
      l.stops = scene::make_stop_list(std::move(stops), schema::Interpolation::Encoded, false);
    }
    std::vector<uint8_t> verbs;
    std::vector<scene::Vec2> points;
    for (uint32_t k = whole(); k-- > 0;) {
      const uint32_t n = whole();
      for (uint32_t j = 0; j < n; ++j) verbs.push_back(j ? 1 : 0), points.push_back({real(), real()});
      verbs.push_back(4);
    }
    scene::Draw2 d;
    d.geometry = scene::GeometryRef::generated(scene::make_path32(std::move(verbs), std::move(points)));
    d.fill_rule = schema::FillRule::EvenOdd;
    d.transform = {1, 0, 0, 1, 0, 0}, d.color = {0, 0, 0, 1}, d.opacity = 1;
    d.paint = scene::PaintKind::Form, d.form = scene::make_form_use(std::move(f));
    if (net != kNone) d.rest = bent.at(net);
    draws_.push_back(std::move(d));
  }
}

}  // namespace palladion::render::coverage2d::testing
