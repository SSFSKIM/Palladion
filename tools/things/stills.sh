#!/bin/bash
# stills.sh: stills of stage.py, one a line of its input: <name> VAR=value ...; run under l4-run
cd "$(dirname "$0")"; mkdir -p out
while read -r o v; do [ -n "$o" ] && env $v ./draw.sh stage.py out/$o.jpg < /dev/null; done
