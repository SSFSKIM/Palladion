#include "palladion/ir/footage.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

#include "palladion/ir/schema.h"

namespace palladion::ir {

std::int64_t source_frame(const ClipCadence& c, std::int64_t k) {
  // n / master x rate to the nearest, ties to the earlier: a slot of hours at any rate of 32-bit terms fits 128 bits.
  const auto shown = [&](std::int64_t n) {
    using Wide = __int128;
    const Wide a = Wide(n) * c.master_den * c.num, d = Wide(c.master_num) * c.den;
    return std::int64_t((2 * a + d - 1) / (2 * d));
  };
  const std::int64_t last = c.frames - 1;
  if (c.pinned && c.slot > 1 && (shown(c.slot - 1) != last || shown(c.slot) != c.frames))
    return (2 * k * last + (c.slot - 1)) / (2 * (c.slot - 1));
  return std::min(shown(k), last);
}

std::uint32_t FootageClip::width() const { return file->turned() % 2 ? file->height() : file->width(); }
std::uint32_t FootageClip::height() const { return file->turned() % 2 ? file->width() : file->height(); }

std::int64_t FootageClip::frame_at(double seconds) const {
  const double last = double(cadence.frames - 1), at = std::ceil(seconds * cadence.num / cadence.den - 0.5 - 1e-6);
  return !(at > 0) ? 0 : std::int64_t(std::min(at, last));
}

double FootageClip::slot_seconds(std::int64_t frame) const {
  if (cadence.slot <= 0) return 0;
  const std::int64_t n = source_frame(cadence, std::clamp<std::int64_t>(frame - first, 0, cadence.slot - 1));
  return double(n) * cadence.den / cadence.num;
}

// The frame's number lies over the first eight bytes, which is where a store of contents takes its place from.
Hash FootageClip::picture(std::int64_t frame) const {
  Hash out = name;
  std::uint64_t head;
  std::memcpy(&head, out.bytes.data(), sizeof head);
  head ^= std::uint64_t(frame) + 1;
  std::memcpy(out.bytes.data(), &head, sizeof head);
  return out;
}

std::optional<std::int64_t> FootageClip::frame_of(const Hash& picture) const {
  if (std::memcmp(picture.bytes.data() + 8, name.bytes.data() + 8, picture.bytes.size() - 8) != 0) return std::nullopt;
  std::uint64_t a, b;
  std::memcpy(&a, picture.bytes.data(), sizeof a);
  std::memcpy(&b, name.bytes.data(), sizeof b);
  const std::uint64_t n = (a ^ b) - 1;
  return n < std::uint64_t(cadence.frames) ? std::optional(std::int64_t(n)) : std::nullopt;
}

Hash clip_name(const Hash& blob, const schema::ClipFile& f, const Hash& opening, const Hash& ending, const Hash& matte) {
  const auto n = [](auto v) { return std::to_string(v); };
  const std::string s = "palladion.footage.v3 " + blob.hex() + " " + n(f.primaries()) + " " + n(f.transfer()) + " " + n(f.matrix()) +
                        (f.full_range() ? " full " : " limited ") + n(f.chroma_location()) + " bilinear " +
                        (f.turned() ? "turned " + n(f.turned()) + " " : "") + (f.uneven() ? "uneven " + n(f.rate()->num()) + "/" + n(f.rate()->den()) + " " : "") +
                        (f.alpha() == schema::ClipAlpha::Straight ? "alpha " : f.alpha() == schema::ClipAlpha::Premultiplied ? "premultiplied " : "") + (matte.is_zero() ? "" : "matte " + matte.hex() + " ") +
                        (opening.is_zero() ? "-" : opening.hex()) + " " + (ending.is_zero() ? "-" : ending.hex());
  return blake3({reinterpret_cast<const std::uint8_t*>(s.data()), s.size()});
}

static std::optional<FootageClip> footage_of(const schema::ScenePackage& p, std::uint32_t clip, const schema::ClipFile* file) {
  constexpr std::uint32_t kNone = 0xFFFFFFFFu;
  const auto digest = [&](std::uint32_t blob) {
    Hash out{};
    if (p.blobs() && blob < p.blobs()->size()) std::memcpy(out.bytes.data(), p.blobs()->Get(blob)->digest()->bytes()->Data(), out.bytes.size());
    return out;
  };
  FootageClip out;
  if (clip != kNone) {
    const auto* clips = p.composition() ? p.composition()->generated() : nullptr;
    const auto* solved = p.baked() ? p.baked()->solved() : nullptr;
    if (!clips || clip >= clips->size() || !solved || !p.frame_rate()) return std::nullopt;
    out.clip = clips->Get(clip);
    out.file = out.clip->interpolated() ? out.clip->interpolated() : out.clip->file();
    if (!out.file || out.clip->interval() >= solved->size()) return std::nullopt;
    const schema::SolvedInterval& at = *solved->Get(out.clip->interval());
    out.first = at.start(), out.cadence.slot = std::max<std::int64_t>(at.end() - at.start(), 0);
    out.cadence.pinned = out.clip->first() != kNone && out.clip->last() != kNone;
  } else {
    out.file = file;
  }
  if (!out.file || !out.file->rate()) return std::nullopt;
  if (p.frame_rate()) out.cadence.master_num = std::uint32_t(p.frame_rate()->num()), out.cadence.master_den = std::uint32_t(p.frame_rate()->den());
  out.cadence.frames = out.file->frames();
  out.cadence.num = std::uint32_t(out.file->rate()->num()), out.cadence.den = std::uint32_t(out.file->rate()->den());
  out.name = clip_name(digest(out.file->blob()), *out.file, out.clip ? digest(out.clip->first()) : Hash{}, out.clip ? digest(out.clip->last()) : Hash{},
                       out.file->matte() ? clip_name(digest(out.file->matte()->blob()), *out.file->matte(), {}, {}) : Hash{});
  return out;
}
std::optional<FootageClip> footage_of(const schema::ScenePackage& p, const schema::Footage& f) { return footage_of(p, f.clip(), f.file()); }
std::optional<FootageClip> footage_of(const schema::ScenePackage& p, std::uint32_t clip) { return footage_of(p, clip, nullptr); }

}  // namespace palladion::ir
