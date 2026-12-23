// The looks of a video: names an author or a command gives, each a view transform of the frame
// pipeline's table (palladion/render/frame/view_transform.h). A look changes scene-referred light
// alone; display-referred ink is the same bytes under every one. The preset's
// settings.view_transform carries the transform's name, and with it the look is in every key.
#pragma once
#include <array>
#include <string_view>

namespace palladion::ir {

struct Look {
  std::string_view name, view_transform;
};

inline constexpr std::array kLooks = {
    Look{"film", "AgX film"},              // AgX with more contrast and saturation around the same middle grey
    Look{"vivid", "Khronos PBR Neutral"},  // a surface in white light keeps the colour it was given
    Look{"soft", "AgX"},                   // AgX alone: low contrast, highlights that fade to white
};
inline constexpr std::string_view kDefaultLook = "film";

// The view transform of the look of that name; empty where there is none.
constexpr std::string_view look_view_transform(std::string_view name) {
  for (const Look& l : kLooks)
    if (l.name == name) return l.view_transform;
  return {};
}

// "film, vivid, soft", for a message that refuses another name.
constexpr std::string_view kLookNames = "film, vivid, soft";

}  // namespace palladion::ir
