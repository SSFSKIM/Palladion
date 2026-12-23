"""Profile the trusted shot library at CPU build time. No renderer, providers or timing."""
import argparse
from collections import Counter
from contextlib import contextmanager
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

if __package__:
    from . import evidence
else:
    import evidence

ROOT = Path(__file__).resolve().parents[2]
BIN = ROOT / "build/release/bin"
IR = ROOT / "build/release/cpp/ir/pld-ir"
TOOLS = [IR, BIN/"palladion", BIN/"palladiond"]
HEIGHTS = (180, 360, 720, 1080, 2160)
FAMILIES = ("math", "illustration", "3d", "cinematic", "character", "mixed", "production")
# One entry per independent timeline, never per variant. These origin groups
# intentionally count the in-tree examples together; they are not five productions.
SHOTS = {
    "vertex_form": ("math", "examples", "typeset-plots", 522, 60, "expressions plot tangent",
                    "rider", "set_value(-1.9)", "set_value(-1.5)"),
    "camera_pixels": ("math", "examples", "typeset-shapes", 180, 30, "morph zoom pan follow",
                      "camera", "ZOOM_IN, ZOOM_OUT = 2.0, 4.0", "ZOOM_IN, ZOOM_OUT = 2.0, 3.5"),
    "circle_area": ("math", "examples", "typeset-shapes", 331, 30, "locked-narration equation fades",
                    "label", "The area of a circle", "Area of a circle"),
    "expr_surface": ("3d", "examples", "analytic-surfaces", 540, 60, "deformation lighting expressions",
                     "shader", "3.0 * rounded", "3.1 * rounded"),
    "foundation_seams": ("mixed", "examples", "analytic-surfaces", 1696, 30,
                         "locked-narration cues world-card overlay spring lighting",
                         "key-light", "sun.illuminance = 6.0", "sun.illuminance = 4.0"),
    "illustration": ("illustration", "cross-pollination", "fluent-emoji", 360, 60,
                     "parallax vector-paths articulation holds", "flight", "APPROACH_LIFT = 35", "APPROACH_LIFT = 105"),
    "raindrop": ("illustration", "raindrop", "raindrop", 1800, 60,
                 "scene-cuts reshaped-paths overlap characters walk-cycles projected-globe trims parallax", "wheel",
                 "WHEEL_SPEED = 62", "WHEEL_SPEED = 40"),
    "physics": ("illustration", "ap2-u14c01-waves-sound-doppler", "doppler", 1110, 30,
                "science wavefronts flashes live-tallies text", "walk", "WALK_SPEED = 0.30", "WALK_SPEED = 0.24"),
    "gears": ("math", "calcab-u3c01-chain-rule", "typeset-shapes", 1606, 30,
              "gear-train sustained-motion equations transform holds", "spin", "W1 = 0.75", "W1 = 0.5"),
    "worked": ("math", "calcab-u3c01-chain-rule", "typeset-plots", 1800, 30,
               "equations plots dashes flash holds", "tag",
               "derivative of the outside, at the inside", "derivative of the outside, evaluated at the inside"),
    "recap": ("math", "calcab-u7c03-separation", "typeset-text", 1439, 30,
              "badges equations write indicate dim holds", "gloss",
              "taking the branch through that point", "choosing the branch through that point"),
    "four_shapes": ("math", "calcab-u5c05-curve-sketching", "typeset-plots", 1584, 30,
                    "plot highlights cards typeset-writes indicate holds", "highlight",
                    "HIGHLIGHT_OPACITY = 0.55", "HIGHLIGHT_OPACITY = 0.8"),
    "cube_shell": ("3d", "cube-shell", "indexed-cube", 180, 30,
                   "shared-mesh transparency relight local-motion orbit", "light", "lesson(revised=False)",
                   "lesson(revised=True)"),
    "unit_circle": ("math", "precalc-unit-circle", "typeset-shapes", 1854, 30,
                    "expressions trigonometry live-readouts", "marker",
                    "color=PT_C, radius=0.1)", "color=PT_C, radius=0.14)"),
    "experiment": ("illustration", "ap2-u15c01-blackbody-photoelectric", "science-diagrams", 1221, 30,
                   "seeded-particles sliders sampled-tables live-readouts", "emission",
                   "forward_pull=0.6, seed=5", "forward_pull=0.6, seed=17"),
    "flask": ("illustration", "apchem-u3c03-ideal-gas-kmt-real-gases", "science-diagrams", 1520, 30,
              "baked-collisions trails zoom live-tallies", "wall-hits", "HIT_C = YELLOW_C", "HIT_C = ORANGE"),
    "discs": ("mixed", "calcab-u8c05-disc-method", "analytic-surfaces", 2280, 30,
              "unlit transparency projected-strokes overlay orbit", "cut-plane",
              'ERROR_C, 0.28, key="oblique"', 'ERROR_C, 0.42, key="oblique"'),
    "formula": ("math", "calcab-u8c05-disc-method", "typeset-plots", 2490, 30,
                "plot fills equations morph", "region",
                "colour=REGION_C, opacity=0.5", "colour=REGION_C, opacity=0.7"),
    "tetrahedron": ("illustration", "apchem-u2c04-vsepr-hybridization", "science-diagrams", 872, 30,
                    "depth-sort projected-shapes spin sampled-tables", "lobes",
                    'DOMAIN = "#FFD84D"', 'DOMAIN = "#FF9450"'),
    "linearity": ("math", "calcab-u4c05-lhospital", "typeset-plots", 2394, 30,
                  "plot zoom hairlines equations cancellation", "result",
                  "color=ANS_C, buff=0.18", "color=ANS_C, buff=0.24"),
    "tangent": ("math", "calcab-u1c01-instant-change", "typeset-plots", 2400, 30,
                "plot secants live-readouts captions", "emphasis",
                "Indicate(tangent, color=LIMIT_C, scale_factor=1.05", "Indicate(tangent, color=LIMIT_C, scale_factor=1.15"),
    "mvt": ("math", "calcab-u5c01-mvt", "typeset-plots", 2115, 30,
            "plot moving-tangent flashes live-readouts", "contact",
            "radius=0.085, color=INST_C", "radius=0.12, color=INST_C"),
    "area_scale": ("math", "linalg-u4c01-determinants", "typeset-shapes", 625, 30,
                   "plane tiles affine-transform", "square", "fill_opacity=0.25", "fill_opacity=0.45"),
    "volume": ("mixed", "linalg-u4c01-determinants", "analytic-surfaces", 1103, 30,
               "perspective orbit deformation transparency equations holds",
               "base-emphasis", "BASE_ALPHA = 0.35", "BASE_ALPHA = 0.50"),
    "row_swap": ("math", "linalg-u4c01-determinants", "typeset-shapes", 1412, 30,
                 "plane matrix morph arcs live-readouts", "parallelogram",
                 "PARA_OPACITY = 0.35", "PARA_OPACITY = 0.5"),
    "projectile": ("illustration", "ap1-u1c03-frames-projectiles", "science-diagrams", 3025, 30,
                   "sampled-tables trail vectors replay", "ball", "C_SUBJECT = YELLOW", "C_SUBJECT = ORANGE"),
    "impulse": ("illustration", "ap1-u4c01-momentum-impulse", "science-diagrams", 2722, 30,
                "cart-motion equations morph live-readouts bars flashes holds",
                "push-force", "PUSH_F = 6.0", "PUSH_F = 5.0"),
    "squeeze": ("illustration", "apchem-u7c05-le-chatelier-q-vs-k", "science-diagrams", 1933, 30,
                "baked-collisions reactions compression live-readouts equations flashes",
                "reaction-halo", "FLASH_LIFE = 0.5", "FLASH_LIFE = 0.8"),
    "thin_film": ("illustration", "ap2-u14c05-thin-film", "science-diagrams", 1207, 30,
                  "waves expression-paths refraction morph equations holds",
                  "inverted-stroke", "FLIP_WIDTH = 7", "FLIP_WIDTH = 10"),
    "standing_wave": ("illustration", "ap2-u14c03-superposition-standing-waves", "science-diagrams", 1518, 30,
                      "sampled-tables expression-paths interference", "sum-width", "SUM_W = 6", "SUM_W = 8"),
    "classroom": ("3d", "japanese-classroom", "novazeeke-classroom", 300, 30,
                  "opaque indexed-mesh dolly occlusion holds", "material",
                  "classroom(revised=False)", "classroom(revised=True)"),
}

SIDECARS = {"squeeze": "checkpoints.json", "flask": "input.json", "discs": "geometry.json.gz",
            "classroom": "geometry.json.gz"}


def _inputs(path):
    yield path
    if path.parent.name in SIDECARS:
        yield path.with_name(SIDECARS[path.parent.name])
    for parent in (path.parent, path.parent.parent):
        config = parent/"palladion.json"
        if config.is_file():
            yield config
            break
    yield from sorted(f for f in (path.parent/"scene.lock").rglob("*") if f.is_file())


# Same source movie, frame count and revision, independent staged bytes.
# Never change the input digest of a historical study when adding a cut.
NATIVE_CUTS = {name + "_native": name for name in (
    "recap", "area_scale", "row_swap", "standing_wave", "mvt", "tangent", "linearity",
    "tetrahedron", "projectile",
)}


def catalog(names):
    timelines = [NATIVE_CUTS.get(name, name) for name in names]
    evidence.require(names and len(names) == len(set(timelines)) and all(n in SHOTS for n in timelines),
                     "need distinct library shots")
    shots, gaps = [], {}
    for name, timeline in zip(names, timelines, strict=True):
        family, project, asset, frames, fps, features, edit_name, old, new = SHOTS[timeline]
        if name == "standing_wave_native":
            features = "phase-tracker expression-paths interference"
        elif name == "projectile_native":
            features = "expression-paths trail vectors replay"
        source = "examples" if project == "examples" else "perf/c11/library"
        folder = ROOT/source/timeline
        script = (folder/"native" if name in NATIVE_CUTS else folder)/"scene.py"
        try:
            evidence.require(script.read_text().count(old) == 1, f"stale edit: {name}")
            hashes = {str(p.relative_to(ROOT)): hashlib.sha256(p.read_bytes()).hexdigest() for p in _inputs(script)}
        except (OSError, ValueError) as exc:
            gaps[name] = str(exc) if isinstance(exc, ValueError) else type(exc).__name__
            continue
        split = "anchor" if project in evidence.ANCHORS else "development"
        shots.append(dict(name=name, family=family, project=project, asset_family=asset, split=split,
                          features=features.split(), frames=frames, fps=fps, script=str(script.relative_to(ROOT)),
                          inputs=hashes, input_sha256=evidence.digest(hashes), edit=edit_name,
                          edit_sha256=evidence.digest([hashes, old, new]), visual_match=None))
    counts = Counter(r["family"] for r in shots)
    return dict(shots=shots, gaps=gaps, projects=len({r["project"] for r in shots}),
                asset_families=len({r["asset_family"] for r in shots}), by_family=counts,
                positions=sum(r["frames"] for r in shots), missing_families=[f for f in FAMILIES if not counts[f]])


def stage(shot, tmp):
    """Copy only the declared inputs, preserving the project root beside the script or above it."""
    for rel, expected in shot["inputs"].items():
        dest = tmp/rel
        dest.parent.mkdir(exist_ok=True, parents=True)
        shutil.copyfile(ROOT/rel, dest)
        evidence.require(hashlib.sha256(dest.read_bytes()).hexdigest() == expected, "input changed")
    return tmp/shot["script"]


def edit(shot, dest):
    name = shot["name"]
    old, new = SHOTS[NATIVE_CUTS.get(name, name)][-2:]
    source = dest.read_text()
    evidence.require(source.count(old) == 1, "stale revision fixture")
    dest.write_text(source.replace(old, new))


def _build(shot, dest, out, env, *, args=()):
    from palladion.ir import container, schema_fb as fb

    proc = subprocess.run([sys.executable, str(dest), *args, "--build", "--no-cache", "--out", str(out)],
                          env=env, cwd=ROOT, capture_output=True, timeout=180)
    evidence.require(proc.returncode != 4, "missing locked asset")
    evidence.require(proc.returncode == 0, f"scene build exit {proc.returncode}")
    report = json.loads((out/"report.json").read_text())
    job, = report["jobs"]
    evidence.require(job["job"] == "build" and job["ok"] is True and report["status"] == 0, "build failed")
    package = out/"scene.pldn"
    verified = json.loads(subprocess.check_output([IR, "verify", package], env=env))
    evidence.require(verified["package_hash"] == job["package_hash"], "wrong package")
    wire = container.read(package.read_bytes())
    pkg = fb.ScenePackage.GetRootAs(wire.ir, 0)
    comp = pkg.Composition()
    kinds = {k: name for name, k in vars(fb.NodeKind).items() if type(k) is int}
    nodes = Counter(kinds[comp.Nodes(i).KindType()] for i in range(comp.NodesLength()))
    raw = subprocess.check_output([IR, "keys", package, "--steps", "1"], env=env)
    rows = [json.loads(line) for line in raw.splitlines()]
    evidence.require(job["rate"] == [shot["fps"], 1] and job["frames"] == shot["frames"]
                     and [r["frame"] for r in rows] == list(range(shot["frames"])), "wrong timeline")
    keys = [r["frame_key"] for r in rows]
    return dict(package_hash=job["package_hash"], schema_version=pkg.SchemaVersion(),
                positions=len(keys), nodes=nodes, blobs=pkg.BlobsLength(),
                key_digest=evidence.digest(keys), distinct=len(set(keys)),
                runs=1+sum(a != b for a, b in zip(keys, keys[1:]))), keys


@contextmanager
def private_build(shot):
    """Use a short socket path and stop only the daemon started for this shot."""
    with tempfile.TemporaryDirectory(prefix="c11-lib-", dir="/tmp") as tmp:
        root = Path(tmp)
        rt = root/"rt"
        rt.mkdir(mode=0o700)
        env = dict(os.environ, PALLADION_RUNTIME_DIR=str(rt), PALLADION_CACHE_DIR=str(root/"cache"),
                   PALLADION_DAEMON=str(BIN/"palladiond"), PALLADION_DAEMON_IDLE_EXIT="60",
                   PALLADION_SELF_CHECK="1")
        dest = stage(shot, root)
        try:
            yield root, dest, env
        finally:
            if any(rt.glob("palladiond-*.sock")):
                subprocess.run([BIN/"palladion", "daemon", "stop", "--wait", "30"], env=env,
                               cwd=ROOT, capture_output=True, timeout=60, check=True)


def check(shot, *, edits, retention=False):
    with private_build(shot) as (root, dest, env):
        first, a = _build(shot, dest, root/"first", env)
        result = dict(first=first)
        if edits or retention:
            edit(shot, dest)
            result["edit"], b = _build(shot, dest, root/"edit", env)
            changes = [i for i, (x, y) in enumerate(zip(a, b, strict=True)) if x != y]
            evidence.require(changes, "edit changed no picture keys")
            if retention:
                if __package__:
                    from .retention import study
                else:
                    from retention import study
                result["retention"] = study(a, b)
                if shot["name"] == "vertex_form":
                    # The main late edit protects the prefix by construction.
                    # Retiming only the opening reveal preserves a long suffix.
                    early = stage(shot, root/"early-src")
                    old = 'drawn.animate(run_time=1.4, key="draw")'
                    new = 'drawn.animate(run_time=1.4, key="draw", rate_func=palladion.linear)'
                    source = early.read_text()
                    evidence.require(source.count(old) == 1, "stale early edit")
                    early.write_text(source.replace(old, new))
                    info, c = _build(shot, early, root/"early", env)
                    diff = [i for i, (x, y) in enumerate(zip(a, c, strict=True)) if x != y]
                    evidence.require(diff, "early edit changed no picture keys")
                    result["early_draw"] = dict(edit=info, first=diff[0], last=diff[-1], changed=len(diff),
                                                edit_sha256=evidence.digest([shot["inputs"], old, new]),
                                                retention=study(a, c))
            result["revision"] = dict(changed=len(changes), first=changes[0], last=changes[-1],
                                      shared_distinct=len(set(a) & set(b)), new_distinct=len(set(b)-set(a)))
        return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("names", nargs="*", help="shot names (default: all)")
    parser.add_argument("--check", action="store_true", help="build and verify packages and evaluate every frame")
    parser.add_argument("--edits", action="store_true", help="also build revisions (implies --check)")
    parser.add_argument("--retention", action="store_true", help="simulate whole-picture budgets (implies --edits)")
    args = parser.parse_args()
    data = catalog(args.names or list(SHOTS))
    data.update(provenance="CPU inputs only; no rendering, visual match or delivery timing")
    if args.check or args.edits or args.retention:
        for shot in data["shots"]:
            try:
                shot["cpu"] = check(shot, edits=args.edits, retention=args.retention)
            except (OSError, ValueError, subprocess.SubprocessError) as exc:
                data["gaps"][shot["name"]] = str(exc) if isinstance(exc, ValueError) else type(exc).__name__
    print(json.dumps(data, indent=2))
    sys.exit(int(bool(data["gaps"])))
