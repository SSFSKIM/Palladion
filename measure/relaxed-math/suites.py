"""The suites that Metal's two checking tools stop, by the API's checks alone, a build at a time: suites.py NAMES_FILE OUT CHECKOUT... From a checkout's root, in tools/env.
A case that ends its program is named and left out, and the rest runs on."""
import json, os, re, subprocess, sys
from pathlib import Path
names, out, found = Path(sys.argv[1]).read_text().split(), Path(sys.argv[2]), {}
out.mkdir(parents=True, exist_ok=True)
for checkout in map(Path, sys.argv[3:]):
    tests = json.loads(subprocess.run(["ctest", "--test-dir", checkout / "build/release", "--show-only=json-v1"], capture_output=True, text=True, check=True).stdout)["tests"]
    for t in tests:
        if t["name"] not in names or "command" not in t: continue
        props = {p["name"]: p["value"] for p in t["properties"]}
        env = os.environ | dict(e.split("=", 1) for e in props.get("ENVIRONMENT", []))
        env |= {"MTL_DEBUG_LAYER": "1", "MTL_SHADER_VALIDATION": "0", "MTL_DEBUG_LAYER_ERROR_MODE": "assert", "PALLADION_GPU_API_VALIDATION_ONLY": "1", "PALLADION_REQUIRE_GPU": "1"}
        bad, ended = [], []
        for turn in range(12):
            log = out / f"{t['name']}-{checkout.name}-{turn}.log"
            try:
                with log.open("w") as f: code = subprocess.run(t["command"] + (["--gtest_filter=-" + ":".join(ended)] if ended else []), cwd=props.get("WORKING_DIRECTORY"), env=env, stdout=f, stderr=f, timeout=600).returncode
            except subprocess.TimeoutExpired: code = "600 s"
            text = log.read_text(errors="replace"); bad += re.findall(r"^\[  FAILED  \] (\S+\.\S+?),? .*\(\d+ ms", text, re.M)
            if re.search(r"^\[==========\] \d+ tests? .* ran", text, re.M): break
            last = re.findall(r"^\[ RUN      \] (\S+)", text, re.M)
            if not last or last[-1] in ended: ended.append(f"(no case: {code})"); break
            ended.append(last[-1])
        passed = len(re.findall(r"^\[       OK \]", text, re.M))
        found.setdefault(t["name"], {})[checkout.name] = (sorted(set(bad)), ended, passed)
for name in names:
    rows = found.get(name, {}); same = len({json.dumps(r[:2]) for r in rows.values()}) == 1 and len(rows) == len(sys.argv) - 3
    print(name, "THE SAME IN EVERY BUILD" if same else "DIFFERENT", {k: {"failed": v[0], "ended the program": v[1], "passed": v[2]} for k, v in rows.items()})
