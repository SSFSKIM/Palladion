// Counterfactual transport of 112eacf54's one-step overlay. This is not
// a GPU backend or a proposed new key. Counts logical bytes, not traffic.
#pragma once
#include "packed.h"
#include <algorithm>
#include <bit>
#include <cassert>
#include <cstdio>
#include <cstring>

namespace transport {
using namespace palladion::render::tier0;
static_assert(sizeof(Paint) == 48 && kTileWords == 4 && kTileRows == 4);

size_t words(const StripBuffer& b) {
  return 4 * (b.tiles.size() + b.commands.size() + b.data.size() + b.simple.size() + b.complex.size());
}
size_t paints(const StripBuffer& b) { return b.paints.size() * sizeof(Paint); }
size_t streams(const StripBuffer& b) {
  return std::max<size_t>(4, words(b)) + std::max(sizeof(Paint), paints(b));
}

// Original wide tile -> position in the packed override, or read base.
// A zero-command clear has a set bit and a real packed output.
struct Rank {
  struct Block { unsigned mask = 0, before = 0; };
  static_assert(sizeof(Block) == 8);
  std::vector<Block> blocks;
  explicit Rank(size_t cells, const std::vector<unsigned>& ids) : blocks((cells + 31) / 32) {
    for (unsigned i : ids) blocks.at(i / 32).mask |= 1u << (i % 32);
    unsigned n = 0;
    for (auto& b : blocks) {
      b.before = n;
      n += std::popcount(b.mask);
    }
    assert(n == ids.size());
    size_t k = 0;
    for (unsigned i = 0; i < cells; ++i) {
      bool set = k < ids.size() && ids[k] == i;
      assert(find(i) == (set ? int(k) : -1));
      k += set;
    }
  }
  int find(unsigned i) const {
    auto b = blocks[i / 32];
    unsigned bit = 1u << (i % 32);
    if (!(b.mask & bit)) return -1;
    return int(b.before + std::popcount(b.mask & (bit - 1)));
  }
};

// Build a stand-alone, ordinary one-tile-wide strip. Preserve local x,
// masks, paint order, complex bits and samples. The shader need not know
// where these tiles will be read. No original address survives the copy.
inline StripBuffer compact(const StripBuffer& s, const std::vector<unsigned>& ids) {
  StripBuffer b;
  b.width = b.wide_w = s.wide_w;
  b.height = kTileRows * int(ids.size());
  b.tiles_x = 1;
  b.tiles_y = int(ids.size());
  b.positions = s.positions;
  b.sample_bits = s.sample_bits;
  b.mode = s.mode;
  std::vector<unsigned> slots(s.paints.size(), ~0u);
  for (unsigned i = 0; i < ids.size(); ++i) {
    auto h = s.tiles.data() + kTileWords * ids[i];
    b.tiles.insert(b.tiles.end(), {unsigned(b.commands.size() / 2), h[1], 0, h[3]});
    (h[3] ? b.complex : b.simple).push_back(i);
    for (unsigned j = h[0]; j < h[0] + h[1]; ++j) {
      unsigned c = s.commands[2*j], p = c >> 16, op = c & 15u;
      auto& local = slots.at(p);
      if (local == ~0u) {
        local = unsigned(b.paints.size());
        b.paints.push_back(s.paints[p]);
      }
      b.commands.push_back((local << 16) | (c & 65535u));
      b.commands.push_back(op == kOpFill ? 0 : unsigned(b.data.size()));
      if (op != kOpFill) {
        assert(op == kOpAlpha || op == kOpMask);
        unsigned n = (1 + ((c >> 10) & 63u) - ((c >> 4) & 63u)) * (op == kOpMask ? 8 : 2);
        size_t off = h[2] + s.commands[2*j+1];
        assert(off + n <= s.data.size());
        b.data.insert(b.data.end(), s.data.begin() + off, s.data.begin() + off + n);
      }
    }
  }
  return b;
}

struct Count {
  size_t n = 0, fresh = 0, upload = 0, no_keep = 0, full = 0, write = 0;
  size_t cpu_headers = 0, uploaded_headers = 0, tiles = 0, zero = 0, maps = 0;
  size_t peak = 0, fresh_peak = 0, pin = 0, pushes = 0, fresh_pushes = 0;
  std::vector<unsigned> recipe_ids;
  StripBuffer recipe;

  // '$input' denotes the current CPU-produced strips, not an upload of
  // that whole table. The fresh oracle is used only for the denominator.
  void add(const StripBuffer& input, const StripBuffer& oracle, bool reuse,
           const std::vector<unsigned>& ids, const Overlay& reference,
           bool stable_coverage, ThreadPool& pool) {
    ++n;
    size_t cells = oracle.tiles.size() / kTileWords;
    size_t image = size_t(oracle.width) * oracle.height * 16;
    assert(image == cells * oracle.wide_w * 4 * 16);  // both native sizes
    auto push = [](const StripBuffer& b) {
      return size_t(96) * (int(!b.simple.empty()) + int(!b.complex.empty()));
    };
    fresh += streams(oracle);
    fresh_pushes += push(oracle);
    full += image;
    fresh_peak = std::max(fresh_peak, image + streams(oracle));
    if (!reuse) {
      std::printf("base %zu %zu %zu %zu\n", n, cells, words(input), paints(input));
      recipe_ids.clear();
      recipe = {};
      upload += streams(input);
      no_keep += streams(input);
      pushes += push(input);
      write += image;
      tiles += cells;
      cpu_headers += cells;
      uploaded_headers += cells;
      peak = std::max(peak, image + streams(input));
      return;
    }
    if (ids.empty()) {
      std::printf("return %zu %zu\n", n, streams(oracle));
      return;
    }
    if (!stable_coverage) cpu_headers += cells;
    Rank rank(cells, ids);
    auto b = compact(input, ids);
    Overlay test;
    resolve(b, pool, test);
    assert(test.rgba.size() == reference.rgba.size());
    assert(!std::memcmp(test.rgba.data(), reference.rgba.data(), test.rgba.size() * sizeof(float)));
    assert(!std::memcmp(test.alpha_at.data(), reference.alpha_at.data(), test.alpha_at.size() * sizeof(float)));
    assert(test.entity == reference.entity);
    for (unsigned i : ids) zero += !input.tiles[i * kTileWords + 1];
    const size_t directory = rank.blocks.size() * sizeof(Rank::Block);
    const size_t patch = size_t(b.width) * b.height * 16;
    no_keep += streams(b) + directory;
    tiles += ids.size();
    write += patch;
    pushes += push(b);
    peak = std::max(peak, image + patch + streams(b) + directory);
    if (stable_coverage && ids == recipe_ids) {
      // Exactly the same coverage and changed slots as when first
      // materialized. Only compact paint records travel on repeats.
      recipe.paints = b.paints;
      assert(recipe.same_content(b));
      upload += std::max(sizeof(Paint), paints(b));
    } else {
      assert(!stable_coverage || recipe_ids.empty()); // one recipe in this fixture
      uploaded_headers += ids.size();
      maps += directory;
      upload += streams(b) + directory;
      if (stable_coverage) {
        recipe = b;
        recipe_ids = ids;
        pin = words(b) + directory;
      }
    }
    std::printf("patch %zu %zu %zu %zu %zu %zu %zu\n", n, ids.size(), words(b),
                paints(b), directory, patch, streams(oracle));
  }

  void print(const char* name, int wide) const {
    std::printf("total %s w=%d n=%zu fresh=%zu upload=%zu no_keep=%zu full=%zu write=%zu "
                "cpu_headers=%zu uploaded_headers=%zu tiles=%zu zero=%zu maps=%zu peak=%zu "
                "fresh_peak=%zu recipe=%zu push=%zu fresh_push=%zu\n",
                name, wide, n, fresh, upload, no_keep, full, write, cpu_headers, uploaded_headers,
                tiles, zero, maps, peak, fresh_peak, pin, pushes, fresh_pushes);
  }
};
}  // namespace transport
