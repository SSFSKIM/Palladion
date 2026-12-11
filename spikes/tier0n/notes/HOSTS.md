# Host rules for this spike's workstreams (kept current by the lead; read before every remote GPU use)

- **05:38Z 2026-12-11: `palladion-l4` and `mini` are OPEN for untimed correctness/development work.** Other lanes' untimed gate jobs share both: any number read there is untimed. A ~25-minute timed block of another lane will be announced here; stay off both hosts during it.
- **13:10Z 2026-12-11: both hosts are ours (the landing's premerge and the other lane's mini job were cancelled).** L4: G1's untimed round-two gap continues and ends as soon as its checks are done (13:55Z at the latest); the lead's timed turn (cpu, g1, h1, s1 sections under `tools/measure`) starts the moment G1 releases its hold; nobody else touches the L4 from then until the lead says the turn is over. Mini: the lead's timed turn (H1's Metal batch, then C0+'s mini section) is queued through `tools/gate hold mac --timed`; G1's untimed Metal-port minutes queue through the same gate after it. Everyone else stays off both hosts.**
- `mini`: open for UNTIMED development (Metal), under the mini's rules (repo-facts: a by-hand run is unannounced; keep runs short; leave other projects' processes alone; a run longer than a few minutes goes under `tools/gate hold mac -- '<command>'`). Builds there only of your own targets.
- `palladion-l4`: open for UNTIMED development under `tools/l4 hold --for <work + 10 min> --reason "tier0n <ws>: <what>"`;
  release the hold (`tools/l4 release <id>`) when the batch ends. Sibling spikes share it: take no figures.
  Announced blocks when nobody of ours may touch it (no ssh, no tools/on, no hold):
  - (none yet; one two-minute replay block expected after about 05:40Z on 2026-12-10, announced here when relayed)
- Timed runs on any host: never by a workstream; scripts are prepared and the lead requests the window.
- `palladion-cpu`: Linux builds, under repo-facts' rules (load-limited ninja, one build per checkout at a time,
  `df -h ~` before a cold build: stop and report below 52 GB free).
- This MacBook: builds at 4 jobs (tools/env). **No GPU program of ours runs on the MacBook at all, however short (coordinator's rule, 2026-12-11): every Metal check goes to the mini.**
