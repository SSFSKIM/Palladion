// The GPU time of the 2D node on the videos' frames (video_frames.h, from
// packages.py's packages) and the first frame of captures, 1080p and 4K: N5's composite, its two
// timed arms, the member that stores finished pixels, and today's node, on
// the same frame in turns. Untimed, it proves nothing: run it alone on the
// machine, with the clocks held (tools/measure --hold-clocks), without
// validation (PALLADION_GPU_NO_VALIDATION=1).
//
//   pld-n5-compose-times LAPS PACKAGES [CAPTURE...]
//
// A line per file, scale and arm: least, median and p90 of LAPS, over the
// whole node and over each of its passes, in microseconds; before them the frame's
// own counts. No ids are asked for, as in a video.
#include <algorithm>
#include <cstdio>
#include <map>

#include "cpu_corpus.h"
#include "node_fixture.h"
#include "palladion/gpu/testkit.h"
#include "video_frames.h"

using namespace palladion::render::coverage2d;
namespace graph = palladion::graph;

namespace {

struct Arm {
  const char* name;
  const char* group;
  const char* member;
  Options options;
};

double at(std::vector<uint64_t> v, double q) {
  std::ranges::sort(v);
  return v.empty() ? -1 : double(v[size_t(q * double(v.size() - 1) + .5)]) / 1000;
}

}  // namespace

int main(int argc, char** argv) try {
  if (argc < 3) throw std::invalid_argument("usage: LAPS PACKAGES [CAPTURE...]");
  const int laps = std::stoi(argv[1]);
  std::string why;
  const auto device = palladion::gpu::testkit::open(palladion::gpu::testkit::options(), &why);
  if (!device) throw std::runtime_error("no device: " + why);
  if (!device->facts().timestamps) throw std::runtime_error("the device has no timestamps");
  const auto validation = device->validationState();
  std::printf("{\"validation\": %s}\n", validation.api || validation.shader ? "true" : "false");

  std::vector<Arm> arms{{"split", kGroup, kRecords, {}},
                        {"one pass", kGroup, kRecords, {}},
                        {"streams copied", kGroup, kRecords, {}},
                        {"finished", kGroup, kFinished, {}},
                        {"today", "tier0", "", {}}};
  arms[1].options.one_pass = true;
  arms[2].options.copied = true;
  struct Warm {
    std::shared_ptr<const graph::RegistrySnapshot> reg;
    std::shared_ptr<const graph::Pipelines> pipelines;
    test::Member member;
  };
  std::vector<Warm> warm;
  for (const Arm& a : arms) {
    auto reg = test::registry(a.options, a.group);
    auto pipelines = graph::Pipelines::warm(*reg, *device, nullptr, &why);
    if (!pipelines) throw std::runtime_error(why);
    warm.push_back({std::move(reg), std::move(pipelines), test::Member(a.member)});
  }

  const auto measure = [&](const std::string& name, const test::Frame& frame, test::Size size,
                           const palladion::render::regions::ResourceFn& resources) {
    // Two setups an arm: the node in one bracket, and each pass in its own.
    std::vector<std::array<std::unique_ptr<test::NodeFrame>, 2>> frames;
    std::vector<std::map<std::string, std::vector<uint64_t>>> times(arms.size());
    for (size_t i = 0; i < arms.size(); ++i) {
      auto& pair = frames.emplace_back();
      for (int each = 0; each < 2; ++each) {
        pair[size_t(each)] = std::make_unique<test::NodeFrame>(
            *device, warm[i].reg, frame, resources, size, 1,
            test::Tuning{{"timed", 1}}, &warm[i].member, warm[i].pipelines, false);
        pair[size_t(each)]->ic.time_each_pass = each == 1;
      }
    }
    for (int lap = -1; lap < laps; ++lap)
      for (size_t k = 0; k < arms.size(); ++k) {
        const size_t i = lap % 2 ? arms.size() - 1 - k : k;
        for (int each = 0; each < 2; ++each) {
          std::string error;
          const auto p = test::run(*frames[i][size_t(each)], error);
          if (!error.empty()) throw std::runtime_error(name + ", " + arms[i].name + ": " + error);
          if (lap < 0) continue;
          for (const auto& [label, ns] : p.times) {
            if (label.find("capture") != std::string::npos) continue;
            const auto from = label.find("coverage2d.") != std::string::npos ? label.find("coverage2d.") : label.find("overlay2d.");
            times[i][each ? label.substr(from == std::string::npos ? 0 : from) : "node"].push_back(ns);
          }
        }
      }
    const StepData* s = frames[0][0]->data->find(frame->overlay[0]->hash);
    const TileLists& l = s->lists;
    const StreamBytes n = stream_bytes(l, *s->drawn);
    std::printf("{\"file\": \"%s\", \"width\": %u, \"height\": %u, \"empty\": %u, \"flat\": %u, \"edged\": %u, \"complex\": %u, "
                "\"entries\": %llu, \"deepest\": %u, \"payload\": %llu, \"batches\": %llu, \"batch_entries\": %llu, "
                "\"masks\": %llu, \"stream_bytes\": %zu}\n",
                name.c_str(), size.width, size.height, l.empty.count, l.flat.count, l.edged.count, l.complex.count,
                (unsigned long long)l.edged_work.entries, l.edged_work.worst.entries, (unsigned long long)l.edged_work.payload,
                (unsigned long long)l.complex_work.batches, (unsigned long long)l.complex_work.batch_entries,
                (unsigned long long)l.complex_work.payload, n.tiles + n.words + n.paints);
    for (size_t i = 0; i < arms.size(); ++i) {
      std::printf("{\"file\": \"%s\", \"height\": %u, \"arm\": \"%s\"", name.c_str(), size.height, arms[i].name);
      for (const auto& [label, v] : times[i])
        std::printf(", \"%s\": [%.1f, %.1f, %.1f]", label.c_str(), at(v, 0), at(v, .5), at(v, .9));
      std::printf("}\n");
    }
    std::fflush(stdout);
  };
  constexpr test::Size kSizes[]{{1920, 1080}, {3840, 2160}};
  for (const auto& p : palladion::render::coverage2d::testing::kPairs) {
    palladion::render::coverage2d::testing::Video video(argv[2], p.scene);
    for (const auto size : kSizes)
      measure(std::string(p.scene) + "@" + std::to_string(p.frame), video.frame(p.frame), size, video.resources());
  }
  for (int a = 3; a < argc; ++a) {
    const std::string file = argv[a];
    const corpus::Corpus input(file);
    for (const float scale : {1.f, 2.f}) {
      const auto picture = input.picture(0, scale);
      measure(file.substr(file.rfind('/') + 1), picture.frame, {uint32_t(picture.list.width), uint32_t(picture.list.height)},
              [](const palladion::ir::Hash&) { return std::span<const uint8_t>{}; });
    }
  }
} catch (const std::exception& e) {
  std::fprintf(stderr, "%s\n", e.what());
  return 1;
}
