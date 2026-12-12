// The fused kernels with the 8-bit products by the target's own pack and unpack, the binary16 ones by roundHalf (hwround.slang): the recorded kinds g.hw8.F1 to F4, compared with the unfused
// chain and failing nothing. Pinned (NO_CONTRACT), so only the rounding differs from fused.slang.
import palladion.graph.forms;
import hwround;
import testops;

#define ROUND_H16 roundHalf4
#define ROUND_U8 hwRoundUnorm84
#include "fused_body.slang"
