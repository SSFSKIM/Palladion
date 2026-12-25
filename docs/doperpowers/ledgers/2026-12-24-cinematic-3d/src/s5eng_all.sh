#!/bin/bash
# s5eng_all.sh <version> "<switches>" <frames,...>: data, package, stills
cd "$(dirname "$0")"; [ -n "$NODATA" ] || ./s5eng_data.sh | grep -v "written\|still1.T" | cut -c1-500; TAILN=9 ./s5eng_build.sh $1 "$2" | grep -v "ADVICE\|^$\|user\|sys"; CUT=1 ./s5l40.sh $1 $3
