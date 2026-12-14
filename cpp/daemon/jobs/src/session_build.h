// The session build's jobs layer (C3's bake session; Y8 as amended for the Python stepped
// bake), private to src/session_build.cpp and its tests: the canonical read record, the
// callout adapter that carries the step stage's calls to the builder, and the job's body.
//
// The daemon's core reads only a session's envelope; this layer gives the rest its meaning:
//   - a query's read is the canonical read record (jobs.fbs, before SessionBuildRequest),
//     decoded, validated as a declared read is, and encoded again; anything that does not
//     encode back to itself is refused by name, so the core's byte comparison of (read,
//     state) is a comparison of reads;
//   - a query's state is a tag of the stage's closed set, refused by name when the set does
//     not hold it, and the read refused by name when the stage cannot serve it in that state;
//   - an answer is a StepAnswer, a kind from a closed set of three, mapped as C3 ruled: writes
//     back to the stage, rebuild to the named outcome "a rebuild was asked" with nothing
//     committed, a refusal to the job's failure under the builder's name for it, anything else
//     STEP_REPLY_INVALID.
// Every refusal fails this job only: the core ends its session, never the daemon.
#pragma once
#include <array>
#include <cstdint>
#include <exception>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "palladion/daemon/core/jobs.h"
#include "palladion/ir/schema.h"

namespace palladion::daemon::jobs {

/// The canonical read record's size: node u32, channel u8, property u16, component u32,
/// frame u32, little-endian.
inline constexpr std::size_t kReadRecordSize = 15;

/// What a query reads: the package's Read without `captured` (the state tag carries it).
struct StepRead {
  std::uint32_t node = 0;
  schema::ReadChannel channel = schema::ReadChannel::Property;
  schema::PropertyId property = schema::PropertyId::Translation;
  std::uint32_t component = 0;
  std::uint32_t frame = 0xFFFFFFFFu;  // the world
  bool operator==(const StepRead&) const = default;
};

/// The record of `read`, as written: no check.
std::array<std::uint8_t, kReadRecordSize> encode_read(const StepRead& read);

/// The read a record names in `composition`, or why it names none: a record of another
/// length; a channel or property outside its enum; a property other than Translation on a
/// channel other than Property; a frame on a Property read; a component outside the
/// channel's; a node that does not exist; a frame that is neither the world nor the node or
/// an ancestor of it (as validation refuses a declared read, eval's facts_through_reads); a
/// record that does not encode back to its own bytes.
std::variant<StepRead, std::string> decode_read(std::span<const std::uint8_t> record,
                                                const schema::Composition& composition);

/// The step stage's side of a query, which the stage page fills at integration (V1).
class StepStage {
 public:
  virtual ~StepStage() = default;
  /// Whether `state` is a tag of the stage's closed set.
  virtual bool knows(std::string_view state) const = 0;
  /// Why the stage cannot serve `read` in `state` with this call (it would need a device,
  /// renderer, frame state or another job's lock, or names what the job cannot serve), or
  /// nothing when it can.
  virtual std::optional<std::string> unservable(const StepRead& read, std::string_view state) const = 0;
  /// The value a declared read of (`read`, `state`) would have carried with this call: the
  /// stage page's payload.
  virtual Bytes value(const StepRead& read, std::string_view state) = 0;
};

/// Thrown by Callout::call when the builder answers Rebuild: the job ends with the named
/// outcome "a rebuild was asked" and commits nothing. Not a JobError, so nothing that
/// catches a failure takes it for one; the stage lets it through.
struct RebuildAsked : std::exception {
  explicit RebuildAsked(Bytes m) : moves(std::move(m)) {}
  const char* what() const noexcept override { return "a rebuild was asked"; }
  Bytes moves;
};

/// The callout adapter: the step stage's calls, carried to the builder through the job's
/// session. Used only from the job's own thread.
class Callout {
 public:
  Callout(Session& session, const schema::Composition& composition, StepStage& stage);
  /// One call: sends the stage's `payload`, serves the builder's queries from the stage, and
  /// returns the writes of its answer. Throws RebuildAsked, JobError (a refusal, by name;
  /// the builder's refusal, under its name), or SessionEnded.
  Bytes call(std::span<const std::uint8_t> payload);
  std::uint32_t calls() const noexcept { return calls_; }

 private:
  Bytes serve(const SessionQuery& query);
  Session& session_;
  const schema::Composition& composition_;
  StepStage& stage_;
  std::uint32_t calls_ = 0;
};

/// The answer of a call: its writes, or RebuildAsked, or JobError naming the builder's refusal
/// or STEP_REPLY_INVALID. `call` numbers it in messages.
Bytes answer_of(std::span<const std::uint8_t> answer, std::uint32_t call);

namespace detail {

/// Typeset calls this thread has made (build.cpp counts them beside the process's count).
std::uint64_t typeset_calls_on_this_thread();

/// What runs where the step stage will: given the session and the wire's package. Until the
/// stage carries the callout (V1, at integration), the registered job runs none; the tests
/// give one that calls through a Callout.
using StepHook = std::function<void(Session& session, const schema::ScenePackage& wire)>;

/// The session build job's body, with `hook` run before the build's stages.
JobReply session_build(const JobRequest& q, const StepHook& hook);

}  // namespace detail

}  // namespace palladion::daemon::jobs
