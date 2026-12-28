// The looks of a video: names an author or a command gives, each a view transform of the frame
// pipeline's table (palladion/render/frame/view_transform.h). A look changes scene-referred light
// alone; display-referred ink is the same bytes under every one. A package states its look
// (Composition.look), which a frame carries (snapshot.fbs ViewSection.look); a preset's
// settings.view_transform, empty unless somebody asks for another look, goes over it.
#pragma once
#include <array>
#include <string_view>

#include "palladion/ir/schema.h"

namespace palladion::ir {

struct Look {
  schema::Look id;
  std::string_view name, view_transform;
};

inline constexpr std::array kLooks = {
    Look{schema::Look::Film, "film", "film 2"},                // AgX with more contrast and saturation around the same middle grey, whose strong colours keep theirs in the lights
    Look{schema::Look::Vivid, "vivid", "Khronos PBR Neutral"},  // a surface in white light keeps the colour it was given
    Look{schema::Look::Soft, "soft", "AgX"},                   // AgX alone: low contrast, highlights that fade to white
};

// The view transform of the look of that name; empty where there is none.
constexpr std::string_view look_view_transform(std::string_view name) {
  for (const Look& l : kLooks)
    if (l.name == name) return l.view_transform;
  return {};
}

// The transform a frame is shown by: what the preset asks for, else its own look's; empty for no look.
constexpr std::string_view shown_by(std::string_view asked, schema::Look look) {
  if (!asked.empty()) return asked;
  for (const Look& l : kLooks)
    if (l.id == look) return l.view_transform;
  return {};
}

// Whether a video in PQ can show light by that transform: the looks alone have a form for a display that is brighter than white.
constexpr bool shows_on_pq(std::string_view view_transform) {
  for (const Look& l : kLooks)
    if (l.view_transform == view_transform) return true;
  return false;
}
// That form's name in the frame pipeline's table is the transform's with this after it.
constexpr std::string_view kOnPq = " on PQ";

// Where the edges of what moves in 3D are developed place by place, as a command names it (preset.fbs).
struct MovingPlacesName {
  schema::MovingPlaces id;
  std::string_view name;
};
inline constexpr std::array kMovingPlaces = {
    MovingPlacesName{schema::MovingPlaces::resting, "resting"},
    MovingPlacesName{schema::MovingPlaces::full, "full"},
    MovingPlacesName{schema::MovingPlaces::none, "none"},
};
constexpr std::string_view kMovingPlacesNames = "resting, full, none";
constexpr const MovingPlacesName* moving_places_of(std::string_view name) {
  for (const MovingPlacesName& m : kMovingPlaces)
    if (m.name == name) return &m;
  return nullptr;
}

// How the edges of solids are drawn where a frame is sharp, as a command names it: by the four samples of a pixel; by how much of the pixel each
// surface has, where a viewer can see the edge; or so at every edge.
enum class Edges : std::uint8_t { samples, areas, every };
struct EdgesName {
  Edges id;
  std::string_view name;
};
inline constexpr std::array kEdges = {EdgesName{Edges::samples, "samples"}, EdgesName{Edges::areas, "areas"}, EdgesName{Edges::every, "every"}};
constexpr std::string_view kEdgesNames = "samples, areas, every";
constexpr const EdgesName* edges_of(std::string_view name) {
  for (const EdgesName& e : kEdges)
    if (e.name == name) return &e;
  return nullptr;
}

// How many views of the scene motion blur in 3D is drawn from, as a command names it, the default first (render/view3d/shutter.h): two for all
// frames; or one for each that has such a view, and two for the others.
enum class BlurViews : std::uint8_t { two, one };
struct BlurViewsName {
  BlurViews id;
  std::string_view name;
};
inline constexpr std::array kBlurViews = {BlurViewsName{BlurViews::two, "two"}, BlurViewsName{BlurViews::one, "one"}};
constexpr std::string_view kBlurViewsNames = "two, one";
constexpr const BlurViewsName* blur_views_of(std::string_view name) {
  for (const BlurViewsName& v : kBlurViews)
    if (v.name == name) return &v;
  return nullptr;
}

// "film, vivid, soft", for a message that refuses another name.
constexpr std::string_view kLookNames = "film, vivid, soft";

}  // namespace palladion::ir
