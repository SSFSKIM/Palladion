"""The held film with pictures put in only where a change is a large step: out/wipe_added, out/girl_added. Each stands five frames of 60, 12 a second; the two or three of a step lie slow, fast, slow on the way; their time comes from the painting that stands
before. `a>b@share` is a picture that film.py made for the sets wipefew and girlfew. Last the largest step between two pictures that follow each other, with the film as it is for comparison."""
import json, os
from shots import ROOT, WIPE, GIRL
PLAN = dict(
    wipe=(264, "0 s_rag|15 i_rag_w1|20 i_rag_w1>s_w1@.26|25 i_rag_w1>s_w1@.74|30 s_w1|47 i_w1_w2|54 s_w2|61 i_w2_w3|67 s_w3|83 s_w3>i_w2_w3@.58|88 i_w2_w3>s_w2@.73|93 i_w1_w2|102 s_w1|113 i_w1_w2|121 s_w2|128 i_w2_w3|136 s_w3|"
          "155 s_w3>i_w3_w4@.16|160 s_w3>i_w3_w4@.5|165 s_w3>i_w3_w4@.84|170 i_w3_w4|175 s_w4|191 s_w4>i_w4_w5@.26|196 s_w4>i_w4_w5@.74|201 i_w4_w5|208 s_w5|214 i_w5_see|221 i_w5_see>s_see@.26|226 i_w5_see>s_see@.74|231 s_see"),
    girl=(114, "0 g_w1|6 j_w1_b|11 g_w1b|17 j_b_c|22 g_w1c|28 j_c_2|33 g_w2|39 j_2_2b|44 g_w2b|50 j_2b_k|55 j_2b_k>g_kneel@.26|60 j_2b_k>g_kneel@.74|65 g_kneel|74 g_kneel>j_k_pl@.5|79 j_k_pl|84 g_plunge|90 j_pl_pl2|95 g_pl2"))
for shot, (end, plan) in PLAN.items():
    few = f"{ROOT}/out/{shot}few_mixed_paint"; shares = json.load(open(few + ".json"))["shares"]; o = f"{ROOT}/out/{shot}_added"; os.makedirs(o, exist_ok=True)
    def picture(n):
        if ">" not in n: return f"{ROOT}/comp/{n}.png"
        (a, b), s = n.split("@")[0].split(">"), float(n.split("@")[1]); them = [(abs(t - s), f, t) for f, p, q, t in shares if (p, q) == (a, b)] + [(abs(1 - t - s), f, 1 - t) for f, p, q, t in shares if (p, q) == (b, a)]
        _, f, t = min(them); print(n, "is", round(t, 2)); return f"{few}/{f:04d}.png"
    row = [(int(x.split()[0]), picture(x.split()[1])) for x in plan.split("|")]
    for f in range(end):
        p = f"{o}/{f:04d}.png"
        if os.path.lexists(p): os.remove(p)
        os.link([n for s, n in row if s <= f][-1], p)
