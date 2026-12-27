// What the blurred pictures of a film's frames cost the processor, when the card draws those that change.
//   pld-soft-film-times HEIGHT FIRST COUNT ROUNDS PACKAGE.pldn...
// A line a package, microseconds a frame on one thread, each the least of ROUNDS over the same frames in their order: to place
// the pictures of the first shutter step and tell them apart (pictures_of), to lay out what engine.soft2d draws of them
// (DrawnSoft), those that it leaves to the processor made here, and the step's own lay-out, which reads them all.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <limits>
#include <map>
#include <string>
#include <unordered_set>

#include "palladion/render/coverage2d/bin.h"
#include "palladion/render/coverage2d/drawn_soft.h"
#include "palladion/render/coverage2d/soft.h"
#include "video_frames.h"

using namespace palladion;
using namespace palladion::render::coverage2d;

int main(int argc, char** argv) try {
  if (argc < 6) return std::fprintf(stderr, "HEIGHT FIRST COUNT ROUNDS PACKAGE...\n"), 2;
  const int H = std::atoi(argv[1]), first = std::atoi(argv[2]), count = std::atoi(argv[3]), rounds = std::atoi(argv[4]);
  const auto now = [] { return std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now().time_since_epoch()).count(); };
  for (int f = 5; f < argc; ++f) {
    const std::string file = argv[f];
    const auto slash = file.rfind('/');
    testing::Video film(slash == std::string::npos ? "." : file.substr(0, slash), file.substr(slash + 1, file.size() - slash - 6));
    std::vector<std::shared_ptr<const scene::FrameDescription>> frames;
    for (int k = 0; k < count; ++k) frames.push_back(film.frame(first + k));
    const float* size = frames[0]->view->frame_size.data();
    const int W = int(std::lround(H * size[0] / size[1]));
    std::array<double, 4> least;
    least.fill(std::numeric_limits<double>::infinity());
    std::array<double, 5> counts{};  // pictures; of them changing; drawings; of the processor; cells drawn
    for (int r = 0; r < rounds; ++r) {
      SoftStore store;
      bin::PathStore paths;
      std::map<size_t, ir::Hash> before;
      std::array<double, 4> spent{};
      counts = {};
      for (const auto& frame : frames) {
        const double a = now();
        std::vector<std::shared_ptr<const PictureWords>> changing;
        std::unordered_set<ir::Hash, NameHash> known;
        size_t nth = 0;
        for (const DrawnPicture& d : pictures_of(*frame, 0, W, H, film.resources(), store))
          for (const auto& w : d.picture.sources()) {
            const size_t at = nth++;
            if (!w) continue;
            ++counts[0];
            const auto was = before.find(at);
            if ((was == before.end() || !(was->second == w->name)) && known.insert(w->name).second) changing.push_back(w);
            before.insert_or_assign(at, w->name);
          }
        const double b = now();
        const auto drawn = DrawnSoft::make(changing, film.resources(), store, &paths);
        const double c = now();
        ResidentPlaces places;
        if (drawn) drawn->places(0, places);
        for (const auto& w : changing)
          if (const auto* cells = dynamic_cast<const LaterCells*>(w.get()); cells && !places.contains(w->name)) **cells, ++counts[3];
        const double d = now();
        const auto u = bin::build(*frame, 0, W, H, film.resources(), kCurveTolerance, &paths, true, &store, &places, nullptr, true, {}, true);
        if (!u) throw std::runtime_error(u.refusal);
        const double e = now();
        counts[1] += double(changing.size());
        if (drawn)
          for (const auto& p : drawn->pictures()) ++counts[2], counts[4] += double(p.width) * p.height;
        const std::array<double, 5> at{a, b, c, d, e};
        for (size_t k = 0; k < 4; ++k) spent[k] += at[k + 1] - at[k];
      }
      for (size_t k = 0; k < 4; ++k) least[k] = std::min(least[k], spent[k] / count);
    }
    std::printf("%-40s %4d rows: place %6.0f, lay out the soft ones %6.0f, make the rest %6.0f, lay out the step %6.0f us; a frame %.1f pictures, %.1f change, in %.1f drawings of %.0f thousand cells, %.1f by the processor\n",
                file.c_str(), H, least[0], least[1], least[2], least[3], counts[0] / count, counts[1] / count, counts[2] / count, counts[4] / count / 1000, counts[3] / count);
  }
  return 0;
} catch (const std::exception& e) {
  return std::fprintf(stderr, "%s\n", e.what()), 1;
}
