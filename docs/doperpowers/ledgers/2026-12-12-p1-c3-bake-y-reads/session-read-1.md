# Architectural read of the session page (the daemon and the client): sound with changes

Reviewer `a6a898c71b0f06918` (doperpowers:adversarial-reviewer), 2026-12-12, of the session page's first version
(frozen copy, 62 lines). Links are from the repository root. Static read only; no builds, tests or GPU runs. Actual
stage parity, runner recovery and timing under load remain unverified.

## Verdict

**Sound with changes; do not start as written.** All seven areas of the brief were examined. No separate defect in
renderer isolation, per-package evaluator ownership, the native CLI's lack of a job deadline, or ending an unservable
session. A real deadline kill can still end unrelated jobs by design (root `I5`).

## Findings

1. **[Critical] Concurrent builds can corrupt a package after its atomic rename** (sections 2–4). Two sessions, or a
   session and an ordinary build, can finish to the same `<stem>.pldn` (`/python/palladion/runner/__init__.py`, 915).
   The build job (`/cpp/daemon/jobs/src/jobs.cpp`, 363–364) calls the atomic writer (`/cpp/ir/src/container.cpp`,
   186–206), whose temporary is unique only by PID. Both writers can open and truncate the same inode; A renames it
   while B's descriptor is still writing, so B alters the public file even if B's rename fails or the daemon dies.
   *Change:* require an exclusive, private temporary per publication, including when racing the ordinary writer, and a
   same-destination overlap test whose only visible bytes are complete packages. No lock across a call is necessary.
2. **[Important] A parked completion can release or overwrite another job's gate** (sections 2–3). While worker B's
   Started is partly written, parked A finishes. Today's single gate and unconditional completion handoff
   (`/cpp/daemon/core/src/server.cpp`, 401–438) replace B's gate with A's; `handed_off`
   (`/cpp/daemon/core/src/job_queue.cpp`, 43–48) does nothing in Announcing, leaving B stuck. A gone client's
   completion can instead release B's pending Result gate prematurely. Also idle and stop (`job_queue.cpp`, 58–71) see
   only the worker, and exit (`server.cpp`, 530–571) joins only that thread. *Change:* bind the distinction: parked jobs
   never operate the worker's gates, remain live for idle and stop until retired, and shutdown can end them without
   waiting for a builder or destroying state under them. The loop remains sole socket reader. Exercise a parked finish
   during a blocked worker gate, idle expiry with only a parked session, and stop with unanswered calls; test 1 ends the
   worker job first and misses these races.
3. **[Important] The answer cannot prove which builder turn it answers** (section 2; test 4). Send query 1 and an
   answer for call N during its service. If the answer is still in the socket when the value is flushed, the loop
   handles worker events before reads (`server.cpp`, 505–518). The answer has no query index and looks identical to one
   formed after the value. Call numbers can also recur on a reused connection across requests
   (`/cpp/daemon/ipc/schema/daemon.fbs`, 48–54). *Change:* require every turn, including an answer, to echo a fresh
   request-scoped grant supplied by the preceding Call or Value, consumed once; define the next valid query index and
   the terminal disposition of a named refusal. Test buffered and split premature answers, reordered and repeated
   indices, a query after the answer, and a stale turn from a previous request. A bare call number is not enough for
   strict alternation.
4. **[Important] The opaque wire omits a binding echo and leaves the lane blocked** (sections 1–5). The platform
   session's ruling (`/docs/doperpowers/specs/2026-12-11-below-package-design.md`, 708) requires the state echoed in the
   value, one spelling per state, and named refusal of unknown and unservable queries. The proposed envelope exposes
   only numbers and bytes; ipc verification (`/cpp/daemon/ipc/src/wire.cpp`, 9–27) knows no jobs schema. *Change:* give
   core one canonical triple from the envelope or a registered decoder, have jobs validate membership and servability
   by name on the session thread, and require the client to check the returned tag. Test missing, unknown and
   mismatched tags, unsupported reads, and per-call counts. Ending the session on job failure is consistent: one
   session is one job. Separately, the file table assigns the lane the unwritten payload tables, and a fake builder
   alone cannot initiate a daemon call: `/cpp/daemon/jobs/src/build.cpp` (660) has no callback. Give the lane a fake
   daemon-side driver and codec as well as the fake builder; move the real tables, real evaluator and declared-read
   parity, and test 7, to integration. Include the generated bindings in the leave for each schema (`daemon.fbs`, 7–8;
   `/cpp/daemon/jobs/schema/jobs.fbs`, 12–15).
5. **[Important] The clocks leave stalled transfers and delayed reads undecided** (section 2; test 5). The amendment's
   section (g) (`/docs/doperpowers/plans/2026-12-12-p1-c3-python-bake-amendment.md`, 311) says last byte to last byte.
   A builder that stops reading mid-Call or mid-Value leaves flush (`server.cpp`, 337–354) at EAGAIN indefinitely,
   before that timer starts. Conversely, an on-time answer can sit unread while the loop is descheduled; a stream read
   cannot tell when it arrived. *Change:* define cumulative intervals from completed Call or Value flush to complete
   Turn receipt, excluding service and dispatch delay, resolve readable-at-expiry before declaring timeout, and bound a
   stalled outbound transfer separately as a session-only failure. If exact peer time rather than observable socket
   time is required, settle that with the platform session. Keep `FD14`'s first-byte drain and no-kill stall rule
   (`/docs/doperpowers/ledgers/2026-12-05-p1-c1-k3-report.md`, 87–92) at every client wait, starting after the entire
   turn is sent. Test two individually short builder intervals exceeding the budget together, an unread large call or
   value, and a partial next frame followed by a genuinely silent daemon turn. Test 5 as phrased passes a timer reset
   on every query.
6. **[Important] A callback can re-enter the outstanding build's connection** (sections 3–5). With no earlier measure
   provider, the runner (`runner/__init__.py`, 901–916) installs `DaemonMeasure(runner.connect)` and uses that same
   cached client for the build. A handler making a first uncached measurement calls measure on it
   (`/python/palladion/runner/measure.py`, 50–57); the server (`server.cpp`, 255–260) closes on the nested Submit.
   *Change:* reserve the connection for the session until the terminal Result; reject reentrant ordinary calls locally
   and require the runner to route allowed auxiliary jobs through a separate client. Test a handler attempting a nested
   job and one raising before returning its answer.
7. **[Important] Loss after the first query is not covered by the replay test** (section 2; tests 2–3).
   `Client._call` (`/python/palladion/client/client.py`, 840–861) resends a bare `_Lost` even for `Replay::No`; only
   the started scope (974–998) converts it. A new query wait or failed turn write that reuses the initial-send drain
   (930–958) after Started was already consumed can wrongly report "ran nothing". This is a constraint on new code, not
   a demonstrated current replay. *Change:* bind Started as irreversible through all nested I/O; test EOF before the
   first Value, failed and partial turn writes, and a close after the final answer before publication. `close_conn`
   (`server.cpp`, 356–362) currently runs started jobs on unanswered. Define cancellation against the atomic commit
   point: observed cancellation before commit suppresses publication; loss after commit may leave one complete package.
   Fresh-script recovery belongs to the runner integration, not to a fake peer alone.
