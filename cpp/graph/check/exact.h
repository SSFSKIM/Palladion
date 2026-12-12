// What graph-check computes on the CPU with every binary32 operation rounded on its own: exact.cpp is built with
// contraction off (the target's -ffp-contract=off and the STDC pragma), so no multiply and add there fuse. The forms'
// rounding as the kernels compute it, and the fusion chains: the expected words the arms print beside a difference, the
// fusion control's proof (that it differs by construction) and the pin's evidence probe's two words.
#pragma once
#include <array>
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
/// roundUnorm8: the 8-bit code (clamp, scale by 255, add a half, floor; each step rounded on its own), then the code's
/// value k / 255 correctly rounded, from integers as unorm8Value builds it.
float round_unorm8(float x);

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

// ---- The fusion control and the pin's evidence ---------------------------------------------------------------------

/// The fusion control's parameters for a link of `kind`: its multiply's operand (mad and over: p0; lerp: p1) moved by
/// one unit in the last place of binary32, through its bits. The control applies it to the chain's last link, whose
/// product is stored as binary32 and so keeps the difference (an elided binary16 or 8-bit product would round it away
/// on almost every input): exact.cpp's proof, run in the CPU test, shows it differs on every chain and seed.
std::array<float, 8> ulp_moved(const std::string& kind, std::array<float, 8> p);

/// The words over a chain's whole picture (width x height x 4) in which the control's chain differs from the chain.
std::uint64_t control_differs(const Chain& ch, std::uint32_t seed, std::uint32_t width, std::uint32_t height);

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
