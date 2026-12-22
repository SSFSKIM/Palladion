"""The multiplication principle: one of the new paths takes both shortcuts."""

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "python"))

import palladion as P  # noqa: E402
from palladion.chart import Graph  # noqa: E402
from palladion.rate import linear  # noqa: E402


def build():
    s = P.Scene(fps=30)
    first = {"S": list("ABC"), "A": ["M"], "B": ["M"], "C": ["M"],
             "M": list("DEF"), "D": ["T"], "E": ["T"], "F": ["T"], "T": []}
    second = {**first, "S": [*first["S"], "M"]}
    third = {**second, "M": [*second["M"], "T"]}
    network = Graph(first, second, third, layout="layered", direction="right", key="map")
    network.scale(1.1).move_to((0, .06, 0))
    network.vertices["M"].set_stroke("#efefef", width=3)
    shortcuts = network.edges["S", "M"], network.edges["M", "T"]
    for edge in shortcuts:
        edge.set_stroke("#e37b20", width=6)

    def line(text, y, size, color="#efefef", key=None):
        return P.Text(text, font_size=size, color=color, key=key).move_to((0, y, 0))

    def caption(graph, note):
        left, right = len(graph["S"]), len(graph["M"])
        total = line(f"{left} × {right} = {left * right} paths", -2.72, 44, key=f"count.{left * right}")
        return P.VGroup(total, line(note, -3.44, 27, "#cdcdcd"))

    now = caption(first, "Each way into M pairs with every way out.")
    s.add(line("How can two shortcuts add seven paths?", 3.35, 42),
          line("Travel right from S to T. Every path goes through M.", 2.67, 27, "#cdcdcd"),
          network, now)
    beats = [P.Wait(2)]
    for graph, note in ((second, "One new way in adds three paths."),
                        (third, "One new way out adds four more. One uses both shortcuts.")):
        following = caption(graph, note)
        beats.extend([P.FadeOut(now, run_time=.2), network.advance(run_time=.8),
                      P.FadeIn(following, run_time=.2), P.Wait(1.8)])
        now = following

    for edge in shortcuts:
        pulse = edge.copy().set_stroke("#ffffff", width=9)
        beats.append(P.ShowPassingFlash(pulse, time_width=.48, rate_func=linear, run_time=.9))
    s.timeline = P.Sequential(*beats, P.Wait(1))
    return s


if __name__ == "__main__":
    P.run(build())
