// The fusion arm's fused forms: each computes its chain's last product in one kernel, applying each elided product's
// rounding where the unfused chain stores and loads it (fusion's second condition). Built twice:
//  - in pld_graph_shaders with NO_CONTRACT, as the registered fused forms g.fuse.F1 to F4;
//  - in pld_graph_control_shaders without it: the fusion control, the kinds g.ctl.F1 to F4, which must differ from the
//    unfused chain on at least one input on each GPU, showing the arm can see what it guards. The control runs on an
//    unmutated device under derived synchronisation, and these kernels are straight-line arithmetic with no loop and no
//    index taken from data, so nothing in it can hang a GPU.
// The kernels' text is fused_body.slang; here the roundings are the forms' own (palladion/graph/forms.slang).
import palladion.graph.forms;
import testops;

#define ROUND_H16 roundHalf4
#define ROUND_U8 roundUnorm84
#include "fused_body.slang"
