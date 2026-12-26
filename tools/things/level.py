"""The level: a close picture of a film of each subject, from its words alone (`shot`).  python3 level.py subjects.toml [--seeds 1,2] [names]"""
import argparse
import sys
import tomllib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "gen-things"))
from comfy import Comfy  # noqa: E402
from pictures import klein  # noqa: E402

FILM = "Close shot from a finished feature film, photographed with a 100 mm lens at a wide aperture: {}. A large soft window from the left and a cool edge of light from behind, dark plain out-of-focus background. The subject fills two thirds of the frame. Natural colours, fine detail of the surface."
a = argparse.ArgumentParser()
a.add_argument("words", type=Path), a.add_argument("names", nargs="*"), a.add_argument("--seeds", default="1,2")
a = a.parse_args()
who = {k: v for k, v in tomllib.loads(a.words.read_text()).items() if "is" in v}
with Comfy(card_gb=6.3) as comfy:
    for n in a.names or who:
        comfy.run(klein(FILM.format(who[n]["shot"]), 1536, 864, [int(s) for s in a.seeds.split(",")], f"pictures/{n}-level"))
        print(n, flush=True)
