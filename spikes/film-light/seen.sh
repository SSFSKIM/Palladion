# seen.sh OUT W H NAME...: on the card's machine: each of those films beside OUT/ref, as a viewer sees them (perf/c11/stretch.py of c11/run-50 in ~/film-light/judge)
mkdir -p ~/film-light/stand-in; printf "#!/bin/sh\ncat > /dev/null\n" > ~/film-light/stand-in/ffmpeg; chmod +x ~/film-light/stand-in/ffmpeg; export PATH=~/film-light/stand-in:$PATH  # its clip is not wanted
cd ~/film-light; o=$1 w=$2 h=$3; shift 3
for n in ref "$@"; do ~/.local/bin/uv run -q --with numpy --with pillow python src/pictures.py folder $w $h out/$o/$n; done
for n in "$@"; do ~/.local/bin/uv run -q judge/perf/c11/stretch.py compare out/$o/ref out/$o/$n --out out/$o/seen/$n 2>&1 | tail -1 | cut -c1-420; done
