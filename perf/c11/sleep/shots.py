"""shots.py [--frame] [--runs N]: C11's film as one scene, against its shots as scenes of their own, each built by its own clean
process: one shot after another, one alone (what an edit would cost), and all at once."""
import json, os, statistics as S, sys, threading, time
argv = sys.argv[1:]
sys.argv = ["drive.py", "--scenes", "", *argv]
exec(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "drive.py")).read().split("\ntry:\n")[0].replace("Path(__file__).resolve().parents[3]", repr(os.getcwd()) + " and Path(os.getcwd())"))
try:
    dst = tmp / "film"; subprocess.run([sys.executable, "-m", "perf.c11.film", "stage", str(dst)], cwd=ROOT, check=True); (dst / ".git").mkdir()
    plan = json.loads((dst / "film.json").read_text())["shots"]; m = lambda rows, k: S.median(r.get(k, 0) for r in rows)
    def edit(p, k):  # one line that changes nothing, so that the text is new
        t = p.read_text().split("\n_edit = ")[0]; return [(p, t + f"\n_edit = {k}\n")]
    k = 0; run(dst / "scene.py", 300, False); alone = {}
    film = [run(dst / "scene.py", 300, False) for _ in range(o.runs)]
    print(f"one scene: picture {m(film, 'picture'):.0f}  script {m(film, 'script'):.0f}  compile {m(film, 'compile'):.0f}  build {m(film, 'build'):.0f}  frame {m(film, 'frame'):.0f}", flush=True)
    for p in plan:
        s = dst / p["script"]; run(s, round(p["frames"] / 60), False); rows = [run(s, round(p["frames"] / 60), False) for _ in range(o.runs)]; alone[p["name"]] = rows
        print(f"  {p['name']:24s} {p['frames']/30:5.0f} s  picture {m(rows, 'picture'):5.0f}  script {m(rows, 'script'):4.0f}  compile {m(rows, 'compile'):4.0f}  build {m(rows, 'build'):4.0f}  frame {m(rows, 'frame'):4.0f}", flush=True)
    each = [m(r, "picture") for r in alone.values()]
    print(f"shots alone: median {S.median(each):.0f}, dearest {max(each):.0f}, one after another {sum(each):.0f}")
    whole = []
    for _ in range(o.runs):
        t = time.perf_counter(); th = [threading.Thread(target=run, args=(dst / p["script"], 1, False)) for p in plan]
        for x in th: x.start()
        for x in th: x.join()
        whole.append(1e3 * (time.perf_counter() - t))
    print(f"all shots at once: {S.median(whole):.0f}")
finally:
    try: ask({"ask": "stop"})
    except OSError: pass
    subprocess.run([str(E.PALLADION), "daemon", "stop"], env=env, capture_output=True); base.wait(5)
    shutil.rmtree(tmp, ignore_errors=True); shutil.rmtree(rt, ignore_errors=True)
