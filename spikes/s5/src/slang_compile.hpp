// In-process Slang compilation (the daemon links libslang; no process spawn per edit).
#pragma once
#include <cstdint>
#include <string>
#include <vector>
namespace s5 {
enum class SlangTarget { SPIRV, Metal, WGSL };
struct SlangTiming { double global_session_ms = 0, session_ms = 0, compile_ms = 0; };
// First call creates the global session (loads Slang's core module): the cold cost.
// Returns target code: SPIR-V bytes, or MSL / WGSL text. Empty + err on failure.
// Reuse one ISession per target across edits (unique module names) instead of a session per edit.
void slang_reuse_session(bool on);
std::string slang_compile(const std::string& src, SlangTarget tgt, SlangTiming& t, std::string& err);
}
