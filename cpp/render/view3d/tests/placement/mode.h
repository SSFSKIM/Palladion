#pragma once
namespace palladion::render::view3d {
enum class Placement { Centre, Lane, Raw, Post };
// The trial builds, submits and drains one graph before selecting the next.
inline Placement placement = Placement::Centre;
}
