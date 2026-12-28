#pragma once
// What a surface that a shader fades takes of a ray that is one of many, from all round: by the places that
// opacity/kept.slang asked its shader about. A lamp's rays ask the shader itself (rays/asks.slang), by which an edge is as sharp as it is.
#include "let_by.slang"
#include "kept_places.slang"

// `kept`: the product; `which`: of the structures that it was made for.
uint keptTakes(uint* kept, uint which, uint draw, uint instance, uint triangle, float2 corner) {
    KeptRow* r = (KeptRow*)(kept + kept[draw]);
    const uint cells = r->cells;
    if (cells == 0u) return r->at;
    const uint copy = r->rows > 1u ? (instance - r->first[which]) % r->rows % r->copies : 0u;
    const uint at = r->at + (copy * r->triangles + min(triangle >> r->shift, r->triangles - 1u)) * cells * cells + cellAt(corner, cells);
    return taken(float(kept[at >> 2u] >> 8u * (at & 3u) & 255u) / 255.0);
}
extension<let F : RAY_FLAG> RayQuery<F> {
    // candidateTakes', of a draw whose shader says it too (isTold).
    [ForceInline] uint candidateKept(uint* kept, uint which, uint64_t base, uint word, float wide) {
        if (kept == nullptr || !isTold(base, word)) return candidateTakes(base, word, wide);
        if (isCut(base, word, CandidateObjectRayOrigin() + CandidateTriangleRayT() * CandidateObjectRayDirection())) return 0u;
        return keptTakes(kept, which, candidateDraw(), CandidateInstanceIndex(), CandidatePrimitiveIndex(), CandidateTriangleBarycentrics());
    }
}
