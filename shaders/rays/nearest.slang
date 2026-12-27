// The nearest thing in a way, whatever it is taken for solid: how far off, or less than 0 for none. With `first` the first
// one that is found, for who asks only whether there is any. With `solid` only of what is opaque.
//
// On a Mac by an intersector, which looks through the same structure a sixth faster than a query does (an M2 Pro).
#pragma once

typedef DescriptorHandle<RaytracingAccelerationStructure> CastScene;

[ForceInline] float metalNearest(RaytracingAccelerationStructure scene, float3 from, float3 way, float near, float far, uint mask, bool first, bool solid) {
    __target_switch {
    case metal:
        __requirePrelude(R"(
float pld_nearest(raytracing::acceleration_structure<raytracing::instancing> scene, float3 from, float3 way, float near, float far, uint mask, bool first, bool solid) {
    raytracing::intersector<raytracing::instancing> i;
    i.assume_geometry_type(raytracing::geometry_type::triangle);
    if (solid) i.set_opacity_cull_mode(raytracing::opacity_cull_mode::non_opaque);
    else i.force_opacity(raytracing::forced_opacity::opaque);
    i.accept_any_intersection(first);
    const auto hit = i.intersect(raytracing::ray(from, way, near, far), scene, mask);
    return hit.type == raytracing::intersection_type::none ? -1.0 : hit.distance;
}
)");
        __intrinsic_asm "pld_nearest($0, $1, $2, $3, $4, $5, $6, $7)";
    default: return -1.0;
    }
}
// The nearest thing taken for solid from `near` on, and what it is: how far off, or less than 0; its geometry in its instance,
// that instance's own number, and its place among the instances: of copies, that have one number, the row's.
struct Thing {
    float at;
    uint geometry, instance, row;
};
[ForceInline] float4 metalNearestThing(RaytracingAccelerationStructure scene, float3 from, float3 way, float near, float far, uint mask) {
    __target_switch {
    case metal:
        __requirePrelude(R"(
float4 pld_nearest_thing(raytracing::acceleration_structure<raytracing::instancing> scene, float3 from, float3 way, float near, float far, uint mask) {
    raytracing::intersector<raytracing::instancing> i;
    i.assume_geometry_type(raytracing::geometry_type::triangle);
    i.force_opacity(raytracing::forced_opacity::opaque);
    const auto hit = i.intersect(raytracing::ray(from, way, near, far), scene, mask);
    if (hit.type == raytracing::intersection_type::none) return float4(-1.0, 0.0, 0.0, 0.0);
    return float4(hit.distance, as_type<float>(hit.geometry_id), as_type<float>(hit.user_instance_id), as_type<float>(hit.instance_id));
}
)");
        __intrinsic_asm "pld_nearest_thing($0, $1, $2, $3, $4, $5)";
    default: return -1.0;
    }
}
[ForceInline] Thing nearestThing(CastScene scene, float3 from, float3 way, float near, float far, uint mask) {
    Thing o = { -1.0, 0u, 0u, 0u };
    __target_switch {
    case metal: {
        const float4 of = metalNearestThing(scene, from, way, near, far, mask);
        o = { of.x, asuint(of.y), asuint(of.z), asuint(of.w) };
        return o;
    }
    default: {
        RayDesc r;
        r.Origin = from, r.Direction = way, r.TMin = near, r.TMax = far;
        RayQuery<RAY_FLAG_FORCE_OPAQUE> q;
        q.TraceRayInline(scene, RAY_FLAG_NONE, mask, r);
        q.Proceed();
        if (q.CommittedStatus() == COMMITTED_TRIANGLE_HIT) o = { q.CommittedRayT(), q.CommittedGeometryIndex(), q.CommittedInstanceID(), q.CommittedInstanceIndex() };
        return o;
    }
    }
}
// Which instance has a surface's place `at`, whose triangle's side is `flat`: 1 + its row, or 0 where none has. A ray's other hits
// tell by it that they are the same copy's. The place is on it by `past`; or between its triangles, where those meet at an angle, and
// no more than `off` from them.
[ForceInline] uint standsAt(CastScene scene, float3 at, float3 flat, float past, float off, uint mask) {
    const Thing on = nearestThing(scene, at - flat * 2.0 * past, flat, 0.0, 4.0 * past, mask);
    if (on.at >= 0.0) return 1u + on.row;
    const Thing over = nearestThing(scene, at, flat, 0.0, off, mask), under = nearestThing(scene, at, -flat, 0.0, off, mask);
    if (over.at >= 0.0 && (under.at < 0.0 || over.at < under.at)) return 1u + over.row;
    if (under.at >= 0.0) return 1u + under.row;
    return 0u;
}
// From where on in its way a ray looks (its TMin: a place moved there would round to before what it is past), within `upTo`, to be
// past what it meets first of its own: of the draw `whose`, 1 + its number; or where that is ~0u of the instance `row` (standsAt),
// which is 0 where it isn't in there. Of a surface whose rays begin on the side that isn't seen that is itself and the triangles beside its own
// that stand up there. What is another's ends it.
[ForceInline] float pastOwn(CastScene scene, uint whose, uint row, float3 from, float3 way, float upTo, uint mask) {
    float begin = 0.0;
    for (uint k = 0u; k < 8u; ++k) {
        const Thing met = nearestThing(scene, from, way, begin, upTo, mask);
        if (met.at < 0.0 || (whose != ~0u ? met.instance + met.geometry + 1u != whose : met.row + 1u != row)) break;
        begin = max(asfloat(asuint(met.at) + 2u), 1e-30);
        if (!(begin < upTo)) break;
    }
    return begin;
}
[ForceInline] float nearest<let first : bool, let solid : bool = false>(CastScene scene, RayDesc r, uint mask) {
    __target_switch {
    case metal: return metalNearest(scene, r.Origin, r.Direction, r.TMin, r.TMax, mask, first, solid);
    default:
        RayQuery<RAY_FLAG_NONE> q;
        q.TraceRayInline(scene, (first ? RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH : RAY_FLAG_NONE) | (solid ? RAY_FLAG_CULL_NON_OPAQUE : RAY_FLAG_FORCE_OPAQUE), mask, r);
        q.Proceed();
        return q.CommittedStatus() == COMMITTED_TRIANGLE_HIT ? q.CommittedRayT() : -1.0;
    }
}
