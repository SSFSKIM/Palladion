// The evidence records (C12 N3; C12's writer's rulings on the fusion control, part (c), and on the binary16 fault of
// runs A and B): what each device does with the arithmetic and the conversions the forms do not leave to it. A record
// never fails a run; each line reads on its own (executor, device class, what was probed, what was found, the words).
//
//   build time   the compiled modules read on the CPU (pld_graph_pin_test, a ctest): every pinned module of the
//                required set carries NoContraction on each binary32 add, subtract and multiply in its SPIR-V and no
//                fused multiply-add in Metal's intermediate code; no kernel that produces a product in a graph calls
//                fma; the unpinned build of the same source lacks the marks (the reading's own control).
//   per device   (graph-check's PinEvidenceRecorded, written to pin-evidence.txt in the executor's artifact directory,
//                beside N2's manifest)
//                - contraction and fma (probe.slang, pinned and unpinned, on four triples whose fused and twice-rounded
//                  words differ: exact.h): whether the pinned a*b+c is the twice-rounded word, whether the unmarked
//                  a*b+c was contracted, whether an explicit fma (undecorated: NoContraction never covers it)
//                  rounded once;
//                - stores (store_probe.slang): the direction of a compute kernel's image store and of a fragment store
//                  (a render pass's colour attachment) to RGBA16Float and to RGBA8Unorm, and whether the device keeps
//                  the binary16 cast pair (the round trip roundHalf was before runs A and B) or drops it.
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "exact.h"
#include "palladion/gpu/gpu.h"

namespace palladion::graph::check {

// ---- Reading a module's SPIR-V ---------------------------------------------------------------------------------------

struct SpirvReading {
  std::uint32_t arithmetic = 0;  // results of OpFAdd, OpFSub, OpFMul, OpVectorTimesScalar
  std::uint32_t marked = 0;      // of those, decorated NoContraction
  std::uint32_t fma = 0;         // GLSL.std.450 Fma instructions
  bool valid = false;            // a SPIR-V header was found
};
SpirvReading read_spirv(std::span<const std::uint8_t> words);

/// How a record names the explicit fma it measured: "metal fma" on Metal, "fma (undecorated)" on SPIR-V (N2's tool
/// never decorates it: NoContraction covers only the core arithmetic instructions).
std::string fma_form(bool metal);

// ---- Classifying the probe's words ---------------------------------------------------------------------------------

enum class Rounding : std::uint8_t {
  Once,     // every word is its triple's fused word
  Twice,    // every word is its triple's twice-rounded word
  Mixed,    // each word is one of the two, not all the same one
  Neither,  // a word is neither (the first is named)
};
struct Reading {
  Rounding rounding = Rounding::Neither;
  std::string first;  // for Neither: the first such triple, its word and the two expected
};
/// The words of one probe column (a*b+c, or fma) against the triples' two words.
Reading classify(std::span<const ProbeTriple> triples, std::span<const std::uint32_t> words);
const char* rounding_name(Rounding r);

/// Words as 8-digit hex, space-separated.
std::string hex_words(std::span<const std::uint32_t> words);

/// Who a record line is about: "graph-check <what>, <executor> (<device class>): ".
std::string record_head(const std::string& what, const std::string& executor, const std::string& device_class);

/// The contraction and fma lines, from the words of the pinned and the unpinned probe (8 words each: per triple, a*b+c
/// then fma).
std::string pin_evidence(const std::string& executor, const std::string& device_class, bool metal,
                         std::span<const std::uint32_t> pinned, std::span<const std::uint32_t> free);

// ---- The store probes ----------------------------------------------------------------------------------------------

/// The values the store probe stores: binary16 near 1 (ties at 1 + 2^-11, whose lower neighbour is even, and at
/// 1 + 3 * 2^-11, whose upper neighbour is even; a quarter and three quarters of the way, at 1 + 2^-12 and
/// 1 + 3 * 2^-12), then their negatives; 8-bit around codes 100 and 101 (a quarter and three quarters of the way, and
/// the binary32 values just below and just above the half-way point, which no binary32 value is exactly).
struct StoreValues {
  std::array<float, 8> half, unorm;
};
const StoreValues& store_values();

/// The direction a binary16 store took, from the 8 values loaded back: "nearest even", "nearest, ties away", "toward
/// zero", "away from zero", "toward -inf", "toward +inf", or "none of these"; with the words in and out.
std::string half_direction(std::span<const std::uint32_t> loaded);
/// The same for an 8-bit store, by the codes loaded back: "nearest", "toward zero (down)", "away from zero (up)", or
/// "none of these"; ties are not probed (no binary32 value is one).
std::string unorm_direction(std::span<const std::uint32_t> loaded);
/// Whether the cast pair kept its rounding: "kept (the forms' roundHalf on every value)", "dropped (its input
/// unrounded)", or "neither"; from its 8 words and roundHalf's 8 on the same inputs.
std::string pair_finding(std::span<const std::uint32_t> pair, std::span<const std::uint32_t> integer);

/// The store lines: the binary16 and 8-bit compute stores, the same through a fragment store, and the cast pair.
/// `loaded` is csLoadProbe's 16 words after the compute store, `pair` csStoreProbe's 16, `fragment` csLoadProbe's 16
/// after the fragment store (each empty when its probe did not run: its lines say "no words").
std::string store_evidence(const std::string& executor, const std::string& device_class, bool metal,
                           std::span<const std::uint32_t> loaded, std::span<const std::uint32_t> pair,
                           std::span<const std::uint32_t> fragment);

// ---- Running the probes ---------------------------------------------------------------------------------------------

/// Runs csProbe of `module` once on `d` over the triples and gives its 8 words; empty, with `error`, when it could not.
/// Its pipeline, frame and recording are let go after the wait on its submission (`settle` in its place on the trace
/// device, where the test completes the work).
std::vector<std::uint32_t> run_probe(gpu::Device& d, const std::shared_ptr<const gpu::ShaderModule>& module,
                                     const std::function<void()>& settle, std::string* error);
/// Runs store_probe.slang's two kernels once and gives csLoadProbe's 16 words then csStoreProbe's 16 (32 in all);
/// empty, with `error`, when it could not. Let go as run_probe is.
std::vector<std::uint32_t> run_store_probe(gpu::Device& d, const std::shared_ptr<const gpu::ShaderModule>& module,
                                           const std::function<void()>& settle, std::string* error);
/// Runs store_probe.slang's fragment store (vsFragProbe and fsFragProbe drawing one triangle over the two 2 x 1 colour
/// attachments) and csLoadProbe after it, and gives the 16 words loaded; empty, with `error`, when it could not. Let
/// go as run_probe is.
std::vector<std::uint32_t> run_fragment_probe(gpu::Device& d, const std::shared_ptr<const gpu::ShaderModule>& module,
                                              const std::function<void()>& settle, std::string* error);


// ---- The 8-bit encode against the model (graph-check's Unorm8EncodeEqualsTheModel, required) --------------------------

/// Runs unorm8_check.slang's csUnorm8 over `inputs` (whole float4s) and gives two words per input: the device's
/// unorm8Code and the bits of its roundUnorm8, as the shipped kernels call them; empty, with `error`, when it could not.
/// Let go as run_probe is.
std::vector<std::uint32_t> run_unorm8_probe(gpu::Device& d, const std::shared_ptr<const gpu::ShaderModule>& module,
                                            std::span<const float> inputs, const std::function<void()>& settle,
                                            std::string* error);
/// Empty when every input's two words equal the model's (exact.h's unorm8_code and round_unorm8); else how many inputs
/// differ, and the first with both sides' words.
std::string unorm8_mismatches(std::span<const float> inputs, std::span<const std::uint32_t> words);

}  // namespace palladion::graph::check
