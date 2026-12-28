"""Euler trails in three connected graphs. The diagrams share a single clock."""

import sys
from collections import Counter
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "python"))

import palladion as P  # noqa: E402
from palladion import expr as X  # noqa: E402
from palladion.chart import Flowchart, Graph  # noqa: E402
from palladion.rate import linear  # noqa: E402


def build():
    s = P.Scene(fps=30)
    nodes = {"A": (-5.8, 1.62, 0), "B": (-3.65, 0, 0), "C": (-1.5, 1.62, 0), "D": (-3.65, -2.05, 0)}
    edges = (("AB", "BC", "BD"), ("AB", "BC", "BD", "AC"), ("AB", "BD", "AC", "CD"))
    odd = [{v for v, d in Counter("".join(row)).items() if d % 2} for row in edges]
    network = Graph(*({u: [b for a, b in row if a == u] for u in nodes} for row in edges),
                    layout=nodes, key="network")

    def decision(names):
        count = str(len(names))
        result = {0: "Circuit", 2: "Open trail"}.get(len(names), "Impossible")
        return {"Rings": [count], count: [result], result: []}

    rule = Flowchart(*map(decision, odd), direction="right", key="rule").shift((2.94, -.06, 0))
    s.add(P.Text("Can one stroke cover every edge?", font_size=42).move_to((0, 3.2, 0)),
          P.Text("Use each edge exactly once.   Rings mark vertices of odd degree.",
                 font_size=26, color="#bdbdbd").move_to((0, -3.22, 0)), network, rule)
    for v, center in nodes.items():
        ring = P.Circle(radius=.46, color="#e76624", stroke_width=4, key=f"ring.{v}").move_to(center)
        alpha = X.sampled(X.SampledTable(0, 2, [float(v in group) for group in odd], corners=True), network.phase.value)
        ring.node.opacity = alpha
        ring.node.visible = X.where(alpha > 0., 1., 0.)
        s.add(ring)

    beats = [P.Wait(1.4)]
    for stage, walk in enumerate(("DBACB", "DBACD"), start=1):
        beats.append(P.Parallel(network.advance(), rule.advance()))
        trail = []
        for i, (u, v) in enumerate(zip(walk, walk[1:])):
            edge = network.edges.get((u, v))
            if edge is None:
                edge = network.edges[v, u]
                start, end = edge.get_end(), edge.get_start()
            else:
                start, end = edge.get_start(), edge.get_end()
            ink = P.Line(start, end, color="#12b176", stroke_width=6, key=f"pass{stage}.{i}")
            beats.append(P.Create(ink, run_time=.5, rate_func=linear))
            trail.append(ink)
        beats.append(P.Wait(1.2))
        if stage == 1:
            beats.append(P.Parallel(*(P.FadeOut(edge, run_time=.3) for edge in trail)))
    s.timeline = P.Sequential(*beats)
    return s


if __name__ == "__main__":
    P.run(build())
