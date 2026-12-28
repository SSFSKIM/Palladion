Jobs of `devcloud run` for clear solids, each run from a checkout of c12/clear-solids (2026-12-28).

build.sh     builds everything and gathers the GPU suites and the frame and time programs into cs-out/
few.sh       after build.sh: the programs and the packages of the films into cs-few/ (few.tzst, packs.tzst)
gpu.sh       after build.sh, on a card: the suites of the view and of clear solids; gpu-rest.sh the ones that lie about them
film.sh      after few.sh, on a card: clear_tumbler, the same with flat opacity in place of clear=, and the study's three stages in motion
packex.sh    packages of the examples without a clear solid
all_scene.py the still with every clear body; sea_scene.py P3-simulation's sea behind glass, which is too dark (the page's open item 5)

They look for packex.sh as cs-scenes/cs-packex.sh, for all_scene.py as cs-scenes/all_scene.py, and for the study's stages as
cs-scenes/stage.tzst: `tar` of a directory cs-stage/ with tumbler, whisky, gems, optics, frost and specimen, each written by ../solids.py.
