// graph-cost's salt (C12 N3; cost.cpp's warming arms): a copy of the warmed class whose code no cache has held, and
// the proof that a warmed set's pipelines are real ones.
//
// The salted copy is pld_graph_cost_salt_shaders, built by shaders/graph/cost_salt.py from the same sources as the
// shipped modules with every compute entry's thread position passed through `t.x == kCostSalt ? uint3(0, t.y, t.z) :
// t`. Its kCostSalt is kSaltSentinel; `salted` replaces it at load with an arm's salt, in the SPIR-V's one OpConstant
// and the Metal text's literal, so the compiled code differs per salt: the constant is an operand of every entry's
// first comparison, which no compiler can fold. A salt is at least kSaltFloor, so no dispatch of fewer than that many
// threads in x reaches it and every result is the shipped module's. Nothing graph-check runs loads the copy.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "harness.h"
#include "take.h"
#include "palladion/gpu/gpu.h"
#include "palladion/graph/registry.h"

namespace palladion::graph::check {

constexpr std::uint32_t kSaltSentinel = 0xC0575A17u;
constexpr std::uint32_t kSaltFloor = 0xF0000000u;

/// How often the sentinel occurs: as a 32-bit unsigned OpConstant in SPIR-V, and as the literal `3226950167U` (a whole
/// token) in Metal text.
std::size_t sentinels(const std::vector<std::uint8_t>& spirv);
std::size_t sentinels(const std::string& msl);

/// `copy` with its sentinel replaced by `salt` and its id suffixed with it: the one OpConstant's operand in the SPIR-V
/// (a word of the sentinel's value anywhere else is not touched) and the one literal in the Metal text, which every
/// module of the copy has. Null, with the
/// module and the reason, when the salt is below kSaltFloor or either form holds the sentinel other than exactly once,
/// so a tool that folds or duplicates the constant fails the arm instead of leaving it warm.
std::shared_ptr<const gpu::ShaderModule> salted(const gpu::ShaderModule& copy, std::uint32_t salt, std::string* error);

/// The world (harness.h) registered over the salted copy of each module it declares pipelines from, the copy's
/// entries checked equal to the shipped module's. Null, with the reason, on any refusal.
std::shared_ptr<const RegistrySnapshot> salted_world(std::uint32_t salt, std::string* error);

/// The salted copy of every module of the class (the twelve the warm compiles), each salted by `salt`. Empty, with the
/// module and the reason, on any refusal.
std::vector<std::shared_ptr<const gpu::ShaderModule>> salted_modules(std::uint32_t salt, std::string* error);

/// A module's id without its namespaces or its salt: "kinds" for palladion::graph::cost_salt::kinds~saltf0c0ffee. The
/// name of the module's files in an offline-library directory (graph-cost's writer, and what reads the libraries).
std::string module_stem(const std::string& id);

/// graph-cost's writer for the offline compile (run_graph_check.sh): each module's Metal text to <dir>/<stem>.metal, in
/// order. False, with the module and the reason, for a module without Metal text, two modules of one stem, or a file
/// that cannot be written.
bool write_msl(const std::string& dir, const std::vector<std::shared_ptr<const gpu::ShaderModule>>& modules,
               std::string* error);

/// <dir>/<stem>.metallib for each module, in order, as run_graph_check.sh's offline compile left them. Empty, with the
/// module and the reason, when one is absent, empty or unreadable.
std::vector<std::vector<std::uint8_t>> read_metallibs(const std::string& dir,
                                                      const std::vector<std::shared_ptr<const gpu::ShaderModule>>& modules,
                                                      std::string* error);

/// FNV-1a over the distinct modules the declarations name, in the order of their ids: each id, SPIR-V and Metal text.
/// The unsalted warming lines print it beside kShippedText, the shipped modules' hash pinned when their text last moved
/// (Slang 2026.23.1; a painted surface is told in sRGB's primaries what light arrives), so a line says whether its text is the pinned one, and a
/// change of the kernels moves the pin in the open: figures before and after it are of different code.
std::uint64_t text_hash(const std::vector<PipelineDecl>& decls);
constexpr std::uint64_t kShippedText = 0x06e3230dd605af3cull;

/// Paths for the archive arm's read-back (cost.cpp), here so a CPU test reaches them. `physical`: the path with every
/// link and dot resolved (realpath), "" when it cannot be. `cache_relative`: a physical `file` named relative to the
/// physical `dir` ("<cache dir>/..."), or "a file outside the cache directory"; no path naming the user is printed.
/// `open_files_containing`: every file this process holds open whose path contains `marker`, resolved physically
/// (F_GETPATH over the descriptors on macOS, /proc/self/fd elsewhere).
std::string physical(const std::string& path);
std::string cache_relative(const std::string& dir, const std::string& file);
std::vector<std::string> open_files_containing(const std::string& marker);

/// The entries Apple's shader cache writes in a program's folder, as the script names them to the binary
/// (PALLADION_GRAPH_COST_APPLE_PARTS, space-separated): each an exact name `com.apple.` followed by lowercase letters.
/// Empty, with the reason, when the variable is unset or any name is not of that form.
std::vector<std::string> apple_parts(const char* env, std::string* error);

/// Apple's cache files among `files` (physical paths a process holds open): those under the physical cache directory
/// `dir` with one of `parts` as a path component. Inside when under <dir>/<id>/<part>/, counted per part in `parts`'
/// order (distinct files, not descriptors); every other such file (the shared root's same entries, another
/// identifier's) is outside, the first named relative to `dir`. Files not under `dir`, or with no part as a component,
/// are not counted.
struct AppleOpen {
  std::vector<std::size_t> inside;  // per part
  std::vector<std::string> inside_files;  // relative to dir ("<cache dir>/..."), sorted
  std::size_t outside = 0;  // distinct files
  std::string first_outside;
};
AppleOpen apple_open(const std::string& dir, const std::string& id, const std::vector<std::string>& parts,
                     const std::vector<std::string>& files);

/// The declarations' pipelines created by a pool of `threads` threads, each taking the next declaration in turn,
/// through the device's public calls (graph-cost's threaded arm, and graph-check's validated meeting of it). The
/// counts are read after every thread has joined. `made` is in the declarations' order, null where refused.
struct Pool {
  std::vector<std::shared_ptr<gpu::Pipeline>> made;
  std::size_t refused = 0, distinct = 0;
  double ms = 0;  // the pool's wall time, from the first thread's start to the last join
};
Pool create_on_pool(gpu::Device& d, const std::vector<PipelineDecl>& decls, std::uint32_t threads);

/// What a warmed set's pipelines did when the job's runs and the coverage runs (arms.h) ran through them.
struct Dispatched {
  std::size_t held = 0;      // pipelines the set holds
  std::size_t distinct = 0;  // of them, distinct pipeline objects
  std::size_t by_job = 0;    // dispatched by the acceptance runs
  std::size_t by_all = 0;    // dispatched by the acceptance runs and the coverage runs together
  std::vector<std::string> undispatched;  // the labels of those no run dispatched
  std::uint64_t digest = 0;  // FNV-1a over every run's name and captured bytes, in order (equal across salts)
  /// Each run on its own, in the order run (the acceptance runs, then the coverage runs): its name, the FNV-1a of its
  /// name and captured bytes from a fresh seed, and the kinds its works took (sorted; a fused form as "fused:<form>",
  /// which the job's filter leaves whole), so two executors' lines compare run by run. `hardware`: a kind of the
  /// target's own pack (fused_hw8, fused_hw16) ran.
  struct RunDigest {
    std::string name;
    bool coverage = false;
    std::uint64_t digest = 0;
    std::vector<std::string> kinds;
    bool hardware = false;
  };
  std::vector<RunDigest> runs;
  /// The first run's wall time (take.h, ColdSample): a creation left undone would land here. None where the first run
  /// failed or waited for room; no later, warmed run stands in for it.
  ColdSample first;
  std::string error;         // the first run that failed, and why
};
Dispatched dispatch_every(const Exec& ex);

}  // namespace palladion::graph::check
