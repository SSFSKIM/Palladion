import sys; sys.argv = ["carry.py", "wipe"]
from carry import *
for a, c in (("i_rag_w1", "s_w1"), ("s_w1", "i_w1_w2"), ("i_w4_w5", "s_w5")):
    (f, s), (r, _) = match(a, c)
    for x, y in ((440, 300), (400, 380), (600, 300), (560, 130)):
        q = f[:, y, x]; rr = at(r, q.reshape(2, 1, 1))[:, 0, 0]
        print(a, (x, y), "->", [round(v, 1) for v in q.tolist()], "->", [round(v, 1) for v in rr.tolist()], "sure", round(float(s[y, x]), 2))
