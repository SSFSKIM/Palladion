// Figures lit from their forms, drawn by the CPU executor from a stream of words of 32 bits: `width, height`, the counts of
// images, numbers, nets, forms and draws, and the ground's colour; then each of these as it is read below. Places are pixels
// from the frame's middle, y up. Out: a PNG's worth of bytes, `width x height` pixels of three.
//   pld-n5-form-film IN OUT [REPEATS]
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>

#include <flatbuffers/flatbuffers.h>

#include "palladion/render/coverage2d/cpu.h"
#include "palladion/render/coverage2d/soft.h"
#include "palladion/render/coverage2d/transfer.h"
#include "palladion/scene/rest.h"

using namespace palladion;
using namespace palladion::render::coverage2d;

int main(int argc, char** argv) {
  if (argc < 3) return std::fprintf(stderr, "usage: pld-n5-form-film IN OUT [REPEATS]\n"), 2;
  std::ifstream from(argv[1], std::ios::binary);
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
  const uint32_t W = whole(), H = whole(), images = whole(), numbers = whole(), nets = whole(), forms = whole(), draws = whole();
  const scene::Vec3 ground{real(), real(), real()};
  std::map<uint32_t, std::vector<uint8_t>> resources;
  const auto name = [](uint32_t n) {
    ir::Hash h{};
    std::memcpy(h.bytes.data(), &n, 4), h.bytes[31] = 1;
    return h;
  };
  const CpuResources of = [&](const ir::Hash& h) {
    uint32_t n;
    std::memcpy(&n, h.bytes.data(), 4);
    return std::span<const uint8_t>(resources.at(n));
  };
  const auto keep = [&](flatbuffers::FlatBufferBuilder& b) {
    const uint32_t n = uint32_t(resources.size());
    resources[n] = {b.GetBufferPointer(), b.GetBufferPointer() + b.GetSize()};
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
  std::vector<scene::Draw2> all;
  scene::Draw2 back;
  const float w = .5f * float(W), h = .5f * float(H);
  back.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, {{-w, -h}, {w, -h}, {w, h}, {-w, h}}));
  back.transform = {1, 0, 0, 1, 0, 0}, back.color = {ground[0], ground[1], ground[2], 1}, back.opacity = 1;
  all.push_back(back);
  for (uint32_t i = 0; i < draws; ++i) {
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
    all.push_back(std::move(d));
  }
  scene::DescriptionBuilder b;
  scene::View v;
  v.frame_size = {float(W), float(H)};
  v.steps.emplace_back();
  b.view(std::move(v));
  b.overlay_step(std::move(all));
  const auto frame = b.finish();
  SoftStore store;
  CpuExecutor by;
  std::vector<Y5> pixels;
  double best[2] = {1e9, 1e9};
  for (int k = 0; k < (argc > 3 ? std::atoi(argv[3]) : 1); ++k) {
    const auto now = [] { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); };
    const double t0 = now();
    const CpuFrame made(frame, int(W), int(H), of, .05f, Keys::Write, nullptr, nullptr, &store);
    const double t1 = now();
    pixels = made.sizes(0, by).finish().pixels;
    best[0] = std::min(best[0], t1 - t0), best[1] = std::min(best[1], now() - t1);
  }
  std::printf("%u x %u, %u draws, %u forms: placed in %.2f ms, drawn in %.1f ms\n", W, H, draws, forms, best[0], best[1]);
  std::ofstream to(argv[2], std::ios::binary);
  for (const Y5& c : pixels)
    for (const uint32_t half : {c[0] & 0xffffu, c[0] >> 16, c[1] & 0xffffu}) to.put(char(std::lround(std::clamp(double(from_half(uint16_t(half))), 0., 1.) * 255)));
}
