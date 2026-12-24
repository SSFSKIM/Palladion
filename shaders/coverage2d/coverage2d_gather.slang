// N5: the words of one picture's report that the host reads, laid behind the other pictures'.
#include "../../cpp/render/coverage2d/include/palladion/render/coverage2d/bin_layout.h"

struct Gather {
    uint* from_;
    uint* to_;
};
[[vk::push_constant]] ConstantBuffer<Gather> g;

[shader("compute")]
[numthreads(K_WORDS, 1, 1)]
void gatherReport(uint lane : SV_DispatchThreadID) { g.to_[lane] = g.from_[lane]; }
