"""How a hand is held, in words, for drawn figures and solid ones alike: `"hold"`, `"fist"`, `{"index": .3}`."""

from __future__ import annotations

#: How a hand is held: the curl of each finger's three joints in radians, from the palm out, and how far the thumb lies across the palm and
#: how it curls. `spread`: the fingers apart, in radians each.
HANDS: dict[str, dict] = {
    "relaxed": dict(index=(.22, .30, .18), middle=(.30, .36, .22), ring=(.38, .42, .25), pinky=(.44, .46, .28), thumb=(.25, .15, .15), spread=.02),
    "flat": dict(index=(0, 0, 0), middle=(0, 0, 0), ring=(0, 0, 0), pinky=(0, 0, 0), thumb=(.05, 0, 0), spread=0.0),
    "open": dict(index=(-.12, .05, .03), middle=(-.08, .05, .03), ring=(-.08, .06, .04), pinky=(-.10, .08, .05), thumb=(-.25, -.05, -.05), spread=.16),
    "fist": dict(index=(1.35, 1.55, .95), middle=(1.40, 1.60, .95), ring=(1.42, 1.60, .95), pinky=(1.42, 1.55, .95), thumb=(.75, .55, .75), spread=-.02),
    "point": dict(index=(.02, .05, .04), middle=(1.25, 1.50, .9), ring=(1.35, 1.55, .9), pinky=(1.38, 1.50, .9), thumb=(.65, .45, .55), spread=0.0),
    "pinch": dict(index=(.55, .68, .53), middle=(.66, .78, .42), ring=(.62, .72, .40), pinky=(.52, .62, .35), thumb=(.70, .10, 0), spread=.02),
    "hold": dict(index=(.62, .78, .45), middle=(.70, .82, .48), ring=(.74, .85, .50), pinky=(.76, .85, .50), thumb=(.70, .20, .35), spread=.02),
}

#: What of a hand is put on a place: `{"at": cup, "with": "pinch"}`.
GRIPS = ("palm", "fingers", "pinch", "wrist")

#: What of a hand's fingers a pose says by itself, over how the hand is held: each finger's curl, 1 as in a fist, and how far they are apart.
CURLS = ("thumb", "index", "middle", "ring", "pinky", "spread")

__all__ = ["CURLS", "GRIPS", "HANDS"]
