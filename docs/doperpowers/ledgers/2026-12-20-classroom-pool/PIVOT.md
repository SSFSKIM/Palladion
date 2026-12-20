# Which visible samples can share a shade?

[Response key and negative controls](response.h), `607d5d05b`.
Japanese Classroom by NovaZeeke via Benedikt Bitterli (CC BY 3.0);
retain the modification notice at
`01fd2283d:perf/c11/library/classroom/LICENSE.txt`.

Keep the four opening samples separate. For later poses resolve
visibility **before** grouping; never infer one member's visibility
from another's. The key uses no target flag or reference colour.
Mesh ID preserves both current material and the ability to edit
one independently, even if two meshes happen to look identical.
For a face, compute the same double cross-product, normalized and
float-narrowed normal, normalize again and orient it with that
member's camera ray. No rounded-angle bins.

* Sky is a separate display background, not an unlit object.
* Under the one authored directional source, if the oriented normal
  gives n·l ≤ 0, the shader skips direct lighting. All such members
  on the same mesh have identical response: constant environment
  only. Use the zero vector as a class marker, **not** as a normal
  for a new lighting direction. The eraser's directional edit gain
  is zero here. This merger is exact independent of view for both
  base colours and for changes to source power and spectrum.
* Otherwise keep the exact oriented normal and mesh. For fixed
  geometry, lights and camera model the remaining argument is
  unit direction to the eye. An identical view gives the same
  radiance. Different directions on that key are a **quadrature
  approximation**, even on a perfectly flat face. Coalescing equal
  values is mathematically exact, not a promise of identical
  floating summation order.

For nonempty lit classes the normalized positive weighted sum of
directions gives a representative view. The first-order change in
a smooth BRDF cancels in the tangent plane: the weighted sum of
directions projected perpendicular to that representative is zero.
This does not bound the second-order term or survive arbitrary
clamps. GGX depends on the half-vector and Smith visibility; even
the diffuse response to a base edit contains the view-dependent
Schlick factor. Affine in base colour or illumination **does not
mean affine in view**. Compare with the complete per-face centroid
integral at the same poses and weights. Charge those extra checks
to the audit, not as savings.

## The first member fixes the side

A pooled direction may point behind or outside the first triangle.
Do not perform a new nearest query or recompute its side at that
direction. `pivot` verifies the key against the first face and its
actual camera position and counts potential reversals. Pass the
first camera and face to `Illumination::add`, with the same ray
as the pooled shade. For constant classes the actual first ray
is sufficient. The independent [illumination check](../2026-12-20-classroom-moments/ILLUMINATION.md)
is against the **same representatives**; its negative yaw is not
the error against a fully reintegrated scene with new sun direction.

The synthetic controls use light direction s and perpendicular t.
Normals proportional to ±t−.001s are both dark at views proportional
to s+.01t and s−.02t respectively. Their average view would flip
the first face, creating fictitious direct light. A separate metal
with n=s and symmetric views proportional to s±ut checks nonlinearity:
the normalized mean stays s, yet direct light differs from the
average even at u=.00025. The larger u=.05 is a stress case, not
a statement about this camera's angular speed. Both controls report
linear radiance, not predicted scene frequencies or display error.
