#!/usr/bin/env bash
# Spike B's knock-out batch on one host (spikes/gpulayer/notes/knockouts.md): run.py's rows for
# each scene and preset, KO_RUNS measured runs each. Timed, it runs under the caller's
# measurement lock (tools/measure spikes/gpulayer/knockouts/batch.sh), which run.py never takes.
#
#   [KO_SCENES=vertex_form,expr_surface,foundation_seams] [KO_PRESETS=master-1080p,master-4k] [KO_RUNS=3] \
#     spikes/gpulayer/knockouts/batch.sh
#
# Rows: baseline, null, nodispatch, replay, nodispatch1; stage clocks in the two nodispatch rows.
# One JSON line per row on stdout and in spikes/gpulayer/knockouts/out/rows.jsonl.
set -euo pipefail
cd "$(dirname "$0")/../../.."
scenes=${KO_SCENES:-vertex_form,expr_surface,foundation_seams}
scenes=${scenes//,/ }
presets=${KO_PRESETS:-master-1080p,master-4k}
presets=${presets//,/ }
runs=${KO_RUNS:-3}
rows=${KO_ROWS:-baseline,null,nodispatch,replay,nodispatch1}
echo "[ko] batch: scenes [$scenes] presets [$presets] runs $runs rows $rows; load $(uptime | sed 's/.*load average[s]*: //')" >&2
status=0
for preset in $presets; do
  for scene in $scenes; do
    python3 spikes/gpulayer/knockouts/run.py "$scene" --preset "$preset" --rows "$rows" --runs "$runs" \
      --stages nodispatch,nodispatch1 || status=1
  done
done
exit $status
