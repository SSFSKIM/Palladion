// A finish (finish.h) of a pixel's own light, which spreads none and has no grain, inside a kernel that goes on to do something
// else with each pixel: a fused form one of whose links is engine.finish. The kernel includes shaders/loop/finish_picture.slang and
// finishes the composite's own pixels; the form's callbacks take from here what that file reads.
#pragma once
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "palladion/graph/exec.h"

namespace palladion::render::loop::finish_step {

/// Whether a finish is one of these.
bool own_light(const graph::Node& finish);
/// The uses of what is fixed to the frame, the finish being link `link` of the form: none, its pixels, or its pixels and its tiles.
std::vector<graph::UseTemplate> fixed_uses(const graph::NodeShape& finish, std::uint32_t link, std::uint32_t stages);
/// finish_picture.slang's Finish for such a pass, in `to`, row_bytes of a slot of the form: without the picture and without what is
/// fixed, and with the rows of the conversion to a video's planes. What finishedLight does last, in the output's codes, it leaves to the
/// kernel: to set neighbours apart by so much (ditherAt), and to lay on what is fixed.
std::uint64_t row_bytes();
void put_row(const graph::Node& finish, std::uint32_t width, std::uint32_t height, std::span<std::byte> to);
float dither_of(const graph::Node& finish);

}  // namespace palladion::render::loop::finish_step
