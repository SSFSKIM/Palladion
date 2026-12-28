"""The wide set: is what our authors can make as good as the films people watch, in every field? See wide.md.

    python3 -B -m perf.c11.wide pool TITLES                        # once: from each channel's list of films, FIELD.CHANNEL.tsv: id, seconds, views, title
    python3 -B -m perf.c11.wide works TITLES                       # once, the same for the kinds of shot: works.json, the films of each channel
    python3 -B -m perf.c11.wide moments READINGS OURS              # from the finished files, READINGS/**/FIELD/master.mp4: OURS/FIELD-{1,2,3}.png, a quarter, half and three quarters through
                                                                  # each author's shot, and OURS/strips/FIELD-{1,2}.jpg, eight neighbouring frames where the picture changes most
    python3 -B -m perf.c11.wide pairs ROUND_DIRECTORY OURS JUDGES    # what the judges of pictures see
    python3 -B -m perf.c11.wide best ROUND_DIRECTORY OURS THEIRS JUDGES    # from the second round on: ours beside eight seconds of free films at their best, in motion too. OURS and THEIRS
                                                                         # are `moments --slow` of ours and of the cuts that free.json names, FIELD-1 and FIELD-2
    python3 -B -m perf.c11.wide draw TREE DIRECTORY --hosts HOST ... [--kinds 8] [--subjects 4] [--kept ROUND]    # the films of a round, and a directory for each author

A round lies in wide/ROUND/ once it is read: round.json, and for each film its author's script and report. Until then nobody who builds hears its films."""
import argparse
from fractions import Fraction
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
SPATIAL, FLAT = {"mathematics_in_space", "acting", "creature"}, {"mathematics", "acting_drawn"}  # what the field says of its form already
# From the third round on, films that aren't about a subject. Channels, and what a title must have to be such a film:
A_STORY = r"(3D|animated|animation)\b.{0,20}\bshort\b|open movie"
WORKS = dict(CGMeetup=A_STORY, TheCGBros=A_STORY, BlenderStudio=A_STORY, gobelins=A_STORY, thelineanimation=None, ordinaryfolk=None, TerritoryStudio=None,
    Apple=r"introducing|new\b|meet|hello|design|macbook|iphone|airpods", BangOlufsen=None, teenageengineering=r"introduc|OP\W.*overview", MaxCooperMax=None, beeple=None, cyriak=None)
SHORTS, DRAWN = ["CGMeetup", "TheCGBros", "BlenderStudio"], ["gobelins", "thelineanimation"]
# A kind of shot: whose films it can be from, and what its author is told of it.
KINDS = dict(
    acting=(SHORTS, "The shot is acting: we are near enough to read a face and a body. Somebody wants something, and within these eight seconds what they feel changes."),
    acting_drawn=(DRAWN, "The shot is acting, and it is drawn: we are near enough to read a face and a body. Somebody wants something, and within these eight seconds what they feel changes."),
    action=(SHORTS+DRAWN, "The shot is action: a whole body moves with all its weight, in a chase, a leap, a fight, a fall or a dance."),
    creature=(SHORTS, "The shot is a creature, an animal or something that never lived, near enough to see its skin, fur, feathers or scales. It is alive and does something."),
    effect=(SHORTS+DRAWN, "The shot is an effect: something burns, breaks, floods, explodes, melts or is conjured, and that is what one looks at."),
    world=(SHORTS+DRAWN, "The shot is a place: we travel through it or over it, and after eight seconds know what it is like to be there, its size, its weather and its light."),
    motion_design=(["ordinaryfolk", "TerritoryStudio"], "The shot is motion design: type, marks, shapes or the screens of a machine that turn into one another in time, as if to a beat."),
    product=(["Apple", "BangOlufsen", "teenageengineering"], "The shot is from a product film: a thing that somebody could buy, shown so that one wants it, for its form, its materials and how light goes over it. It needn't be that maker's own thing."),
    abstract=(["MaxCooperMax", "beeple", "cyriak"], "The shot is from a music video without a story: form, colour and movement carry it."))
STORIES = {"acting", "acting_drawn", "action", "creature", "effect", "world"}  # their authors are told what a film's makers say of it
NOT_A_FILM = r"\blogs?\b|trailer|breakdown|showcase|teaser|secret|exclusive|q ?& ?a|\blive\b|behind the|making of|announce|merch|podcast|compilation|reupload|preview|update|course|tutorial|interview|patreon|livestream|members|basics of business"
NO_WORK = NOT_A_FILM+r"|live.action|reels?\b|setup|censored|montage|\bCEO\b|cutdown|\bhow to\b|jingle|concept|process\b|\bWIP\b|unboxing|webinar|conference|festival|\bwe made\b|speedrun|animatic|music by|\bdemo\b|bande.annonce"
HELD_OUT = r"photoelectric|black ?body|unit circle|dis[ck]s? (method|integration)|\bamc\b"
BRIEF = """You are making eight seconds of film with Palladion, an animation library driven from Python. You haven't seen it before; its guide is written for that.

**The film they are from:** a film called "{title}".
**The shot:** eight seconds, 60 frames a second, 16:9, silent.{form}

Make the best eight seconds you can: the moment of that film that you would put into its trailer. What it shows and in which style is yours to decide. It will lie beside eight seconds of the best films that people watch on such a subject, and somebody who makes films for a living will say which of the two they would rather have made. Look at your pictures often, at moments all through the shot and at neighbouring frames, and keep going until you wouldn't change anything a viewer would notice.

**What you may read:** `docs/authoring.md` (start there), the docstrings of `python/palladion/`, and `examples/`. Nothing else in the repository, its history or its other checkouts: not `perf/`, `docs/doperpowers/`, `tests/` or anything of other sessions. Assets: whatever you draw or build in code yourself, and what the repository's `examples/` ship. No downloads, and don't look the film up.

**How you run it:** write `{dir}/scene.py` on this machine. Nothing is rendered here; `{dir}/run` copies the directory to a machine with a graphics card, runs a command of the guide there, and brings the pictures back into `{dir}/out/`. Others use the card too, so a picture can take a minute or two:

    {dir}/run preview scene.py --at 1.5              # the full-size picture at 1.5 s, and a contact sheet of the whole shot
    {dir}/run preview scene.py --at 6 --no-sheet     # only the picture
    {dir}/run python3 scene.py --strip 90-130 --lint --out out    # neighbouring frames, to judge a movement; and what the checker says

The finished file is made by someone else, so leave `--encode` out.

Open the pictures with Read. If the library refuses something or a picture is wrong for a reason you can't find in the guide, find another way to show it. Don't change the library.

**When it's done,** write `{dir}/report.md`, under 250 words: what the shot shows; **what you would have shown if you could and didn't**, each with what stopped you: the message you got, or that the guide has nothing for it; what you had to fake or compute yourself; and what still looks poor to you. Leave `scene.py` final."""
OF_A_KIND = BRIEF.replace("""a film called "{title}".
""", """a film called "{title}".{said}
""").replace("silent.{form}\n", "silent.{form} {shot}\n").replace("the moment of that film that you would put into its trailer. What it shows and in which style is yours to decide.",
    "one that such a film would be remembered for. What is in it and in which style is yours to decide.").replace("the best films that people watch on such a subject", "the best films of its kind")
FORM = " It is three-dimensional, or mixes drawn and three-dimensional."


def films(titles, fields=FIELDS, unwanted=NOT_A_FILM, shortest=60, least=8):
    """{field: its films, the better-seen half of what its channels have}, from each channel's list."""
    out = {}
    for field, (channels, words) in fields.items():
        rows = []
        for channel in channels:
            file, = [p for p in titles.iterdir() if p.name.split(".")[1:] == [channel, "tsv"]]
            own = []
            for line in file.read_text().splitlines():
                key, seconds, views, title = line.split("\t", 3)
                if views.isdigit() and seconds.replace(".", "").isdigit() and shortest <= float(seconds) <= 5400 and not re.search(unwanted+"|"+HELD_OUT, title, re.I):
                    own.append((int(views), dict(id=key, channel=channel, title=title)))
            own.sort(key=lambda r: -r[0])
            rows += [r for _, r in own[:len(own)//2] if not words or re.search(r"\b("+words+")", r["title"], re.I)]
        require(len(rows) >= least, f"{field} has {len(rows)} films")
        out[field] = rows
    return out


def lot(tree, *said):
    return sha256("\0".join((tree, *said)).encode()).hexdigest()


def drawn(pool, tree, count, kept=None, fits=lambda field, film: True, elsewhere=frozenset()):
    """`count` fields by lot and of each the film that the lot puts first, that isn't `elsewhere` in the round and that `fits`; every second one that leaves the choice is three-dimensional. Two of three stay from the
    round before, as far as it had fields of this pool."""
    order = sorted((f for f in kept or () if f in pool), key=lambda f: lot(tree, "stay", f))
    stay = {f: kept[f] for f in order[:round(count*2/3)]}
    fields = sorted((f for f in pool if f not in stay), key=lambda f: lot(tree, "field", f))[:count-len(stay)]
    out, spatial = dict(stay), False
    for f in fields:
        taken = {film["id"] for film in out.values()} | elsewhere
        out[f] = next(film for film in map(dict, sorted(pool[f], key=lambda r: lot(tree, f, r["title"]))) if film["id"] not in taken and fits(f, film))
        if f in SPATIAL or f in FLAT:
            out[f]["spatial"] = f in SPATIAL
        else:
            spatial = not spatial
            out[f]["spatial"] = spatial
    return out


def of_kinds(works):
    """The pool of the kinds of shot, from the films of each channel."""
    return {kind: [film for channel in channels for film in works[channel]] for kind, (channels, _) in KINDS.items()}


def told(description):
    """What a film's makers say happens in it: the first one to three plain English sentences of its description, or None."""
    for line in description.splitlines():
        line = re.sub(r'^.*?\bpresents:?\s+(the )?(\W*[A-Z0-9 -]+ )?["“].*?["”]\s*(-?\s*(directed |created )?by [^-–:]+[-–:])?\s*', "", line.strip(), flags=re.I).strip(" -–\"“”*")
        if re.search(r"https?:|www\.|@|#|©|subscri|thank|featured|follow|director|produc|graduat|student|school|film (by|made|about how)|\b(une|les|des|est|dans|pour|avec)\b", line, re.I) or not re.search(r"\b(the|a|an|is|to|his|her|their)\b", line):
            continue
        sentences = re.findall(r"[^.!?…]+[.!?…]+[\"”’)]*", line)
        out = ""
        for sentence in sentences[:3]:
            if len(out)+len(sentence) > 320:
                break
            out += sentence
        if len(out.split()) >= 8 and not out.strip()[0].islower():
            return out.strip()
    return None


def makers_say(kind, film):
    """Keeps what the film's makers say of it; a story film whose makers say nothing is passed over."""
    if kind not in STORIES:
        return True
    got = subprocess.run(["yt-dlp", "--no-update", "--skip-download", "--print", "%(description)s", f"https://www.youtube.com/watch?v={film['id']}"], capture_output=True, text=True)
    film["said"] = got.returncode == 0 and told(got.stdout) or None
    return film["said"] is not None


def plain(title):
    """The film's name without its channel, its year, its part or its speaker."""
    if re.search(r"\bshort\b|official.*video", title, re.I) and (quoted := re.search(r'["“]\s*(.+?)\s*(["”]| - by |$)', title)):
        return quoted[1]
    title = re.sub(r"\s*[|\-–]+\s*(Animat(ed|ion) Short|Blender Open Movie|Animation).*|\s*\(official.*|^Max Cooper - ", "", title, flags=re.I)
    return re.split(r" \| | - (?=[A-Z][a-zé]+ [A-Z])| [-–]+ (?:OverSimplified|by |History of)|\s+\((?:Part|Updated|Recap)", re.sub(r"^\d{4} - ", "", title))[0].strip()


def pools():
    """The films of each subject, and of each kind of shot."""
    subjects, works = (json.loads((HERE/name).read_text()) for name in ("pool.json", "works.json"))
    return subjects, of_kinds(works)


def drawn_round(tree, kinds, subjects, kept=None, fits=lambda kind, film: True):
    """A round's films, none of them twice: a film can be in the pool of a kind and of a subject."""
    of_subjects, of_shots = pools()
    ids = lambda films: {film["id"] for film in films.values()}
    shots = drawn(of_shots, tree, kinds, kept, fits, ids(kept or {}))
    return shots | drawn(of_subjects, tree, subjects, kept, elsewhere=ids(shots))


def stage(tree, directory, hosts, kinds, subjects, kept=None):
    chosen = drawn_round(tree, kinds, subjects, kept, makers_say)
    directory.mkdir(parents=True)
    for k, (field, film) in enumerate(sorted(chosen.items(), key=lambda f: not f[1]["spatial"])):
        at = directory/field
        at.mkdir()
        brief = OF_A_KIND if field in KINDS else BRIEF
        for key, said in dict(title=plain(film["title"]), form=FORM if film["spatial"] else "", dir=at, said=f' Its makers say of it: "{film["said"]}"' if film.get("said") else "",
                shot=KINDS[field][1] if field in KINDS else "").items():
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

MOVEMENT = """You finish films for a living: the last pass over every shot, frame by frame, before it goes out. Below {dir} are strips of {count} short shots, SUBJECT-1.jpg and SUBJECT-2.jpg of each. A strip is eight neighbouring frames of a finished video at 60 frames a second, in reading order (two across, four down), at half size: the eight in which the picture changes most in the shot's first half, and in its second. The shutter is open for half of each frame's time, so what moves is meant to be smeared a little.

Open each with Read, and compare each frame with the one before it, place by place; cut a strip up and enlarge parts with ffmpeg or Python if it helps (into a directory of your own, {dir}-notes). Then write {out}, a JSON list with one object for each shot:
- "shot": its subject
- "ship": true if you would let the movement go out as it is
- "first": the first thing about its movement that you would send back: what, where in the frame, in which of the eight frames. For example something that jumps, flickers, pops in, slides, stands still where it should move, separate steps where there should be a smear, a line that crawls. "" if nothing.
- "others": a list of further ones, at most three, each one sentence.
- "good": what in its movement works. Half a sentence.
Say only what you can point at in these frames, and say when you can't tell from eight. Read nothing else on this machine, start no other agents, and message nobody. Your last message: "done"."""


def moments(readings, ours, slow=False):
    """What the judges see of each finished video: three pictures, and two strips where it moves most. `slow`: the strip's pictures a thirtieth of a second apart or the film's own
    step, whichever is longer, so that a film of 60 a second lies fairly beside one of 24."""
    import numpy as np
    ff = lambda *c, **k: subprocess.run(["ffmpeg", "-nostdin", "-v", "error", "-y", *map(str, c)], check=True, **k)
    rgb = "scale=in_color_matrix=bt709:in_range=tv:flags=bicubic+accurate_rnd+full_chroma_int,format=rgb24"
    (ours/"strips").mkdir(parents=True, exist_ok=True)
    for movie in sorted(readings.glob("**/master.mp4")):
        name, step = movie.parent.name, 1
        if slow:
            rate = subprocess.run(["ffprobe", "-v", "error", "-select_streams", "v:0", "-show_entries", "stream=avg_frame_rate", "-of", "csv=p=0", movie], check=True, capture_output=True, text=True).stdout
            step = max(1, round(Fraction(rate.strip().strip(","))/30))
        small = np.frombuffer(ff("-i", movie, "-vf", "scale=160:90,format=gray", "-f", "rawvideo", "-", stdout=subprocess.PIPE).stdout, "u1").reshape(-1, 90, 160).astype(float)
        for k in (1, 2, 3):
            ff("-i", movie, "-vf", f"select=eq(n\\,{len(small)*k//4}),{rgb}", "-frames:v", "1", ours/f"{name}-{k}.png")
        run = np.convolve(np.abs(np.diff(small, axis=0)).mean((1, 2)), np.ones(7*step+1), "valid")
        half = len(run)//2
        starts = int(run[:half].argmax()), half+int(run[half:].argmax())
        for k, n in enumerate(starts, 1):
            ff("-i", movie, "-vf", f"select=between(n\\,{n}\\,{n+7*step})*not(mod(n-{n}\\,{step})),{rgb},scale=960:-2:flags=area,tile=2x4:padding=6", "-frames:v", "1", "-q:v", "2", ours/"strips"/f"{name}-{k}.jpg")
        print(name, len(small), "frames, strips from", *starts, flush=True)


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
    of_subjects, of_shots = pools()
    pool = of_subjects | of_shots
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


BEST = """Thirty years of films for people who want to understand or enjoy something: you have made them, and you have hired the people who make them. Below {dir} are {count} pairs of short films, eight seconds each, by their field. Of each film you see three moments, a quarter, half and three quarters through (pair-NN/A1.jpg to A3.jpg of the one, B1.jpg to B3.jpg of the other), and how it moves: A-moves-1.jpg and A-moves-2.jpg, B-moves-1.jpg and B-moves-2.jpg are strips of eight neighbouring pictures in reading order (two across, four down), about a thirtieth of a second apart, where the film changes most in its first half and in its second. subjects.txt says the field of each pair. The two films of a pair needn't show the same thing. You may recognise a film; judge by what you see, and guess at nobody's origin.

Look at every picture (open each with Read, all ten of a pair before you write about it). Then write {out}, a JSON list with one object for each pair:
- "pair": its number
- "rather": "A" or "B", the one you would rather have made
- "other": how far the other one is behind it: "level" (as good, another taste), "nearly" (a day's work would do), "clearly"
- "moves": "A", "B" or "level": whose movement is better, by the strips alone
- "A_lacks", "B_lacks": for each the first thing that you would send its makers back for, concrete enough to act on: what, and where in which picture. One sentence.
- "A_best", "B_best": the best thing in each. Half a sentence.
Be as strict as with a film that has your name on it. Read nothing else on this machine, start no other agents, and message nobody. Your last message: "done"."""


FIRST = "4b3ac101a749d363127ad0e3eb64d250e6eeca5e"  # the first round's tree draws each field's opponent for good, so that rounds can be compared


def best(directory, ours, theirs, judges, more=2):
    """JUDGES/pair-NN: ours beside a free film of its field, in every round the same one of the two, and `more` pairs of two free films from fields that
    the round doesn't have, so that no film is seen twice. Every picture 1280 across and as strongly compressed."""
    said = json.loads((directory/"round.json").read_text())
    tree, fields = said["tree"], [f for f in said["films"] if (theirs/f"{f}-1-1.png").exists()]
    lots = lambda *a: int(lot(tree, "best", *a), 16)
    has = lambda f, k: (theirs/f"{f}-{k}-1.png").exists()
    rows = [((ours, f), (theirs, f"{f}-{1+int(lot(FIRST, 'best', f), 16) % 2 if has(f, 2) else 1}")) for f in fields]
    rows += [((theirs, f"{f}-1"), (theirs, f"{f}-2")) for f in sorted((f for f in [*FIELDS, *KINDS] if f not in fields and has(f, 2)), key=lambda f: lots("two free ones", f))[:more]]
    rows.sort(key=lambda r: lots("order", r[0][1], str(r[0][0] == ours)))
    judges.mkdir(parents=True)
    key, subjects = [], []
    for n, two in enumerate(rows, 1):
        at = judges/f"pair-{n:02}"
        at.mkdir()
        two = two[::-1] if lots("side", str(n)) % 2 else two
        for side, (whose, name) in zip("AB", two):
            for a, b in [(whose/f"{name}-{k}.png", f"{side}{k}.jpg") for k in (1, 2, 3)]+[(whose/"strips"/f"{name}-{k}.jpg", f"{side}-moves-{k}.jpg") for k in (1, 2)]:
                subprocess.run(["ffmpeg", "-nostdin", "-v", "error", "-y", "-i", a, "-vf", "scale=1280:-2:flags=area" if "moves" not in b else "null", "-q:v", "3", "-pix_fmt", "yuvj420p", at/b], check=True)
        field = min((name for _, name in two), key=len).removesuffix("-1").removesuffix("-2")
        key.append(dict(pair=n, field=field, **{side: "ours" if whose == ours else name for side, (whose, name) in zip("AB", two)}))
        subjects.append(f"{n:02}  {field.replace('_', ' ')}")
    (judges/"subjects.txt").write_text("\n".join(subjects)+"\n")
    judges.with_name(judges.name+"-key.json").write_text(json.dumps(key, indent=1)+"\n")
    return key


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    do = p.add_subparsers(dest="do", required=True)
    for name in ("pool", "works"):
        do.add_parser(name).add_argument("titles", type=Path)
    j = do.add_parser("pairs")
    for name in ("directory", "ours", "judges"):
        j.add_argument(name, type=Path)
    m = do.add_parser("moments")
    for name in ("readings", "ours"):
        m.add_argument(name, type=Path)
    m.add_argument("--slow", action="store_true", help="for `best`")
    b = do.add_parser("best")
    for name in ("directory", "ours", "theirs", "judges"):
        b.add_argument(name, type=Path)
    d = do.add_parser("draw")
    d.add_argument("tree")
    d.add_argument("directory", type=Path)
    d.add_argument("--hosts", nargs="+", required=True)
    d.add_argument("--kinds", type=int, default=8)
    d.add_argument("--subjects", type=int, default=4)
    d.add_argument("--kept", help="the round before, of which two films in three stay")
    a = p.parse_args()
    if a.do in ("pool", "works"):
        pool = films(a.titles) if a.do == "pool" else films(a.titles, {channel: ([channel], words) for channel, words in WORKS.items()}, NO_WORK, 30, 4)
        (HERE/f"{a.do}.json").write_text(json.dumps(pool, indent=0, ensure_ascii=False)+"\n")
        print(*(f"{f}: {len(r)}" for f, r in pool.items()), sep="\n")
    elif a.do == "moments":
        moments(a.readings, a.ours, a.slow)
    elif a.do == "best":
        print(len(best(a.directory, a.ours, a.theirs, a.judges)), "pairs")
    elif a.do == "pairs":
        print(len(pairs(a.directory, a.ours, a.judges)), "pairs")
    else:
        for field, film in stage(a.tree, a.directory.resolve(), a.hosts, a.kinds, a.subjects, a.kept and json.loads((HERE/a.kept/"round.json").read_text())["films"]).items():
            print(field, "3D" if film["spatial"] else "", plain(film["title"]), sep="\t")
        for host in a.hosts:
            unseen_writers.set_up(host, gpu=True)
