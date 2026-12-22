// Counting tool for the four C11 packages, one shutter step, RGBA8
// output, no IDs. This is a retrospective ceiling, not a cache policy.
#include <algorithm>
#include <array>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>
#include "palladion/eval/scene.h"
#include "palladion/render/coverage2d/cpu.h"
#include "palladion/render/coverage2d/transfer.h"
#include "palladion/scene/compose.h"
#include "palladion/scene/frame_program.h"
#include "palladion/scene/hashes.h"

namespace {
using namespace palladion;
using namespace render::coverage2d;
using Draws = std::vector<ir::Hash>;
using Bytes = std::vector<uint8_t>;
constexpr int lags[] = {1, 4, 16};

// Exact common subsequence over composed, entity-free draw hashes.
// Enumerate matches backwards so duplicates cannot reuse a draw.
size_t retained(const Draws& before, const Draws& after) {
  std::map<ir::Hash, std::vector<size_t>> places;
  for (size_t i = 0; i < before.size(); ++i) places[before[i]].push_back(i);
  std::vector<size_t> tails;
  for (const auto& h : after) {
    const auto it = places.find(h);
    if (it == places.end()) continue;
    for (auto j = it->second.rbegin(); j != it->second.rend(); ++j) {
      auto t = std::lower_bound(tails.begin(), tails.end(), *j);
      if (t == tails.end()) tails.push_back(*j);
      else *t = *j;
    }
  }
  return tails.size();
}

Bytes finish(const Overlay& y, int w, int h, const scene::Vec3& bg) {
  const std::span<const Y5> s[] = {y.pixels};
  return encode_rgba8(composite(w, h, s, {bg[0], bg[1], bg[2]}));
}

struct Tile {
  Key geometry{};
  std::vector<std::array<float, 4>> colors;
  Bytes bytes;
  bool edge = false;
};

struct Frame {
  Draws draws;
  scene::Vec3 background;
  std::vector<std::shared_ptr<const Tile>> tiles;
  size_t empty = 0, solid = 0;
};

// The X2 geometry key does not include paint. Compare the ordered
// post-cut paints and backdrop too. Verify final-byte coincidence
// separately; a changed edge or paint may quantize to the same codes.
Frame count(const std::shared_ptr<const scene::FrameDescription>& desc, int w, int h, CpuExecutor& exec,
            const CpuResources& resources, const Frame* last, bool verify) {
  if (!desc->view || !desc->scene3 || !desc->scene3->draws.empty() || !desc->scene3->cards.empty() ||
      !desc->scene3->lights.empty() || desc->scene3->environment != scene::Vec3{} || desc->overlay.size() != 1)
    throw std::runtime_error("not one 2D step");
  Frame f;
  const auto& step = *desc->overlay.front();
  for (const auto* d : step.draws)
    if (const auto draw = scene::composed_draw(*d, step.header)) f.draws.push_back(scene::draw2_hash(*draw));
  f.background = desc->view->background;
  CpuFrame input(desc, w, h, resources);
  const auto& result = input.sizes(0, exec);
  const auto c = result.view();
  const auto paints = result.paints();
  if (paints.size() != f.draws.size()) throw std::runtime_error("paint order");
  const int cols = (w + 15) / 16;
  f.tiles.resize(c.index.size());
  const auto reference = verify ? finish(result.finish(), w, h, f.background) : Bytes{};
  std::shared_ptr<Tile> empty[2];
  std::vector<std::array<float, 4>> colors;
  for (size_t i = 0; i < c.index.size(); ++i) {
    const auto words = c.tile(i);
    const auto& index = c.index[i];
    auto& slot = f.tiles[i];
    const int x = 16 * (i % cols), y = 16 * (i / cols);
    const int tw = std::min(w - x, 16), th = std::min(h - y, 16);
    if (tw != 16) throw std::runtime_error("choose 16-aligned width");
    colors.clear();
    bool edge = false;
    if (!words.empty()) {
      const auto start = (words[1] & kHasComplex) ? 10 : 2;
      for (uint32_t j = 0; j < words[0]; ++j) {
        const auto entry = words[start + j];
        edge |= (entry & kEdged) != 0;
        const auto draw = entry & kIndexMask;
        if (draw >= paints.size()) throw std::runtime_error("invalid paint index");
        colors.push_back(paints[draw].color);
      }
      if (colors.empty()) throw std::runtime_error("noncanonical empty");
      if (!edge) ++f.solid;
    } else {
      ++f.empty;
      slot = empty[th != 16];
    }
    if (!slot && last && !words.empty() && last->background == f.background) {
      const auto& old = last->tiles.at(i);
      if (old->geometry == index.key && old->colors == colors) slot = old;
    }
    if (!slot) {
      auto t = std::make_shared<Tile>();
      t->geometry = index.key;
      t->colors = colors;
      t->edge = edge;
      const auto overlay = replay({tw, th, c.index.subspan(i, 1), c.words}, paints);
      t->bytes = finish(overlay, tw, th, f.background);
      if (!edge && !colors.empty()) {
        for (size_t k = 4; k < t->bytes.size(); ++k)
          if (t->bytes[k] != t->bytes[k % 4]) throw std::runtime_error("nonconstant solid");
      }
      if (words.empty()) empty[th != 16] = t;
      slot = std::move(t);
    }
    if (verify) {
      for (int r = 0; r < th; ++r)
        if (!std::equal(slot->bytes.begin() + r * tw * 4, slot->bytes.begin() + (r+1)*tw*4,
                        reference.begin() + 4 * ((y+r)*w + x))) throw std::runtime_error("tile replay mismatch");
    }
  }
  return f;
}

void report(int pos, bool held, const Frame& f, const std::array<std::shared_ptr<Frame>,17>& ring) {
  const auto& last = ring[(pos+16) % 17];
  const size_t n = f.draws.size(), prev = last ? last->draws.size() : 0;
  const size_t keep = last ? &f == last.get() ? n : retained(last->draws, f.draws) : 0;
  std::cout << pos << ',' << held << ',' << n << ',' << prev << ',' << keep << ',' << f.tiles.size()
            << ',' << f.empty << ',' << f.solid;
  for (int lag : lags) {
    size_t same = 0, exact = 0, solids = 0, geo = 0;
    if (pos >= lag) {
      const Frame& prior = *ring[(pos-lag) % 17];
      for (size_t i = 0; i < f.tiles.size(); ++i) {
        const auto& tile = *f.tiles[i];
        if (tile.colors.empty()) continue;  // empty wins before the reuse test
        const auto& other = *prior.tiles[i];
        const bool coverage = !other.colors.empty() && tile.geometry == other.geometry;
        geo += coverage;
        const bool match = coverage && f.background == prior.background && tile.colors == other.colors;
        same += match;
        const bool equal = tile.bytes == other.bytes;
        if (match && !equal) throw std::runtime_error("input hit changed bytes");
        exact += equal;
        solids += !tile.edge && equal;
      }
    }
    std::cout << ',' << geo << ',' << same << ',' << exact << ',' << solids;
  }
  std::cout << '\n';
}
}  // namespace

int main(int argc, char** argv) try {
  if (argc != 5) throw std::runtime_error("usage: pld-n5-change-lags scene.pldn keys width frames");
  const int width = std::stoi(argv[3]), frames = std::stoi(argv[4]);
  if (width != 1920 && width != 3840) throw std::runtime_error("1080p or UHD only");
  std::ifstream keys(argv[2]);
  ir::Diagnostics diag;
  auto opened = scene::OpenedScene::open_file(argv[1], diag);
  if (!opened || frames <= 0 || frames > opened->duration()) throw std::runtime_error("invalid input");
  scene::Worker worker(opened);
  CpuExecutor exec(3);
  CpuResources resources = [&](const ir::Hash& hash) { return opened->evaluator().resource(hash).value(); };
  std::array<std::shared_ptr<Frame>,17> ring;
  std::string previous;
  ir::Hash digest{};
  std::cout << "frame,held,draws,prev,keep,tiles,empty,solid";
  for (int lag : lags) std::cout << ",geo" << lag << ",input" << lag << ",bytes" << lag << ",solidbytes" << lag;
  std::cout << '\n';
  for (int i = 0; i < frames; ++i) {
    std::string key;
    if (!(keys >> key)) throw std::runtime_error("missing key");
    auto desc = worker.describe(i, 1, diag);
    if (!desc || diag.has_errors()) throw std::runtime_error("description failed");
    const bool held = i && previous == key;
    auto& f = ring[i % 17];
    const auto& last = ring[(i+16) % 17];
    if (held && desc->digest == digest) f = last;
    else f = std::make_shared<Frame>(count(desc, width, width * 9 / 16, exec, resources, last.get(),
                                          i == 0 || i == 1 || i == 17 || i == frames-1));
    report(i, held, *f, ring);
    previous = key;
    digest = desc->digest;
  }
  return 0;
} catch (const std::exception& e) {
  std::cerr << e.what() << '\n';
  return 1;
}
