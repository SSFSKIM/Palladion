#!/bin/bash
# Queue item 6's summary on palladion-cpu (M1 for V10, C3, 2026-12-17), run whole under queue-item.sh: fp_summary.py
# over fp.jsonl (one stream), then the raw file's size and sha256 into item6.log for the record. The raw file is kept
# until the pruned samples are on eng2, then deleted by exact path from the MacBook.
cd $HOME/c1/c3-v10-m1 || exit 1
log() { echo "$(date -u +%FT%TZ) $*" >> item6.log; }
log "summary start, load $(cut -d' ' -f1 /proc/loadavg)"
nice -n 10 python3 -I fp_summary.py fp.jsonl pop/population.json fp-summary.md fp-out > fp-summary.out 2>&1
log "summary exit $?"
log "raw fp.jsonl: $(stat -c %s fp.jsonl) bytes, sha256 $(sha256sum fp.jsonl | cut -c1-64), $(wc -l < fp.jsonl) lines"
log "summary end, load $(cut -d' ' -f1 /proc/loadavg)"
