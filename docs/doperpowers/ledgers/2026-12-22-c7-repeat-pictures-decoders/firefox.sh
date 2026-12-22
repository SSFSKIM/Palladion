#!/usr/bin/env bash
R=~/.local/share/c7-repeats; tag=$1; P=$R/prof/ff-$tag; rm -rf "$P"; mkdir -p "$P"; : > $R/results/$tag.jsonl
cat > "$P/user.js" <<'U'
user_pref("media.autoplay.default", 0); user_pref("media.autoplay.blocking_policy", 0); user_pref("app.update.enabled", false);
user_pref("datareporting.policy.dataSubmissionEnabled", false); user_pref("toolkit.telemetry.enabled", false); user_pref("browser.aboutwelcome.enabled", false);
user_pref("app.normandy.enabled", false); user_pref("browser.shell.checkDefaultBrowser", false);
U
MOZ_LOG="PlatformDecoderModule:4,MediaDecoder:1" MOZ_LOG_FILE=$R/$tag.moz $R/tmp/ff/Firefox.app/Contents/MacOS/firefox --headless --no-remote --profile "$P" "http://localhost:8917/test.html?tag=$tag&$2" > $R/$tag.browser.log 2>&1 &
pid=$!; for ((i=0;i<${LIMIT:-300};i++)); do grep -q '"done": *true' $R/results/$tag.jsonl 2>/dev/null && break; kill -0 $pid 2>/dev/null || { echo browser exited; break; }; sleep 1; done
kill $pid 2>/dev/null; wait $pid 2>/dev/null; echo "ran ${i}s"; rm -rf "$P"
