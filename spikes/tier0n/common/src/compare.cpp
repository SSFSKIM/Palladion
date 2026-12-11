#include "tier0n/compare.h"

#include <cstring>
#include <sstream>

namespace tier0n {
namespace {

uint32_t data_words(uint32_t op, uint32_t ncols) {
  if (op == t0::kOpMask) return ncols * 8;
  if (op == t0::kOpAlpha) return ncols * 2;
  return 0;
}

struct Fnv {
  uint64_t h = 1469598103934665603ull;
  void add(uint32_t v) {
    for (int i = 0; i < 4; ++i) {
      h ^= (v >> (8 * i)) & 255;
      h *= 1099511628211ull;
    }
  }
};

template <class F>
void walk(const t0::StripBuffer& b, F&& f) {  // f(tile, cmd index, w0, data pointer, data words)
  const size_t nt = size_t(b.tiles_x) * size_t(b.tiles_y);
  for (size_t t = 0; t < nt; ++t) {
    const uint32_t* tw = &b.tiles[t0::kTileWords * t];
    for (uint32_t i = 0; i < tw[1]; ++i) {
      uint32_t w0 = b.commands[2 * (tw[0] + i)], off = b.commands[2 * (tw[0] + i) + 1];
      uint32_t op = w0 & 15, x0 = (w0 >> 4) & 63, x1 = (w0 >> 10) & 63;
      uint32_t n = data_words(op, x1 - x0 + 1);
      f(t, i, w0, n ? &b.data[size_t(tw[2]) + off] : nullptr, n);
    }
  }
}

}  // namespace

std::string compare(const t0::StripBuffer& e, const t0::StripBuffer& a) {
  std::ostringstream o;
  if (e.width != a.width || e.height != a.height || e.wide_w != a.wide_w || e.tiles_x != a.tiles_x ||
      e.tiles_y != a.tiles_y || e.mode != a.mode || e.sample_bits != a.sample_bits || !(e.positions == a.positions))
    return "frame, width, mode or sample bits differ";
  if (e.paints.size() != a.paints.size()) {
    o << "paints: " << e.paints.size() << " expected, " << a.paints.size() << " actual";
    return o.str();
  }
  for (size_t i = 0; i < e.paints.size(); ++i)
    if (!(e.paints[i] == a.paints[i])) {
      o << "paint " << i << " differs";
      return o.str();
    }
  if (e.simple != a.simple) return "simple list differs";
  if (e.complex != a.complex) return "complex list differs";
  const size_t nt = size_t(e.tiles_x) * size_t(e.tiles_y);
  for (size_t t = 0; t < nt; ++t) {
    const uint32_t* te = &e.tiles[t0::kTileWords * t];
    const uint32_t* ta = &a.tiles[t0::kTileWords * t];
    if (te[1] != ta[1] || te[3] != ta[3]) {
      o << "wide tile " << t << " (x " << t % size_t(e.tiles_x) << ", row " << t / size_t(e.tiles_x) << "): "
        << te[1] << " commands / complex " << te[3] << " expected, " << ta[1] << " / " << ta[3] << " actual";
      return o.str();
    }
    for (uint32_t i = 0; i < te[1]; ++i) {
      uint32_t we = e.commands[2 * (te[0] + i)], wa = a.commands[2 * (ta[0] + i)];
      if (we != wa) {
        o << "wide tile " << t << " command " << i << ": word 0 " << std::hex << we << " expected, " << wa << " actual";
        return o.str();
      }
      uint32_t op = we & 15, x0 = (we >> 4) & 63, x1 = (we >> 10) & 63, n = data_words(op, x1 - x0 + 1);
      if (!n) continue;
      const uint32_t* de = &e.data[size_t(te[2]) + e.commands[2 * (te[0] + i) + 1]];
      const uint32_t* da = &a.data[size_t(ta[2]) + a.commands[2 * (ta[0] + i) + 1]];
      for (uint32_t k = 0; k < n; ++k)
        if (de[k] != da[k]) {
          o << "wide tile " << t << " command " << i << " (op " << op << ", paint " << (we >> 16) << ") data word " << k
            << ": " << std::hex << de[k] << " expected, " << da[k] << " actual";
          return o.str();
        }
    }
  }
  return "";
}

std::string compare(const t0::Overlay& e, const t0::Overlay& a) {
  if (e.width != a.width || e.height != a.height) return "overlay size differs";
  const size_t n = size_t(e.width) * size_t(e.height);
  for (size_t p = 0; p < n; ++p) {
    if (std::memcmp(&e.rgba[4 * p], &a.rgba[4 * p], 16) || std::memcmp(&e.alpha_at[4 * p], &a.alpha_at[4 * p], 16) ||
        e.entity[p] != a.entity[p]) {
      std::ostringstream o;
      o << "pixel (" << p % size_t(e.width) << ", " << p / size_t(e.width) << ") differs";
      return o.str();
    }
  }
  return "";
}

uint64_t decoded_hash(const t0::StripBuffer& b) {
  Fnv f;
  f.add(uint32_t(b.width));
  f.add(uint32_t(b.height));
  f.add(uint32_t(b.wide_w));
  for (const auto& p : b.paints) {
    uint32_t w[12];
    std::memcpy(w, &p, sizeof w);
    for (uint32_t v : w) f.add(v);
  }
  const size_t nt = size_t(b.tiles_x) * size_t(b.tiles_y);
  for (size_t t = 0; t < nt; ++t) f.add(b.tiles[t0::kTileWords * t + 3]);
  walk(b, [&](size_t t, uint32_t i, uint32_t w0, const uint32_t* d, uint32_t n) {
    f.add(uint32_t(t));
    f.add(i);
    f.add(w0);
    for (uint32_t k = 0; k < n; ++k) f.add(d[k]);
  });
  return f.h;
}

}  // namespace tier0n
