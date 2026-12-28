#include "palladion/render/source/sums.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>

#include <cstdlib>
#include <fstream>
#include <map>
#include <array>
#include <sstream>

namespace palladion::render::source {
namespace {
// DIAGNOSTIC, never lands. A sum whose samples are among PALLADION_TELL_AT, to $PALLADION_TELL/NAME-SAMPLES.told: a line of JSON filled up to 1024 bytes,
// then planes of height by width: halves (means over the samples, but for the squares, of which it is the root of the mean), floats, whole
// numbers; and the table of places of things.
void tell(const traced::State& state, std::span<const std::byte> words) {
  const char* dir = std::getenv("PALLADION_TELL");
  const char* at = std::getenv("PALLADION_TELL_AT");
  if (!dir || !at) return;
  const std::size_t width = state.none[0], height = state.none[1], pixels = width * height, before = traced::told_bytes(state.parts);
  const int n = int(std::lround(state.samples));
  bool wanted = false;
  for (std::istringstream in(at); in;) {
    int k = 0;
    if (in >> k) wanted = wanted || k == n;
  }
  if (!wanted || words.size() < before + pixels * 560) return;
  std::string name;
  std::ifstream(std::string(dir) + "/name") >> name;
  const auto word = [&](std::size_t p, std::size_t k) {
    float f;
    std::memcpy(&f, words.data() + before + 4 * (p * 140 + k), 4);
    return f;
  };
  const auto whole = [&](std::size_t p, std::size_t k) {
    std::uint32_t f;
    std::memcpy(&f, words.data() + before + 4 * (p * 140 + k), 4);
    return f;
  };
  std::ofstream out(std::string(dir) + "/" + name + "-" + std::to_string(n) + ".part", std::ios::binary);
  std::string head = "{\"width\": " + std::to_string(width) + ", \"height\": " + std::to_string(height) + ", \"samples\": " + std::to_string(n) + ", \"second\": 1, \"level\": " + std::to_string(state.level) + ", \"worst\": " + std::to_string(state.worst) + "}";
  head.resize(1023, ' '), head += '\n';
  out.write(head.data(), std::streamsize(head.size()));
  std::vector<_Float16> half(pixels);
  const auto halves = [&](std::size_t k, float by, bool root) {
    for (std::size_t p = 0; p < pixels; ++p) {
      const float x = word(p, k) * by;
      half[p] = _Float16(std::clamp(root ? std::sqrt(std::max(x, 0.f)) : x, -65504.f, 65504.f));
    }
    out.write(reinterpret_cast<const char*>(half.data()), std::streamsize(2 * pixels));
  };
  const float each = 1 / float(n), quarter = 4 * each;
  for (std::size_t k = 0; k < 24; ++k) halves(k, quarter, false);         // light rgb and cover of each quarter; the glints' luminance and share
  for (std::size_t k = 0; k < 24; ++k) halves(24 + k, quarter, false);    // each quarter's first surface: with nothing in the lamps' way, and as they come
  for (std::size_t k = 24; k < 48; ++k) halves(24 + k, each, false);      // to the normal
  for (std::size_t k = 53; k < 57; ++k) halves(24 + k, each, false);      // width, near, near mirrored, share mirrored
  for (std::size_t k = 57; k < 61; ++k) halves(24 + k, each, true);
  for (std::size_t k = 61; k < 65; ++k) halves(24 + k, each, false);      // how many met a surface; what is shown
  std::vector<float> full(pixels);
  for (const std::size_t k : {48, 49, 50, 51, 52, 65, 66, 67}) {          // place and distance, over those that met a surface; one sample's place
    for (std::size_t p = 0; p < pixels; ++p) full[p] = word(p, 24 + k) * (k >= 65 ? 1.f : 1 / std::max(word(p, 24 + 61), 1.f));
    out.write(reinterpret_cast<const char*>(full.data()), std::streamsize(4 * pixels));
  }
  std::vector<std::uint32_t> id(pixels);
  for (std::size_t k = 136; k < 140; ++k) {
    for (std::size_t p = 0; p < pixels; ++p) id[p] = whole(p, k);
    out.write(reinterpret_cast<const char*>(id.data()), std::streamsize(4 * pixels));
  }
  for (std::size_t k = 80; k < 95; ++k) halves(24 + k, each, false);       // of the surface that is mirrored: base, lit, matte colour, mirrored colour, normal
  for (std::size_t k = 98; k < 112; ++k) halves(24 + k, each, k == 100 || k >= 110);  // hits, width, spread of lit; sky; what follows by matte and by mirrored; their spreads
  for (std::size_t k = 95; k < 98; ++k) {
    for (std::size_t p = 0; p < pixels; ++p) full[p] = word(p, 24 + k) / std::max(word(p, 24 + 98), 1.f);
    out.write(reinterpret_cast<const char*>(full.data()), std::streamsize(4 * pixels));
  }
  std::map<std::array<std::uint32_t, 2>, std::array<float, 12>> placed;
  for (std::size_t p = 0; p < pixels; ++p) {
    if (whole(p, 138) == 0) continue;
    auto& to = placed[{whole(p, 138), whole(p, 139)}];
    for (std::size_t k = 0; k < 12; ++k) to[k] = word(p, 24 + 68 + k);
  }
  for (const auto& [key, to] : placed) out.write(reinterpret_cast<const char*>(key.data()), 8), out.write(reinterpret_cast<const char*>(to.data()), 48);
  out.close();
  std::rename((std::string(dir) + "/" + name + "-" + std::to_string(n) + ".part").c_str(), (std::string(dir) + "/" + name + "-" + std::to_string(n) + ".told").c_str());
}
}  // namespace

using U = std::uint32_t;

std::shared_ptr<graph::PlanMemo> plans_of_sums() { return std::make_shared<graph::PlanMemo>(std::size_t(1) << 15); }

SumsSource::SumsSource(With with) : with_(std::move(with)) {
  if (!with_.most) throw std::invalid_argument("a sum of no parts");
  const auto whole = of(1);
  for (U frame = 0; frame < with_.has.size(); ++frame) frames_.push_back(whole->frames(0, frame));
  std::lock_guard l(m_);
  next_frames();
}
std::shared_ptr<loop::JobSource> SumsSource::of(U sums) {
  constexpr std::size_t kKept = 4;        // those on their way, and the one after them
  std::shared_ptr<loop::JobSource> gone;  // let go outside the lock
  std::lock_guard l(m_);
  if (const auto it = std::ranges::find(kept_, sums, [](const auto& k) { return k.first; }); it != kept_.end()) {
    std::rotate(it, it + 1, kept_.end());
    return kept_.back().second;
  }
  if (kept_.size() == kKept) gone = std::move(kept_.front().second), kept_.erase(kept_.begin());
  return kept_.emplace_back(sums, with_.of(sums)).second;
}
void SumsSource::next_frames() {
  for (; frame_ < with_.has.size(); ++frame_) {
    if (with_.has[frame_]) {
      at_.push_back({frame_, 0}), at_.push_back({frame_, 1}), steps_ = 2;
      return;
    }
    at_.push_back({frame_, 0, 1});
  }
}
U SumsSource::positions() const {
  std::lock_guard l(m_);
  return U(at_.size());
}
void SumsSource::extend(std::unique_lock<std::mutex> l) {
  if (!more_) return;  // begin tells of them
  const auto more = more_;
  const loop::StreamMore now{.positions = U(at_.size()), .last = frame_ == with_.has.size()};
  l.unlock();
  more(now);
}
void SumsSource::begin(std::function<void(loop::StreamMore)> more) {
  std::unique_lock l(m_);
  more_ = std::move(more);
  extend(std::move(l));
}
std::optional<traced::State> SumsSource::state(U frame) const {
  std::lock_guard l(m_);
  const auto it = states_.find(frame);
  return it == states_.end() ? std::nullopt : std::optional(it->second);
}
SumsSource::Met SumsSource::met(U frame) const {
  const auto s = state(frame);
  if (!s || with_.enough({s->worst, s->samples})) return Met::Yes;
  if (ends(*s)) return Met::Ended;
  constexpr float kNear = 1.1f;  // what a place says of itself is no truer
  return s->worst <= with_.enough.codes * kNear ? Met::Yes : Met::LightFoundLate;
}
bool SumsSource::ends(const traced::State& s) const { return s.parts >= with_.most || (with_.most_samples > 0 && s.samples >= with_.most_samples); }
U SumsSource::begun(U stream, U frame) {
  if (!with_.standing) return 0;
  {
    std::lock_guard l(m_);
    if (const auto found = begun_.find(frame); found != begun_.end()) return found->second;
  }
  U sums = 0;
  const auto standing = [&](U of_first) {
    const auto d = of(of_first)->describe(stream, frame);
    return d && d->refusal.empty() ? with_.standing(*d) : loop::Engine::Standing{};
  };
  if (const U ever = standing(1).ever) sums = standing(std::min(ever, with_.most)).now;
  std::lock_guard l(m_);
  return begun_.try_emplace(frame, sums).first->second;
}
std::shared_ptr<const loop::Described> SumsSource::describe(U stream, U pos) {
  At a;
  {
    std::lock_guard l(m_);
    a = at_.at(pos);
  }
  if (a.sums) return of(a.sums)->describe(stream, a.frame);
  // One that stands is told of first, and the position beside it, which was asked for before anybody knew, is the same.
  const U stood = begun(stream, a.frame);
  return of(std::min(with_.most, stood ? stood + std::max(a.step, 1u) - 1 : a.step + 1))->describe(stream, a.frame);
}
U SumsSource::frames(U, U pos) const {
  std::lock_guard l(m_);
  const At a = at_.at(pos);
  return a.sums ? frames_.at(a.frame) : 0;
}
void SumsSource::told(U, U pos, std::span<const std::byte> words) {
  std::unique_lock l(m_);
  const At a = at_.at(pos);
  if (!with_.has.at(a.frame)) {
    if (with_.whole) l.unlock(), with_.whole(a.frame, 1);
    return;
  }
  traced::State state;
  if (words.size() < sizeof state) throw std::logic_error("a sum told less than it has to");
  std::memcpy(&state, words.data(), sizeof state);
  tell(state, words);
  if (with_.heard) with_.heard(a.frame, state);
  if (a.sums) {
    states_[a.frame] = state;
    if (with_.whole) l.unlock(), with_.whole(a.frame, a.sums);
    return;
  }
  if (a.frame != frame_) return;  // its picture is on its way already
  if (words.size() < traced::told_bytes(state.parts)) throw std::logic_error("a sum told less than it has to");
  U good = 0;
  for (; good < state.parts; ++good) {
    traced::State::After after;
    std::memcpy(&after, words.data() + sizeof state + good * sizeof after, sizeof after);
    if (with_.enough(after)) break;
  }
  if (good < state.parts || ends(state)) {
    at_.push_back({frame_, 0, std::min(good + 2, with_.most)});
    ++frame_;
    next_frames();
  } else {
    at_.push_back({frame_, steps_++});
  }
  extend(std::move(l));
}

SummedSource::SummedSource(std::function<std::shared_ptr<loop::JobSource>(U)> of, U frames, std::function<void(loop::StreamMore)> extend)
    : of_(std::move(of)), extend_(std::move(extend)) {
  const auto first = of_(1);
  for (U k = 0; k < frames; ++k) counts_.push_back(first->frames(0, k));
}
void SummedSource::whole(U frame, U sums) {
  std::unique_lock l(m_);
  if (frame != sums_.size()) throw std::logic_error("a frame of sums out of its order");
  sums_.push_back(sums);
  const U now = U(sums_.size());
  l.unlock();
  extend_({.positions = now, .last = now == counts_.size()});
}
std::shared_ptr<const loop::Described> SummedSource::describe(U stream, U pos) {
  std::unique_lock l(m_);
  const U sums = sums_.at(pos);
  l.unlock();
  return of_(sums)->describe(stream, pos);
}

}  // namespace palladion::render::source
