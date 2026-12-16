"""M4's read-driven plot row (the composite's row from C3; spike C's edit 6, make_edits.py at
406a2fc50): writes two copies of examples/foundation_seams under <out>, `foundation_seams_base`
(unchanged) and `foundation_seams_plot`, whose constant plot y = x^2 is made to read a tracker that
holds 1 until a tween at the end of the timeline takes it to 1.2. Both come from one builder, so the
only difference between their packages is the edit. Each copy keeps the scene's lock beside it and
<out> gets the examples' project file; each script's `sys.path` line points at this checkout's
python/. Prints `name:path` per copy; the packages are built as an example is
(`python3 <out>/<name>/scene.py --build --out <dir>`).

    python3 cpp/scene/perf/plot_edit.py <out>
"""
import shutil
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
FS_SEQ_END = '        FadeIn(bowl, card, label, run_time=1.5, key="world_in").at(narration.cue("hundred strips")),\n    ),'
EDITS = {
    "foundation_seams_base": [],
    "foundation_seams_plot": [
        ("curve = axes.plot(lambda x: x * x,", "bend = ValueTracker(1.0, key=\"bend\")\n"
                                               "curve = axes.plot(lambda x: bend.value * x * x,"),
        ("Sequential, SpringTo, Text)", "Sequential, SpringTo, Text, ValueTracker)"),
        ("scene.add(axes, title, dot, stray,", "scene.add(bend, axes, title, dot, stray,"),
        (FS_SEQ_END, FS_SEQ_END[:-7] + "\n        bend.animate(run_time=1.0, key=\"bend_late\").set_value(1.2),\n    ),"),
    ],
}


def main(out: Path) -> int:
    out.mkdir(parents=True, exist_ok=True)
    shutil.copy(ROOT / "examples" / "palladion.json", out / "palladion.json")
    for name, edits in EDITS.items():
        src, dst = ROOT / "examples" / "foundation_seams", out / name
        if dst.exists():
            shutil.rmtree(dst)
        shutil.copytree(src, dst)
        text = (dst / "scene.py").read_text()
        old = 'sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "python"))'
        if text.count(old) != 1:
            sys.exit(f"plot_edit: {name}: the sys.path line is not found once")
        text = text.replace(old, f'sys.path.insert(0, {str(ROOT / "python")!r})')
        for a, b in edits:
            if text.count(a) != 1:
                sys.exit(f"plot_edit: {name}: {a!r} is found {text.count(a)} times, not once")
            text = text.replace(a, b)
        (dst / "scene.py").write_text(text)
        print(f"{name}:{dst / 'scene.py'}")
    return 0


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    sys.exit(main(Path(sys.argv[1]).resolve()))
