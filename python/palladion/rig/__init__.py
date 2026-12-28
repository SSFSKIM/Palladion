"""palladion.rig — drawings that move: outlines bent by named marks (`bend`), and several drawings of one thing
(`drawings`); what bends along a chain of joints (`chain`), lies on one joint or goes over from one way of bending to another
(`skin`); the joints themselves (`skeleton`), poses and acts (`pose`), walks (`walk`), four legs (`paces`) and ways of standing (`stance`); a head
that turns (`form`), what its features do (`face`), both as one object (`head`), and several of these as one head drawn from all sides
(`turnaround`); what comes after: a value on a spring (`spring`), a chain that hangs
loose (`loose`); what a spoken line does in who says it and who hears it (`speech`); and light that lies on a drawing (`light`), carried along by a net under it (`net`)."""

from .acting import Act, Walk
from .drawn import Drawings
from .figure import Rig
from .hang import Hang
from .head import Face
from .paces import Paces
from .parts import Limb
from .pose import mix
from .speech import Hears, Says
from .spring import Spring
from .turnaround import Head
from .walk import Gait

__all__ = ["Rig", "Limb", "Drawings", "Face", "Head", "Act", "Says", "Hears", "Walk", "Gait", "Paces", "Spring", "Hang", "mix"]
