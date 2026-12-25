"""The people of the study, by numbers. `cast.py girl fisherman ...` writes their folders into `figures/`."""
import sys
import time

from people import Person

OUT = "/home/ubuntu/pbw/fig"


def girl():
    g = Person("girl", age=7, gender=0, weight=.45, muscle=.4, height=.45, **{"nose point": .9, "nose scale-horiz": -.5, "nose hump": -.8, "nose scale-vert": -.5, "cheek volume": .9, "chin width": -.6, "chin height": -.4,
                                                                             "mouth scale-horiz": .3, "mouth upperlip-volume": .5, "ear wing": .7, "head fat": .5, "neck scale-horiz": -.6, "neck scale-depth": -.5})
    g.style(head=1.25, hands=1.05, feet=1.15, jaw=.88, cheeks=1.05, soften=.8, features=dict(eyes=1.42, eyes_apart=.22, eyes_up=-.15, eyes_out=-.1, nose=.72, nose_up=-.1, mouth=.95, ears=1.1))
    g.skin("young_caucasian_female", rough=.52).eyes(iris="#4d7c4a", size=.10, pupil=.42)
    return g.wear("elvs_double_mh_braid", tint="#8f3f1a", rough=.55).wear("eyebrow010", tint="#6e3216").wear("eyelashes04").wear("teeth_base").wear("tongue01").wear("ews_striped_shirt").wear("male_worksuit01", tint="#3f5f8a", much=.8).wear("shoes04")


def fisherman():
    f = Person("fisherman", age=74, gender=1, weight=.62, muscle=.55, height=.5, **{"nose hump": .7, "nose volume": .8, "nose scale-vert": .4, "eye bag": .9, "cheek bones": .6, "cheek volume": -.4, "chin prominent": .4, "ear scale": .6,
                                                                                  "eyebrows trans": -.5, "mouth upperlip-volume": -.7, "mouth lowerlip-volume": -.4, "stomach pregnant": .25, "neck double": .3})
    f.skin("old_caucasian_male", rough=.55).eyes(iris="#5f7f92", size=-.09, pupil=.36, white="#e6ddd0")
    return f.wear("grinsegold_full_beard", tint="#cfcac2").wear("eyebrow006", tint="#c9c4bb").wear("eyelashes01").wear("teeth_base").wear("tongue01").wear("mindfront_knitted_hat_01", tint="#23304a").wear("toigo_fisherman_sweater", tint="#e2d8bf").wear("toigo_wool_pants").wear("culturalibre_male_boots")


def astronaut():
    a = Person("astronaut", age=41, gender=.08, weight=.45, muscle=.6, height=.55, **{"cheek bones": .7, "nose hump": .25, "chin width": -.3, "mouth scale-horiz": .3, "eye corner2": .3})
    a.skin("middleage_asian_female", rough=.5).eyes(iris="#3a261a", size=-.08, pupil=.36)
    return a.wear("short02").wear("eyebrow004").wear("eyelashes02").wear("teeth_base").wear("tongue01").wear("grinsegold_mars_suit")


def stout():
    s = Person("stout", age=44, gender=1, weight=.98, muscle=.4, height=.42, **{"head fat": .9, "neck double": .9, "nose volume": .8, "nose scale-horiz": .6, "stomach pregnant": .8, "chin height": -.3, "cheek volume": .8})
    s.style(head=1.2, hands=1.1, soften=.5, cheeks=1.08, features=dict(eyes=1.12, nose=1.3, ears=1.1, mouth=.95))
    s.skin("middleage_caucasian_male", rough=.5).eyes(iris="#5a4632")
    return s.wear("culturalibre_dal_moustache", tint="#7a4a22").wear("short03", tint="#7a4a22").wear("eyebrow008", tint="#5e3a1c").wear("eyelashes01").wear("teeth_base").wear("tongue01").wear("male_elegantsuit01").wear("shoes02")


def lanky():
    s = Person("lanky", age=35, gender=1, weight=.12, muscle=.35, height=.95, **{"head scale-vert": .8, "nose scale-vert": .8, "nose hump": .8, "nose scale-depth": .8, "chin height": .8, "ear wing": .8, "cheek volume": -.8, "neck scale-vert": .8, "head fat": -.8})
    s.style(head=1.2, hands=1.1, soften=.4, jaw=.86, features=dict(eyes=1.12, nose=(1.0, 1.25), ears=1.25, mouth_up=-.15))
    s.skin("young_caucasian_male", rough=.5).eyes(iris="#6a8a8a")
    return s.wear("short01", tint="#2a1c14").wear("eyebrow002").wear("eyelashes01").wear("teeth_base").wear("tongue01").wear("male_elegantsuit01", tint="#8f8a6a", much=.7).wear("shoes02").wear("elvs_male_flat_cap1")


def young():
    s = Person("young", age=20, gender=1, weight=.42, muscle=.6, height=.55, **{"nose point": .5, "chin cleft": .6, "mouth scale-horiz": .4, "cheek volume": .3})
    s.style(head=1.2, hands=1.1, soften=.5, jaw=1.03, features=dict(eyes=1.25, eyes_apart=.1, nose=.9, ears=1.1))
    s.skin("young_caucasian_male2", rough=.48).eyes(iris="#4a6a9a")
    return s.wear("punkduck_alpha7_curly", tint="#b0793a").wear("eyebrow001", tint="#7a5228").wear("eyelashes02").wear("teeth_base").wear("tongue01").wear("elvs_male_shirt_untucked_bd1").wear("toigo_wool_pants").wear("shoes02")


if __name__ == "__main__":
    for n in sys.argv[1:]:
        t = time.time()
        globals()[n]().write(f"{OUT}/{n}")
        print(n, f"{time.time() - t:.1f} s", flush=True)
