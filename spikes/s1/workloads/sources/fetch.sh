#!/usr/bin/env bash
# Downloads the pinned W-illus art into ~/.local/share/palladion-spikes/s1-sources (data only; nothing executed).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
DEST="${S1_SOURCES:-$HOME/.local/share/palladion-spikes/s1-sources}"
FLUENT_COMMIT=1ffb34c752ecf5d402f04cfb4b392c77f57c54bc
mkdir -p "$DEST/fluentui-emoji/svg" "$DEST/blankmap-world"
curl -sSfL -o "$DEST/fluentui-emoji/LICENSE" "https://raw.githubusercontent.com/microsoft/fluentui-emoji/$FLUENT_COMMIT/LICENSE"
while read -r p; do
  f="$DEST/fluentui-emoji/svg/$(basename "$p")"
  [ -s "$f" ] || curl -sSfL -o "$f" "https://raw.githubusercontent.com/microsoft/fluentui-emoji/$FLUENT_COMMIT/$p"
done < "$HERE/fluent-emoji-files.txt"
(cd "$DEST/fluentui-emoji/svg" && shasum -a 256 -c --quiet "$HERE/fluent-emoji.sha256")
MAP="$DEST/blankmap-world/BlankMap-World.svg"
[ -s "$MAP" ] || curl -sSfL -A 'palladion-s1-fetch/1.0' -o "$MAP" https://upload.wikimedia.org/wikipedia/commons/4/4d/BlankMap-World.svg
echo "45bf62cb455555028cf0a7593ceb7beef08a6298  $MAP" | shasum -c --quiet
[ -s "$DEST/blankmap-world/LICENSE.txt" ] || cat > "$DEST/blankmap-world/LICENSE.txt" <<'LIC'
BlankMap-World.svg - Wikimedia Commons, https://commons.wikimedia.org/wiki/File:BlankMap-World.svg
Revision 2021-08-14T09:25:37Z, sha1 45bf62cb455555028cf0a7593ceb7beef08a6298
Licence: Public domain (per the Commons description page; adapted from the CIA World Factbook
"Political World" 2005 map, a US-government work). Author: Canuckguy and contributors.
LIC
echo "sources ok in $DEST"
