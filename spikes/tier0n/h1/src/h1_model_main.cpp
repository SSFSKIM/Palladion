// h1-model FILE.pdl [--frames LIST|all|everyN] [--scales LIST] [--threads N]
// H1's CPU model against production in mask64 (StripBuilder + CPU mirror resolve): the overlays must be
// bit-identical (rgba, b_s, entity). Prints one JSON line per frame with the cost drivers of H1 on a GPU:
// span fragments (ordered interlock entries), (item, pixel) transitions, complex applications.
#include <chrono>
#include <cstdio>
#include <string>
#include <vector>

#include "model.h"
#include "palladion/perf/pdl.h"
#include "tier0n/compare.h"

using namespace palladion;
namespace t0 = palladion::render::tier0;

static std::vector<std::string> split(const std::string& s) {
  std::vector<std::string> v;
  size_t a = 0;
  while (a <= s.size()) {
    size_t b = s.find(',', a);
    if (b == std::string::npos) b = s.size();
    if (b > a) v.push_back(s.substr(a, b - a));
    a = b + 1;
  }
  return v;
}

int main(int argc, char** argv) {
  if (argc < 2) {
    std::fprintf(stderr, "usage: h1-model FILE.pdl [--frames LIST|every:N] [--scales LIST] [--threads N]\n");
    return 2;
  }
  std::string frames = "every:4", scales = "1";
  int threads = 0;
  for (int i = 2; i + 1 < argc; i += 2) {
    std::string k = argv[i];
    if (k == "--frames") frames = argv[i + 1];
    else if (k == "--scales") scales = argv[i + 1];
    else if (k == "--threads") threads = std::stoi(argv[i + 1]);
  }
  perf::pdl::File file = perf::pdl::read(argv[1]);
  std::vector<uint32_t> fl;
  if (frames.rfind("every:", 0) == 0) {
    uint32_t n = uint32_t(std::stoul(frames.substr(6)));
    for (uint32_t f = 0; f < file.frame_count; f += n) fl.push_back(f);
  } else if (frames == "all") {
    for (uint32_t f = 0; f < file.frame_count; ++f) fl.push_back(f);
  } else {
    for (auto& s : split(frames)) fl.push_back(uint32_t(std::stoul(s)));
  }
  t0::ThreadPool pool(threads);
  t0::StripBuilder builder(pool);
  int bad = 0;
  for (auto& ss : split(scales)) {
    const float scale = std::stof(ss);
    for (uint32_t f : fl) {
      t0::DisplayList dl = perf::pdl::frame(file, f, scale);
      t0::StripBuffer sb;
      t0::Config cfg;
      cfg.mode = t0::Mode::Mask64;
      builder.build(dl, cfg, sb);
      t0::Overlay prod;
      t0::resolve(sb, pool, prod);
      auto t0c = std::chrono::steady_clock::now();
      tier0n::h1::FrameGeom g;
      tier0n::h1::build_geom(dl, t0::kFlattenTolerance, 64, g);
      auto t1c = std::chrono::steady_clock::now();
      t0::Overlay mine;
      tier0n::h1::ModelStats st;
      tier0n::h1::model_resolve(g, mine, st);
      std::string d = tier0n::compare(prod, mine);
      bad += !d.empty();
      std::printf(
          "{\"frame\": %u, \"scale\": %s, \"size\": [%d, %d], \"items\": %zu, \"segments\": %llu, \"pieces\": %zu, "
          "\"max_row_pieces\": %d, \"max_abs_winding\": %d, \"fragments\": %llu, \"fragments_bbox\": %llu, \"tested\": %llu, "
          "\"item_pixels\": %llu, \"applied\": %llu, \"complex_applied\": %llu, \"overflows\": %llu, \"prod_overflows\": %llu, "
          "\"geom_ms_1thread\": %.2f, \"overlay\": \"%s\"}\n",
          f, ss.c_str(), g.W, g.H, g.items.size(), (unsigned long long)g.segments, g.pieces.size(), g.max_row_pieces,
          st.max_abs_winding, (unsigned long long)st.fragments, (unsigned long long)st.fragments_bbox,
          (unsigned long long)st.tested, (unsigned long long)st.item_pixels, (unsigned long long)st.applied,
          (unsigned long long)st.complex_px, (unsigned long long)st.overflows, (unsigned long long)prod.overflows,
          std::chrono::duration<double, std::milli>(t1c - t0c).count(), d.empty() ? "identical" : d.c_str());
      std::fflush(stdout);
    }
  }
  return bad ? 1 : 0;
}
