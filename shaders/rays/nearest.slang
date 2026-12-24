// The nearest thing in a way, whatever it is taken for solid: how far off, or less than 0 for none. With `first` the first
// one that is found, for who asks only whether there is any.
//
// On a Mac by an intersector, which looks through the same structure a sixth faster than a query does (an M2 Pro).
#pragma once

typedef DescriptorHandle<RaytracingAccelerationStructure> CastScene;

[ForceInline] float metalNearest(RaytracingAccelerationStructure scene, float3 from, float3 way, float far, uint mask, bool first) {
    __target_switch {
    case metal:
        __requirePrelude(R"(
float pld_nearest(raytracing::acceleration_structure<raytracing::instancing> scene, float3 from, float3 way, float far, uint mask, bool first) {
    raytracing::intersector<raytracing::instancing> i;
    i.assume_geometry_type(raytracing::geometry_type::triangle);
    i.force_opacity(raytracing::forced_opacity::opaque);
    i.accept_any_intersection(first);
    const auto hit = i.intersect(raytracing::ray(from, way, 0.0, far), scene, mask);
    return hit.type == raytracing::intersection_type::none ? -1.0 : hit.distance;
}
)");
        __intrinsic_asm "pld_nearest($0, $1, $2, $3, $4, $5)";
    default: return -1.0;
    }
}
[ForceInline] float nearest<let first : bool>(CastScene scene, RayDesc r, uint mask) {
    __target_switch {
    case metal: return metalNearest(scene, r.Origin, r.Direction, r.TMax, mask, first);
    default:
        RayQuery<RAY_FLAG_FORCE_OPAQUE> q;
        q.TraceRayInline(scene, first ? RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH : RAY_FLAG_NONE, mask, r);
        q.Proceed();
        return q.CommittedStatus() == COMMITTED_TRIANGLE_HIT ? q.CommittedRayT() : -1.0;
    }
}
