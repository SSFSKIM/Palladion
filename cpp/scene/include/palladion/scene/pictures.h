// Blurred pictures (description.h SoftPicture) in their normal form: contents that show the same are one picture.
#pragma once
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "palladion/scene/description.h"

namespace palladion::scene {

/// A PictureContent with its hash.
std::shared_ptr<const PictureContent> make_picture_content(std::vector<Draw2> draws, std::vector<DrawGroup> groups = {},
                                                           std::vector<eval::IncompleteDraw> loose = {}, bool direct = false,
                                                           std::vector<std::uint32_t> by = {});

/// A blurred picture, and the colour it is painted in where it is its alpha alone: every colour of its content, if that
/// has one only (then the picture times that colour is the same as the blurred content, at a quarter of the bytes, and a
/// change of colour makes no new picture).
struct SoftPaint {
  std::shared_ptr<const SoftPicture> picture;
  std::optional<Vec3> colour;
};
/// `content` blurred by `sigma` in `light`. `tinted`: only its alpha will be read. `inverse`: only what that is
/// short of 1 will be, and then what the content paints counts as opaque. `growth`: how `sigma` grows over it.
SoftPaint make_soft_picture(std::shared_ptr<const PictureContent> content, std::array<double, 2> sigma,
                            schema::Interpolation light, bool tinted, bool inverse = false, bool colours = false, const ir::Growth& growth = {});

/// Another blur of the same content, sharing the drawing and the work of taking its alpha or its colours.
std::shared_ptr<const SoftPicture> with_blur(SoftPicture picture, std::array<double, 2> sigma, schema::Interpolation light, const ir::Growth& growth = {});

/// Paints `d` with it: in `tint` where there is one (its alpha counts), else in the picture's own colours, times
/// `alpha`. `inverse` needs a tint. `place` takes the content's space to d's geometry. `kept`: PictureUse's.
void paint_with(Draw2& d, const SoftPaint& paint, const Affine2d& place, const std::optional<Vec4>& tint, float alpha = 1,
                bool inverse = false, float kept = 0);

/// `d`, the whole of a picture without a blur laid Atop, as the draws that the picture is of, put after `out` in d's place and
/// paint; false, and none, where they would not show the same. As a picture the content's cover counts once in its alpha and
/// once more in what it lies on, so that at the edge of a thing that it is a picture of it falls short: a white-hot line got a
/// dark seam. A draw is laid on what it covers of a pixel. They are the picture where each lies apart from the others, or
/// where nothing fades it. `resource`: a PathData's bytes. `apart`: what is known of the content so far, that first.
bool as_draws(const Draw2& d, const std::function<std::span<const std::uint8_t>(const Hash&)>& resource, std::optional<bool>& apart,
              std::vector<Draw2>& out);

/// Whether a kept picture can be read where `to_frame` lays it: a map that slides, mirrors, scales, turns by a right angle,
/// or turns by any and scales evenly. A draw of any other is drawn on the frame's own pixels.
bool reads_kept(const Affine2d& to_frame);

/// Whether a colour of what is drawn may pass white where no sum stops there, as in a layer in the world: a draw, or a group,
/// that is added to what lies below it, or a brightness above 1, those of the blurred pictures that it shows included. Told from
/// how it is drawn and not from where, so it may say yes of a picture whose colours all stay below.
bool may_pass_white(const OverlayStep& step);
bool may_pass_white(const PictureContent& content);

}  // namespace palladion::scene
