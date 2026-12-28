"""The same few seconds for every figure: FIGURE=rain python3 tools/figures/audition/scene.py. A person stands, walks to a table, takes a cup, drinks, puts it down, and is then seen near:
looks round, is glad, is worried, says a word. What has no hands looks, walks to something on the ground, eats it, and shows each of its own words. All lengths go by the figure's height."""
import os

import palladion as P
from palladion.core import Light
from palladion.figures.audition import food_of

D = P.DEGREES
who = P.Figure(os.environ["FIGURE"])
low, high = who.plain.size
tall, wide, long = (float(v) for v in (high - low)[[2, 0, 1]])
person, has = bool(who.plain._controls.hands), who.plain._controls
s = tall / 1.65
big = s if person else max(tall, .8 * long) / 1.65                # what the camera and the room go by
own = [w for w in has.words][:5]
scene = P.Scene(fps=24, background="#4a6272")
view = scene.camera
speaks = person and not has.lacks("jawOpen")
line = scene.narrate("word", "Only a small one.", provider="elevenlabs", model="eleven_multilingual_v2", settings={"stability": "0.35", "style": "0.35", "speed": "0.9"}, voice="EXAVITQu4vr4xnSDxMaL") if speaks else None


def at(x, y, z):
    return (x * s, y * s, z * s)


def turned(points, color, rough=.35):
    return P.SolidOfRevolution(P.Polygon(*((r * s, z * s, 0) for r, z in points)), axis=P.UP, color=color, roughness=rough).rotate(90 * D, axis=P.RIGHT, about_point=P.ORIGIN)


def shot(look_at, distance, azimuth, elevation=5, fov=28):
    return dict(look_at=look_at, distance=distance, azimuth=azimuth * D, elevation=elevation * D, fov=fov * D)


floor = P.Box(80 * big, 80 * big, .1 * big, color="#8d8378", roughness=.75).shift((0, 0, -.05 * big))
wall = P.Box(80 * big, .1 * big, 20 * big, color="#7f95a0", roughness=.95).move_to((0, (3.2 if person else 5) * big, 9 * big))
far = (3 if person else 7) * big  # what walks a long way is in its light all along
scene.add(floor, wall, who, who.lamp(view, 6, away=far, size=.4 * far), who.lamp(view, 3.5, side=150 * D, away=far, color="#a9bdf0"), P.Mobject(Light(kind="fill", color="#8b8f98")))
if person:
    TOP = .76
    who.shift(at(0, .55, 0))
    table = P.Group(P.Box(1.1 * s, .6 * s, .04 * s, bevel=.006 * s, color="#a87447", roughness=.5).move_to(at(0, -1.10, TOP - .02)),
                    *(P.Box(.05 * s, .05 * s, (TOP - .04) * s, color="#5d4030").move_to(at(x, y, (TOP - .04) / 2)) for x in (-.48, .48) for y in (-1.34, -.86)))
    cup = turned([(0, 0), (.030, 0), (.036, .085), (.032, .085), (.027, .006), (0, .006)], "#d2562e").shift(at(-.12, -.98, TOP))
    rim, stood = at(-.12, -.945, TOP + .085), cup.get_center()
    scene.add(table, cup)
    walk = P.Walk(who, to=at(0, -.56, 0), facing=at(0, -3, 0))
    sets_out = .9
    takes = sets_out + walk.there + .45
    lifts, drinks, tips, down = takes + .8, takes + 2.1, takes + 2.6, takes + 4.4
    near = down + 1.0
    face = shot(at(0, -.60, 1.49), 1.3 * s, -72, 2, 22)
    view.set(**shot(at(0, -.45, .88), 3.7 * s, -52))
    poses = {
        0: {"gaze": view}, sets_out - .5: {"gaze": cup}, takes: {"right hand": {"at": cup, "holds": cup}}, lifts: {"right hand": {"at": at(-.12, -.98, 1.16)}},
        drinks: {"right hand": {"at": "mouth", "with": rim, "aims": {"up": 1, "back": .5}}, "mouth": {"oh": .3}, "gaze": {"at": at(0, -3, 1.2), "head": .2}},
        tips: {"right hand": {"aims": {"back": 1, "up": .2}}, "head": {"nod": .18}, "eyes": {"low": .6}},
        down - .9: {"right hand": {"at": at(-.12, -.95, 1.12)}, "head": {"nod": 0}, "mouth": "rest", "eyes": "rest", "gaze": cup},
        down: {"right hand": {"at": stood, "holds": None}}, down + .7: {"right hand": {"at": "right side"}, "gaze": view},
        near + .4: {"gaze": {"at": at(2.5, .3, 1.6), "head": .8}}, near + 1.5: {"gaze": view}, near + 2.0: {"feels": "happy"}, near + 3.6: {"feels": "worried"}, near + 5.1: {"feels": None, "gaze": view}}
    word = near + 5.7
    if speaks:
        poses |= {word + .5: {"brows": {"up": .4}, "mouth": {"smile": .3}}}
    plays = [walk.at(sets_out), P.Act(who, poses), view.animate(run_time=0).set(**face).at(near)]
    if speaks:
        plays += [P.Sequential(P.Wait(word), line), P.Says(who, line, ahead=.4).at(word - .4)]
    scene.play(*plays)
    scene.wait(.7)
else:
    places = who.plain.own_places
    mouth = next((n for n in ("mouth", "bill", "beak", "muzzle", "nose") if n in places), None)
    takes = next((n for n, limb in who.plain.card.limbs.items() if limb.fingers), None)  # a trunk, a claw
    ahead = 1.75 * long - food_of(who.plain)[1]
    if takes is not None:  # as far as it comes with ease
        limb = who.plain.chains[takes]
        _, y, z = who.plain.rig.bones[limb.limb.bones[0]]["rest"][:3, 3]
        ahead = 1.75 * long - y + max((.85 * limb.long) ** 2 - z * z, .1 * limb.long ** 2) ** .5
    food = P.Sphere(radius=.05 * big, color="#c23a1e", roughness=.35).move_to((0, -ahead, .05 * big))
    scene.add(food)
    walk = P.Walk(who, to=(0, -1.75 * long, 0))
    sets_out = 1.6
    there = sets_out + walk.there
    view.set(**shot((0, -1.15 * long, .45 * tall), 3.1 * long + 1.2 * tall, -30, 8))
    poses = {0: {"gaze": view} if who.plain.sees else {}, sets_out - .7: {"gaze": food} if who.plain.sees else {}}
    looks = {"gaze": view} if who.plain.sees else {}
    if takes is not None:
        poses |= {there + 1.0: {takes: {"at": food, "holds": food}}, there + 2.0: {takes: {"at": mouth or (0, -ahead, .8 * tall)}} | looks, there + 3.0: poses[sets_out - .7], there + 3.6: {takes: {"at": food.get_center(), "holds": None}}, there + 4.4: {takes: None} | looks}
    elif mouth:
        poses |= {there + 1.0: {"head": {"at": food, "with": mouth}}, there + 2.0: {"head": None} | looks}
    begins = there + (3.0 if takes is None else 4.9)
    for i, w in enumerate(own):
        poses |= {begins + .9 * i: {w: 1}, begins + .9 * i + .5: {w: 0}}
    ends = begins + .9 * len(own)
    if not has.lacks("eyeBlink"):
        poses |= {ends + .4: {"eyes": "shut"}, ends + .9: {"eyes": "rest"}}
    scene.play(walk.at(sets_out), P.Act(who, poses), view.animate(run_time=0).set(**shot((0, -1.75 * long + float(who.plain.rig.bones[who.plain.card.body["head"][-1][0]]["rest"][1, 3]), .8 * tall) if "head" in who.plain.card.body else (0, -1.75 * long, .6 * tall), 2.4 * big, -40, 4)).at(begins - .3))
    scene.wait(.8)
P.run(scene)
