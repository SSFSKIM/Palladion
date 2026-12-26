// Frame descriptors resolved on a built package (frame_of.h).
#include "palladion/eval/frame_of.h"

#include <string>

namespace palladion::eval {

namespace {

namespace S = schema;

const flatbuffers::Vector<const S::SolvedInterval*>* solved(const S::ScenePackage& pkg) {
  return pkg.baked() ? pkg.baked()->solved() : nullptr;
}

// The solved span of a generated clip's interval, if the package has one for it.
const S::SolvedInterval* span_of(const S::ScenePackage& pkg, const S::GeneratedClip& c) {
  const auto* sv = solved(pkg);
  return sv && c.interval() < sv->size() ? sv->Get(c.interval()) : nullptr;
}

std::string frames_text(std::int64_t count) {
  return count > 0 ? "the scene's " + std::to_string(count) + " frames (0 to " + std::to_string(count - 1) + ")"
                   : "the scene's 0 frames: it plays and waits for no time at all, and `scene.wait(1)` holds it for a second";
}

}  // namespace

std::int64_t frame_count(const S::ScenePackage& package) {
  const S::Composition* comp = package.composition();
  const auto* sv = solved(package);
  if (!comp || !comp->timing() || !sv) return 0;
  const std::uint32_t root = comp->timing()->root();
  return root < sv->size() ? sv->Get(root)->end() : 0;
}

std::optional<std::int64_t> frame_of(const S::ScenePackage& package, std::int64_t index, ir::Diagnostics& diagnostics) {
  const std::int64_t count = frame_count(package);
  if (index >= 0 && index < count) return index;
  diagnostics.add(ir::code("FRAME_UNRESOLVED"),
                  "frame " + std::to_string(index) + " is outside " + frames_text(count));
  return std::nullopt;
}

std::optional<std::int64_t> frame_of(const S::ScenePackage& package, std::string_view anchor, FrameEdge edge,
                                     std::int64_t offset, ir::Diagnostics& diagnostics) {
  const std::int64_t count = frame_count(package);
  const std::string what = "anchor \"" + std::string(anchor) + "\" (" + (edge == FrameEdge::Start ? "start" : "end") +
                           ", offset " + std::to_string(offset) + ")";
  const auto* clips = package.composition() ? package.composition()->generated() : nullptr;
  const S::GeneratedClip* clip = nullptr;
  for (std::uint32_t i = 0; clips && i < clips->size() && !clip; ++i)
    if (clips->Get(i)->key() && clips->Get(i)->key()->string_view() == anchor) clip = clips->Get(i);
  if (!clip) {
    diagnostics.add(ir::code("FRAME_UNRESOLVED"),
                    what + ": no generated clip of the scene has this key; the scene has " +
                        std::to_string(count) + " frames");
    return std::nullopt;
  }
  const S::SolvedInterval* span = span_of(package, *clip);
  if (!span) {
    diagnostics.add(ir::code("FRAME_UNRESOLVED"),
                    what + ": the clip's interval " + std::to_string(clip->interval()) +
                        " has no solved span; the scene has " + std::to_string(count) + " frames");
    return std::nullopt;
  }
  const std::int64_t base = edge == FrameEdge::Start ? span->start() : span->end();
  std::int64_t index = 0;
  if (__builtin_add_overflow(base, offset, &index)) {
    // The sum fits in 128 bits; written out, it is the index reached.
    __int128 sum = static_cast<__int128>(base) + offset;
    const bool negative = sum < 0;
    unsigned __int128 m = negative ? -static_cast<unsigned __int128>(sum) : static_cast<unsigned __int128>(sum);
    std::string digits;
    do digits.insert(digits.begin(), char('0' + int(m % 10))); while ((m /= 10) != 0);
    diagnostics.add(ir::code("FRAME_UNRESOLVED"), what + " reaches frame " + (negative ? "-" : "") + digits +
                                                      " (past int64), outside " + frames_text(count));
    return std::nullopt;
  }
  if (index >= 0 && index < count) return index;
  diagnostics.add(ir::code("FRAME_UNRESOLVED"),
                  what + " reaches frame " + std::to_string(index) + ", outside " + frames_text(count));
  return std::nullopt;
}

std::vector<std::string_view> clips_within(const S::ScenePackage& package, std::int64_t index) {
  std::vector<std::string_view> out;
  const auto* clips = package.composition() ? package.composition()->generated() : nullptr;
  for (std::uint32_t i = 0; clips && i < clips->size(); ++i) {
    const S::GeneratedClip* c = clips->Get(i);
    const S::SolvedInterval* span = span_of(package, *c);
    if (span && c->key() && span->start() <= index && index < span->end()) out.push_back(c->key()->string_view());
  }
  return out;
}

}  // namespace palladion::eval
