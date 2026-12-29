#include "resident_pictures.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include "palladion/scene/encoder.h"

namespace palladion::render::coverage2d {
namespace {

// Pictures that lie in one resident range, one after another: a range costs the driver much the same whatever its size.
struct Run {
  std::vector<std::shared_ptr<const PictureWords>> pictures;
  uint64_t bytes = 0, nanos = 0;
  uint32_t entity = 0;  // that the first of them paints
  ir::Hash name;
};
// What a run takes: one of few sizes, a quarter apart, so that what one shot leaves serves the next.
uint64_t room_of(uint64_t bytes) {
  const uint64_t n = std::max<uint64_t>(bytes, 1 << 14), step = std::bit_floor(n) / 4;
  return (n + step - 1) / step * step;
}
constexpr uint64_t kLongRun = 1 << 20, kAlone = 1 << 19;
uint64_t bytes_of(const PictureWords& p) { return (uint64_t(p.words) * 4 + 15) / 16 * 16; }

// The names say where a run ends, after half a megabyte or 32 pictures on average, so a changed picture changes its own
// run and leaves the others; where they let one grow to a whole megabyte that ends it, and the next begin elsewhere too.
std::vector<Run> runs_of(const std::vector<PaintsWith>& pictures, uint64_t most) {
  std::vector<Run> out;
  Run open;
  uint64_t all = 0;
  uint32_t reader = 0;  // of the open one
  std::unordered_set<ir::Hash, NameHash> alone_, open_, known;  // by themselves, in the open one, and the runs
  const auto close = [&](Run& r) {
    scene::Encoder e("palladion.coverage2d.run.v1");
    for (const auto& p : r.pictures) e.hash(p->name);
    r.name = e.done();
    if (known.insert(r.name).second) all += room_of(r.bytes), out.push_back(std::move(r));
    r = {};
  };
  for (const auto& [p, entity, by] : pictures) {
    const uint64_t n = bytes_of(*p);
    const bool large = lies_alone(*p);
    if (!large && by != std::exchange(reader, by)) {
      if (!open.pictures.empty()) close(open);
      open_.clear();
    }
    if ((large ? alone_ : open_).contains(p->name)) continue;
    Run alone;
    Run& to = large ? alone : open;
    if (all + (large ? room_of(open.bytes) : 0) + room_of(to.bytes + n) > most) continue;  // it goes with the frame
    (large ? alone_ : open_).insert(p->name);
    if (to.pictures.empty()) to.entity = entity;
    to.pictures.push_back(p), to.bytes += n, to.nanos += n * p->nanos;
    if (large) {
      close(alone);
      continue;
    }
    const uint64_t draw = p->name.bytes[30] << 8 | p->name.bytes[31];  // even up to 2^16
    if (open.bytes >= kLongRun || draw * kAlone < (std::max(n, kAlone / 32) << 16)) close(open);
  }
  if (!open.pictures.empty()) close(open);
  return out;
}

class PictureLoader final : public loop::ResidentLoader {
 public:
  explicit PictureLoader(std::vector<Run> runs) {
    for (Run& r : runs) runs_.try_emplace(r.name, std::move(r));
  }
  loop::ResidentLayout measure(const ir::Hash& name) const override {
    const Run& run = runs_.at(name);
    loop::ResidentLayout layout;
    layout.bytes = room_of(run.bytes), layout.writeNs = run.nanos;
    return layout;
  }
  std::string name(const ir::Hash& name) const override {
    const Run& run = runs_.at(name);
    return run.entity ? "the pictures that paint entity " + std::to_string(run.entity) + (run.pictures.size() > 1 ? " and others" : "") : "the pictures that paint a kept layer";
  }
  void write(const ir::Hash& name, const loop::ResidentLayout& layout, std::span<std::byte> to) const override {
    const Run& run = runs_.at(name);
    if (to.size() != layout.bytes || to.size() < run.bytes) throw std::invalid_argument("coverage2d: a resident range of another size");
    size_t at = 0;
    const auto clear = [&](size_t end) { std::memset(to.data() + at, 0, end - at), at = end; };
    for (const auto& p : run.pictures) {
      const auto made = p->make();
      if (made->size() != p->words) throw std::logic_error("coverage2d: a picture is not as large as was said");
      const size_t end = at + bytes_of(*p);
      std::memcpy(to.data() + at, made->data(), made->size() * 4), at += made->size() * 4;
      clear(end);
    }
    clear(to.size());
  }

 private:
  std::unordered_map<ir::Hash, Run, NameHash> runs_;
};

}  // namespace

bool lies_alone(const PictureWords& picture) { return bytes_of(picture) >= kAlone; }

ResidentPictures keep_pictures(loop::ResidentStore& store, const std::vector<PaintsWith>& pictures, uint64_t room) {
  ResidentPictures out;
  const auto runs = runs_of(pictures, room);
  if (runs.empty()) return out;
  loop::ResidentRequest ask{"coverage2d.pictures", 1, gpu::ResidentUsage::Bytes, {}, nullptr};
  for (const Run& r : runs) ask.contents.push_back(r.name);
  ask.loader = std::make_shared<PictureLoader>(runs);
  out.set = store.request(ask);
  if (out.set)
    for (size_t r = 0; r < runs.size(); ++r)
      for (uint64_t at = 0; const auto& p : runs[r].pictures) out.places[p->name] = {out.set->place(r), at}, at += bytes_of(*p);
  return out;
}

}  // namespace palladion::render::coverage2d
