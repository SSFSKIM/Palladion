import sys
sys.path.insert(0, "python")
import palladion.core.scene as CS
import palladion.core.nodes as N
seen = []
for cls in vars(CS).values():
    if isinstance(cls, type) and hasattr(cls, "kind"):
        real = cls.kind
        def kind(self, n, real=real):
            if isinstance(n, N.Morph):
                seen.append((n.key, getattr(n.source, "key", None), getattr(n.target, "key", None)))
            return real(self, n)
        cls.kind = kind
exec(open(__import__("pathlib").Path(__file__).with_name("sdk_tms.py")).read().split("from palladion.timeline.tests.wiremodel")[0])
print(seen)
