"""People out of words, in two steps with a look between them.

    python3 tools/people/figure.py draw people.toml [name ...]          four pictures of each, side by side, in some two minutes
    python3 tools/people/figure.py make people.toml name=2 [other=4]    the figure from the picture that you choose, in some eight minutes

`people.toml` says who they are, as one tells it to a painter:

    [keeper]            # a name that is nobody else's: the figures of all casts lie in one folder on the machines
    face = "a lighthouse keeper of about sixty with a grey beard, ..."   # who it is: age, face, eyes, hair
    wear = "a dark blue wool jacket, ..."                                # what they have on, down to the shoes
    style = "film"      # film (an animated film's figure), party (a caricature), real, or a sentence of your own
    age = 60            # in years
    man = true          # the body under the clothes; false for a woman, 0.5 between them
    height = 1.78       # in metres, as it stands in the scene
    weight = 0.5        # 0 thin to 1 stout (a number needs its 0 before the point)

What comes out: `<name>/`, a folder that `palladion.Figure("<folder>")` opens, with its card, and two sheets of what it can do, faces and poses. A
body that is seen in every scene is worth a second picture; try `--seeds 5,6,7,8` for four others.

It works on two machines, by ssh: one with a card (`PEOPLE_CARD`, ComfyUI and the models under ~/pbw, jobs through ~/bin/l4-run) and one with
processors (`PEOPLE_HOST`, this folder and MakeHuman's parts under ~/pbw)."""
from __future__ import annotations

import argparse
import json
import os
import shlex
import subprocess
import sys
import time
import tomllib
from pathlib import Path

HERE = Path(__file__).resolve().parent
CARD, HOST = os.environ.get("PEOPLE_CARD", "palladion-l4-spot"), os.environ.get("PEOPLE_HOST", "palladion-eng3")
OUT = Path(os.environ.get("PEOPLE_OUT", "people")).resolve()


def run(*what, host=None, quiet=False, **how):
    """One command, here or over there; its output as text."""
    what = ["ssh", host, " ".join(what)] if host else [str(x) for x in what]
    r = subprocess.run(what, capture_output=True, text=True, **how)
    if r.returncode and not quiet:
        sys.exit(f"{' '.join(what)[:300]}\n{(r.stdout + r.stderr)[-3000:]}")
    return r.stdout + r.stderr


def on_card(name, minutes, command, beside="--cores 4 --gb 20 --gpu", retry=2):
    """A job of the card's machine in line with everybody's; `beside`: what it uses, where that leaves room for others."""
    ahead = os.environ.get("PEOPLE_AHEAD", "")  # what the machine's keeper allows: "--ahead 8"
    line = f"~/bin/l4-run {ahead} --name 'people: {name}' --limit {minutes} {beside} -- bash -c 'cd ~/pbw && . venv/bin/activate && {command}'"
    for _ in range(retry):
        r = subprocess.run(["ssh", CARD, line], capture_output=True, text=True)
        if r.returncode != 75:  # the card was lost, to somebody else as a rule
            break
    if r.returncode:
        sys.exit(f"{command}\n{(r.stdout + r.stderr)[-3000:]}")
    return r.stdout


def said(t0, *what):
    print(f"{(time.time() - t0) / 60:5.1f} min ", *what, flush=True)


def subjects(path):
    who = tomllib.loads(Path(path).read_text())
    for n, w in who.items():
        if "face" not in w or "wear" not in w:
            sys.exit(f"{path}: [{n}] needs a `face`, who it is, and what they `wear`")
        w.setdefault("kind", "person")
        w.setdefault("style", "film")
    return who


def sent(path, who):
    """The words and the scripts over there; the words as `generate/pictures.py` reads them."""
    keep = ("kind", "style", "face", "wear", "near")
    styles = {f"own-{n}": w["style"] for n, w in who.items() if " " in w["style"]}
    rows = ["[styles]", *(f"{k} = {json.dumps(v)}" for k, v in styles.items())]
    for n, w in who.items():
        rows += [f"[{n}]", *(f"{k} = {json.dumps(f'own-{n}' if k == 'style' and ' ' in w[k] else w[k])}" for k in keep if k in w)]
    OUT.mkdir(parents=True, exist_ok=True)
    file = OUT / ".words.toml"
    file.write_text("\n".join(rows) + "\n")
    tag = "words-" + str(os.getpid())
    run("rsync", "-a", f"{HERE}/generate/", f"{CARD}:pbw/gen/")
    run("scp", "-q", file, f"{CARD}:pbw/tmp/{tag}.toml")
    file.unlink()
    return f"SUBJECTS=$HOME/pbw/tmp/{tag}.toml python3 gen/pictures.py"


def sheet(files, out, high=760, words=None):
    from PIL import Image, ImageDraw

    ims = [Image.open(f).convert("RGB") for f in files]
    ims = [i.resize((round(i.width * high / i.height), high)) for i in ims]
    page = Image.new("RGB", (sum(i.width for i in ims), high + 26), (30, 31, 34))
    x = 0
    for i, w in zip(ims, words or range(1, 99)):
        page.paste(i, (x, 26))
        ImageDraw.Draw(page).text((x + 8, 6), str(w), fill=(255, 255, 255))
        x += i.width
    page.save(out, quality=90)


def fetched(host, name, to):
    """The newest file over there whose name starts so."""
    path = run(f"ls -t {name} 2>/dev/null | head -1", host=host).strip()
    if not path:
        sys.exit(f"nothing was made: {name} on {host}")
    run("scp", "-q", f"{host}:{path}", to)
    return path


def draw(who, names, seeds, call, t0):
    said(t0, f"{len(names)} to draw, {len(seeds)} pictures each")
    on_card("pictures", 6, f"{call} draw --with klein --what figure --seeds {','.join(map(str, seeds))} {' '.join(names)}")
    for n in names:
        folder = OUT / "pictures" / n
        folder.mkdir(parents=True, exist_ok=True)
        files = []
        for s in seeds:
            files.append(folder / f"{s}.png")
            fetched(CARD, f"pbw/out/pictures/{n}-figure-klein-{s}_*.png", files[-1])
        sheet(files, OUT / f"{n}-pictures.jpg", words=seeds)
        said(t0, f"look at {OUT / f'{n}-pictures.jpg'} and choose: make ... {n}=<number>")


def make(who, picks, call, t0, fov):
    names = list(picks)
    run("rsync", "-a", "--exclude", "generate", f"{HERE}/", f"{HOST}:pbw/people/")
    for n, s in picks.items():
        if not (OUT / "pictures" / n / f"{s}.png").exists():
            sys.exit(f"{n}: there is no picture {s}; draw first")
        run("scp", "-q", OUT / "pictures" / n / f"{s}.png", f"{CARD}:pbw/tmp/{n}-figure.png")
    # In one job. First the same person near, as dressed: a face is too small a part of a whole figure to hold in a close shot. Then two shapes a
    # person, some two minutes for the figure and three for the head. They take 13 GB of the card: a small one alone, a large one beside others
    # (`PEOPLE_BESIDE="--cores 2 --gb 14 --gpu"`).
    near = {n: [OUT / "pictures" / n / f"{s}-near-{i}.png" for i in (1, 2, 3)] for n, s in picks.items()}
    new = [n for n in names if not near[n][0].exists()]
    for n in new:  # the drawer follows a cut round the head: of the whole figure it follows the distance too
        cut = OUT / "pictures" / n / f"{picks[n]}-cut.png"
        run("scp", "-q", OUT / "pictures" / n / f"{picks[n]}.png", f"{HOST}:pbw/pictures/{n}-figure.png")
        run(f"cd ~/pbw && bash venv.sh people/near_crop.py pictures/{n}-figure.png pictures/{n}-cut.png", host=HOST)
        run("scp", "-q", f"{HOST}:pbw/pictures/{n}-cut.png", cut)
        run("scp", "-q", cut, f"{CARD}:pbw/tmp/{n}-cut.png")
    rows = "; ".join(f"echo {n}.figure = \\\"$HOME/pbw/tmp/{n}-cut.png\\\"" for n in new)
    if new:
        run(f"({rows}) > pbw/tmp/picks-{os.getpid()}.toml", host=CARD)
    for n in names:
        if n not in new:
            run("scp", "-q", near[n][0], f"{CARD}:pbw/tmp/{n}-close.png")
    old = " ".join(f"out/meshes/{n}-figure-pixal3d-1*.glb out/meshes/{n}-close-pixal3d-1*.glb" for n in names) + "".join(f" out/pictures/{n}-close-from-figure-*.png" for n in new)
    beside = os.environ.get("PEOPLE_BESIDE", "")
    room = "--card-gb 14" if beside else ""
    of_whole, of_near = (f"python3 gen/meshes.py {room} {f'--fov {x}' if x else ''} --triangles {t} --texture 4096" for x, t in zip(fov, (100000, 200000)))
    first = f"{call} close {room} --from tmp/picks-{os.getpid()}.toml --seeds 1,2,3 {' '.join(new)} && " + "".join(f"cp out/pictures/{n}-close-from-figure-1_*.png tmp/{n}-close.png && " for n in new) if new else ""
    on_card("shapes", min(4 + 6 * len(names), 20), f"rm -f {old}; {first}{of_whole} {' '.join(f'tmp/{n}-figure.png' for n in names)} && {of_near} {' '.join(f'tmp/{n}-close.png' for n in names)}", beside)
    for n in names:
        for i, f in enumerate(near[n]):
            if n in new:
                fetched(CARD, f"pbw/out/pictures/{n}-close-from-figure-{i + 1}_*.png", f)
        sheet([f for f in near[n] if f.exists()], OUT / f"{n}-near.jpg")
    said(t0, "shapes made")
    going = {}
    for n in names:
        for what in ("figure", "close"):
            mesh = OUT / f".{n}-{what}.glb"
            fetched(CARD, f"pbw/out/meshes/{n}-{what}-pixal3d-1_*.glb", mesh)
            run("scp", "-q", mesh, f"{HOST}:pbw/meshes/{n}-{what}.glb")
            mesh.unlink()
        run("scp", "-q", OUT / "pictures" / n / f"{picks[n]}.png", f"{HOST}:pbw/pictures/{n}-figure.png")
        run("scp", "-q", near[n][0], f"{HOST}:pbw/pictures/{n}-close.png")
        w = who[n]
        numbers = f"--height {w.get('height', 1.7)} --age {w.get('age', 30)} --gender {float(w.get('man', .5))} --weight {w.get('weight', .5)}"
        going[n] = subprocess.Popen(["ssh", HOST, f"cd ~/pbw && bash venv.sh people/actor.py meshes/{n}-figure.glb meshes/{n}-close.glb fig/{n} {numbers} --picture pictures/{n}-close.png --whole-picture pictures/{n}-figure.png --wear {shlex.quote(' '.join(w['wear'].split()))} --who {shlex.quote(' '.join(w['face'].split()))}"], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    for n, p in going.items():
        log = p.communicate()[0]
        (OUT / f"{n}.log").write_text(log)
        if p.returncode:
            print(f"{n}: no figure came out; the end of {OUT / f'{n}.log'}:\n{log[-1200:]}")
            continue
        run("rsync", "-a", f"{HOST}:pbw/fig/{n}", f"{OUT}/")
        run(f"cd ~/pbw && ./run2 people/sheets.py $HOME/pbw/fig/{n} out/s_{n}.jpg", host=HOST)
        for k in ("faces", "poses"):
            run("scp", "-q", f"{HOST}:pbw/out/s_{n}-{k}.png", OUT / f"{n}-{k}.png")
        said(t0, f"{OUT / n} is a figure; {OUT / f'{n}-faces.png'} and -poses.png show what it does")


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("do", choices=("draw", "make")), a.add_argument("words"), a.add_argument("names", nargs="*")
    a.add_argument("--seeds", default="1,2,3,4"), a.add_argument("--fov", default="40,34", help="how many degrees wide the whole and the near picture are taken to be; 0,0 lets MoGe-2 say so (weights not for commercial use)")
    a = a.parse_args()
    t0, who = time.time(), subjects(a.words)
    call = sent(a.words, who)
    if a.do == "draw":
        return draw(who, a.names or list(who), [int(s) for s in a.seeds.split(",")], call, t0)
    make(who, {n: int(s) for n, s in (x.split("=") for x in a.names)}, call, t0, [float(x) for x in a.fov.split(",")])


if __name__ == "__main__":
    main()
