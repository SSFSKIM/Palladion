// The fused kernels with the binary16 products by the target's own conversion, the 8-bit ones by roundUnorm8 (hwround.slang): the recorded kinds g.hw16.F1 to F4, compared with the unfused
// chain and failing nothing. Pinned (NO_CONTRACT), so only the rounding differs from fused.slang.
import palladion.graph.forms;
import hwround;
import testops;

#define ROUND_H16 hwRoundHalf4
#define ROUND_U8 roundUnorm84
#include "fused_body.slang"
