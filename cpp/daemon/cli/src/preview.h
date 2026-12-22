// `palladion preview <script>`: `python3 <script>`, started from a Python that is already up.
//
// Two processes stand behind it, both outside palladiond, so that neither can take the device
// down and a daemon that dies takes no script with it:
//
// - the spare (python/palladion/runner/spare.py): one Python with the SDK loaded and no scene in
//   it. It becomes one run and ends with it.
// - the keeper (`palladion spare-keeper`, about 2 MB): the spare's parent. It starts the spare
//   and, when that one's run has ended, the next; it hands a request over, and gives the
//   caller the run's own exit status. Being the parent it learns that from the kernel, whatever
//   way the run ends, which the command cannot. It leaves within seconds of its daemon.
//
// Between them the caller sees what `python3 <script>` gives. The script has the caller's
// standard streams, arguments, environment and working directory; the caller's signals reach it;
// it dies when the caller does; and the command ends as the run ended, by the same signal if by
// one. Where the spare could not promise that, the command becomes `python3 <script>` itself
// (exec), which is also what happens while there is no spare: at the first run, and while the
// spare is in use.
//
// The keeper serves only callers whose `python3`, limits and start-up environment are its own
// (`key`): those are fixed when a process starts. On any other caller, or once a file the spare
// loaded has changed, it leaves, and that caller starts the next keeper on its way to its own
// fresh run. So there is never more than one spare per daemon build and runtime directory.
#pragma once

namespace palladion::daemon::cli {

/// `argv` after `palladion preview`. Returns the exit status, unless the process becomes the
/// script's Python or ends by the signal its run ended by.
int preview(int argc, char** argv);

/// `argv` after `palladion spare-keeper`: the socket to serve. Returns when the daemon is gone.
int keep_spare(int argc, char** argv);

}  // namespace palladion::daemon::cli
