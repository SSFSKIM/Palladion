Q2 (the daemon job). Read at origin/main b414bf502, from a read-only helper's reading. I checked its load-bearing citations myself: job_queue.h:1-16, jobs.h:50-56, process.cpp:96-101, client.py:7-10, and the root spec's I5 at :125 (the helper cited :124, which is off by one).

Answer: YES, with a named cost. About 400-700 lines in C1's files (daemon/core, ipc, jobs, the client and the runner), a daemon-side per-call timeout that does not exist today, and three judgments that are C1's and one that is the owner's.

What exists and a session reuses:
- Failure by name: build diagnostics are registered codes (ir/diagnostics.h:20-23). A failed build returns diagnostics and writes nothing (jobs.cpp:353-361). A JobError becomes Failed, and anything else Internal (job_queue.cpp:106-118).
- No leftover output: build_package works in memory and returns nothing on failure (daemon/jobs/src/build.cpp:641-664). The package is written only on success, atomically (jobs.cpp:190, :364).
- State a failed build can leave: the process counters and the blob-digest memo (build.cpp:37, :488-489, :524-525; keyed by file metadata, so it stays correct) and the typesetting caches (evicted per batch). No session state exists to go stale. An exception inside the bake's thread pool terminates the daemon (cpp/eval/src/bake.cpp:305-314), which is a crash-only exit, not a poisoned structure.
- Child processes: media::ChildProcess (cpp/media/src/process.cpp) spawns cleanly and names how the child exited. But it never reads stdout, and its close() is a blocking waitpid with no kill (:96-101, :205-236).

What is missing:
(a) The wait. A running job has no channel to its client: JobRequest carries no connection (core/jobs.h:50-56), the server loop owns every socket, and daemon.fbs has no daemon-to-client message during a job. The route I recommend is the PEER route: the builder is the client that submitted the build, the scene process the runner already runs (runner/__init__.py:372-397), which holds the author's live objects anyway. That needs Call and Answer messages, a channel in JobRequest, routing in the server loop with the worker blocking on the answer, and call dispatch in client.py and the runner (about 350 lines). The spawn route (the daemon starts a builder) costs more: a two-way process helper with kill, the interpreter and environment carried per request since one daemon serves several worktrees, and orphans on _Exit or SIGKILL. I'd not take it.
(b) Failing by name. A dead peer is not seen today: close_conn lets the job run on unanswered (server.cpp:361). Needed: a read of the connection's close and a per-call timeout in the wait, a verify_root check of each answer (ipc already has it, jobs.h:94-98), and new codes, for example BAKE_BUILDER_GONE, BAKE_BUILDER_TIMEOUT and BAKE_BUILDER_REPLY. About 70 lines.
(c) No state left behind. It already holds for the build path. The peer route adds nothing that outlives the job. The spawn route would need a kill-and-reap guard.

The named cost that matters most: the daemon runs ONE serial worker (job_queue.h:1-16), and a job holds it from admission to hand-off. A build session holds it for the whole bake. The only timeout on main is the job owner's client deadline, which kills the daemon (client.py:7-10, :982-988), and a client whose job is only queued never kills. Under the peer route the job's owner IS the builder, so if the builder hangs inside author code, no one enforces a deadline, and every other session's build on that daemon (shared per user runtime dir) waits indefinitely. A daemon-side per-call timeout is therefore required, not optional, and it is a new kind of bound in C1's daemon.

Needs C1's word:
- whether a build may hold the serial worker for a session, against the concurrency below-package NX7 plans (specs/2026-12-11-below-package-design.md:769);
- the per-call timeout's value and whether a timeout fails the job or ends the daemon;
- whether the session job is Replay::Yes (a replay reruns author code).
Needs the owner's word: root I5 item 1 (palladion-design.md:125) says the builder "is short-lived and its only output is Composition IR". A builder that answers the daemon's calls during a build changes that binding clause. X keeps it as written.

What a wrong answer costs later:
- If the per-call timeout were left out or set wrong, one hung step function would stall every agent's builds on a machine until someone kills the daemon. That cost is operational and recurring, the costliest item here.
- If I5 isn't amended, the spec contradicts the build.
- The rest (message types, failure codes) is local and reversible.
Flip condition 2 as V5 states it ("cannot be held by the crash-only daemon") does not fire. It CAN be held, but only with the daemon-side timeout and C1's yes on holding the worker. If C1 says a build may not hold the worker for a session, the condition fires.
