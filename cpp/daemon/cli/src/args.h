// The command line's value parsers (C1 FD14): each takes a whole token or nothing, so a value
// is never read from a prefix of what was typed.
#pragma once
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "json.h"

namespace palladion::daemon::cli::args {

/// A non-negative decimal integer, digits only, that fits in int64.
std::optional<std::int64_t> whole(std::string_view text);

/// Frames and inclusive ranges, "0,5,10-20", at most `limit` frames in all; nothing, with
/// `error` set, otherwise.
std::optional<std::vector<std::int64_t>> frame_list(std::string_view text, std::string& error,
                                                    std::int64_t limit = 10'000'000);

/// An output pixel "X,Y", each a whole number below 2^32.
std::optional<std::pair<std::uint32_t, std::uint32_t>> point(std::string_view text);

/// A finite, non-negative number of seconds, the whole token.
std::optional<double> seconds(std::string_view text);

/// An integer literal as written (an optional '-', then digits) that int64 holds: a frame
/// descriptor's frame, read from the JSON literal rather than from a double that has rounded it.
std::optional<std::int64_t> integer(std::string_view text);

/// The package hash in a built .pldn's container header (BuildReply.package_hash), as 64
/// lowercase hex digits; nothing, with `error` set, for a file that is not a built package.
std::optional<std::string> package_hash(const std::filesystem::path& file, std::string& error);

/// A frame descriptor (C1 FD14), exactly one of two forms: `{"v": 1, "frame": N}`, the index N
/// (any integer: the daemon refuses one off the grid), or `{"v": 1, "anchor": "<key>", "edge":
/// "start"|"end", "offset": K}`, K an integer and 0 when absent. Integers are read from their
/// literals. Any other member, or a mix of the two forms, is no descriptor: a misspelt member
/// read as absent would name another frame without saying so.
struct FrameDescriptor {
  std::optional<std::int64_t> frame;  // the index form
  std::string anchor;                 // the anchor form, when `frame` is absent
  bool end = false;                   // its edge: "end" (else "start")
  std::int64_t offset = 0;
};
std::optional<FrameDescriptor> descriptor(const json::Value& v);

/// How a descriptor is written, for usage messages.
inline constexpr char kDescriptorForms[] =
    "{\"v\": 1, \"frame\": <index>} or {\"v\": 1, \"anchor\": \"<asset id>\", \"edge\": \"start\"|\"end\", "
    "\"offset\": <integer, 0 when absent>}";

/// How much of 3D's light is drawn (--light, --light-grain, --light-samples), as a request's settings have it: one value, so that whoever
/// hands on what was asked for hands on all of it.
struct Light {
  std::string name;           // "quick", "plain", or "full" as when empty
  std::uint32_t samples = 0;  // with one of these two, all of it: jobs.fbs
  float grain = 0;
  bool all() const { return samples || grain > 0; }
};

}  // namespace palladion::daemon::cli::args
