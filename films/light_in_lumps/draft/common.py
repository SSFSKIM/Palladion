"""What the scenes of "Light comes in lumps" share."""
from pathlib import Path

import palladion as P
from palladion import expr as X

HERE = Path(__file__).parent
VOICE = dict(provider="elevenlabs", model="eleven_multilingual_v2", voice="JBFqnCBsd6RMkjVDRZzb")
WARM, EMBER, NIGHT = "#F3E7CF", "#FF4D00", "#070B1E"
FW, FH = P.config.frame_width, P.config.frame_height
LIGHT, THIN = "fonts/Spectral-Light.ttf", "fonts/Spectral-ExtraLight.ttf"


def px(x, y):
    """A place of the 1920 x 1080 picture, in the scene."""
    return ((x / 1920 - .5) * FW, (.5 - y / 1080) * FH, 0)


def u(n):
    """A length of n of its pixels."""
    return n / 1920 * FW


def words(s, size=30, color=WARM, font=LIGHT, **more):
    return P.Text(s, font=font, font_size=size, color=color, **more)


def new_scene():
    s = P.Scene(fps=60)
    P.set_theme(font=LIGHT, number_font=LIGHT)
    s.add(P.FullScreenRectangle(fill_color="#000000", fill_opacity=1, stroke_width=0, key="black"))
    return s


def finish(scene, *effects, spill=.5, radius=1.1, corners=.42, grain=.05, fade=1.):
    """The scene's own effects, then the glow and the last touch that all scenes have."""
    glow = P.ShaderEffect("finish.slang", "Spill", values=dict(radius=radius, amount=spill, wide=0.))
    last = P.ShaderEffect("finish.slang", "Finish", values=dict(grain=grain, corners=corners, frame=X.floor(X.time() * 12), lift="#070612",
                                                                     fade=fade))
    scene.camera.add_effects(*effects, glow, last)
    return glow, last


def sheet(tracker, *steps):
    """An exposure sheet: (when, drawing) one after another, each held until the next."""
    return [tracker.animate(run_time=0).set_value(n).at(t) for t, n in steps]


class Drawings:
    """The drawings of one figure by name, `art/names1.json` says where each lies, and which is seen: `him.act((t, "s_look i_look_lay s_lay"), ...)`
    puts them on from t, twelve a second or `rate`, the last one held."""

    def __init__(self, file, who, first, rate=12):
        import json
        names = json.loads((HERE / file).read_text())[who]
        self.number = {n: i for i, n in enumerate(names)} | {"": -1}
        self.rate, self.shown = rate, P.ValueTracker(self.number[first])

    def act(self, *runs):
        steps = []
        for t, names, *rate in runs:
            steps += [(t + k / (rate[0] if rate else self.rate), self.number[n]) for k, n in enumerate(names.split(" "))]
        return P.Sequential(*sheet(self.shown, *steps))

    @property
    def value(self):
        return self.shown.value
