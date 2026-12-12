// What graph-check computes on the CPU with every binary32 operation rounded on its own: exact.cpp is built with
// contraction off (the target's -ffp-contract=off and the STDC pragma), so no multiply and add there fuse. The forms'
// rounding as the kernels compute it, the fusion chains and the package kernels: the expected words the arms check and
// print beside a difference, the fusion control's inputs and its proof (that it differs by construction), and the pin's
// evidence probe's two words.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "kinds.h"

namespace palladion::graph::check {

// ---- The forms' rounding (shaders/graph/palladion/graph/forms.slang) on the CPU ------------------------------------

/// roundHalf: the same integer steps on the float's bits as forms.slang's (clamp to 65504, round to nearest even at
/// binary16's precision, subnormal halves and signed zero kept), so the CPU and every device give the same bits.
float round_half(float x);
/// roundUnorm8: the 8-bit code (unorm8_code), then the code's value (unorm8_value).
float round_unorm8(float x);
/// unorm8Code exactly as the kernels compute it: clamp to [0, 1], c * 255 rounded to binary32, + 0.5 rounded to
/// binary32, floor. It is not round-half-up of the real c * 255 everywhere: check_test's Unorm8EncodeAtEveryHalfCodePoint
/// names the binary32 values where the two differ and the codes they give.
std::uint32_t unorm8_code(float x);
/// unorm8Value: k / 255 correctly rounded to binary32, from integers.
float unorm8_value(std::uint32_t k);
/// The code over the reals, round half up: floor(c * 255 + 1/2) for the clamped c, computed in binary64, where the
/// product (24 by 8 significant bits) and the sum (both below 2^9, the product's last bit at or above 2^-41) are exact.
std::uint32_t unorm8_code_exact(float x);
/// unorm8Code's expression with one rounding, floor(fma(c, 255, 0.5)): what a compiler that contracted it would give.
std::uint32_t unorm8_code_fused(float x);
/// The binary32 neighbours of every half-code point (k + 1/2) / 255, k = 0 to 254: per k, the two values below it and
/// the two at or above it, in increasing order (1020 values). Only k = 127's point, 1/2, is a binary32 value (a tie,
/// which round half up sends to 128); it is the first of its two.
std::vector<float> unorm8_boundary_inputs();

/// How a binary16 product is rounded where the chains are evaluated: by the forms' function (what every kernel does
/// now), or as runs A and B (34e3c543b, both Vulkan executors) were found to: toward zero (the store's conversion, with
/// the kernel's cast round trip dropped) or not at all (the fused kernel, the round trip dropped). The store rounds
/// toward zero on Metal too (graph-check's store evidence); only the dropped round trip is Vulkan's. Kept as the test
/// asset that explains that failure (check_test's Binary16CastDroppedOnVulkan).
enum class Half : std::uint8_t { Forms, TowardZero, None };
/// binary16 rounded toward zero, clamped as roundHalf is.
float round_half_toward_zero(float x);

// ---- The fusion chains on the CPU ----------------------------------------------------------------------------------

/// The RGBA32F texel a chain's last link stores at (x, y), from g.source's texel of `seed`: each link's operation (mad
/// a*p0+p1, over p1+(1-a)*p0, lerp a+(p0-a)*p1, in testops.slang's order) and then its form's rounding (h16 roundHalf,
/// u8 roundUnorm8, f32 none), per component. `params` holds each link's 8 floats, as the graph gives them.
std::array<float, 4> chain_texel(const Chain& ch, std::span<const std::array<float, 8>> params, std::uint32_t x,
                                 std::uint32_t y, std::uint32_t seed, Half half = Half::Forms);
/// The chain's links' parameters as the fusion arm gives them for `seed`.
std::vector<std::array<float, 8>> chain_params(const Chain& ch, std::uint32_t seed);

/// The insertion arm's frame effect at (x, y): Tint (colour * gain + bias, each operation rounded on its own) over
/// g.source's texel of seed 3, then its binary16 form.
std::array<float, 4> effect_texel(std::uint32_t x, std::uint32_t y, Half half = Half::Forms);
/// The insertion arm's stochastic frame effect at (x, y): Grain (colour + (n - 0.5) * amount, n four 24-bit fractions
/// of a hash of the pixel and the node's seed) over g.source's texel of seed 3, then its 8-bit form.
std::array<float, 4> grain_texel(std::uint32_t x, std::uint32_t y, std::uint32_t seed, const std::array<float, 4>& amount);
/// The insertion arm's data texel into a binary16 product (pkgtypes.slang's FieldTexel) at (x, y), with the wrapper's
/// rounding: roundHalf of each 24-bit fraction.
std::array<float, 4> field_texel_h16(std::uint32_t x, std::uint32_t y, std::uint32_t salt, std::uint32_t seed);

// ---- The fusion control ---------------------------------------------------------------------------------------------

/// A link's parameters with its multiply's operand (mad and over: p0; lerp: p1) moved by one unit in the last place of
/// binary32, through its bits, so no arithmetic enters.
std::array<float, 8> ulp_moved(const std::string& kind, std::array<float, 8> p);

/// The control's link: link 0, which in every chain writes the chain's first elided product, in binary16 or 8-bit
/// (check_test asserts it), so the one-ulp difference has to pass that form's rounding and every later link to reach
/// the stored word.
inline constexpr std::size_t kControlLink = 0;
/// The control's parameters for `seed`: chain_params with link 0's operand moved (ulp_moved).
std::vector<std::array<float, 8>> control_params(const Chain& ch, std::uint32_t seed);

/// The control's inputs (g.points' texels for a chain and seed): kControlInputs texels, each component chosen on the
/// CPU to straddle a rounding boundary of link 0's form, so that link 0's stored word and the chain's last word both
/// differ between the chain and the control (a component where no such input was found holds a plain fraction).
/// Texel (x, y) of a picture `width` wide is entry (y * width + x) % kControlInputs.
inline constexpr std::uint32_t kControlInputs = 256;
std::vector<std::array<float, 4>> control_inputs(const Chain& ch, std::uint32_t seed);

/// The CPU's proof that the control differs by construction, over a width x height picture of its inputs with every
/// binary32 operation rounded on its own: the words in which link 0's stored product (its binary16 or 8-bit word)
/// differs between the chain and the control, and the words of the last product that differ.
struct ControlProof {
  std::uint64_t intermediate = 0, last = 0, words = 0;
};
ControlProof control_proof(const Chain& ch, std::uint32_t seed, std::uint32_t width, std::uint32_t height);
/// The chain's last product over the control's inputs, per texel of a width x height picture in row order: with
/// `control`, under the control's parameters.
std::vector<std::array<float, 4>> control_picture(const Chain& ch, std::uint32_t seed, std::uint32_t width,
                                                  std::uint32_t height, bool control);

// ---- The pin's evidence: the probe's triples ------------------------------------------------------------------------

/// A triple on which the exactly rounded fused result and the twice-rounded one differ in binary32, with both words:
/// `once` is std::fma's, `twice` the product rounded and then the sum rounded.
struct ProbeTriple {
  float a, b, c;
  std::uint32_t once, twice;
};
/// The probe's four triples (shaders/graph/probe.slang reads them, one per component of its pushed a, b and c).
const std::array<ProbeTriple, 4>& probe_triples();

}  // namespace palladion::graph::check
