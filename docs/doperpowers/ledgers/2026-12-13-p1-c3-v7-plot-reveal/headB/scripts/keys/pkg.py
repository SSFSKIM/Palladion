"""SUPPORTED keys (C3 V7 head B, thirtieth landing): each examples/SUPPORTED scene's wire and package in one tree.
Run from the tree's root under its tools/env, with PYTHONPATH, PALLADION_DAEMON and PALLADION_TYPESET_TOOL naming the
tree's own SDK, palladiond and pld-measure.
    pkg.py compile <out> <label>                 compiles each scene's wire as supported_wires.py does (scene.py run
                                                 from the tree's root, `_to_wire(None)`, measured by pld-measure), and
                                                 builds its package through the tree's palladiond
    pkg.py package <out> <label> <info label>    builds <out>/<label>_<name>.wire's package through the tree's
                                                 palladiond, with the blob store the <info label> compile recorded
Writes <out>/<label>_<name>.{wire,pldn,json}. The daemon runs under a private runtime directory made here, is stopped
and the directory removed before this exits (path_reveal.py's way)."""
import hashlib
import json
import os
import runpy
import shutil
import sys
import tempfile
from pathlib import Path

MODE, OUT, LABEL = sys.argv[1], Path(sys.argv[2]).resolve(), sys.argv[3]
ROOT = Path.cwd()
names = list(dict.fromkeys(line.split()[0] for line in (ROOT / "examples" / "SUPPORTED").read_text().splitlines()
                           if line.strip() and not line.startswith("#")))
items = []  # (name, wire bytes, blob info)
if MODE == "compile":
    from palladion.mobject import using_measure_provider
    from palladion.tex.structure import TypesetToolProvider, typeset_tool

    exe = typeset_tool()
    assert exe, "no pld-measure: set PALLADION_TYPESET_TOOL"
    with using_measure_provider(TypesetToolProvider(exe)):
        for name in names:
            sys.argv = [str(ROOT / "examples" / name / "scene.py")]
            # The scene's lock directory and project are named from the script Python was started on
            # (palladion.core.invocation.scene_script): while it compiles, that is the scene's own scene.py,
            # as when `python3 examples/<name>/scene.py` runs it. BuildInfo's script is named from sys.argv[0].
            main = sys.modules["__main__"]
            own = main.__file__
            main.__file__ = str((ROOT / "examples" / name / "scene.py").resolve())
            try:
                ns = runpy.run_path(str(Path("examples") / name / "scene.py"), run_name="supported_example")
                scene = ns["scene"] if "scene" in ns else ns["build"]()
                wire = scene._to_wire(None)
            finally:
                main.__file__ = own
            core = getattr(scene, "core", scene)
            store = getattr(scene, "selected_blob_store", None)
            info = {"needs_blobs": bool(core.blobs), "blob_root": str(store.root) if store is not None else None}
            items.append((name, wire, info))
elif MODE == "package":
    other = sys.argv[4]
    for name in names:
        info = json.loads((OUT / f"{other}_{name}.json").read_text())["blobs"]
        items.append((name, (OUT / f"{LABEL}_{name}.wire").read_bytes(), info))
else:
    raise SystemExit(f"pkg.py: unknown mode {MODE}")

from palladion.runner import Runner  # noqa: E402

runtime = tempfile.mkdtemp(prefix="pkk", dir="/tmp")
os.environ["PALLADION_RUNTIME_DIR"] = runtime
failed = []
try:
    for name, wire, info in items:
        (OUT / f"{LABEL}_{name}.wire").write_bytes(wire)
        package = OUT / f"{LABEL}_{name}.pldn"
        runner = Runner(out=OUT, stem=f"{LABEL}_{name}", project=ROOT,
                        blob_root=Path(info["blob_root"]) if info["blob_root"] else None,
                        needs_blobs=info["needs_blobs"])
        ok = runner.build(wire, package)
        job = runner.report["jobs"][-1]
        row = {"scene": name, "label": LABEL, "mode": MODE, "tree": str(ROOT), "ok": ok, "blobs": info,
               "wire_bytes": len(wire), "wire_sha256": hashlib.sha256(wire).hexdigest(),
               "package_sha256": hashlib.sha256(package.read_bytes()).hexdigest() if ok else None,
               "frames": job.get("frames"), "build": job}
        (OUT / f"{LABEL}_{name}.json").write_text(json.dumps(row, default=str))
        print(json.dumps({k: row[k] for k in ("scene", "label", "ok", "wire_bytes", "frames", "package_sha256")}),
              flush=True)
        if not ok:
            failed.append(f"{name}: {job}")
        if runner.client is not None:
            try:
                runner.client.close()
            except Exception:  # noqa: BLE001
                pass
finally:
    try:
        from palladion.client import Client

        Client().stop(wait=10)
    except Exception as e:  # noqa: BLE001
        failed.append(f"stopping its palladiond failed: {e!r}")
    shutil.rmtree(runtime, ignore_errors=True)
if failed:
    raise SystemExit("\n".join(failed))
