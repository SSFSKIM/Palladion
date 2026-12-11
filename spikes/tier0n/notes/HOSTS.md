# Host rules for this spike's workstreams (kept current by the lead; read before every remote GPU use)

- **05:38Z 2026-12-11: `palladion-l4` and `mini` are OPEN for untimed correctness/development work.** Other lanes' untimed gate jobs share both: any number read there is untimed. A ~25-minute timed block of another lane will be announced here; stay off both hosts during it.
- **Advance notice (06:2xZ): another lane's ~30-minute timed block on `mini` and `palladion-l4` together starts within 1-2 hours; the lead will post the start here and message you. At that time stop your own processes on both (by pid), release your L4 hold (by id), and stay off both until the lead says it ended. Keep L4 holds short until then. Our own timed window follows it: have `timed.sh` ready, trimmed to the runs the verdict needs, with its length.**
- `mini`: open for UNTIMED development (Metal), under the mini's rules (repo-facts: a by-hand run is unannounced; keep runs short; leave other projects' processes alone; a run longer than a few minutes goes under `tools/gate hold mac -- '<command>'`). Builds there only of your own targets.
- `palladion-l4`: open for UNTIMED development under `tools/l4 hold --for <work + 10 min> --reason "tier0n <ws>: <what>"`;
  release the hold (`tools/l4 release <id>`) when the batch ends. Sibling spikes share it: take no figures.
  Announced blocks when nobody of ours may touch it (no ssh, no tools/on, no hold):
  - (none yet; one two-minute replay block expected after about 05:40Z on 2026-12-10, announced here when relayed)
- Timed runs on any host: never by a workstream; scripts are prepared and the lead requests the window.
- `palladion-cpu`: Linux builds, under repo-facts' rules (load-limited ninja, one build per checkout at a time,
  `df -h ~` before a cold build: stop and report below 52 GB free).
- This MacBook: builds at 4 jobs (tools/env); GPU programs only through tools/env under the load guard
  (start below a one-minute load of 30, stop above 60), only kernels whose loops are all bounded and that
  already passed on the L4 or on a CPU model; anything that could hang a GPU waits for the mini.
