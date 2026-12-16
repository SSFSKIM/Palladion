#!/usr/bin/env bash
# Runs one step (sig, forms or shapes) once, starting only below a one-minute load of 48 with 40 GB free (both read
# just before the start). Markers: STEP.start / STEP.done with time and load; the step's pid is in STEP.start.
cd "$HOME/c1/c3-v10-s4" || exit 1
S=$1
mkdir -p out
until L=$(cut -d" " -f1 /proc/loadavg); F=$(df -BG --output=avail ~ | tail -1 | tr -dc 0-9)
      awk -v l="$L" -v f="$F" 'BEGIN{exit !(l<48 && f>=40)}'; do sleep 30; done
echo "start $(date -u +%FT%TZ) load $L free ${F}G pid $$" > "$S.start"
PY="env -i HOME=$HOME PATH=$HOME/c1/c3-v10-suspension/.TinyTeX/bin/x86_64-linux:/usr/bin:/bin PYTHONHASHSEED=0 $HOME/c1/c3-v10-suspension/env/bin/python -I"
case $S in
  sig) timeout 600 nice -n 10 $PY sig.py out/sig.md > sig.log 2>&1 ;;
  forms) timeout 7200 nice -n 10 $PY forms.py "$HOME/c1/c3-v10-suspension/ref" "$HOME/c1/c3-v10-redraw/scenes.json" \
           "$HOME/c1/c3-v10-p1/copies.json" "$HOME/c1/c3-v10-redraw/redraw.py" out > forms.log 2>&1 ;;
  shapes) timeout 1800 nice -n 10 $PY shapes.py out/B1.jsonl out/B2.jsonl > shapes.log 2>&1 ;;
  *) echo "unknown step $S" > "$S.done"; exit 2 ;;
esac
echo "exit $? $(date -u +%FT%TZ) load $(cut -d' ' -f1 /proc/loadavg)" > "$S.done"
