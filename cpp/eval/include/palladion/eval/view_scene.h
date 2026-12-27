// The scene that a view sees (package.fbs View): the package's own, changed only as an author could have written it. So all
// that is behind it, evaluation, what holds still, keys and the renderers, takes it as an ordinary scene, and that scene's
// frame is what the view shows, by definition.
//
// What changes: which camera sees it and through which frame, the frame's size, and what isn't seen, which is hidden. The
// scene's effects and its finish are left out. Every node keeps its index and every read its value.
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <vector>

#include "palladion/ir/container.h"
#include "palladion/ir/diagnostics.h"
#include "palladion/ir/schema.h"

namespace palladion::eval {

/// Whether node `node` is a Footage that shows a view, and that view.
const schema::View* view_of(const schema::Composition& comp, std::uint32_t node);
/// The scene that a view of another shows (package.fbs View.shot): its package, which lies in this one's bytes. Nothing for any other
/// view, and with VIEW_INVALID where it is no built package or its frame is not what the view says.
std::optional<ir::Container> shot_of(const ir::Container& package, const schema::View& view, ir::Diagnostics& diagnostics);
/// The same of a resource's bytes; `known`: their hash stands for them, so only their structure is read.
std::optional<ir::Container> shot_in(std::span<const std::uint8_t> resource, bool known, const schema::View& view, ir::Diagnostics& diagnostics);
/// Calls `f` with each package that lies in this one as a shot, and those that lie in them, however often they are shown.
void each_shot(const ir::Container& package, const std::function<void(const ir::Container&)>& f);
/// A view's frame, in units.
std::array<double, 2> view_size(const schema::Composition& comp, const schema::View& view);

/// The views of a package: each names what is there, and asks for what is drawn (VIEW_INVALID, VIEW_UNSUPPORTED).
bool check_views(const schema::ScenePackage& package, ir::Diagnostics& diagnostics);

/// The canonical IR of the scene that the view of Footage `node` sees, over the package's own resources. `package`: one that
/// passes check_views. Nothing, with VIEW_UNSUPPORTED, for one that hides what it cannot.
std::optional<std::vector<std::uint8_t>> view_scene(const schema::ScenePackage& package, std::uint32_t node, ir::Diagnostics& diagnostics);

/// The package as the view of Footage `node`, which gives trackers other values (View.given), has it: the trackers have those, the
/// engine's bakes are theirs, and the view gives nothing any more. So what that view sees is a view of this one, and so are the
/// views that it sees in turn. `package`: one that passes check_views.
std::vector<std::uint8_t> given_scene(const schema::ScenePackage& package, std::uint32_t node);

/// The Footage nodes whose views the package's own scene may show, or the one that view `of` sees: never that view, itself or
/// through others.
std::vector<std::uint32_t> views_shown(const schema::Composition& comp, std::optional<std::uint32_t> of);
/// Of the views that give no tracker a value, those that GivenBakes hold sent light for: what surfaces send on is found from where
/// a camera sees them, so of each Space, and of each camera that is not the scene's, the first.
std::vector<std::uint32_t> views_lit_apart(const schema::Composition& comp);
/// The scene of a view with all that is there, whatever the view leaves out: what is measured for it holds for others.
std::optional<std::vector<std::uint8_t>> whole_view_scene(const schema::ScenePackage& package, std::uint32_t node, ir::Diagnostics& diagnostics);

/// The Footage nodes whose views may hold light above white: 3D light, layers in the world, or flat drawings that shine under
/// the scene's finish. `package`: one that passes check_views. For a video that goes brighter than its white (PQ), since a
/// view is a picture that ends there. Of a view of another scene that one is asked (past_white).
std::vector<std::uint32_t> views_past_white(const schema::ScenePackage& package);
/// Whether a scene's own picture may hold such light.
bool past_white(const schema::ScenePackage& package);

}  // namespace palladion::eval
