#!/bin/bash
# Sparse, blobless clones of three emoji repos; checks out only the SVG paths.
set -euo pipefail
B=~/.local/share/palladion-spikes/s2/src-repos
clone() { # name url pattern
  local d=$B/$1
  if [ ! -d $d ]; then
    git clone -q --filter=blob:none --no-checkout --depth 1 "$2" $d
    git -C $d sparse-checkout set --no-cone "$3"
    git -C $d checkout -q
  fi
  echo "$1 $(git -C $d rev-parse HEAD) $2 $(git -C $d ls-files | grep -c '\.svg$')"
}
clone fluentui-emoji https://github.com/microsoft/fluentui-emoji '/assets/*/Color/*.svg'
clone openmoji https://github.com/hfg-gmuend/openmoji '/color/svg/*.svg'
clone twemoji https://github.com/jdecked/twemoji '/assets/svg/*.svg'
