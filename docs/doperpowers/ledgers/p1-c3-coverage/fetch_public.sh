#!/usr/bin/env bash
# Fetch each public repository of S2's harvest at the commit S2 recorded, shallow, as
# untrusted data that is only parsed, never run. Usage: clone_pinned.sh <summary.json> <dest>
set -u
SUMMARY=$1; DEST=$2
python3 -I -c '
import json,sys
for r in json.load(open(sys.argv[1]))["repos"]:
    print(r["repo"], r["sha"])' "$SUMMARY" | xargs -P 6 -n 2 sh -c '
r=$0; sha=$1; d="'"$DEST"'/$(echo "$r" | tr / _)"
[ -f "$d/.done" ] && exit 0
rm -rf "$d"; mkdir -p "$d" && cd "$d" && git init -q && git remote add origin "https://github.com/$r" &&
GIT_LFS_SKIP_SMUDGE=1 git fetch -q --depth 1 --filter=blob:limit=2m origin "$sha" 2>/dev/null && GIT_LFS_SKIP_SMUDGE=1 git checkout -q FETCH_HEAD 2>/dev/null && touch .done || echo "FAILED $r $sha"'
