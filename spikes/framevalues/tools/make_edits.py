"""Writes spike C's edited copies of example scripts under fv-out/edits/<name>/ (run from the
checkout root). Each edit is a list of exact replacements, each applied exactly once; a copy keeps
its scene's lock directory and project file beside it, and its `sys.path` line points at this
checkout's python/. The originals are rebuilt as `<scene>_base` the same way, so both sides of
every comparison come from one builder.

  python3 spikes/framevalues/tools/make_edits.py     # prints `name:path` lines for build_packages.sh
"""
import shutil
import sys
from pathlib import Path

ROOT = Path.cwd()
OUT = ROOT / "fv-out" / "edits"

VF_TAIL = '    Wait(0.6, key="rest"),\n)'
FS_SEQ_END = '        FadeIn(bowl, card, label, run_time=1.5, key="world_in").at(narration.cue("hundred strips")),\n    ),'

EDITS = {
    "vertex_form_base": ("vertex_form", []),
    # 1. A colour: the ghost curve's grey, on every frame it shows.
    "vertex_form_colour": ("vertex_form", [("ghost = VMobject(color=GREY_D,", "ghost = VMobject(color=GREY_C,")]),
    # 2. One object's position: the vertex label, shown from the stretch on.
    "vertex_form_move": ("vertex_form", [('screen(2, -1.65))', 'screen(2.25, -1.65))')]),
    # 3. An inserted wait: half a second before the lift (every later frame shifts by 30).
    "vertex_form_wait": ("vertex_form", [("    Parallel(k.animate(run_time=1.0, key=\"lift\")",
                                          "    Wait(0.5, key=\"inserted\"),\n    Parallel(k.animate(run_time=1.0, key=\"lift\")")]),
    # 4. An animation added late to a node that was constant: the x axis shifts at the very end.
    "vertex_form_late": ("vertex_form", [(VF_TAIL, '    Wait(0.6, key="rest"),\n'
                                          '    x_axis.animate(run_time=0.5, key="late").shift((0.0, 0.2, 0.0)),\n)')]),
    # 5 (base and edit). Paint ranks renumbered without reordering: z values 1 and 2, then 10 and 20.
    "vertex_form_z12": ("vertex_form", [("scene.add(drawn, h, k, a, u, x_axis, y_axis, *ticks, curve)",
                                         "tangent.z_index = 1\nrider.z_index = 2\n"
                                         "scene.add(drawn, h, k, a, u, x_axis, y_axis, *ticks, curve)")]),
    "vertex_form_z1020": ("vertex_form", [("scene.add(drawn, h, k, a, u, x_axis, y_axis, *ticks, curve)",
                                           "tangent.z_index = 10\nrider.z_index = 20\n"
                                           "scene.add(drawn, h, k, a, u, x_axis, y_axis, *ticks, curve)")]),
    "foundation_seams_base": ("foundation_seams", []),
    # 6. A constant plot made to depend on a tracker that moves only at the end: y = b x^2, b = 1
    #    until a late tween takes it to 1.2.
    "foundation_seams_plot": ("foundation_seams", [
        ("curve = axes.plot(lambda x: x * x,", "bend = ValueTracker(1.0, key=\"bend\")\n"
                                               "curve = axes.plot(lambda x: bend.value * x * x,"),
        ("Sequential, SpringTo, Text)", "Sequential, SpringTo, Text, ValueTracker)"),
        ("scene.add(axes, title, dot, stray,", "scene.add(bend, axes, title, dot, stray,"),
        (FS_SEQ_END, FS_SEQ_END[:-7] + "\n        bend.animate(run_time=1.0, key=\"bend_late\").set_value(1.2),\n    ),"),
    ]),
}


def main() -> int:
    OUT.mkdir(parents=True, exist_ok=True)
    shutil.copy(ROOT / "examples" / "palladion.json", OUT / "palladion.json")
    for name, (scene, edits) in EDITS.items():
        src = ROOT / "examples" / scene
        dst = OUT / name
        if dst.exists():
            shutil.rmtree(dst)
        shutil.copytree(src, dst)
        text = (dst / "scene.py").read_text()
        old = 'sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "python"))'
        assert text.count(old) == 1, (name, "sys.path line")
        text = text.replace(old, f'sys.path.insert(0, {str(ROOT / "python")!r})')
        for a, b in edits:
            assert text.count(a) == 1, (name, a, text.count(a))
            text = text.replace(a, b)
        (dst / "scene.py").write_text(text)
        print(f"{name}:{dst / 'scene.py'}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
