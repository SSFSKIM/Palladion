# Repo facts — Palladion

Facts for executors (C1 `FD1`, `FD2`, contract `Y9`). Owned by K0. This file adds
requirements and never relaxes a plan.

## Bootstrap (once per machine and lock)

- Prerequisites, which `tools/bootstrap` checks before anything else and does not install:
  a C toolchain (`cc`: Xcode's command line tools on macOS, `build-essential` on Ubuntu) and
  rustup with the Rust that `rust-toolchain.toml` pins (`rustup toolchain install <version>`).
- `tools/bootstrap` builds the dependency install for this checkout's lock
  (`deps.lock` plus `deps.d/*.lock`) at `~/.local/share/palladion-deps/<platform>/<lock hash>/`
  (root overridable with `$PALLADION_DEPS`). A second run prints the versions and does
  nothing. It writes nothing in the repository, and worktrees with the same lock share
  one install. Packages are built once per recipe under `<platform>/pkgs/`. A published
  install never changes, so a branch that changes the lock leaves every other install
  usable.
- Builds keep the Rust crates' outputs (libraries, programs and test executables) in
  `~/.local/share/palladion-rust-store/`, one entry per content key, so a checkout whose crate
  matches one already built links them and runs no Cargo. The store stays under 12 GB on Linux
  and 5 GB on macOS (`$PALLADION_RUST_STORE_GB`) by evicting the least recently used entries;
  one of the typesetting crate is 1.5 GB on Linux. Deleting the directory whole is always safe:
  the next build rebuilds in its tree. `$PALLADION_RUST_STORE` moves it;
  `PALLADION_NO_RUST_STORE=1` turns it off (it is off under `CI`).
- What `pld_shaderc.py` makes of a shader module is kept the same way, by the content of every
  file the module reads, in `~/.local/share/palladion-shader-store/` (4 GB,
  `$PALLADION_SHADER_STORE_GB`; `$PALLADION_SHADER_STORE`; `PALLADION_NO_SHADER_STORE=1`).
- A new dependency goes in your own fragment, `deps.d/<child>.lock`, in `deps.lock`'s
  format. Never edit `deps.lock` itself.
- A system package only some machines need (a CPU Vulkan driver for the machines without a GPU)
  is an extra, never a base `apt` entry, which every Linux host would install: in your fragment,
  `[system.linux-x86_64] apt_extras = { <name> = ["<apt package>", ...] }`. Only
  `tools/bootstrap --extra <name>` installs it, on the machine it runs on, and prints the
  versions it installed. A job that needs it starts its line with
  `tools/bootstrap --require-extra <name> &&`: that checks the machine's own packages, prints
  their versions into the job's log, and otherwise fails naming the fix. A role whose hosted
  runner needs it lists it in its `bootstrap_extras` (`ci/hosts.toml`); its other machines get
  it by hand (`tools/on <machine> tools/bootstrap --extra <name>`).
- `tools/bootstrap --list` shows installs and packages with their sizes.
  `tools/bootstrap --gc` removes the ones no current checkout's lock uses.
- Remote machines need it too: `tools/on mini tools/bootstrap`, `tools/on l4 tools/bootstrap`.
  Run it as its own `tools/on` call: the environment of one call is fixed when the call starts.
  A fresh Linux machine whose system Python is older than 3.11 (Ubuntu 22.04) cannot take a
  `tools/on` sync yet, since the sync's last step runs Python there: clone the repository on it
  and run `tools/bootstrap` from that clone once.

## Environment, build, test

- Every command runs inside `tools/env` (`tools/env <cmd>`, or `eval "$(tools/env --print)"`).
  It puts the install, the venv's `python3`/`pytest`, the pinned `cmake`/`ninja` (Linux),
  `slangc`, `flatc`, `ffmpeg` and `$VULKAN_SDK` on the paths, and puts `python/` and
  `python/palladion_materializer/src` on `PYTHONPATH`.
- Last, it reads the machine's own file, `~/.config/palladion/machine.env` (`NAME=value`
  lines, outside the repository). A machine without the file is uncapped.
  - This Mac's file caps builds at 4 jobs (`CMAKE_BUILD_PARALLEL_LEVEL`, `CARGO_BUILD_JOBS`).
  - It also sets the load limits that GPU test binaries obey (`cmake/gpu_test_guard.cpp`):
    such a binary does not start while the one-minute load is above `PALLADION_LOAD_CEILING`
    (30), and stops itself if the load rises above `PALLADION_LOAD_STOP` (60). Either one is a
    failure that names the load; rerun when the machine is quieter.
  - The guard is in every test labelled `gpu` and in the RHI battery. The shell and Python GPU
    programs (`run_gpu.sh`, `perf/tools/pdl/gpu_check.py`) do not carry it: on this Mac start
    them only under a load of 30, and stop them above 60.
  - `PALLADION_DAEMON_IDLE_EXIT` is how long, in whole seconds, a `palladiond` that no client
    uses lives before it ends itself (0 for never; 3600 when unset or empty). A machine sets it
    so that an idle daemon holds its GPU memory for less time. The L4 sets 300. A daemon
    started with `--idle-exit` (only tests pass it) ignores the variable. A value that is not
    a whole number of seconds stops the daemon from starting, and the error names the
    variable. A client's start line ("started palladiond pid …") ends with the limit in force
    and where it came from. The variable reaches a daemon only through the environment of
    whatever starts it. So a command run outside `tools/env`, which never reads this file,
    gets the default.
  - `PALLADION_FRAME_PATH` says who draws a video (`palladion master`, `palladion chunks`,
    `scene.py --encode`) and a picture (`palladion frame`, `sheet`, `storyboard`, `pick` and
    `preview`, a script's own frame and sheets). Unset: the frame loop (C12), and the present
    renderer for what the loop refuses, which a line with `FRAME_LOOP_REFUSED` in the daemon's
    log says, and of a video standard error and `--json`'s `loop_refused` too. A package that
    only the loop can draw (a gradient, a group that shows as one, a blend mode) has its
    `render` and `keys` by the loop as well. `present`: the
    present renderer. `loop`: the loop alone, whose refusal is an error, and `render` and `keys`
    are the loop's too: these two are the present renderer's where the variable isn't `loop`. So the
    render key that `frame` prints isn't the one `keys` gives; its `renderer` says who drew.
    The loop keeps no frame cache. One daemon serves unset and
    `present`; `loop` has its own, by its socket's name, and `palladion daemon status` and
    `stop` reach it only with the variable set. `PALLADION_2D` picks the loop's 2D function:
    `coverage2d` (N5's, also when unset) or `tier0` (today's). `PALLADION_LOOP_FRAMES_MB`
    caps the GPU memory the loop's frames may take, and `PALLADION_LOOP_RINGS_MB` that of its
    encoders' surfaces. `PALLADION_GPU_ADAPTER` picks its device
    by a part of the name; Mesa's CPU driver is taken only so (`llvmpipe`, with
    `VK_DRIVER_FILES=$PALLADION_LAVAPIPE_ICD`).
  - `tools/env python3 cpp/gpu/testkit/run_on_processor.py [-R SUITES] [-T CASES]` runs a build's GPU tests on Mesa's processor
    driver, each case in a process of its own, on any pool machine (`devcloud run --cores 32 …`): no card, no queue for one. Use it
    before a kernel's first run on a card: a read by a bad address, which hangs a card, ends one process there. It judges what
    is drawn, not NVIDIA's compiler or its times.
  - `PALLADION_REQUIRE_GPU=1` on every GPU suite run by hand: without it a suite whose device doesn't open skips all of its
    tests and exits 0. On Metal validation is asked for unless told otherwise, and then needs `MTL_DEBUG_LAYER=1` and
    `MTL_SHADER_VALIDATION=1`; with `PALLADION_GPU_API_VALIDATION_ONLY=1` the first alone, which the lit view needs, since
    the shader validation doubles a kernel's threadgroup memory past what Metal allows.
  - `PALLADION_MARKS=1`, for a hung GPU on Vulkan (`cpp/gpu`; Metal ignores it): as the stall watchdog
    ends the process it first prints, for each submission outstanding on the device, the dispatch, draw,
    copy or fill the device had not finished and its neighbours. Each of them then writes a timestamp, so
    set it for a diagnosis, never for a timed run. `cpp/gpu/src/watchdog.h` (`marksAsked`) says more.
  - `PALLADION_GPU_FIGURES=1`, for a slow kernel on Vulkan: a line for each pipeline built, with its registers
    and what the driver spilled. `docs/gpu-figures.md` says how to read them and what to try.
  - A pointer that a kernel moves by a wrong index reads 0 and writes nothing on an NVIDIA GPU, and nobody is told
    (`DeviceFacts::strayReach`), so something missing in a picture may be one. The guard (`DeviceOptions::guard`) on the
    software driver names it. `PALLADION_GPU_MOAT=0` makes it lose the device again, and hold the card for all who share it.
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
- Test: `tools/env ctest --preset release` and `tools/env python3 -m pytest -q -n auto`.
  - Of the frame loop's model (`pld_loop_model_test`) that searches a share. `PALLADION_LOOP_MODEL_WHOLE=1` before `ctest`
    is the whole search, half an hour of a processor: premerge's `n4-loop-model-whole` makes it where `cpp/render/loop`
    changed, and a change to its core or model runs it before it is handed on.
  - `-n` runs pytest on pytest-xdist's workers, as `unit` does. A shared machine's `test_workers`
    (`ci/hosts.toml`) is how many `-n auto` starts there, in a gate node and through `tools/on`. Each worker gets a daemon runtime
    directory of its own (the root `conftest.py`), so a test that reaches the default daemon shares
    it with no other worker. Anything else a test writes goes under its `tmp_path`: tests run in any
    order and at once, so one that needs a fixed path, a port or the tree is not parallel-safe.
  - A gate job writes Python bytecode under the run's runtime directory (`PYTHONPYCACHEPREFIX`),
    never into the checkout; the gate's own scripts write none (`tools/lib/py`).
  - Every ctest test has a time bound, by whatever route it runs: its own `TIMEOUT`, or 1200 s in
    the release build, and 1800 s in the sanitize build and for every test labelled `gpu`
    (`cmake/Palladion.cmake`). ctest ends a
    test past it and names it (`***Timeout`). ctest's `--timeout` does not lengthen a bound;
    `-DPALLADION_TEST_TIMEOUT=<s>` at configure changes the default for that build directory.
  - In `pld_daemon_python` and `pld_daemon_cli_python`, a test still running after 300 s fails
    by name, with every thread's stack (`cpp/daemon/core/tests/py/daemon_test_bound.py`).
  GPU tests carry the label `gpu`. They skip without a device unless `PALLADION_REQUIRE_GPU=1`.
  `PALLADION_REQUIRE_METAL_TOOLCHAIN=1` makes `pld_render_tier1_tile_pixel_rate` (labelled `gpu`, macOS
  only) fail when its AIR step cannot run for want of `xcrun metal`, instead of skipping that step;
  `gpu-smoke` sets it beside `PALLADION_REQUIRE_GPU=1`, and the mini has the toolchain (Gate, below).
- Each directory's `CMakeLists.txt` uses `pld_library`, `pld_test` and
  `pld_rust_staticlib` (`cmake/Palladion.cmake`). Children never edit the top-level
  `CMakeLists.txt` or `cmake/`.
- All C, C++ and Objective-C++ code compiles with `-ffp-contract=off -fno-fast-math` (root `I3`).
- The compiler cache (sccache) and what it holds are shared by every checkout on a machine: a C++
  file compiled in one is not compiled again in another whose preprocessed source and options are
  the same. `cmake/sccache-launch` gives the cache one self-contained text for each compile, with paths
  relative to the build directory.
  A definition that holds the checkout's absolute path (`-DX="${CMAKE_SOURCE_DIR}/..."`) keeps its
  file out of the sharing: give it to the one source that reads it, with `pld_source_paths`
  (`cmake/Palladion.cmake`), not to a target of many.
  - An incremental build trusts the dependencies each compile recorded.
  - The `build` and `build-sanitize` jobs end with `tools/lib/py tools/lib/check_build_deps.py
    build/<preset>`, which fails if any recorded dependency lies outside this checkout, the
    install the build was configured against, the toolchain and the platform SDK (another
    checkout's file, or a header from `/usr/local` or Homebrew), naming the object; or if
    `CMakeCache.txt` names a program the install provides (`python3`, `flatc`, ...) from
    elsewhere. Remove a build directory that read another checkout. A file a build must read
    from elsewhere is listed in that file's `OUTSIDE`, by path, with its objects and why.
  - On macOS the toolchain names the SDK outright (`CMAKE_OSX_SYSROOT`): without it Apple
    clang searches `/usr/local/include` ahead of the install's headers. `tools/env` clears
    `CPATH` and the other include path variables.
  - Run that check on a build directory you suspect.
  - The toolchain resolves a program the install provides from the install, whatever `PATH`
    the configure runs under, and names the install's Python to `find_package(Python3)`.
  - `PALLADION_BUILD_EPOCH` in `cmake/Palladion.cmake`, when raised, makes every build directory
    recompile everything on its next build and makes older cache entries miss. Nobody needs to
    delete build directories by hand.
- Linux builds and CPU tests run off this Mac, on the CPU build machine (`palladion-cpu`) or the L4:
  `tools/on l4 '<command line>'` (`tools/on` takes a host, a machine of `ci/hosts.toml` or any ssh
  alias; a host reaches its `machine`, so `tools/on l4` is always the L4). It syncs this
  worktree to `~/c1/<worktree>/` there and runs the line inside `tools/env`. The same
  works for `tools/on mini` (the Metal Mac).
  - A sync is refused while a process still works in that checkout there (an earlier run's node, a
    test's `palladiond`). The message names each pid, its command and any gate run that left
    it; `--no-sync` runs beside them.
  - A sync uploads into `~/c1/.stage.<worktree>.*` beside the checkout and changes the checkout
    only in its last step, which needs the whole file list; a gate run's last step is refused once
    a later attempt of the run has begun there or the attempt was stopped.
  - `palladion-cpu` (64 cores) is shared by every session's builds, so four rules hold there.
    A build passes ninja a load limit: `tools/on` exports `PALLADION_BUILD_LOAD` there
    (`build_load`), so `cmake --build --preset <p> ${PALLADION_BUILD_LOAD:+-- -l $PALLADION_BUILD_LOAD}`
    (Cargo's own jobs do not follow it); without a limit a dozen builds at once each take ten
    times as long. One build or test run per checkout at a time: ninja does not lock a build
    directory, and a remote run outlives a local command that timed out or was stopped, so look
    for processes under your checkout first and wait for them or stop them by pid. Keep at
    least 50 GB free there: a gate run needs only `min_free_gb` (30) to start, but every lane's
    hand builds share the disk and a cold release plus sanitize checkout is about 9.4 GB. So
    read `df -h ~` there before a cold build, and below the floor first remove your own
    checkouts of landed or dropped heads, by name. The rule
    against stopping processes or deleting files by a pattern holds here as on every machine
    (`CLAUDE.md`, Traps).
  - Hosts are booked in slots by the coordinating session: ask it for one before timed or heavy
    work. A timed block takes a host hold: `tools/on <host> --hold --for 90m --holder <session>
    --reason '<block>'` (at most 6 h) prints a token, `tools/on <host> --hold-release <token>` ends
    it and `--hold-status` shows it. While one is live, `tools/on` refuses to sync or run there
    (exit 77) and `tools/gate` waits for it as for a busy slot, unless `PALLADION_HOST_HOLD=<token>`
    is in the environment. A hold stops only work that starts after it. A hold file that cannot be
    read refuses too: `--ignore-unreadable-hold` goes on, `--hold-release --force` clears it, both
    logged there.
  - The build machines `palladion-eng1` to `palladion-eng6` (16 vCPUs and 64 GB up to eng3, 48 vCPUs
    and about 185 GB from eng4; no GPU, lavapipe installed) are for every session's Linux hand
    builds and CPU tests; gate runs stay on `palladion-cpu`, and go to eng4, eng5 or eng6 when it cannot be brought up
    or `--machine linux=<one of them>` says so (`ci/hosts.toml`). None is assigned to anybody:
    `~/.local/share/palladion-eng/room` on this Mac lists them with their load, the emptiest first,
    and `room -1` prints only its alias: `tools/on $(~/.local/share/palladion-eng/room -1) '<cmd>'`.
    A checkout already built on one is usually faster there. At most `-j 24` a build, `-j 12` up to
    eng3. A stopped one (Spot, powered off after 30 idle
    minutes) starts on the first ssh in about two minutes, and a preemption ends a running build.
    The files it was writing can then hold only zeros at their full size, which ninja keeps as up to
    date: remove that `build/<preset>` before you build again (a gate node does this itself, below).
    Each one's `machine.env` sets ninja's load limit and pytest's workers, and
    `palladion-cpu`'s rules above hold there too: one build or test run per checkout at a time, and
    your own landed or dropped checkouts removed by name.
  - On `palladion-cpu` a build or suite started by hand stands still while a gate run has a slot
    there, and goes on by itself afterwards. On the L4s, builds outside a gate run have 4 cores.
  - What each machine is for at the moment, the L4s and their lines included, stands in
    `~/.local/share/palladion-eng/MACHINES.md` on this Mac. The session compute-manager (sminos)
    looks after the machines: ask it for room, a booked block or a change.
- `tools/gate sweep <machine|host|all>... [--remove [--fresh]]` lists, per machine, the checkouts
  in `~/c1` that `tools/on` made (they hold `.pld-sync-manifest`) whose worktree is gone, with
  sizes. It is a dry run by default. With `--remove` it deletes them, except:
  - a checkout a live run or a process there still uses;
  - one written in the last 24 hours, unless `--fresh` is given.
  It wakes the machines it names.

## Gate

- `tools/gate list` shows the jobs. `tools/gate run <job|group>... [--host h1,h2]` runs them.
  Logs and artifacts go to `~/.local/share/palladion-gate/runs/<id>/`, never into the repository.
- A run started from a clean worktree tests that commit: every other machine gets the commit's
  files (their `~/c1/<worktree>/.pld-sync-commit` names it), so edits made while it runs reach
  none of them. Commit before a run you want recorded as one commit. A run made inside such a
  checkout records the commit that file names.
- `--resume --run-dir <dir>` runs what has not passed in that run, and goes on at a new HEAD that contains the
  tested commit: a job's pass is taken over where the job reads nothing of what differs from the commit it
  passed at. `ci/areas.toml` `[reads]` says who reads what; for a path that no line names every job runs, and a
  build, a timed job and a job outside `premerge` always do. A job that was given artifacts stands with that run of
  what made them. The run says at its start what runs again and for which paths; `summary.json`
  gives each node taken over the commit and the run its pass is of (`taken_over`), and the posted status their number.
  A new check script, or a test that reads a document, gets its line there (`tools/tests/test_reads.py` finds most).
  `tools/gate mend [PATH...]` says beforehand what a mend costs: the jobs that run again for these paths, or for each
  kind that the table names, with the minutes they took in the newest runs.
- `--host` narrows what runs, and the gate says what it dropped. A job named with no entry on
  the chosen hosts is refused, naming the hosts it has. Entries asked for that run on none of
  them are named at the start, in the final line, and in `summary.json`'s `left_out`. A pass
  with entries left out did not run them.
- A node's artifacts are capped at 128 MiB. Over the cap the node fails, naming the size, and
  nothing is copied back. Keep raw frames and scratch output out of `$PALLADION_ARTIFACTS`.
- A machine takes its nodes in this order: the jobs a landing's faults have most often been in (the group
  `precheck`), then those whose artifacts another host waits for, then the rest. A test that does not pass is
  printed as it ends (`gate: gpu-smoke@l4: 7/33 Test #98: ... ***Timeout`), long before its node does.
- `unit` and `unit-sanitize` leave out the tests of the programs in `ci/unchanged.toml` (the exact renderer's) on a
  machine where they passed within 14 days when nothing they read has changed since: sources, headers, commands,
  compiler, system (`tools/lib/unchanged.py`). The run says how many, since which commit, and what changed when it
  runs them; `summary.json`'s `tests_left_out` lists them, and a posted status counts them. `--all-tests` runs
  them.
- A few parts of the gate go by what the run's head changes against where it left `origin/main`
  (`ci/areas.toml`): the exact renderer's own tests run where its files changed, and only their check of the
  schema and of SDK packages where the format, the evaluator or the SDK did; `scene-values` takes its
  workloads whole where the frame's values may have changed, else a part (`scene-values-full` by name: whole).
  What a run left out it says, as above. On `main` itself, or where the change can't be told, all of it runs.
- A job that passed and whose artifacts could not be copied back is `unfetched`, not failed.
  The run exits non-zero, and a consumer of those artifacts on another host is skipped. The
  host's commit status counts the job as passed on that commit and names it in the
  description.
- While a gate run uses other machines, `tools/on` from a worktree of the same name refuses
  to sync to those machines. It still syncs to any other machine, and `--no-sync` always
  works. A second gate run from the same worktree is refused. Look at the run's machines with
  plain `ssh` meanwhile.
- Hosts (`ci/hosts.toml`):
  - `mac`: the mini over ssh.
  - `mini`: the same machine, for runs that must happen there.
  - The mini stays logged in at its console as a standing state (a locked screen is fine).
    After a reboot, someone logs back in.
  - If `gpu-smoke` reports no Metal device, the mini is logged out. A session does not touch the
    mini's login settings; it reports it.
  - The mini has Apple's Metal Toolchain component (`xcodebuild -downloadComponent MetalToolchain`,
    about 840 MB), so `xcrun metal` compiles there: `pld_render_tier1_tile_pixel_rate` needs it for
    its AIR step. After an Xcode update, check that `xcrun metal` still runs.
  - `linux`: the CPU build machine (`palladion-cpu`), so a `linux` line wakes no GPU machine; when that can't be brought
    up, the first of its `standby` that can, whose runs count as its own do. Each needs the install for the lock
    (`tools/on <machine> tools/bootstrap`). It has no GPU
    (`gpu = false`), so the gate has ctest leave out every test labelled `gpu` there through the
    test presets (`$PALLADION_CTEST_LABEL_EXCLUDE`); a job line on `linux` may not add another
    `-LE`, which would weaken that.
  - The context `premerge (linux)` is a status that `--post` sets, as the other roles' are, and `tools/land` asks for that
    alone. GitHub's runners still run a check of the same name until the landing after takes it out.
    It runs the role's premerge on parallel runners, its lanes
    (`ci_lanes` in `ci/hosts.toml`), and its last job passes only when the lanes together ran all
    of it (`tools/gate ci-verify`). A new premerge job on `linux` joins the lane without `jobs`.
    On a pull request it runs only for a landing's branch, or while the pull request carries the label `hosted`, which counts
    from the next push. Any other pull request's jobs are skipped and take none of the runners that all of the owner's
    projects share. For one run on any branch: `gh workflow run gate --ref <branch>`; its result stands on the commit, where
    `tools/land` reads it. A push to `main` of documents alone (`docs/`, `.doperpowers/`, the root's `CLAUDE.md`) starts none.
    A landing's pull request keeps what its runs compile, on both hosted platforms and also when a run fails or is
    superseded, so its next run compiles only what changed; its branch is known by its name, `c1/<nn>-landing`.
    Rerun one lane locally with `tools/gate run premerge --host linux --as linux --skip-consumers
    --no-remote --lane <lane> [--shard K/N]`. `unit` and `unit-sanitize` run there in shards:
    their ctest goes through `tools/lib/shard.py` and their pytest takes `--shard`, which run the
    shard's slice and record it for the check; anything else on their lines runs whole in every
    shard.
  - `mac-hosted`: GitHub's hosted macOS runner, without the GPU tests, an advisory check no landing
    waits for (`ci_advisory`). It runs where `premerge (linux)` does; for one run on any branch,
    `gh workflow run mac-hosted --ref <branch>`. It has TeX. A gate run given no `--host` leaves it out.
  - The mini is shared with other projects' CI, and Palladion's jobs come first there (the
    owner's ruling of 2026-12-08). The gate's jobs run at normal priority and wait for no line
    of the mini's quiet file (`~/.local/state/ci-quiet`).
  - Instead, the gate announces itself so that the other projects' CI yields to it. From a
    run's first node on the mini to its last, the gate keeps one line in
    `~/.local/state/ci-quiet.d/palladion` (`announce_file` in `ci/hosts.toml`,
    `tools/lib/gate_announce.py`). The line is in force for 25 minutes and is refreshed every
    5 while a node runs, up to that node's timeout. The file is removed when the run has no
    more nodes on the mini, or when the gate's own process on a node dies of an exception or a
    signal; a job that fails or times out leaves it. A killed run's line expires on its own.
  - A timed node there starts only after the run's line has been up 90 s. It then waits
    while another project's CI job runs (`foreign_job` in `ci/hosts.toml`), up to
    `foreign_wait_min` (45). Past that it fails and nothing is measured. The wait is shown
    on the console and recorded as `foreign_wait_s` in the node's `status.json`.
  - Nobody reserves time on the mini (the owner's ruling of 2026-12-22): a job is started when it is
    ready and waits in the machine's queue (`tools/lib/machine_queue.py`). A landing's jobs go
    first (`premerge --post`, and `--landing` on a landing's own trial), then arrival order;
    untimed jobs with a limit of 2 minutes or less take the next gap, up to 10 minutes of them.
    `tools/gate queue mac` shows what runs, what waits and how long the jobs ahead may take by
    their declared limits, so give `hold` an honest `--timeout`. A landing keeps the machine for 60 s
    between two of its jobs. Only a landing starts while another project's quiet line is in force,
    and after 30 minutes of our jobs without a break the other CI gets a turn of up to 30 (`ci_turn` in
    `ci/hosts.toml`). Every gate machine has the same queue; only the mini has the other CI.
  - A by-hand run on the mini (`tools/on mini …`) is outside the queue: other runs start beside it.
    There, run anything timed or longer than a few minutes as a gate job, or under
    `tools/gate hold mac [--timed] [--timeout MIN] -- '<command>'`. That command queues for the
    mini's slot, writes and removes the run's line, and with `--timed` applies the 90 s and
    the foreign-job wait. Nobody writes a drop-in by hand. Its log and a `summary.json` are
    kept in this Mac's runs root under the hold's run id, which is dated in UTC like every
    run id.
  - Another project's session queues with `~/.local/bin/mini-run` on the mini, a copy of
    `machine_queue.py` and `gate_announce.py` installed from `main`: whoever changes the format of
    the queue's files installs it again. A `mini-run` job that states `--cores` and `--gb` (and
    `--gpu`) runs beside others within the machine's budget (10 cores, 9 GB, one GPU job); one that
    states nothing, or `--alone`, has the machine to itself, and so has every gate node.
  - Never write `~/.local/state/ci-quiet`. Leave the other project's processes and app on the
    mini alone.
  - The measurement lock and the mini's one gate slot are unchanged.
  - `l4`: a Linux GPU. Its `machine` is the L4; `l40s` is a second one (an L40S pod on an
    allowance), which only `--machine l4=l40s` reaches for now. Its alias starts a pod on any
    contact, `ssh -G l40s` included, and the pod bills until it is released; its login can ask
    for a second factor, which nobody answers.
  - `cross`: comparisons over other hosts' artifacts, on the run's Linux GPU machine. In a landing's run
    (`--post`, `--landing`) it has the second L4 for itself when that one comes up with room, and `gpu-smoke`'s
    programs are halved over the two (`apart` and `shares` in `ci/hosts.toml`), one at a time on each; the run checks
    that the halves are the whole. `--machine cross=<machine>` names its card, `--machine l4=` the other's. Each
    card's hold goes when the run's last node there ends, and its idle agent does the rest.
  - A host is a role and runs on a machine (`[machine.*]` in `ci/hosts.toml`). Roles with a choice
    of machine (`prefer`, `others`) share one pick per run, made before their first node, and
    every node of that group runs on the picked machine. The pick:
    - takes what `tools/gate run … --machine l4=<machine>` names;
    - otherwise, if the run has a timed node there, uses the L4, which keeps the performance
      record;
    - otherwise tries each `prefer` machine with one BatchMode ssh, and takes the first that
      answers without a prompt and has room (disk, the install for the lock, a free slot);
    - otherwise uses the role's `machine`.
    The console line `gate: l4,cross -> <machine> (<why>)`, `summary.json`'s `picks` and each
    node's `machine` record it. A status description says which machine ran. A `--resume`
    keeps the pick unless that machine was lost.
  - A machine that can be down (paused, powered off, a pod) is brought up by the run's first
    contact, within its `wake_s`, before its first node.
  - A node that builds into `build/<preset>` marks that tree with the machine's boot until its
    build's files are flushed to disk. After a new boot (a preemption), the next node in that
    checkout, of a fresh run or a resumed one, removes every tree a build was cut off in and says
    so (`removed build/<preset>: ...`), so it is built from nothing (`BuildTrees` in
    `tools/lib/gate.py`). Never on the hosted runner.
  - A remote node runs detached on its machine, and the run follows its output over ssh,
    taking up where a dropped session left off: a machine that answers again within 15 minutes of
    its last contact (`RECONNECT_BUDGET_S` in `tools/lib/gate.py`) loses nothing, and the node's
    verdict, log and figures are as if the link had held. Every other contact of a node (the sync,
    blobs, inputs, its start, the artifacts' fetch), and the run's first contact with a machine
    that is always up (the mini), is tried again on the same budget, which counts silence (the
    last bytes a link carried back, as `tools/lib/ssh_relay.py` records them for rsync); a
    transfer that stalls on a machine that answers is tried twice more, then fails. The node
    keeps its own deadline there (its entries' timeouts and 5 minutes, from its start) and ends
    itself when no run has asked for its output for 25 minutes. A stopped run ends its nodes by
    pid, trying for up to 3 minutes, and a resume ends its earlier attempt's nodes before it
    checks or syncs the checkout; a late call of an earlier attempt's (a dead driver's) never
    touches a later one's nodes, processes or line.
  - **A lost node is not a failure, and is run again without asking.** A machine that stays
    silent past that budget mid-run ends its remaining nodes as `lost`. The run exits 75, and
    `--post` sets that context to `error`, which `tools/land` refuses as it refuses a failure.
  - `summary.json` gives each node `run_s` (its job on the machine, from its slot to its end)
    and `wait_s` (reaching the machine, transfers, reconnecting, the slot and foreign-job waits);
    `seconds` is their sum. Quote `run_s` for machine use.
  - A run's own processes are its own: a `palladiond` one of its nodes left (each node's
    daemons live in `/tmp/pld-run-<tag>`, `PALLADION_RUNTIME_DIR`) passes the checks, and when
    a machine's last node is done the gate ends them there (`ended the run's own processes`).
    It ends there too the `palladiond` processes whose executable is in the run's checkout, and
    their `pld-shaderc`, wherever they work and whatever their environment (a test fixture's daemon): in a checkout
    `tools/on` made, every one; in a git worktree, only those not running when the run began
    (a person's daemon, shared by other clients, is left). It does both for a run stopped by a
    signal too; the run directory's `ended.json` (and `summary.json`'s `ended` and `kept`) names
    what it ended and what it left. A daemon of another checkout is never touched. Two runs from
    one worktree at once on one machine can end each other's daemons: one at a time. A resume
    keeps the run id, so a killed attempt's leftovers are the resume's.
  - Before a node starts in a checkout where another run or command still has processes, the
    gate fails it, naming each pid, its command and the run that left it. It stops nothing
    there, except where only daemons and compilers of that checkout's own build are left, and none is
    at work: those it ends before the run's first sync, as the run before should have. A leftover whose run has no live
    `tools/gate run` (with that id, on the machine that started it) is safe to `kill <pid>`; otherwise
    wait for that run.
  - Before a run starts jobs on a machine, the gate checks its free disk against
    `min_free_gb`. A machine below it fails at once with `<machine> has N GB free, needs M`.
    Free space there before running again. In the same check, a machine without the
    dependency install for the run's lock fails at once. The message names the
    `tools/on <h> tools/bootstrap` to run.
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
  Fixed groups: `premerge` and `xbackend`; `precheck` is the part of `premerge` a landing runs first (Landing).
- `examples` runs every scene in `examples/SUPPORTED` as
  `python3 examples/<dir>/scene.py --all --preset preview --out <dir>`. Add a line there,
  not a job.
- `mixes` records every one, two and three of the things that the engine draws, on the GPU layer's
  trace devices: no GPU, two minutes. It finds null pointers, missing registrations and things that
  no pass draws, so run it before GPU tests. Whoever teaches the engine to draw a new thing adds
  its line to `cpp/render/source/tests/mixes/things.py`.
- A timed job runs under `tools/measure <command>`, which serialises Palladion's own timed runs on
  that machine and nothing else (other projects take their own locks), and records the load average
  beside its rows. Calls do not nest: a script that holds it across a matrix runs the benchmarks
  directly. A benchmark that submits single GPU passes and waits between them adds `--hold-clocks`
  on an NVIDIA host: the driver lowers an idle GPU's clocks, and such passes then time up to ten
  times too slow.
- A film's frames follow one another without a pause, and then the L4 meets its power limit (some
  70 W) and lowers its clock to about 1.4 GHz whatever was asked for. So a film can take half again
  as long as its single frames say, and a pass that does less work gains more there than one that
  does the same work more at once. A claim about films comes from a whole film, with the card's
  load, clock and power beside it.
- A GPU job that is not timed goes to the L4 kept for those (`MACHINES.md`, above), through
  `~/bin/l4-run` there. It runs jobs side by side by the cores and memory they state, tells
  afterwards what a job used, and exits 75 when the card failed meanwhile, whosever program did
  it. A program that can hold the card for about a second in one dispatch runs alone: the driver
  then cannot switch to the others and ends them all (Xid 109).

## Landing

These are the lander's steps. A lane pushes its branch, opens its pull request and runs the named
jobs its change needs; it runs neither the `premerge` group nor `--post`, which set the statuses a
landing is admitted on. Before it names a head for a landing it runs `tools/gate run first-pictures`
there: a few authors' scenes, each a still and a short blurred film, drawn by that head's own programs on an L4
and on the mini. A shader that the driver refuses shows in no compiler and no CPU test, and here in the
first minutes. A lane adds a line to `SCENES` in `tests/landing/first.py` for a new kind of thing that authors write.

1. Push the branch and open a pull request into `main`.
2. Before landing:
   - merge `main` into the branch and push;
   - get a clean milestone review;
   - run `tools/gate run landing-frames` and read its two reports: which frames of its set changed since the landing on `main`,
     and whether towards the exact picture. A change that no row declares is traced first
     (`python3 tests/landing/frames.py --before REF|CHECKOUT --after REF|CHECKOUT SCENE` compares any two trees);
   - on every joined state, beside the processor suites, run each GPU test on Mesa's processor driver in the pool (Test:
     `run_on_processor.py`): it needs no card, and a kernel that would hang one ends a process there;
   - on the closed head, run `tools/gate run precheck --landing`: `first-pictures`, then every GPU program over two L4s, the loop's
     checks on both backends, and the mini's and the CPU machine's `unit`, side by side, each fault printed as it
     comes. A fault found here costs half an hour, in the gate three. When it passes it prints the command that goes
     on from it: the gate then counts what passed at this commit and runs the rest;
   - while a landing has both L4s (the precheck and the gate's `cross`) nothing can be timed on either, so tell the owner of
     the timed runs before you start it, with the hour;
   - with a clean worktree at the pushed head, run `tools/gate run premerge --post`, after a precheck with
     `--resume --run-dir <the precheck's directory>`. It
     sets the commit statuses `premerge (mac)`, `premerge (linux)`, `premerge (l4)` and `premerge (cross)`
     on that exact commit, each from its role's own machines, wherever the run is started. `--post --host linux` runs and
     posts one role by itself;
     `--post --machine l4=l40s` posts only the first two: a role run on a machine of its
     `others` is evidence, not a status, and the run says so (that landing passes `--owe l4`);
     a posted run in which a job failed for a reason outside the change (a known intermittent
     failure, a lost machine) is finished at the same commit with
     `--post --resume --run-dir <its directory>`, which reruns only what did not pass and builds
     again the tree it reads (seconds, when nothing else has been built there); give the
     same `--machine`, and name the job and its reason in the landing message. The same command goes on
     at a new head that mends what the run found, and runs again there what reads the mend;
   - where the landing takes a context out of `ci/hosts.toml`, have it green once more: `tools/land` asks for what `main`
     names, and a check of GitHub's runners is started by `gh workflow run <workflow> --ref <branch>`.
3. Land: `tools/land <branch> --message "<body, ending with your session line>"`. It refuses:
   - a main checkout with changes, or a local `main` ahead of `origin/main`;
   - a head missing any green premerge context, of those that `main` or the head names;
   - a head that lacks a commit of `origin/main` touching anything but documents (`docs/`, `.doperpowers/`, the root's `CLAUDE.md`), unless
     merging `origin/main` changes nothing in the head but documents that nobody reads (`ci/areas.toml` `[reads]`). So a
     head that contains the landing before it needs no second run once that one is on `main`.
   It merges with a merge commit pinned to the tested head.
   If `tools/land` stops at `ci/hosts.toml: bad host … or keys ['announce_file']`,
   the checkout predates the gate's announcement on the mini. Merge `main`, which landing needs
   anyway.
4. When palladion-l4 cannot be brought up (no capacity), the pick hands the `l4` and `cross` roles
   to their standby, palladion-l4-spot2 (`ci/hosts.toml`), and that run posts both contexts: nothing
   is owed. A timed node never falls back to the standby on its own: timings are kept on
   palladion-l4, and a series on the standby is one named with `--machine`.
   A landing may owe the contexts of one machine, and nothing else may be waived:
   - `--owe mac` lands while the Mac's checks are late (the owner allowed it on 2026-12-28, knowing that `main` may be
     broken on a Mac meanwhile). It excuses `premerge (mac)` alone; `premerge (cross)`, which reads the
     Mac's pictures and the L4's, must be green. `--owe l4` lands without `premerge (l4)` and `premerge (cross)` when neither
     L4 can be brought up. Never both, and never Linux: it and one GPU backend are green on the head.
   - Give the gate's run at that head with `--run-dir <its directory>`: the pull request's comment and the merge commit
     then name the jobs that had passed there, those that were red, with their tests, and those that hadn't run.
   - The debt is paid within 24 hours: by the next landing's gate on that machine, or by a run at `main`
     (`tools/gate run premerge --host mac` on a clean worktree of it). A red found by it is mended before anything else.
     The head of landings writes on the same pull request what paid it: the run, its commit and its result.
5. Documents go to `main` directly under the same lock, always with `-k` (without it the
   lock file is unlinked on exit and the next two writers lock different files):
   `lockf -k -t 300 "$(git rev-parse --path-format=absolute --git-common-dir)/palladion-land.lock" <command>`;
   on Linux `flock -w 300` in place of `lockf -k -t 300`. The lock holds within one machine's clone. Between machines
   git decides: a push that comes second is refused, so rebase on `origin/main` and push again.

## The L4 on demand

- The L4 is rented by the hour, so it pauses itself when nothing of ours needs it and comes back
  when something does. `ssh palladion-l4` (so `tools/on l4`, the gate and its artifact fetches)
  finds it running, or waits while it resumes: a delay of minutes, never a failure the pause caused.
  A login refused while the machine is going down shows a "palladion-l4 is pausing" line or a bare
  connection close; rerun it a minute later (the gate's first contact does so on its own).
  A resumed machine is checked before anyone reaches it. A different GPU, driver, Vulkan version or
  disk, or a lost blob or compiler cache, is refused with the difference named, until
  `tools/l4 accept --reason R` takes it as the new baseline. Checkouts and dependency installs come and
  go with sessions' work: one missing since the pause is logged, not refused.
- "In use" is decided on the machine by its idle agent (`tools/l4agent/l4agent.py`). It counts:
  - a logged-in ssh session;
  - the measurement lock (`~/locks/measure`) while held;
  - an unexpired hold. A gate run with jobs there keeps one (`gate run <id>`) from before its
    first sync to its end; a run killed outright leaves it to lapse within 25 minutes;
  - GPU utilisation;
  - detached work of a checkout or a gate run, or on the GPU, for its lifetime; any other
    detached process of ours (a tmux or screen server, `nohup sleep`, a process run as root) only
    while it uses CPU. When it sits idle, the machine pauses under it and the process is gone.
    The engine's daemon (`palladiond`) and the compiler-cache server are of that second kind
    wherever they were started, a gate run or the GPU included: each waits for work and ends on
    its own idle limit (an hour for the daemon), so an idle one does not keep the machine up.
  It pauses after 20 idle minutes (the machine-local config sets the figure).
- Keep it up deliberately with a hold: `tools/l4 hold --for 40m --reason "<why>"` (or
  `--until 2026-12-08T18:00Z`). Size it to the work's planned length plus ten minutes, and take
  another if the work runs over: a long hold keeps a rented machine up after its holder has died
  or stalled. A hold expires on its own and reaches at most 12 hours ahead.
  `tools/l4 release <id>` ends it early, and whoever took it releases it when the work ends.
  `tools/l4 status` shows what keeps it up, the holds, and any failed pause. `tools/l4 pause` lets
  it pause as soon as nothing is in use.
- palladion-l4-spot2 stands by for it: a second L4 (Spot) from the same disk image, which the
  gate's pick uses for the `l4` and `cross` roles only when palladion-l4 cannot be brought up
  (`standby` in `ci/hosts.toml`). Any ssh starts it, and it stops after 30 idle minutes; holds and
  the idle agent work as here (its own `ssh palladion-l4-spot2 python3 /opt/palladion-l4/l4agent.py
  hold add ...`; `tools/l4` drives palladion-l4 only). A preemption stops it at any moment: its
  run's nodes come back lost and the run is run again. Its frames equal palladion-l4's, but its
  timings are another machine's and never compared with them; a timed job runs there only when named
  (`tools/gate run <job> --host l4 --machine l4=palladion-l4-spot2`), as a series of its own.
- A resume may land on other hardware, so a timing comparison never spans one:
  - `tools/l4 token` prints the uptime token (the kernel's boot id).
  - A timed run records the token beside its figures.
  - A before-and-after pair is valid only when both halves carry the same token.
- The L4's ssh host keys are kept across a resume, so a host-key error for `palladion-l4` means
  something is wrong. Never override it (no `ssh-keygen -R`, no `StrictHostKeyChecking=no`): a paused
  machine's address passes to other customers, so the error may mean the alias points at a
  stranger's machine. Stop and report it.
- A resume is a real boot (seen 2026-12-09: new boot id, `/run` cleared, new address). `/tmp` is
  probably empty too, and palladiond and the compiler-cache server start cold; the cache itself is
  kept.
- The client probes port 22 with a bare TCP connection before each ssh, so the L4's sshd and
  fail2ban must not count a connection that closes before authentication as a failed login.
  fail2ban's `normal` mode does not; its `aggressive` and `ddos` modes, and sshd's
  `PerSourcePenalties` (OpenSSH 9.8 and later), would ban the client.

## Public repository

- No session approves a fork's workflow run. A fork controls its own copy of the
  workflow, and an approval gives it the hosted runners' compute.
- Nothing the gate posts, and nothing a workflow prints or uploads, carries a machine's
  hostname or address (beyond the aliases `CLAUDE.md` lists), a token, an account
  identifier or the environment.
