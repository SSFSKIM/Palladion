#pragma once
// Between the extra Screen packet and the area solver. A sum of
// oriented triangles (0,a,b) represents transmission up to one
// positive factor across the pixel. Edges include the square boundary.
// All positions are pixel-local and CCW means positive signed area.
namespace room::boundary {
using P=motion_detail::P;
struct Edge { P a,b; double weight; };
using Edges=std::vector<Edge>;
struct Piece { int face; motion_detail::Ring polygon; };
using Pieces=std::vector<Piece>;
// Unnormalized transmission and first moments, including sky (-1).
struct Mass { double z; ink::Moments weighted; };
} // namespace room::boundary
