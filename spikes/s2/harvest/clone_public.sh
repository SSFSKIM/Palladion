#!/usr/bin/env bash
# Shallow-clone every repo in repos.txt (owner/name per line, '#' comments) into
# $S2/sources/<owner>_<name> as untrusted data (never executed), skipping existing clones.
# Usage: bash clone_public.sh [repos.txt]   (S2 defaults to ~/.local/share/palladion-spikes/s2)
set -u
S2=${S2:-$HOME/.local/share/palladion-spikes/s2}
LIST=${1:-$(dirname "$0")/repos.txt}
mkdir -p "$S2/sources"
grep -v '^\s*#' "$LIST" | awk '{print $1}' | grep . | while read -r r; do
  d="$S2/sources/${r/\//_}"
  [ -d "$d/.git" ] && continue
  echo "$r"
done | xargs -P 8 -I{} sh -c 'r={}; d="'"$S2"'/sources/$(echo $r | tr / _)"; GIT_LFS_SKIP_SMUDGE=1 git clone -q --depth 1 --filter=blob:limit=2m "https://github.com/$r" "$d" 2>/dev/null || echo "FAILED $r"'
