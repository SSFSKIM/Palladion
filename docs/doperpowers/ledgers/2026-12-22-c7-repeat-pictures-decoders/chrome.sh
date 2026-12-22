#!/usr/bin/env bash
# chrome.sh TAG URLQUERY : headless Chrome with a fresh profile; ends when the page reports done (or after LIMIT seconds)
R=~/.local/share/c7-repeats; tag=$1; P=$R/prof/chrome-$tag; rm -rf "$P"; mkdir -p "$P"; : > $R/results/$tag.jsonl
"/Applications/Google Chrome.app/Contents/MacOS/Google Chrome" --headless=new --user-data-dir="$P" --no-first-run --disable-background-networking --disable-sync --use-mock-keychain --password-store=basic --autoplay-policy=no-user-gesture-required --enable-logging=stderr --vmodule='*video_decoder*=2,*decoder_selector*=2' ${EXTRA:-} "http://localhost:8917/test.html?tag=$tag&$2" > $R/$tag.browser.log 2>&1 &
pid=$!; for ((i=0;i<${LIMIT:-300};i++)); do grep -q '"done": *true' $R/results/$tag.jsonl 2>/dev/null && break; kill -0 $pid 2>/dev/null || { echo browser exited; break; }; sleep 1; done
kill $pid 2>/dev/null; wait $pid 2>/dev/null; echo "ran ${i}s"; rm -rf "$P"
