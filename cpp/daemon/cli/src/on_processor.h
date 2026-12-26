// What an author is told of frames that the processor drew because the card's 2D passes refused them.
#pragma once
#include <cstdint>
#include <string>

namespace palladion::daemon::cli {

/// `frames` of `of` that were drawn, the most shapes in one refusal, and that refusal by its name in the engine
/// (ChunkEncodeReply). Empty where there were none.
std::string processor_line(std::uint64_t frames, std::uint64_t of, std::uint32_t draws, const std::string& why);

}  // namespace palladion::daemon::cli
