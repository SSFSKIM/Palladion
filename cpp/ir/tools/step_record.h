// A recorded builder session for the external step stage (cpp/eval's step_bake.h): each call's
// request, the queries the builder made in it with their tags and values, in order, and its
// reply, bound to the wire it was recorded on. `pld-ir build --steps-record <file>` replays one,
// so a package with external StepClips rebuilds without the session (the stage page, section 1,
// item 10).
//
// The format is private to pld-ir, versioned by its magic "PLDSTEP1": no package and no daemon
// wire reads it. Anything that would make one read it (the session lane's recorder, a field that
// names a record) goes to main first, as it would then be an interface. The wire digest joined
// the layout under the same magic: no record had left a test before it. The bytes "PLDSTEP1",
// the BLAKE3-256 of the wire the session built (32 bytes: track and read indices are the
// package's own, so a record replays on that package alone), then each call in order, every
// number little-endian (f64 as its IEEE bits). A call: i64 frame, u8 kind; u32 n and n dues (u32
// track, clip; i64 j, n; u8 flags: 1 marked, 2 entry_calls, 4 heartbeat, 8 has_start; u32 m and m
// f64 start); u32 n and n declared reads (u32 read, u8 state, f64 value); u32 n and n queries
// (u32 node, u8 channel, u8 property, u32 component, u32 frame, u8 state, f64 value); the reply:
// u8 kind, u32 n and n values (u32 m and m f64), u32 n and n bytes of moves, u32 n and n bytes of
// code, u32 n and n bytes of text.
#pragma once
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "palladion/eval/step_bake.h"
#include "palladion/ir/hash.h"

namespace palladion::ir::tools {

struct RecordedQuery {
  eval::ReadKey read;
  eval::ReadState state = eval::ReadState::Shown;
  double value = 0;
};

struct RecordedCall {
  eval::StepRequest request;
  std::vector<RecordedQuery> queries;
  eval::StepReply reply;
};

struct Record {
  Hash wire;  // blake3 of the wire the session built
  std::vector<RecordedCall> calls;
};

std::vector<std::uint8_t> encode_record(const Hash& wire, std::span<const RecordedCall> calls);
/// Nothing, with `error` set, for bytes that are not a whole record.
std::optional<Record> decode_record(std::span<const std::uint8_t> bytes, std::string& error);

/// Records `inner`'s session: each call with the queries it made and its reply, in order. A call
/// in which the stage refused a query is recorded with a terminal refusal in place of its reply
/// (STEP_REPLY_INVALID, which a replay passes to the stage), so a record of a session the stage
/// refused never replays to a package.
class RecordingCallout final : public eval::StepCallout {
 public:
  explicit RecordingCallout(eval::StepCallout& inner) : inner_(inner) {}
  eval::StepReply call(const eval::StepRequest& request, eval::StepQuery& query) override;
  const std::vector<RecordedCall>& calls() const { return calls_; }

 private:
  eval::StepCallout& inner_;
  std::vector<RecordedCall> calls_;
};

/// Answers from a recorded session (its wire checked by the caller: Record::wire): each call must
/// be the record's next request, bit for bit, and each recorded query, asked again of the stage,
/// must give its recorded value; then the recorded reply. A divergence is refused by name
/// (STEP_REPLY_INVALID, through the stage's pass-through of a named refusal), as is a call past
/// the record's last.
class ReplayCallout final : public eval::StepCallout {
 public:
  explicit ReplayCallout(std::vector<RecordedCall> calls) : calls_(std::move(calls)) {}
  eval::StepReply call(const eval::StepRequest& request, eval::StepQuery& query) override;
  /// The calls the build did not make (a record longer than its session): a divergence too.
  std::size_t unused() const { return calls_.size() - next_; }

 private:
  std::vector<RecordedCall> calls_;
  std::size_t next_ = 0;
};

}  // namespace palladion::ir::tools
