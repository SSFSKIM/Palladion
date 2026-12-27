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
// The nearest thing taken for solid from `near` on, and what it is: how far off, or less than 0; its geometry in its instance
// and that instance's own number.
struct Thing {
    float at;
    uint geometry, instance;
};
[ForceInline] float3 metalNearestThing(RaytracingAccelerationStructure scene, float3 from, float3 way, float near, float far, uint mask) {
    __target_switch {
    case metal:
        __requirePrelude(R"(
float3 pld_nearest_thing(raytracing::acceleration_structure<raytracing::instancing> scene, float3 from, float3 way, float near, float far, uint mask) {
    raytracing::intersector<raytracing::instancing> i;
    i.assume_geometry_type(raytracing::geometry_type::triangle);
    i.force_opacity(raytracing::forced_opacity::opaque);
    const auto hit = i.intersect(raytracing::ray(from, way, near, far), scene, mask);
    if (hit.type == raytracing::intersection_type::none) return float3(-1.0, 0.0, 0.0);
    return float3(hit.distance, as_type<float>(hit.geometry_id), as_type<float>(hit.user_instance_id & 0xFFFFFFu));
}
)");
        __intrinsic_asm "pld_nearest_thing($0, $1, $2, $3, $4, $5)";
    default: return -1.0;
    }
}
[ForceInline] Thing nearestThing(CastScene scene, float3 from, float3 way, float near, float far, uint mask) {
    Thing o = { -1.0, 0u, 0u };
    __target_switch {
    case metal: {
        const float3 of = metalNearestThing(scene, from, way, near, far, mask);
        o = { of.x, asuint(of.y), asuint(of.z) };
        return o;
    }
    default: {
        RayDesc r;
        r.Origin = from, r.Direction = way, r.TMin = near, r.TMax = far;
        RayQuery<RAY_FLAG_FORCE_OPAQUE> q;
        q.TraceRayInline(scene, RAY_FLAG_NONE, mask, r);
        q.Proceed();
        if (q.CommittedStatus() == COMMITTED_TRIANGLE_HIT) o = { q.CommittedRayT(), q.CommittedGeometryIndex(), q.CommittedInstanceID() };
        return o;
    }
    }
}
// From where on in its way a ray looks (its TMin: a place moved there would round to before what it is past), within `upTo`, to be past what it meets first of the draw `whose`, 1 + its number, or of any where that is
// ~0u: of a surface whose rays begin on the side that isn't seen, itself and the triangles beside its own that stand up there. What
// is another draw's ends it.
[ForceInline] float pastOwn(CastScene scene, uint whose, float3 from, float3 way, float upTo, uint mask) {
    float begin = 0.0;
    for (uint k = 0u; k < 8u; ++k) {
        const Thing met = nearestThing(scene, from, way, begin, upTo, mask);
        if (met.at < 0.0 || whose != ~0u && met.instance + met.geometry + 1u != whose) break;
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
