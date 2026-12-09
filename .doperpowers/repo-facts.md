# Repo facts — Palladion

Facts for executors (C1 `FD1`, `FD2`, contract `Y9`). Owned by K0. This file adds
requirements and never relaxes a plan.

## Bootstrap (once per machine and lock)

- `tools/bootstrap` builds the dependency install for this checkout's lock
  (`deps.lock` plus `deps.d/*.lock`) at `~/.local/share/palladion-deps/<platform>/<lock hash>/`
  (root overridable with `$PALLADION_DEPS`). A second run prints the versions and does
  nothing. It writes nothing in the repository, and worktrees with the same lock share
  one install. Packages are built once per recipe under `<platform>/pkgs/`. A published
  install never changes, so a branch that changes the lock leaves every other install
  usable.
- A new dependency goes in your own fragment, `deps.d/<child>.lock`, in `deps.lock`'s
  format. Never edit `deps.lock` itself.
- `tools/bootstrap --list` shows installs and packages with their sizes.
  `tools/bootstrap --gc` removes the ones no current checkout's lock uses.
- Remote machines need it too: `tools/on mini tools/bootstrap`, `tools/on l4 tools/bootstrap`.
  Run it as its own `tools/on` call: the environment of one call is fixed when the call starts.

## Environment, build, test

- Every command runs inside `tools/env` (`tools/env <cmd>`, or `eval "$(tools/env --print)"`).
  It puts the install, the venv's `python3`/`pytest`, the pinned `cmake`/`ninja` (Linux),
  `slangc`, `flatc`, `ffmpeg` and `$VULKAN_SDK` on the paths, and puts `python/` and
  `python/palladion_materializer/src` on `PYTHONPATH`.
- Release `ctest` runs with `PALLADION_SELF_CHECK=1` (the test preset sets it; debug and
  sanitizer builds have it always): every snapshot is checked in full where it is produced,
  and every canonical encoding the frame key's plan writes is compared with the reflective
  encoder's, aborting on a difference (`cpp/ir/include/palladion/ir/self_check.h`).
- Build: `tools/env cmake --preset release && tools/env cmake --build --preset release`.
  The sanitizer build is the `sanitize` preset (address and undefined-behaviour).
  Under it, ASan's container-overflow detection stays on for our code.
  - On macOS, libc++ marks a `std::vector`'s unused capacity for ASan only in code built with
    ASan.
  - If a test links a C++ library built without ASan, and that library grows a container whose
    instantiation the test also uses, ASan reports a `heap-buffer-overflow` that is not one.
  - For this reason the preset compiles GoogleTest from source in the build itself
    (`googletest-src` in `deps.lock`), with the build's own compiler and sanitizer flags.
  - If your test links another such library that hands containers to our code, ask the C1
    session to build it the same way. Do not turn the detection off.
  - Only while you wait for that may you scope `ASAN_OPTIONS=detect_container_overflow=0` to
    that one test on Apple, with the reason in a comment.
  Build directories are `build/<preset>/`.
- Test: `tools/env ctest --preset release` and `tools/env python3 -m pytest -q`.
  GPU tests carry the label `gpu`. They skip without a device unless `PALLADION_REQUIRE_GPU=1`.
- Each directory's `CMakeLists.txt` uses `pld_library`, `pld_test` and
  `pld_rust_staticlib` (`cmake/Palladion.cmake`). Children never edit the top-level
  `CMakeLists.txt` or `cmake/`.
- All C, C++ and Objective-C++ code compiles with `-ffp-contract=off -fno-fast-math` (root `I3`).
- The compiler cache (sccache) is shared by every checkout on a machine. Its keys include the
  checkout's path, so it serves hits only to the checkout that stored them. A new worktree's
  first build on a host is therefore cold.
  - An incremental build trusts the dependencies each compile recorded.
  - The `build` and `build-sanitize` jobs end with `tools/lib/py tools/lib/check_build_deps.py
    build/<preset>`, which fails if any recorded dependency lies in another checkout, or if
    `CMakeCache.txt` names a program the install provides (`python3`, `flatc`, ...) from
    elsewhere. Remove such a build directory.
  - Run that check on a build directory you suspect.
  - The toolchain resolves a program the install provides from the install, whatever `PATH`
    the configure runs under, and names the install's Python to `find_package(Python3)`.
  - `PALLADION_BUILD_EPOCH` in `cmake/Palladion.cmake`, when raised, makes every build directory
    recompile everything on its next build and makes older cache entries miss. Nobody needs to
    delete build directories by hand.
- Linux builds and CPU tests run on the L4: `tools/on l4 '<command line>'`. It syncs this
  worktree to `~/c1/<worktree>/` there and runs the line inside `tools/env`. The same
  works for `tools/on mini` (the Metal Mac).

## Gate

- `tools/gate list` shows the jobs. `tools/gate run <job|group>... [--host h1,h2]` runs them.
  Logs and artifacts go to `~/.local/share/palladion-gate/runs/<id>/`, never into the repository.
- Hosts (`ci/hosts.toml`):
  - `mac`: the mini over ssh.
  - `mini`: the same machine, for runs that must happen there.
  - The mini stays logged in at its console as a standing state (a locked screen is fine).
    After a reboot, someone logs back in.
  - If `gpu-smoke` reports no Metal device, the mini is logged out. A session does not touch the
    mini's login settings; it reports it.
  - `linux`: GitHub's hosted Ubuntu 22.04 in CI, the L4 in the local loop.
  - The mini is shared. Its gate jobs run at `nice 10` (`timed = true` in a job entry opts out).
    Before each job there the gate itself reads its quiet file on the mini (`quiet_file` in
    `ci/hosts.toml`, `~/.local/state/ci-quiet`; another session's, never written) and waits out
    any line in force, re-reading while it waits.
  - By hand (`tools/on mini …`), read that file first
    (`ssh mini 'date -u +%FT%RZ; cat ~/.local/state/ci-quiet'`) and start nothing while a line is in
    force, unless every such line carries `niced-ok` and you run under
    `PALLADION_SCCACHE_NICE=10 nice -n 10 …` (the variable sends compiles to a niced sccache server).
  - `l4`: the L4's GPU.
  - `cross`: comparisons over other hosts' artifacts, on the L4.
  - Before a run starts jobs on a machine, the gate checks its free disk against
    `min_free_gb`. A machine below it fails at once with `host <h> has N GB free, needs M`.
    Free space there before running again.
- Jobs are `[[job]]` entries in your own `ci/jobs.d/<child>.toml`. Several files may add
  entries to one job name. Group membership is set with `groups = ["premerge"]` or
  `["xbackend"]`. A cross-host comparison is a job on `cross` with
  `consumes = [{ job = "<job>", hosts = ["mac", "l4"] }]`. It reads
  `$PALLADION_GATE_INPUTS/<job>/<host>/`.
- Test data that is never committed lives in the blob store, and the gate delivers it:
  - Declare it in a committed manifest:
    `tools/gate blobs add ci/blobs/<child>.json <name> <file>` stores the file in this Mac's
    store and writes the entry `{"name", "blob": "sha256:…", "size"}`.
  - The job entry names the manifest with `blobs = "ci/blobs/<child>.json"` and reads
    `$PALLADION_GATE_BLOBS/<name>`.
  - Before the job runs, the gate puts each blob into the host's store over ssh, resuming
    an interrupted copy, and checks its size and hash there.
  - A blob missing from this Mac's store fails the job before anything is sent.
  - Such a job lists only owner hosts (`mac`, `mini`, `l4`, `cross`), never `linux`:
    the hosted runner refuses it.
  - Outside the gate, run the same command with
    `tools/gate blobs run ci/blobs/<child>.json '<command>'`. Nothing runs if a blob is missing
    or does not hash to its id.
  - Blob bytes never go into a log, an artifact or a commit.
  - If premerge's `gate-blobs-selftest` reports its blob missing, regenerate it with
    `tools/lib/py tools/lib/gate_blob_selftest.py put`.
- Fixed job names (`FD2`): `build`, `build-sanitize`, `unit`, `unit-sanitize`, `rhi-battery`,
  `typeset-corpus`, `reference`, `examples`, `replay`, `encode-check`.
  Fixed groups: `premerge` and `xbackend`.
- `examples` runs every scene in `examples/SUPPORTED` as
  `python3 examples/<dir>/scene.py --all --preset preview --out <dir>`. Add a line there,
  not a job.
- A timed job takes the machine's measurement lock (`~/locks/measure`) and records the load average.

## Landing

1. Push the branch and open a pull request into `main`.
2. Before landing:
   - merge `main` into the branch and push;
   - get a clean milestone review;
   - with a clean worktree at the pushed head, run `tools/gate run premerge --post`. It
     sets the commit statuses `premerge (mac)`, `premerge (l4)` and `premerge (cross)`
     on that exact commit;
   - wait for the hosted check `premerge (linux)`.
3. Land: `tools/land <branch> --message "<body, ending with your session line>"`. It refuses:
   - a main checkout with changes, or a local `main` ahead of `origin/main`;
   - a head missing any green premerge context;
   - a head that lacks a commit of `origin/main` touching anything outside `docs/`.
   It merges with a merge commit pinned to the tested head.
4. When the L4 is down, `--owe l4` lands without that context. The debt is written on the
   pull request and must be cleared before the child closes.
5. Documents go to `main` directly under the same lock, always with `-k` (without it the
   lock file is unlinked on exit and the next two writers lock different files):
   `lockf -k -t 300 "$(git rev-parse --path-format=absolute --git-common-dir)/palladion-land.lock" <command>`.

## The L4 on demand

- The L4 is rented by the hour, so it pauses itself when nothing of ours needs it and comes back
  when something does. `ssh palladion-l4` (so `tools/on l4`, the gate and its artifact fetches)
  finds it running, or waits while it resumes: a delay of minutes, never a failure the pause caused.
  A resumed machine is checked before anyone reaches it. A different GPU, driver, Vulkan version or
  disk, or a lost blob or compiler cache, is refused with the difference named, until
  `tools/l4 accept --reason R` takes it as the new baseline. Checkouts and dependency installs come and
  go with sessions' work: one missing since the pause is logged, not refused.
- "In use" is decided on the machine by its idle agent (`tools/l4agent/l4agent.py`). It counts:
  - a logged-in ssh session;
  - the measurement lock (`~/locks/measure`) while held;
  - an unexpired hold;
  - GPU utilisation;
  - a detached process of ours that is using CPU.
  It pauses after 20 idle minutes (the machine-local config sets the figure).
- Keep it up deliberately with a hold: `tools/l4 hold --for 2h --reason "<why>"` (or
  `--until 2026-12-08T18:00Z`). A hold expires on its own and reaches at most 12 hours ahead.
  `tools/l4 release <id>` ends it early. `tools/l4 status` shows what keeps it up, the holds, and
  any failed pause. `tools/l4 pause` lets it pause as soon as nothing is in use.
- A resume may land on other hardware, so a timing comparison never spans one:
  - `tools/l4 token` prints the uptime token (the kernel's boot id).
  - A timed run records the token beside its figures.
  - A before-and-after pair is valid only when both halves carry the same token.
- A host-key error for `palladion-l4` is never overridden (no `ssh-keygen -R`, no
  `StrictHostKeyChecking=no`): a paused machine's address passes to other customers, so the error may
  mean the alias points at a stranger's machine. Tell the C1 session instead.
- A resume is a real boot (seen 2026-12-09: new boot id, `/run` cleared, new address, new host keys).
- The client probes port 22 with a bare TCP connection before each ssh, so the L4's sshd and
  fail2ban must not count a connection that closes before authentication as a failed login.
  fail2ban's `normal` mode does not; its `aggressive` and `ddos` modes, and sshd's
  `PerSourcePenalties` (OpenSSH 9.8 and later), would ban the client.

## Public repository

- No session approves a fork's workflow run. A fork controls its own copy of the
  workflow, and an approval gives it the hosted runners' compute.
- Nothing the gate posts, and nothing a workflow prints or uploads, carries a machine's
  hostname or address (beyond the aliases `mini` and `palladion-l4`), a token, an account
  identifier or the environment.
