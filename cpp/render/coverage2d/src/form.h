// The form paint's halves (form.cpp).
#pragma once
#include <functional>
#include "palladion/render/coverage2d/paint.h"
#include "palladion/render/coverage2d/soft.h"

namespace palladion::render::coverage2d {

// A draw painted by a form. One that no pixel of the frame sees reads none of its pictures.
Paint paint_form(const scene::Draw2& draw, const scene::Affine2d& px, int width, int height, const CpuResources& resources,
                 SoftStore& store, Placed& to, const PlacedNet* net, const std::function<Paint(scene::Draw2)>& lay);  // `lay`: what lies under its lights
C4 form_at(const PlacedForm& form, std::span<const PlacedPicture> pictures, uint32_t what, const std::array<float, 4>& times, const PixelPlace& place,
            const C4* under = nullptr);  // the colour of PlacedForm::under there

// One or two channels of a picture of numbers, which fills (0, 0) to (`width`, `height`) with its first row along y = `height`, placed
// (PICTURE_FROM, PICTURE_TURN and PICTURE_SIZE); `to_px` takes that space to pixels. Nullopt: too flat or too far away to be read.
std::optional<PlacedPicture> place_numbers(const ir::Hash& picture, uint8_t channel, uint8_t second, double width, double height,
                                           const scene::Affine2d& to_px, const CpuResources& resources);

}  // namespace palladion::render::coverage2d
