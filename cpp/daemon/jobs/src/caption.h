#pragma once
// The strip under a captioned cell of a contact sheet: "#12 f1432 0:47.7", or a label, in a small bitmap face of the
// digits, A to Z, a to z and "#:._->".

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace palladion::daemon::jobs {

/// The strip's height in pixels, whatever the cell's size.
std::uint32_t caption_height();
/// The text of a cell's caption.
std::string caption_text(std::uint32_t cell, std::int64_t frame, double seconds);
/// Draws `text` at the left of the strip whose top left pixel is (x0, y0) and which is `width`
/// wide, light on what is there, into an RGB picture `sheet_w` wide. What does not fit is cut
/// after its last whole letter; a character (of UTF-8) that the face lacks is a blank.
void draw_caption(std::string_view text, std::span<std::uint8_t> sheet, std::uint32_t sheet_w, std::uint32_t x0,
                  std::uint32_t y0, std::uint32_t width);

}  // namespace palladion::daemon::jobs
