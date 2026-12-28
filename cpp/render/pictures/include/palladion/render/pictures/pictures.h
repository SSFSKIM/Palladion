// A package's pictures on the GPU: an ImageData as a texture with its smaller copies, each half the last, kept in the
// loop's one store (residency.h). One rule for them, whoever samples them.
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "palladion/gpu/gpu.h"
#include "palladion/ir/hash.h"
#include "palladion/ir/resource_fn.h"
#include "palladion/render/loop/residency.h"

namespace palladion::render::pictures {

/// What a picture's numbers are, which decides what the mean of some of them is, and how a kernel reads one.
enum class Kind : std::uint8_t {
  Color,    // sRGB-encoded, with straight alpha: read as linear light. A mean is of the light, each texel counted by its alpha
  Laid,     // the same image, each texel's light times its alpha, then encoded: what is read between two texels is what they show together. A mean is number by number, of the light
  Numbers,  // as stored, 0 to 1: a mean number by number
  Cut,      // of a surface with holes where the alpha is under a threshold, two channels: the alpha, and the share of a texel's area that is no hole
  Light,    // ImageData.halves, 3 channels: linear light, read as it is. A mean is of the light
  Normals,  // 2 rgb - 1 are unit vectors, which the texture's own texels are made to be; its copies are the means, as short as the vectors differ
};

/// The texture an ImageData of this size is: all its copies down to one texel.
/// `cut`, of a Cut: the least alpha that is not a hole, 1 to 255.
gpu::TextureDesc texture(Kind kind, std::uint32_t width, std::uint32_t height);

/// The bytes of that texture, as gpu::Device::stage has them: `pixels` as they are (of a Light its halves, to which an alpha of 1 is put), then each copy, floor(half) of the last
/// on each side and never under 1. A texel of a copy is the mean of the area it covers, a texel that lies across its edge
/// counted by its share. Where a colour's weights are all 0 it is the plain mean of the colours, so that what is wholly
/// transparent keeps the colour beside it.
void write(Kind kind, std::uint32_t width, std::uint32_t height, std::span<const std::uint8_t> pixels, std::span<std::byte> to, std::uint8_t cut = 0);

/// By a resource's hash its bytes, which stay as long as the function does; empty for none.
using ResourceFn = ir::ResourceFn;

/// The store's request for these pictures. Measuring one that is no ImageData, or larger than a device's textures, throws
/// with its name.
loop::ResidentRequest request(Kind kind, std::vector<ir::Hash> pictures, ResourceFn resources, std::uint8_t cut = 0);
std::string layout_name(Kind, std::uint8_t cut = 0);  // a request's ResidentRequest::layout

/// A spot of a sky's picture (Light.picture, its `caps`) that a lamp stands for: a unit way in the picture's own space, half an
/// angle in radians, and the luminance to which what is brighter there is scaled down.
struct Cap {
  std::array<float, 3> way;
  float half_angle, level;
};
/// A sky's picture as what is polished mirrors it: its light with the caps filled, and smaller sizes of it, each blurred alike
/// in every direction by .6 of a texel at its horizon, so that one read is what a lobe of some width finds. As wide as the
/// largest power of two that the picture has, 4096 at most. Every level is laid out as the picture is.
loop::ResidentRequest sky(ir::Hash picture, std::vector<Cap> caps, ResourceFn resources);
std::string sky_layout(const std::vector<Cap>& caps);
gpu::TextureDesc sky_texture(std::uint32_t width);  // the picture's
void write_sky(std::uint32_t width, std::uint32_t height, std::span<const std::uint8_t> halves, std::span<const Cap> caps, std::span<std::byte> to);
/// A size so many texels wide blurs by a radian as it is read, its own blur and the one between the texels' middles; a
/// narrower one by as much more (shaders/view3d/around_light.slang).
inline constexpr float kSkyWidths = 4.7f;

}  // namespace palladion::render::pictures
