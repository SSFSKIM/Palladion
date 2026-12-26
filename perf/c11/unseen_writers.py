"""The writers' side of a set of unseen shots (unseen.md): a directory for each with its brief, and what runs their scripts on a build host.

    python3 -B -m perf.c11.unseen_writers TREE DIRECTORY --hosts HOST ... --used 1

TREE is the frozen commit, whole. Each host has it built in ~/c1/c11-unseen-tree. DIRECTORY stays outside the repository, and nobody
who works on the renderer or the SDK hears what is in it until the set is read. It gets NAME/{run, brief.txt} for each shot,
then.json, the second request to each, which stays out of its sight until its first script is done, and set.json, which goes into unseen/SET/ with the scripts afterwards."""
import argparse
import json
from pathlib import Path
import re
import subprocess

from . import unseen
from .evidence import require

SERIES = dict(calcab="AP Calculus AB", linalg="linear algebra", ap1="AP Physics 1", ap2="AP Physics 2", apchem="AP Chemistry")
MAKERS = dict(ours="Claude Opus", other="Gemini Neon")  # of a family's topics in the order drawn: the first and third, the second and fourth
SMALL = set("a an and by for from how if in is its look not of on one s the their they to up were what where which why with would".split())
RUN = r'''#!/bin/bash
# Copies this directory to a build host, runs one of the guide's commands there, and brings out/ back.
#   ./run preview scene.py --at 1.5 [--no-sheet]     ./run python3 scene.py --strip 90-130 --lint --out out
set -eu
here=$(cd "$(dirname "$0")" && pwd -P); name=$(basename "$here"); host=$(cat "$here/.host"); there="c1/c11-unseen/shots/$name"
if [ -f "$here/.host-else" ] && [ -z "$(find ~/.local/share/$host/.c11-seen -mmin -15 2>/dev/null)" ]; then  # a machine that may be paused
  if [ "$(~/.local/share/$host/bin/pause-now --check 2>/dev/null)" = Running ]; then touch ~/.local/share/$host/.c11-seen; else host=$(cat "$here/.host-else"); fi
fi
# A connection of this shot's own that stays, and nothing else reads the ssh configuration: on a loaded Mac opening one takes a minute, reading it ten seconds.
way="$HOME/.ssh/c11-$name-$host"; on() { ssh -F none -S "$way" "$@"; }; copy() { rsync -a -e "ssh -F none -S $way" "$@"; }
on -O check "$host" 2>/dev/null || ssh -S "$way" -o ControlMaster=yes -o ControlPersist=30m -fN "$host" < /dev/null > /dev/null 2>&1
copy --delete --exclude out --exclude '.host*' --exclude run --exclude '*.txt' "$here/" "$host:$there/"
printf -v args ' %q' "$@"
on "$host" "cd c1/c11-unseen-tree && tools/env bash ../c11-unseen/in-shot.sh $name$args < /dev/null; status=\$?; tools/env bash ../c11-unseen/after-shot.sh $name; exit \$status" || status=$?
mkdir -p "$here/out"; copy --exclude '*.pldn' "$host:$there/out/" "$here/out/"
exit ${status:-0}
'''
IN_SHOT = r'''# From the frozen tree's checkout, inside tools/env: NAME, then `preview ...` or `python3 ...`, run in that shot's directory.
tree=$PWD; name=$1; shift; cd ../c11-unseen/shots/$name
export PALLADION_RUNTIME_DIR=/tmp/c11-unseen-$name PALLADION_CACHE_DIR=$HOME/c1/c11-unseen/cache/$name PALLADION_DAEMON=$tree/build/release/bin/palladiond PALLADION_DAEMON_IDLE_EXIT=900
export VK_DRIVER_FILES=$PALLADION_LAVAPIPE_ICD PALLADION_GPU_ADAPTER=llvmpipe
mkdir -p "$PALLADION_RUNTIME_DIR" "$PALLADION_CACHE_DIR"; chmod 700 "$PALLADION_RUNTIME_DIR"
case $1 in preview) exec nice -n5 timeout 600 $tree/build/release/bin/palladion "$@";; *) exec nice -n5 timeout 600 "$@";; esac
'''

IN_SHOT_ON_A_GPU = r'''# The same where one card is shared by a line of jobs (~/bin/l4-run): each command waits for its turn, and its daemon ends with it.
tree=$PWD; name=$1; shift; cd ../c11-unseen/shots/$name
export PALLADION_RUNTIME_DIR=/tmp/c11-unseen-$name PALLADION_CACHE_DIR=$HOME/c1/c11-unseen/cache/$name PALLADION_DAEMON=$tree/build/release/bin/palladiond PALLADION_DAEMON_IDLE_EXIT=60
mkdir -p "$PALLADION_RUNTIME_DIR" "$PALLADION_CACHE_DIR"; chmod 700 "$PALLADION_RUNTIME_DIR"
export CLI=$tree/build/release/bin/palladion
case $1 in preview) set -- "$CLI" "$@";; esac
~/bin/l4-run --name "C11 authors: $name" --limit 5 --cores 4 --gb ${C11_GB:-14} --gpu --ahead ${C11_AHEAD:-14} -- bash -c 'timeout --foreground 280 "$@"; status=$?; "$CLI" daemon stop --wait 15 > /dev/null 2>&1; exit $status' - "$@" 2> >(grep -v "^queue: " >&2)
'''

AFTER_SHOT = r'''# What a command of the guide left goes into out/, large pictures as JPEG under their own names: whoever opens them can't tell, and they arrive in a twentieth of the time.
cd ../c11-unseen/shots/$1; mkdir -p out
for made in *.out/; do [ ! -d "$made" ] || rsync -a --exclude '*.pldn' "$made" out/; done
find out -name '*.png' -size +400k | while read -r f; do
  [ "$(head -c 4 "$f" | tail -c 3)" != PNG ] || { ffmpeg -nostdin -v error -y -i "$f" -q:v 2 -pix_fmt yuvj444p "$f.jpg" && touch -r "$f" "$f.jpg" && mv "$f.jpg" "$f"; }
done
'''


def set_up(host, gpu=False):
    """What a build host needs beside the frozen tree."""
    for file, said in (("in-shot.sh", IN_SHOT_ON_A_GPU if gpu else IN_SHOT), ("after-shot.sh", AFTER_SHOT)):
        subprocess.run(["ssh", host, f"mkdir -p c1/c11-unseen/shots c1/c11-unseen/cache && cat > c1/c11-unseen/{file} && test -x c1/c11-unseen-tree/build/release/bin/palladion"], input=said, text=True, check=True)


def name(topic):
    """A shot's directory: the last two words of its topic that say something."""
    said = topic.split("-", 2)[2].split("-") if re.fullmatch(r"\w+-u\d+c\d+-.+", topic) else re.findall(r"\w+", topic.lower())
    return "_".join([w for w in said if w not in SMALL][-2:])


def phrase(topic):
    """What a writer reads: a chapter's name with its course, or the topic as it stands."""
    if not (chapter := re.fullmatch(r"(\w+)-u\d+c\d+-(.+)", topic)):
        return topic
    return f"{chapter[2].replace('-', ' ')} ({SERIES[chapter[1]]})"


def briefs(directory, family, topic):
    """The words for one writer, and the ones for when its shot is done, as unseen/brief.md has them from the second set on."""
    text = unseen.SETS.joinpath("brief.md").read_text()
    kinds = {r[0]: r[1:] for r in ([c.strip() for c in line.strip("|").split("|")] for line in text.splitlines() if line.startswith("| ")) if r[0] in unseen.AIMS}
    quoted = lambda head: "\n".join(line[2:] if line.startswith("> ") else "" for line in text.split(head)[1].split("\n## ")[0].splitlines() if line.startswith(">")).strip()
    brief, then, narrated = (quoted(h) for h in ("## The brief", "## When the shot is done", "## From the second set on"))
    length, kind = kinds[family]
    if family != "3D with light":
        for old, new in ((", silent.", "."), (" without a word being spoken", ""), ("{kind}", "{kind}\n\n"+narrated)):
            require(brief.count(old) == 1, f"the brief says {old!r} {brief.count(old)} times")
            brief = brief.replace(old, new)
    for key, said in dict(topic=phrase(topic), length=length, kind=kind, dir=directory).items():
        brief = brief.replace("{"+key+"}", str(said))
    require("{" not in brief, "something in the brief isn't filled in")
    return brief, then


def stage(tree, directory, hosts, used=()):
    """{shot: its family, topic and maker}, and the directories."""
    earlier = [a["topic"] for s in used for a in json.loads((unseen.SETS/s/"set.json").read_text())["shots"].values()]
    shots = {}
    for family, topics in unseen.draw(tree, earlier).items():
        for k, topic in enumerate(topics):
            require(name(topic) not in shots, f"two shots named {name(topic)}")
            shots[name(topic)] = dict(family=family, topic=topic, maker=MAKERS["other" if k % 2 or family == "illustrated film" else "ours"])
    directory.mkdir(parents=True)
    later = {}
    for k, (shot, about) in enumerate(shots.items()):
        at = directory/shot
        at.mkdir()
        brief, later[shot] = briefs(at, about["family"], about["topic"])
        for file, said in (("brief.txt", brief), (".host", hosts[k % len(hosts)]), ("run", RUN)):
            (at/file).write_text(said.rstrip("\n")+"\n")
        (at/"run").chmod(0o755)
    (directory/"then.json").write_text(json.dumps(later, indent=1) + "\n")
    (directory/"set.json").write_text(json.dumps(dict(tree=tree, shots=shots), indent=1) + "\n")
    return shots


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("tree")
    p.add_argument("directory", type=Path)
    p.add_argument("--hosts", nargs="+", required=True)
    p.add_argument("--used", nargs="*", default=(), help="earlier sets, whose topics are not drawn again")
    a = p.parse_args()
    for shot, about in stage(a.tree, a.directory.resolve(), a.hosts, a.used).items():
        print(f"{shot}: {about['family']}, {about['maker']}")
    for host in a.hosts:
        set_up(host)
