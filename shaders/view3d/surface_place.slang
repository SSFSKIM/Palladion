// Who answers for a place on a surface that is known by two numbers, u and v, and what is done with the answer: a hit on one
// of the surface's triangles is moved along its line onto the surface itself. For any kernel: nothing here names a binding.
//
// The surface is a slot and not "a formula": a figure's subdivided cage, samples read by a smooth rule, or a chain of maps from
// space to space (each hands on the place and both slopes, as Stood below does) answer the same question, and what follows
// asks nobody who they are. Whoever answers says only what is true of the shape that is meant: slopes that show the facets of
// what it was made from belong to no answer.
#pragma once

struct SurfacePlace {
    float3 at;    // the position at (u, v)
    float3 u, v;  // what it changes by with u and with v
};
interface ISurfacePlace {
    // At a moment of the shutter, one of those that the frame is described at.
    SurfacePlace place(float2 uv, uint moment);
}

// The same point of a surface at another moment: what moves with the surface, whatever its triangles are then.
float3 samePointAt<S : ISurfacePlace>(S surface, float2 uv, uint moment) { return surface.place(uv, moment).at; }

// A surface that stands in the scene: each place and both slopes through its matrix. Nothing here divides, so one that is
// flattened to a plane is as good as another. The includer has places.slang.
struct Stood<S : ISurfacePlace> : ISurfacePlace {
    S own;
    Placed stand;
    SurfacePlace place(float2 uv, uint moment) {
        const SurfacePlace p = own.place(uv, moment);
        const SurfacePlace o = { stand.point(p.at), stand.way(p.u), stand.way(p.v) };
        return o;
    }
}

// A line of sight, or a ray: from + way * t.
struct Line {
    float3 from, way;
    float3 at(float t) { return from + way * t; }
};
// Where a hit may go, and what counts as there.
struct MayMove {
    float2 low, high;  // the surface's range
    float2 aside;      // how far u and v may go from where the triangle has them
    float along;       // and the hit along its line, in the line's t
    float pixel;       // what is seen as one place, across the line; a hundredth of it is nothing
    float side;        // 1 or -1: which side of cross(u, v) the line comes from
};
enum HitIs : uint {
    Triangles = 0,  // it stays what the triangle says it is
    Drawn = 1,      // it stays where the triangle has it, and `normal` is the surface's at its u and v
    Moved = 2,      // it is on the surface
};
struct MovedHit {
    HitIs what;
    float2 uv;
    float2 went;    // and how far that is from where it began: in a range that lies far from 0, closer than uv tells it
    float t;
    float3 normal;  // cross(u, v) there, of any length: on either side of the surface, and through a mirroring matrix turned
    uint asked;     // how often the surface was
};
bool isPlace(float3 v) { return all(abs(v) < 1e30); }  // false of what is no number

// From (u, v) and t where a triangle is met. A step takes the surface for the plane of its two slopes, and goes to where the
// line meets that: at + u * du + v * dv = from + way * (t + dt). A surface that is bent less than its triangles are coarse is
// there after one or two. No step is taken that moves the picture by less than a sixteenth of a pixel, so where triangles are
// fine the surface is asked once or twice, and not three times.
static const float kThere = 1.0 / 16.0, kGrazes = 1e-3;
MovedHit movedHit<S : ISurfacePlace>(S surface, uint moment, Line line, float2 uv, float t, MayMove may, uint steps) {
    MovedHit o = { HitIs::Triangles, uv, 0.0, t, 0.0, 0u };
    const float way2 = dot(line.way, line.way);
    float2 to = uv, went = 0.0;
    float far = t, missed = 0.0;
    for (uint k = 0u;; ++k) {
        const SurfacePlace p = surface.place(to, moment);
        const float3 n = cross(p.u, p.v);
        const float n2 = dot(n, n), into = dot(n, line.way);
        ++o.asked;
        if (!isPlace(p.at) || !(n2 > 0.0) || !(n2 < 1e30)) return o;
        const float3 gap = line.at(far) - p.at;
        const float on = dot(gap, line.way) / way2, misses = length(gap - line.way * on);
        // From behind it is another fold than the one that the triangle shows.
        const bool shown = into * may.side < 0.0;
        if (k == 0u && shown) o.what = HitIs::Drawn, o.normal = n;
        if (k > 0u && !(misses <= max(missed, kThere * may.pixel))) return o;  // it came no nearer
        if (misses <= kThere * may.pixel || k == steps) {
            // Past half a pixel it isn't there yet.
            if (shown && misses <= .5 * may.pixel) o.what = HitIs::Moved, o.uv = to, o.went = went, o.t = far - on, o.normal = n;
            return o;
        }
        missed = misses;
        if (!(abs(into) > kGrazes * sqrt(n2 * way2))) return o;
        const float by = -dot(n, gap) / into;
        const float3 on_plane = gap + line.way * by;
        went += float2(dot(cross(on_plane, p.v), n), dot(cross(p.u, on_plane), n)) / n2;
        to = uv + went;
        far += by;
        if (any(to < may.low) || any(to > may.high) || any(abs(to - uv) > may.aside) || abs(far - t) > may.along) return o;
    }
}
