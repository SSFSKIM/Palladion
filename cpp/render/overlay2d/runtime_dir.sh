# The daemon runtime directory for a job script's run: the one place it is chosen. Source this file (from any
# directory: it reads nothing relative to the caller), then
#   pld_runtime_dir <tag> || exit 1     # before anything starts
#   trap 'pld_runtime_dir_finish <palladion binary>' EXIT
# pld_runtime_dir keeps an inherited PALLADION_RUNTIME_DIR (the gate sets its own); with none (unset or empty) it makes
# one with mktemp under /tmp, mode 700 (the daemon requires it), named /tmp/<tag>-rt.XXXXXX, and exports it. Either way
# it then checks that the daemon's socket path fits the platform: the daemon listens at
# <PALLADION_RUNTIME_DIR>/palladiond-<32 hex>.sock (cpp/daemon/cli/src/client.cpp, socket_path), as the variable's
# string gives it, and a Unix socket's path holds at most 103 bytes on macOS and 107 on Linux (sun_path less its NUL;
# cpp/daemon/ipc's kMaxSocketPath). A path over that fails here, naming the directory and both lengths, before
# anything is built or started (a macOS TMPDIR under /var/folders is too long: why the default is /tmp).
# pld_runtime_dir_finish stops the daemon started under a directory this run made (by that directory, so no other
# run's daemon) and removes the directory; an inherited one is left as it was.
pld_runtime_dir() {
  local tag=${1:-pld} limit sock LC_ALL=C
  case $(uname -s) in
    Darwin) limit=103 ;;
    *) limit=107 ;;
  esac
  PLD_RUNTIME_DIR_OWN=""
  if [[ -z ${PALLADION_RUNTIME_DIR-} ]]; then
    PLD_RUNTIME_DIR_OWN=$(mktemp -d "/tmp/$tag-rt.XXXXXX") ||
      { echo "$tag: cannot make a daemon runtime directory under /tmp" >&2; return 1; }
    chmod 700 "$PLD_RUNTIME_DIR_OWN"
    export PALLADION_RUNTIME_DIR=$PLD_RUNTIME_DIR_OWN
  fi
  sock="$PALLADION_RUNTIME_DIR/palladiond-00000000000000000000000000000000.sock"
  if ((${#sock} > limit)); then
    echo "$tag: the daemon runtime directory is too long for its socket: '$PALLADION_RUNTIME_DIR' gives a socket" \
      "path of ${#sock} bytes, over this platform's $limit; set PALLADION_RUNTIME_DIR shorter, or unset it for one" \
      "under /tmp" >&2
    if [[ -n $PLD_RUNTIME_DIR_OWN ]]; then rm -rf "$PLD_RUNTIME_DIR_OWN"; PLD_RUNTIME_DIR_OWN=""; fi
    return 1
  fi
}

pld_runtime_dir_finish() {
  [[ -n ${PLD_RUNTIME_DIR_OWN-} ]] || return 0
  if [[ -n ${1-} && -x $1 ]]; then "$1" daemon stop > /dev/null 2>&1; fi
  rm -rf "$PLD_RUNTIME_DIR_OWN"
  PLD_RUNTIME_DIR_OWN=""
}
