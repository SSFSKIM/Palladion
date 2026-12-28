"""Light comes in lumps."""
from common import *
import s1, s2, s3, s4, s5, s6, s8

film = P.Film(s1.smithy, s1.daughter, s1.pail, s2.hump, s3.old, s4.steps, s4.seasons, s5.hertz, s6.zinc, s8.night_, P.FadeThrough("#000000", 2.4))

if __name__ == "__main__":
    P.run(film)
