"""You test positive. How likely is it that you are ill? Each mark is one person, all film long.

Change the numbers below: every count, sentence, block and label follows. `--data rare` plays the same
script for 1 in 500 of 100,000 people and two tests."""

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "python"))

import palladion as P  # noqa: E402

# people, how many are ill, and of each test the share of the ill it finds and of the well it alarms
DATA = {"usual": (1_000, 10, [(.9, .1)]),
        "rare": (100_000, 200, [(.9, .04), (.98, .01)])}
RESULTS = [("positive", "negative"), ("positive again", "negative now")]
ILL, WELL, ANSWER, MUTE = "#ff8c6b", "#55b4e0", "#ffd45e", "#9fb0c3"


def tested(n, shares, results=RESULTS):
    """The counts of `n` people by the result of each test in turn."""
    if not shares:
        return n
    (yes, no), found = results[0], round(n * shares[0])
    return {yes: tested(found, shares[1:], results[1:]), no: n - found}


def build(people, ill, tests):
    scene = P.Scene(fps=30, background="#0f1622")
    page = P.Grid(width=13.2, height=7.4, columns=("1fr",), rows=(.8, .6, "1fr", .6, .8),
                  areas=["title", "over", "field", "under", "answer"], row_gap=.1)
    field = page.area("field")

    def text(words, size=30, color=MUTE):
        return P.Text(words, font_size=size, color=color)

    def named(groups, what, side, area):
        """The count of the ill and of the well in `groups`, over or under them."""
        return P.LabelColumn({groups[who]: text(f"{groups.count(who, *what):,} {who}", color=color)
                              for who, color in (("ill", ILL), ("well", WELL))}, side=side, within=page.area(area),
                             buff=.15, leaders="never")

    counts = {"ill": tested(ill, [a for a, _ in tests]), "well": tested(people - ill, [b for _, b in tests])}
    crowd = P.Crowd(counts, within=field, color=MUTE)

    title = page.area("title").place(text("You test positive. Are you ill?", 40, ANSWER), align=P.ORIGIN)
    everyone = page.area("under").place(text(f"{people:,} people"), align=P.ORIGIN)
    scene.play(P.FadeIn(title, crowd, everyone))
    scene.wait(.8)

    scene.play(P.FadeOut(everyone), crowd["ill"].animate.set_color(ILL), crowd["well"].animate.set_color(WELL))
    apart = crowd.split()
    labels = named(apart.target, (), P.UP, "over")
    scene.play(apart, P.FadeIn(labels))
    scene.wait(.8)

    stay = []                                             # the results of those who are still in the picture
    for (yes, no), _ in zip(RESULTS, tests):
        scene.play(crowd.split(*(stay[-1:] or ("ill", "well"))), P.FadeOut(labels))
        scene.play(crowd[no].animate.set_opacity(.3))
        stay.append(yes)
        gathering = crowd.gather(*stay, within=field)
        labels = named(gathering.target, (), P.DOWN, "under")
        scene.play(P.Sequential(gathering, P.FadeIn(labels, run_time=.5)))
        sick, both = crowd.count("ill", *stay), crowd.count(*stay)
        answer = page.area("answer").place(text(f"{yes}: {sick:,} of {both:,} are ill, {sick / both:.0%}", 36, ANSWER),
                                           align=P.ORIGIN)
        scene.play(P.FadeIn(answer))
        scene.wait(1.2)
        if len(stay) < len(tests):
            scene.play(P.FadeOut(answer))
    return scene


if __name__ == "__main__":
    data = sys.argv.pop(sys.argv.index("--data") + 1) if "--data" in sys.argv else "usual"
    sys.argv = [a for a in sys.argv if a != "--data"]
    P.run(build(*DATA[data]))
