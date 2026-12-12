import sys
sys.path.insert(0, "python")
from palladion.timeline.tests import test_owners as T
s, ns = T.three_branches("ordered")
err = T.refused(s)
print("three_branches remedy:", T._by_hand("FadeOut(j)", err, ns))
print("moved_after remedy:", T.REFUSED["moved_after"][3])
