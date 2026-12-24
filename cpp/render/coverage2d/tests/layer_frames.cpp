// Whole frames of a picture cut into layers that are kept (engine.layer2d) and read (engine.overlay2d), as a render has
// them: each layer slides at its own rate, or all are zoomed into or turn. For every frame shown: the words that differ
// from the CPU's, and from the same frame drawn alone with nothing kept; the parts it reads and had to make; the GPU's time for reading
// (pld-n5-layer-make has that of making); and what the host does before anything is recorded.
//
//   pld-n5-layer-frames LAPS HEIGHT pan|zoom|turn FRAME,... LAYER.wire...
//
// PLD_N5_FRONT or PLD_N5_RECORDS names the member that reads, else the frame's own choice.
// PLD_N5_FIGURE=K: layer K is not kept but its draws are the step's own, and stand still, as a figure does between the ground
// and what is before it.
// LAPS -1: by the CPU, without a device: how far each frame is from the same drawn without layers, of 255, and over all of
// them, in order, how much that changes from frame to frame; and what the layers' parts take.
// LAPS 0: the pixels alone, no times. Times mean something on a machine of its own with its clocks held and without
// validation (tools/measure --hold-clocks, PALLADION_GPU_NO_VALIDATION=1).
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <map>
#include <sstream>

#include "kept_scenes.h"
#include "layer_wires.h"
#include "node_fixture.h"
#include "palladion/gpu/testkit.h"
#include "palladion/render/coverage2d/cpu.h"
#include "palladion/render/coverage2d/layer.h"
#include "palladion/render/coverage2d/soft.h"
#include "palladion/render/coverage2d/transfer.h"
#include "palladion/render/tier0/strips.h"

using namespace palladion;
using namespace render::coverage2d;
namespace cut = render::coverage2d::testing;

namespace {
double now_us() { return std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
uint64_t differ(const test::Pixels& a, const test::Pixels& b) {
  if (a.y5.size() != b.y5.size()) throw std::runtime_error("frames of two sizes");
  uint64_t n = 0;
  for (size_t i = 0; i < a.y5.size(); ++i) n += a.y5[i] != b.y5[i];
  for (size_t i = 0; i < std::min(a.records.size(), b.records.size()); ++i) n += a.records[i] != b.records[i];
  return n;
}
}  // namespace

int main(int argc, char** argv) try {
  if (argc < 6) throw std::invalid_argument("usage: LAPS HEIGHT pan|zoom|turn FRAME,... LAYER.wire...");
  const int laps = std::stoi(argv[1]), H = std::stoi(argv[2]);
  const std::string way = argv[3];
  std::vector<int> frames;
  for (std::istringstream in(argv[4]); in;)
    if (std::string f; std::getline(in, f, ',')) frames.push_back(std::stoi(f));
  std::vector<cut::Layer> layers;
  std::vector<std::shared_ptr<const scene::PictureContent>> contents;
  for (int a = 5; a < argc; ++a) {
    layers.push_back(cut::read_layer(argv[a]));
    contents.push_back(scene::make_picture_content(layers.back().draws, layers.back().groups));
  }
  const int W = layers[0].wire.width(H);
  const auto size = layers[0].wire.frame->view->frame_size;
  const CpuResources resources = [&](const ir::Hash& h) {
    for (const auto& l : layers)
      if (const auto r = l.wire.scene->evaluator().resource(h)) return r.value();
    throw std::runtime_error("a resource that no layer has");
  };
  const char* const figure = std::getenv("PLD_N5_FIGURE");
  // The nearer the faster, the last 0.12 of the width a second.
  const auto describe = [&](int f) {
    std::vector<scene::Draw2> draws;
    std::vector<scene::DrawGroup> groups;
    for (size_t k = 0; k < layers.size(); ++k) {
      if (figure && size_t(std::stoi(figure)) == k) {
        for (scene::DrawGroup g : layers[k].groups) {
          for (uint32_t* i : {&g.first, &g.last, &g.mask_first}) *i += uint32_t(draws.size());
          groups.push_back(g);
        }
        draws.insert(draws.end(), layers[k].draws.begin(), layers[k].draws.end());
        continue;
      }
      const double t = double(f) / 60, n = double(layers.size()), rate = -.12 * std::pow(.1, 1 - double(k + 1) / n);
      scene::Affine2d m{1, 0, 0, 1, 0, 0};
      if (way == "pan") m[4] = rate * t * size[0];
      else if (way == "zoom") m[0] = m[3] = std::pow(1.6, double(f) / 119);
      else {
        const double a = 20 * std::numbers::pi / 180 * std::sin(2 * std::numbers::pi * (t + double(k) / n)), r = .25 * size[1];
        m = {std::cos(a), std::sin(a), -std::sin(a), std::cos(a), -std::sin(a) * r, -(1 - std::cos(a)) * r};
      }
      draws.push_back(cut::KeptScenes::layer(contents[k], m, 1, uint32_t(k + 1)));
    }
    scene::DescriptionBuilder db;
    db.view(*layers[0].wire.frame->view);
    db.overlay_step(std::move(draws), std::nullopt, std::nullopt, std::move(groups));
    return db.finish();
  };

  if (laps < 0) {
    const auto cells = std::make_shared<LayerCells>(size_t(8) << 30);
    SoftStore soft;
    CpuExecutor by;
    std::vector<float> last;
    std::map<const void*, size_t> held;
    for (const int f : frames) {
      const auto d = describe(f);
      const auto read = frame_layers(*d, W, H, resources, cells);
      if (!read) throw std::runtime_error("a frame without layers");
      const auto shown = [&](std::shared_ptr<const scene::FrameDescription> frame, std::shared_ptr<const std::vector<StepLayers>> of) {
        return CpuFrame(std::move(frame), W, H, resources, render::tier0::kFlattenTolerance, Keys::Skip, nullptr, nullptr, &soft, std::move(of));
      };
      const CpuFrame runs = shown(read->drawn, {read, &read->read});
      std::vector<Overlay> drawn;
      for (size_t k = 0; k < read->read.size(); ++k) drawn.push_back(runs.sizes(k, by).finish());
      std::vector<const Overlay*> at;
      for (const Overlay& o : drawn) at.push_back(&o);
      const auto& step = read->steps.at(0);
      const CpuFrame anew = shown(d, nullptr);
      const Overlay got = step.stack ? lay(*step.stack, at, W, H) : drawn.at(0), exact = anew.sizes(0, by).finish();
      std::vector<float> off(3 * got.pixels.size());
      double sum = 0, change = 0, most = 0;
      std::array<size_t, 2> above{};
      for (size_t i = 0; i < got.pixels.size(); ++i) {
        float worst = 0;
        for (size_t k = 0; k < 3; ++k) {
          const auto value = [&](const Overlay& o) { return render::coverage2d::from_half(uint16_t(o.pixels[i][k / 2] >> (16 * (k % 2)))) * 255; };
          float& e = off[3 * i + k];
          e = value(got) - value(exact), sum += std::fabs(e), worst = std::max(worst, std::fabs(e));
          if (!last.empty()) change += std::fabs(e - last[3 * i + k]);
        }
        above[0] += worst > 4, above[1] += worst > 12, most = std::max(most, double(worst));
      }
      const auto views = [&](const StepLayers& s) {
        for (const auto& [draw, view] : s.views)
          for (uint32_t k = 0; k < view->parts.size(); ++k)
            if (view->parts[k].at.across) {
              const auto words = view->words(k);
              held[words.get()] = 4 * words->size();
            }
      };
      for (const StepLayers& s : read->read) views(s);
      views(step.laid);
      size_t bytes = 0;
      for (const auto& [words, n] : held) bytes += n;
      const double n = double(got.pixels.size());
      std::printf("{\"way\": \"%s\", \"height\": %d, \"frame\": %d, \"mean\": %.4f, \"over_4\": %.5f, \"over_12\": %.5f, \"most\": %.0f, \"changes\": %.4f, \"parts\": %zu, \"MB\": %.0f}\n",
                  way.c_str(), H, f, sum / (3 * n), double(above[0]) / n, double(above[1]) / n, most, last.empty() ? 0. : change / (3 * n), read->parts(), double(bytes) / 1e6);
      std::fflush(stdout);
      last = std::move(off);
    }
    return 0;
  }
  std::string why;
  const auto device = gpu::testkit::open(gpu::testkit::options(), &why);
  if (!device) throw std::runtime_error("no device: " + why);
  Options o;
  o.members = std::getenv("PLD_N5_FRONT") ? Options::Members::Front : std::getenv("PLD_N5_RECORDS") ? Options::Members::Records : Options::Members::Both;
  const auto reg = test::registry(o, kGroup);
  const auto pipelines = graph::Pipelines::warm(*reg, *device, nullptr, &why);
  if (!pipelines) throw std::runtime_error(why);

  // What a render keeps from frame to frame: the products, the layers' facts, and what is learned of their room.
  graph::LocalResolver products(*device, device->derivedBudget());
  products.policy = [](const graph::ProductRequest& r) { return r.label.find("layer2d") != std::string::npos ? graph::Answer::Publish : graph::Answer::Keep; };
  products.own_unit = [](const graph::ProductRequest&) { return false; };
  const auto store = std::make_shared<LayerStore>();
  std::map<graph::CapacityId, uint64_t> demands;
  // `timed`: a node at a time, of which a recording can hold the times of 32, so not where the parts are made.
  const auto frame_of = [&](int f, const std::shared_ptr<LayerStore>& kept, bool timed = false) {
    auto out = std::make_unique<test::NodeFrame>(*device, reg, describe(f), resources, test::Size{uint32_t(W), uint32_t(H)}, 1,
                                                 timed ? test::Tuning{{"timed", 1}} : test::Tuning{}, nullptr, pipelines,
                                                 false, LightSteps::Cpu, nullptr, kept);
    if (!out->error.empty()) throw std::runtime_error(out->error);
    return out;
  };
  std::map<std::string, double> each;  // the least time of each pass that reads
  const auto draw = [&](test::NodeFrame& f, size_t& made, double* time) {
    std::string error;
    const auto in = graph::instantiate(f.ic);
    if (!in.instance) throw std::runtime_error(in.error);
    made = 0;
    for (const auto& name : in.instance->units.at(0).labels.passes) made += name.starts_with(kLayerKind) && name.ends_with(kLayerPack);
    test::Pixels p = test::run(f, *in.instance, error);
    if (p.layer_words) {
      test::room_for_layers(f, p.layer_words), error.clear();
      if (f.ic.resolver == &products) products.forget();  // as a render's judge has a part without room fail, so that nobody reads it
      p = test::run(f, error);
      demands = f.ic.demands;
    }
    if (!error.empty()) throw std::runtime_error(error);
    if (time)
      for (const auto& [label, ns] : p.times)
        if (label.find("capture") == std::string::npos) {
          *time += double(ns) / 1000;
          if (f.ic.time_each_pass) {
            auto& t = each.try_emplace(label.substr(label.find('.', label.find('#')) + 1), 1e30).first->second;
            t = std::min(t, double(ns) / 1000);
          }
        }
    return p;
  };
  for (const int f : frames) {
    each.clear();
    const uint64_t laid = store->laid_out();
    double start = now_us();
    auto at = frame_of(f, store);
    const double host_first = now_us() - start;
    at->ic.resolver = &products, at->ic.demands = demands;
    size_t made = 0, again = 0, alone_made = 0;
    double read = 1e30;
    const auto pixels = draw(*at, made, nullptr);
    const uint64_t laid_here = store->laid_out() - laid;
    double host = 1e30;
    for (int lap = 0; lap < std::max(laps, 1); ++lap) {
      start = now_us();
      auto next = frame_of(f, store, laps != 0);
      next->ic.resolver = &products, next->ic.demands = demands;
      const auto in = graph::instantiate(next->ic);
      host = std::min(host, now_us() - start);
      double t = 0;
      const auto p = draw(*next, again, &t);
      if (const auto n = differ(p, pixels)) std::printf("{\"frame\": %d, \"lap\": %d, \"differs_from_first\": %llu}\n", f, lap, (unsigned long long)n);
      read = std::min(read, t);
      if (laps) {
        auto apart = frame_of(f, store, true);
        apart->ic.resolver = &products, apart->ic.demands = demands, apart->ic.time_each_pass = true;
        draw(*apart, again, &t);
      }
    }
    std::printf("{\"way\": \"%s\", \"height\": %d, \"frame\": %d, \"parts\": %zu, \"made\": %zu, \"laid_out\": %llu, \"made_again\": %zu", way.c_str(), H, f,
                at->parts, made, (unsigned long long)laid_here, again);
    if (laps) {
      const auto d = describe(f);
      double naming = 1e30;
      for (int k = 0; k < 5; ++k) start = now_us(), frame_layers(*d, W, H, resources, store->cells()), naming = std::min(naming, now_us() - start);
      std::printf(", \"read_us\": %.0f, \"host_first_us\": %.0f, \"host_us\": %.0f, \"naming_us\": %.0f", read, host_first, host, naming);
      for (const auto& [name, t] : each) std::printf(", \"%s\": %.0f", name.c_str(), t);
    } else {
      const auto lone = frame_of(f, std::make_shared<LayerStore>());
      const auto by_itself = draw(*lone, alone_made, nullptr);
      std::printf(", \"differs_alone\": %llu, \"made_alone\": %zu", (unsigned long long)differ(by_itself, pixels), alone_made);
      std::printf(", \"differs_cpu\": %llu", (unsigned long long)differ(test::finished(*at), pixels));
    }
    std::printf("}\n");
    std::fflush(stdout);
  }
} catch (const std::exception& e) {
  std::fprintf(stderr, "%s\n", e.what());
  return 1;
}
