"""The wide set: is what our authors can make as good as the films people watch, in every field? See wide.md.

    python3 -B -m perf.c11.wide pool TITLES                        # once: from each channel's list of films, FIELD.CHANNEL.tsv: id, seconds, views, title
    python3 -B -m perf.c11.wide pairs ROUND_DIRECTORY OURS JUDGES    # OURS/FIELD-{1,2,3}.png are a quarter, half and three quarters through each author's shot
    python3 -B -m perf.c11.wide draw TREE DIRECTORY --hosts HOST ... [--count 12] [--kept ROUND]    # the films of a round, and a directory for each author

A round lies in wide/ROUND/ once it is read: round.json, and for each film its author's script and report. Until then nobody who builds hears its films."""
import argparse
from hashlib import sha256
import json
from pathlib import Path
import re
import subprocess

from . import unseen_writers
from .evidence import require

HERE = Path(__file__).with_name("wide")
# A field's channels, and what a title must have where a channel makes films of every field.
FIELDS = dict(
    life_and_the_body=(["kurzgesagt"], r"virus|cell|bod(y|ies)|brain|immun|bacteri|cancer|blood|sleep|gene|evol|disease|parasite|alcohol|smok|loneliness|sick|vaccin|fat|weight|infect|plague|bone|heart|muscle|breath|hormone|pregnan|death|heal"),
    medicine=(["nucleusmedicalmedia"], None),
    machines=(["JaredOwen", "animagraffs"], None),
    buildings_and_cities=(["JaredOwen", "animagraffs", "TEDEd", "kurzgesagt"], r"tower|building|bridge|house|stadium|cit(y|ies)|castle|cathedral|pyramid|elevator|dam\b|canal|tunnel|station|temple|skyscraper|statue|colosseum"),
    earth_and_weather=(["MinuteEarth", "NASAGoddard"], r"earth|weather|climate|rain|storm|hurricane|ocean|river|mountain|island|volcan|ice|snow|cloud|wind|tornado|forest|tree|desert|wave|sea|lightning|soil|rock|lake|water|carbon|fire"),
    astronomy=(["melodysheep", "NASAGoddard", "kurzgesagt"], r"universe|star|planet|galax|moon|sun\b|solar|black hole|mars|space|orbit|cosm|asteroid|comet|jupiter|saturn|neptun|venus|neutron|supernova|nebula|time"),
    chemistry=(["fuseschool", "TEDEd"], r"chemistry|molecul|atom|acid|metal|reaction|bond|plastic|soap|crystal|element|periodic|ions?\b|oxid|salt"),
    physics=(["ScienceClicEN", "minutephysics"], None),
    mathematics=(["3blue1brown"], None),
    mathematics_in_space=(["ThinkTwiceLtu"], None),
    history=(["OverSimplified", "KingsandGenerals"], None),
    data_and_places=(["MetaBallStudios", "CGPGrey"], None),
    music=(["smalin"], None),
    language_and_letters=(["NativLang"], None),
    food=(["TEDEd", "MinuteEarth", "kurzgesagt"], r"food|eat|cook|bread|cheese|chocolate|coffee|tea\b|sugar|salt|milk|egg|meat|fruit|banana|rice|spic|pepper|diet|vitamin|kitchen|butter|wine|beer|taste|corn|potato"),
    animals_and_people=(["TEDEd", "MinuteEarth"], r"cat|dog|bird|horse|whale|elephant|penguin|animal|spider|octopus|bee|butterfl|shark|snake|people|child|dance|myth|legend|king|queen|woman|man\b"),
    drawn_and_strange=(["alanbecker", "BlenderStudio"], None))
SPATIAL, FLAT = {"mathematics_in_space"}, {"mathematics"}  # what the field says of its form already
NOT_A_FILM = r"\blogs?\b|trailer|breakdown|showcase|teaser|secret|exclusive|q ?& ?a|\blive\b|behind the|making of|announce|merch|podcast|compilation|reupload|preview|update|course|tutorial|interview|patreon|livestream|members|basics of business"
HELD_OUT = r"photoelectric|black ?body|unit circle|dis[ck]s? (method|integration)|\bamc\b"
BRIEF = """You are making eight seconds of film with Palladion, an animation library driven from Python. You haven't seen it before; its guide is written for that.

**The film they are from:** a film called "{title}".
**The shot:** eight seconds, 60 frames a second, 16:9, silent.{form}

Make the best eight seconds you can: the moment of that film that you would put into its trailer. What it shows and in which style is yours to decide. It will lie beside eight seconds of the best films that people watch on such a subject, and somebody who makes films for a living will say which of the two they would rather have made. Look at your pictures often, at moments all through the shot and at neighbouring frames, and keep going until you wouldn't change anything a viewer would notice.

**What you may read:** `docs/authoring.md` (start there), the docstrings of `python/palladion/`, and `examples/`. Nothing else in the repository, its history or its other checkouts: not `perf/`, `docs/doperpowers/`, `tests/` or anything of other sessions. Assets: whatever you draw or build in code yourself, and what the repository's `examples/` ship. No downloads, and don't look the film up.

**How you run it:** write `{dir}/scene.py` on this machine. Nothing is rendered here; `{dir}/run` copies the directory to a build host, runs a command of the guide there on its processors, and brings the pictures back into `{dir}/out/`:

    {dir}/run preview scene.py --at 1.5              # the full-size picture at 1.5 s, and a contact sheet of the whole shot
    {dir}/run preview scene.py --at 6 --no-sheet     # only the picture
    {dir}/run python3 scene.py --strip 90-130 --lint --out out    # neighbouring frames, to judge a movement; and what the checker says

The finished file is made by someone else, so leave `--encode` out.

Open the pictures with Read. If the library refuses something or a picture is wrong for a reason you can't find in the guide, find another way to show it. Don't change the library.

**When it's done,** write `{dir}/report.md`, under 250 words: what the shot shows; **what you would have shown if you could and didn't**, each with what stopped you: the message you got, or that the guide has nothing for it; what you had to fake or compute yourself; and what still looks poor to you. Leave `scene.py` final."""
FORM = " It is three-dimensional, or mixes drawn and three-dimensional."


def films(titles):
    """{field: its films, the better-seen half of what its channels have}, from each channel's list."""
    out = {}
    for field, (channels, words) in FIELDS.items():
        rows = []
        for channel in channels:
            file, = [p for p in titles.iterdir() if p.name.split(".")[1:] == [channel, "tsv"]]
            own = []
            for line in file.read_text().splitlines():
                key, seconds, views, title = line.split("\t", 3)
                if views.isdigit() and seconds.replace(".", "").isdigit() and 60 <= float(seconds) <= 5400 and not re.search(NOT_A_FILM+"|"+HELD_OUT, title, re.I):
                    own.append((int(views), dict(id=key, channel=channel, title=title)))
            own.sort(key=lambda r: -r[0])
            rows += [r for _, r in own[:len(own)//2] if not words or re.search(r"\b("+words+")", r["title"], re.I)]
        require(len(rows) >= 8, f"{field} has {len(rows)} films")
        out[field] = rows
    return out


def lot(tree, *said):
    return sha256("\0".join((tree, *said)).encode()).hexdigest()


def drawn(pool, tree, count, kept=None):
    """`count` fields by lot and of each the film that the lot puts first; every second one that leaves the choice is three-dimensional. Of the round before, two of three stay."""
    stay = {}
    if kept:
        order = sorted(kept, key=lambda f: lot(tree, "stay", f))
        stay = {f: kept[f] for f in order[:round(len(order)*2/3)]}
    fields = sorted((f for f in pool if f not in stay), key=lambda f: lot(tree, "field", f))[:count-len(stay)]
    out, spatial = dict(stay), False
    for f in fields:
        out[f] = dict(min(pool[f], key=lambda r: lot(tree, f, r["title"])))
        if f in SPATIAL or f in FLAT:
            out[f]["spatial"] = f in SPATIAL
        else:
            spatial = not spatial
            out[f]["spatial"] = spatial
    return out


def plain(title):
    """The film's name without its channel, its year, its part or its speaker."""
    return re.split(r" \| | - (?=[A-Z][a-zé]+ [A-Z])| [-–]+ (?:OverSimplified|by |History of)|\s+\((?:Part|Updated|Recap)", re.sub(r"^\d{4} - ", "", title))[0].strip()


def stage(tree, directory, hosts, count, kept=None):
    chosen = drawn(json.loads((HERE/"pool.json").read_text()), tree, count, kept)
    directory.mkdir(parents=True)
    for k, (field, film) in enumerate(sorted(chosen.items(), key=lambda f: not f[1]["spatial"])):
        at = directory/field
        at.mkdir()
        brief = BRIEF
        for key, said in dict(title=plain(film["title"]), form=FORM if film["spatial"] else "", dir=at).items():
            brief = brief.replace("{"+key+"}", str(said))
        for file, said in (("brief.txt", brief), (".host", hosts[k % len(hosts)]), ("run", unseen_writers.RUN)):
            (at/file).write_text(said.rstrip("\n")+"\n")
        (at/"run").chmod(0o755)
    (directory/"round.json").write_text(json.dumps(dict(tree=tree, films=chosen), indent=1, ensure_ascii=False)+"\n")
    return chosen


# ---------------------------------------------------------------- the judges' pictures
JUDGE = """Thirty years of films for people who want to understand or enjoy something: you have made them, and you have hired the people who make them. Below {dir} are {count} pairs of short films, each by its subject. Of each film you see three moments, a quarter, half and three quarters through: pair-NN/A1.jpg to A3.jpg are of the one, B1.jpg to B3.jpg of the other. subjects.txt says what each pair is about. You may recognise a film; judge by what you see, and guess at nobody's origin.

Look at every picture (open each with Read, all six of a pair before you write about it). Then write {out}, a JSON list with one object for each pair:
- "pair": its number
- "rather": "A" or "B", the one you would rather have made, for its pictures
- "other": how far the other one is behind it: "level" (as good, another taste), "nearly" (a day's work would do), "clearly"
- "A_lacks", "B_lacks": for each the first thing that you would send its makers back for, concrete enough to act on: what, and where in which picture. One sentence.
- "A_best", "B_best": the best thing in each. Half a sentence.
Be as strict as with a film that has your name on it. Read nothing else on this machine, start no other agents, and message nobody. Your last message: "done"."""


def real(film, to):
    """Three moments of a public film, as its page has them: a quarter, half and three quarters through."""
    for k in (1, 2, 3):
        for name in (f"maxres{k}", f"hq{k}"):
            at = to.with_name(f"{to.name}{k}.jpg")
            if subprocess.run(["curl", "-sf", "-o", at, f"https://i.ytimg.com/vi/{film['id']}/{name}.jpg"]).returncode == 0 and at.stat().st_size > 3000:
                break
        else:
            raise SystemExit(f"no picture {k} of {film['id']}")


def like(picture, model, to):
    """Our picture as large as the real film's, and as strongly compressed."""
    size = subprocess.run(["ffprobe", "-v", "error", "-show_entries", "stream=width,height", "-of", "csv=p=0:s=x", model], check=True, capture_output=True, text=True).stdout.strip()
    for q in range(2, 16):
        subprocess.run(["ffmpeg", "-nostdin", "-v", "error", "-y", "-i", picture, "-vf", f"scale={size.replace('x', ':')}:flags=lanczos", "-q:v", str(q), "-pix_fmt", "yuvj420p", to], check=True)
        if to.stat().st_size <= 1.3*model.stat().st_size:
            break


def pairs(directory, ours, judges, more=2):
    """JUDGES/pair-NN/{A,B}{1,2,3}.jpg and subjects.txt; which side is whose goes beside the directory, for nobody to find in it."""
    said = json.loads((directory/"round.json").read_text())
    tree, chosen = said["tree"], said["films"]
    pool = json.loads((HERE/"pool.json").read_text())
    rows = [(f, "ours", film) for f, film in chosen.items()]
    for f in sorted(chosen, key=lambda f: lot(tree, "two real ones", f))[:more]:  # real films both: how strict the judges are
        others = sorted((r for r in pool[f] if r["id"] != chosen[f]["id"]), key=lambda r: lot(tree, "two real ones", r["title"]))
        rows.append((f, others[0], others[1]))
    rows.sort(key=lambda r: lot(tree, "order", r[0], str(r[1] == "ours")))
    judges.mkdir(parents=True)
    key, subjects = [], []
    for n, (field, one, other) in enumerate(rows, 1):
        at = judges/f"pair-{n:02}"
        at.mkdir()
        first = "AB"[int(lot(tree, "side", str(n)), 16) % 2]
        second = "BA"["AB".index(first)]
        real(other, at/second)
        if one == "ours":
            for k in (1, 2, 3):
                like(ours/f"{field}-{k}.png", at/f"{second}{k}.jpg", at/f"{first}{k}.jpg")
        else:
            real(one, at/first)
        key.append(dict(pair=n, field=field, **{first: one if one == "ours" else one["title"], second: other["title"]}))
        subjects.append(f"{n:02}  {plain(other['title']) if one == 'ours' else field.replace('_', ' ')}")
    (judges/"subjects.txt").write_text("\n".join(subjects)+"\n")
    judges.with_name(judges.name+"-key.json").write_text(json.dumps(key, indent=1, ensure_ascii=False)+"\n")
    return key


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    do = p.add_subparsers(dest="do", required=True)
    do.add_parser("pool").add_argument("titles", type=Path)
    j = do.add_parser("pairs")
    for name in ("directory", "ours", "judges"):
        j.add_argument(name, type=Path)
    d = do.add_parser("draw")
    d.add_argument("tree")
    d.add_argument("directory", type=Path)
    d.add_argument("--hosts", nargs="+", required=True)
    d.add_argument("--count", type=int, default=12)
    d.add_argument("--kept", help="the round before, of which two films in three stay")
    a = p.parse_args()
    if a.do == "pool":
        HERE.mkdir(exist_ok=True)
        pool = films(a.titles)
        (HERE/"pool.json").write_text(json.dumps(pool, indent=0, ensure_ascii=False)+"\n")
        print(*(f"{f}: {len(r)}" for f, r in pool.items()), sep="\n")
    elif a.do == "pairs":
        print(len(pairs(a.directory, a.ours, a.judges)), "pairs")
    else:
        for field, film in stage(a.tree, a.directory.resolve(), a.hosts, a.count, a.kept and json.loads((HERE/a.kept/"round.json").read_text())["films"]).items():
            print(field, "3D" if film["spatial"] else "", plain(film["title"]), sep="\t")
        for host in a.hosts:
            unseen_writers.set_up(host)
