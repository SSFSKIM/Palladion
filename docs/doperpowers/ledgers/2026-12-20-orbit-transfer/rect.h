#pragma once
// No graph or engine dependency. Coordinates in pixels, transfer offsets in bytes.
#include <algorithm>
#include <bit>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <stdexcept>
#include <vector>

namespace orbit_patch {
using U = std::uint32_t;
using A = std::uint64_t;
using I = std::int32_t;
static_assert(std::endian::native == std::endian::little);
struct Box {
  U x, y, w, h;
  bool operator==(const Box&) const = default;
};
struct Request {
  U width, height;
  Box box;
  bool linear;
  U pixels() const { return box.w * box.h; }
  A plane() const { return A(pixels()) * 4; }
  A color() const { return (linear ? 5 : 1) * plane(); }
  A roots() const { return color() + plane(); }
  A donor() const { return plane() * (8 * 4 + 1); }
  bool valid() const {
    return width && height && box.w && box.h && A(box.x)+box.w <= width &&
           A(box.y)+box.h <= height && A(width)*height <= UINT32_MAX/5;
  }
};

inline std::optional<Request> clip(U width, U height, I x, I y, U w, U h, bool linear = false) {
  auto edge = [](std::int64_t i, U limit) { return U(std::clamp<std::int64_t>(i, 0, limit)); };
  const U x0 = edge(x,width), y0 = edge(y,height);
  Request r{width,height,{x0,y0,edge(std::int64_t(x)+w,width)-x0,
                                edge(std::int64_t(y)+h,height)-y0},linear};
  if (!r.valid()) return std::nullopt;  // no zero dispatch, full fallback, or wrapping end
  return r;
}

// The RHI exposes a flat Y5 buffer of eight row-major uint4 images,
// plus ONE separate uint image. Compact the matching rows, step-major.
struct Row {
  bool ids;
  A source, destination, bytes;
};
template<class Send>
void rows(Request r, Send send) {
  if (!r.valid()) throw std::invalid_argument("bad rectangle");
  const auto [x,y,w,h] = r.box;
  for (U k = 0; k <= 8; ++k) {
    const bool ids = k == 8;
    const U size = ids ? 4 : 16;
    const A src = ids ? 0 : A(k)*r.width*r.height*size;
    const A dst = A(k)*w*h*16;
    for (U j = 0; j < h; ++j)
      send(Row{ids,src+(A(y+j)*r.width+x)*size,dst+A(j)*w*size,A(w)*size});
  }
}

struct Image {
  std::span<const std::uint8_t> rgba;
  std::span<const U> linear, ids;
};
// Independent oracle: no row table, extraction routine or shader indexing helper.
inline bool matches(Request r, Image full, Image got) {
  if (!r.valid()) return false;
  const A n = A(r.width)*r.height;
  if (full.rgba.size()!=4*n || full.linear.size()!=4*n || full.ids.size()!=n ||
      got.rgba.size()!=r.plane() || got.ids.size()!=r.pixels() ||
      got.linear.size()!=(r.linear ? 4*r.pixels() : 0)) return false;
  U consumed = 0;
  for (U y=0; y<r.height; ++y) for (U x=0; x<r.width; ++x) {
    if (x<r.box.x || y<r.box.y || x-r.box.x>=r.box.w || y-r.box.y>=r.box.h) continue;
    const A i=A(y)*r.width+x;
    if (got.ids[consumed]!=full.ids[i]) return false;
    for (U c=0; c<4; ++c) {
      if (got.rgba[4*consumed+c]!=full.rgba[4*i+c]) return false;
      if (r.linear && got.linear[4*consumed+c]!=full.linear[4*i+c]) return false;
    }
    ++consumed;
  }
  return consumed==r.pixels();
}

// Consume a kept root during its last-writer hook. Never retain a span.
// A retry may inherit an already consumed pick only via explicit carry.
struct Intake {
  Request r;
  bool got_color = false, got_ids = false, failed = false;
  A copied = 0;
  template<class Out>
  void begin(Out& out, bool carry) {
    if (!r.valid() || (carry && out.entity.size()!=r.pixels()))
      throw std::invalid_argument("bad root or carry");
    got_color = failed = false;
    got_ids = carry;
    out.rgba8.resize(r.plane());
    out.linear.resize(r.linear ? 4*r.pixels() : 0);
    out.entity.resize(r.pixels());
  }
  template<class Out>
  void take(bool ids, std::span<const std::byte> b, Out& out) {
    bool& seen = ids ? got_ids : got_color;
    if (seen || failed || b.size()!=(ids ? r.plane() : r.color()) ||
        out.entity.size()!=r.pixels() || out.rgba8.size()!=r.plane() ||
        out.linear.size()!=(r.linear ? 4*r.pixels() : 0)) {
      failed = true;
      return;
    }
    if (ids) std::memcpy(out.entity.data(), b.data(), r.plane());
    else {
      std::memcpy(out.rgba8.data(), b.data(), r.plane());
      if (r.linear) std::memcpy(out.linear.data(), b.data()+r.plane(), 4*r.plane());
    }
    copied += b.size();
    seen = true;
  }
  bool complete() const { return got_color && got_ids && !failed; }
};
}  // namespace orbit_patch
