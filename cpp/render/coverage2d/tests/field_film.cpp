// Light between the places of a lamp, drawn by the CPU executor from the numbers that palladion.rig.light makes, for a
// comparison with that module's own sum. In: words of 32 bits, `parts, frames, places`, then binary32 weights a frame; a
// part: `width, height`, binary32 box (left, bottom, right, top), ends (low, high), softest, two tones (light, shade), and
// its 16-bit numbers, distance and softness, place by place. Out: every part over its own box, frame by frame, as
// `width x height` pixels of three binary32, encoded.
//   pld-n5-field-film IN OUT PIXELS_A_UNIT
#include <cmath>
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
  if (argc != 4) return std::fprintf(stderr, "usage: pld-n5-field-film IN OUT PIXELS_A_UNIT\n"), 2;
  std::ifstream from(argv[1], std::ios::binary);
  const std::vector<char> in{std::istreambuf_iterator<char>(from), {}};
  std::ofstream to(argv[2], std::ios::binary);
  const double unit = std::atof(argv[3]);
  size_t at = 0;
  const auto take = [&]<class T>(T) {
    T v;
    if (at + sizeof v > in.size()) throw std::runtime_error("the file ends early");
    std::memcpy(&v, in.data() + at, sizeof v), at += sizeof v;
    return v;
  };
  const uint32_t parts = take(0u), frames = take(0u), places = take(0u);
  std::vector<float> weights(size_t(frames) * places);
  for (float& w : weights) w = take(0.f);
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
  SoftStore store;
  CpuExecutor by;
  for (uint32_t p = 0; p < parts; ++p) {
    const uint32_t w = take(0u), h = take(0u);
    std::array<float, 4> box;
    for (float& v : box) v = take(0.f);
    const float low = take(0.f), high = take(0.f), softest = take(0.f);
    std::array<std::array<float, 3>, 2> tones;
    for (auto& t : tones)
      for (float& v : t) v = take(0.f);
    for (uint32_t k = 0; k < places; ++k) {
      std::vector<uint16_t> v(size_t(w) * h * 2);
      for (uint16_t& x : v) x = take(uint16_t{});
      flatbuffers::FlatBufferBuilder b;
      b.Finish(schema::CreateImageDataDirect(b, w, h, nullptr, &v, 2));
      resources[p * places + k] = {b.GetBufferPointer(), b.GetBufferPointer() + b.GetSize()};
    }
    std::vector<scene::GradientStop> stops;  // the profile of a Gaussian of .27
    for (int i = 0; i <= 32; ++i) {
      const double t = i / 16. - 1, share = .5 * std::erfc(t / .27 / std::sqrt(2.));
      scene::Vec4 c{0, 0, 0, 1};
      for (size_t k = 0; k < 3; ++k) c[k] = float(tones[1][k] + share * (tones[0][k] - tones[1][k]));
      stops.push_back({float(i) / 32, c});
    }
    const auto list = scene::make_stop_list(std::move(stops), schema::Interpolation::Encoded, false);
    const float wide = box[2] - box[0], tall = box[3] - box[1];
    const int W = int(std::ceil(wide * unit)), H = int(std::ceil(tall * unit));
    for (uint32_t f = 0; f < frames; ++f) {
      scene::FieldUse use;
      use.stops = list, use.from = -1, use.to = 1, use.width = wide, use.height = tall;
      // The box's upper left corner in the frame's.
      use.place = {1, 0, 0, 1, -.5 * W / unit, .5 * H / unit - tall};
      for (uint32_t k = 0; k < places; ++k) use.sets.push_back({name(p * places + k), 0, 1, weights[size_t(f) * places + k], low, high, softest});
      scene::Draw2 d;
      const float x = float(W / unit), y = float(H / unit);
      d.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, {{-x, -y}, {x, -y}, {x, y}, {-x, y}}));
      d.transform = {1, 0, 0, 1, 0, 0}, d.color = {0, 0, 0, 1}, d.opacity = 1;
      d.paint = scene::PaintKind::Field, d.field = scene::make_field(std::move(use));
      scene::DescriptionBuilder b;
      scene::View v;
      v.frame_size = {float(W / unit), float(H / unit)};
      v.steps.emplace_back();
      b.view(std::move(v));
      b.overlay_step({d});
      const CpuFrame frame(b.finish(), W, H, of, .05f, Keys::Write, nullptr, nullptr, &store);
      const auto pixels = frame.sizes(0, by).finish().pixels;
      std::vector<float> out;
      for (const Y5& c : pixels)
        for (const uint32_t half : {c[0] & 0xffffu, c[0] >> 16, c[1] & 0xffffu}) out.push_back(float(from_half(uint16_t(half))));
      to.write(reinterpret_cast<const char*>(out.data()), std::streamsize(out.size() * 4));
    }
  }
}
