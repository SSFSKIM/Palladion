"""What tells one man in the tiers from another: beards, moustaches, spectacles and hats, put on the two that there are. All of it is in
metres from the middle of a head, x to its left, -y before it, z up; both have the mouth .06 below that and the eyes .04 above it."""
import palladion as P
from palladion import expr as X

D = P.DEGREES


def lump(at, size, color, turn=0, about=P.UP, rough=.85):
    """A pat of modelling wax with the comb drawn through it, half as large as `size` says along each of its three ways."""
    a, b, c = size
    def skin(u, v):
        g = 1 + .055*X.sin(13*u + 2.5*X.cos(v))*X.sin(v)
        return a*g*X.cos(u)*X.sin(v), b*g*X.sin(u)*X.sin(v), c*X.cos(v)
    ball = P.ParametricSurface(skin, u_range=(0, 2*P.PI), v_range=(0, P.PI), resolution=(40, 12), color=color, lines=False, roughness=rough)
    return ball.rotate(turn, axis=about, about_point=P.ORIGIN).shift(at)


def moustache(color, wide=.034, high=.013):
    return [lump((s*.022, -.160, -.050), (wide, .017, high), color, s*.30, P.UP) for s in (-1, 1)]


def beard(color, long=.10):
    """A full beard from ear to ear, with a moustache over it."""
    return [lump((0, -.126, -.088 - .5*long), (.060, .044, .5*long + .030), color, -.15, P.RIGHT),
            *(lump((s*.040, -.106, -.088), (.042, .054, .044), color, s*.45, P.OUT) for s in (-1, 1)),
            *(lump((s*.074, -.056, -.045), (.018, .042, .062), color, s*.15, P.OUT) for s in (-1, 1)), *moustache(color)]


def whiskers(color):
    """Side whiskers, the chin bare."""
    return [*(lump((s*.078, -.064, -.050), (.017, .042, .056), color, s*.25, P.OUT) for s in (-1, 1)), *moustache(color, .038, .015)]


def glasses():
    wire = dict(color="#1a1714", roughness=.4, metalness=.5)
    return [*(P.Torus(.025, .0026, **wire).rotate(90*D, axis=P.RIGHT, about_point=P.ORIGIN).shift((s*.037, -.180, .038)) for s in (-1, 1)),
            P.Line3D((-.013, -.183, .045), (.013, -.183, .045), thickness=.0026, **wire)]


def hat(high=.17):
    black = dict(color="#0d0c0c", roughness=.35)
    return [P.Group(P.Cylinder(.175, .012, **black), P.Cylinder(.128, high, **black).shift((0, 0, high/2))).rotate(-.10, axis=P.RIGHT, about_point=P.ORIGIN).shift((0, -.035, .125))]


# For the tiers in front, and for those behind, where a hat stands in nobody's way.
OLD = [lambda: beard("#cfc9bb", .10), lambda: moustache("#77726a", .040, .018) + glasses(), lambda: whiskers("#a29c90"), lambda: beard("#8f8a80", .04),
       lambda: beard("#6d655a", .07) + glasses(), lambda: moustache("#c4beb0", .044, .020)]
YOUNG = [lambda: [], lambda: glasses(), lambda: beard("#17110d", .11), lambda: beard("#2a1c12", .05), lambda: beard("#120e0c", .06) + glasses()]
OLD_FAR, YOUNG_FAR = [lambda: hat() + whiskers("#8b867c"), *OLD, lambda: hat() + beard("#8f8a80", .04)], [lambda: hat(), *YOUNG, lambda: hat() + beard("#1b130e", .05)]


def collar(r=.091, high=.066, z=-.043, y=-.054):
    """A stiff white collar of the time, open in front."""
    band = P.ParametricSurface(lambda u, v: (1.0*(r + .010*v)*X.cos(u), 1.12*(r + .010*v)*X.sin(u), high*v), u_range=(-P.PI/2 + .22, 1.5*P.PI - .22), v_range=(0, 1),
                               resolution=(48, 4), color="#e2e1dc", lines=False, roughness=.6)
    return [band.rotate(.12, axis=P.RIGHT, about_point=P.ORIGIN).shift((0, y, z))]
