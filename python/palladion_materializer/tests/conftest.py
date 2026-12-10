from __future__ import annotations

import json
import os
import shutil
import subprocess
import tempfile
from pathlib import Path

import pytest

from palladion_materializer.blobstore import default_home

PACKAGE = Path(__file__).resolve().parent.parent
FIXTURE = PACKAGE / "fixtures" / "s4-narration"

_REAL_HOME = default_home()


def _snapshot(root: Path) -> list[tuple[str, int, int]]:
    """Everything under the real home except its blob store, which C1's gate fills from other
    sessions while this one runs (a blob a test wrote there by mistake is caught by
    ``_isolated_home`` sending every default elsewhere, not by this snapshot)."""
    if not root.exists():
        return []
    out = []
    for dirpath, dirs, files in os.walk(root):
        if Path(dirpath) == root and "blobs" in dirs:
            dirs.remove("blobs")
        st = os.stat(dirpath)
        out.append((dirpath, st.st_mtime_ns, -1))
        for f in files:
            st = os.stat(os.path.join(dirpath, f))
            out.append((os.path.join(dirpath, f), st.st_mtime_ns, st.st_size))
    return sorted(out)


@pytest.fixture(scope="session", autouse=True)
def _real_home_untouched():
    """The default $PALLADION_HOME is the real store other children read: no test writes there."""
    before = _snapshot(_REAL_HOME)
    yield
    assert _snapshot(_REAL_HOME) == before, f"a test wrote under {_REAL_HOME}"


@pytest.fixture(autouse=True)
def _isolated_home(tmp_path, monkeypatch):
    home = tmp_path / "palladion-home"
    monkeypatch.setenv("PALLADION_HOME", str(home))
    monkeypatch.setenv("XDG_DATA_HOME", str(tmp_path / "xdg-data"))  # the default home's parent, elsewhere
    monkeypatch.delenv("PALLADION_BLOB_ROOT", raising=False)
    return home


@pytest.fixture(autouse=True)
def _project_file(request, tmp_path):
    """Every test's tmp directory is one project, ``demo`` (helpers.PROJECT): the materializer
    refuses a lock directory no ``palladion.json`` scopes (C6-D6). A test that places its own
    project files, or needs none, is marked ``own_project``."""
    if request.node.get_closest_marker("own_project") is None:
        (tmp_path / "palladion.json").write_text('{"format": "palladion.project/1", "project": "demo"}\n')


EXECUTION_DOCUMENT = PACKAGE.parents[1] / "docs/doperpowers/plans/2026-12-05-p1-c6-materializer.md"


def example_manifest_text() -> str:
    """C6-D6's example manifest: the first json block after the ``### C6-D6`` heading."""
    text = EXECUTION_DOCUMENT.read_text()
    section = text[text.index("\n### C6-D6") :]
    start = section.index("```json\n") + len("```json\n")
    return section[start : section.index("\n```", start)]


_EXAMPLE = example_manifest_text()


@pytest.fixture
def manifest():
    """C6-D6's example manifest, read from the execution document."""
    return json.loads(_EXAMPLE)


@pytest.fixture(scope="session")
def s3_server():
    """A local S3 server (moto's server mode) for the S3 remote; ``{"endpoint", "make_bucket"}``."""
    import logging
    import socket
    import uuid

    import boto3
    from moto.server import ThreadedMotoServer

    logging.getLogger("werkzeug").setLevel(logging.ERROR)
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    port = s.getsockname()[1]
    s.close()
    server = ThreadedMotoServer(ip_address="127.0.0.1", port=port, verbose=False)
    server.start()
    endpoint = f"http://127.0.0.1:{port}"
    creds = {"aws_access_key_id": "test", "aws_secret_access_key": "test"}

    def make_bucket() -> str:
        name = "pldn-" + uuid.uuid4().hex[:12]
        boto3.client("s3", endpoint_url=endpoint, region_name="us-east-1", **creds).create_bucket(Bucket=name)
        return name

    yield {"endpoint": endpoint, "make_bucket": make_bucket, "port": port, "creds": creds, "server": server}
    server.stop()


ENGINE_CLI = PACKAGE.parents[1] / "build" / "release" / "bin" / "palladion"


@pytest.fixture(scope="session")
def engine_runtime_dir():
    """The runtime directory of the daemon the ``engine`` tests start, their own, and the daemon
    stopped in it when the session ends.

    A test environment drops every ``PALLADION_*`` variable (``helpers.Env``), the gate run's
    runtime directory among them, so without this the daemon would be the user's shared one,
    outside anything the gate stops, idling for an hour. It is stopped through its own directory,
    never by name: other sessions' daemons run on the same machine. The path is short, since a
    socket path has a platform limit that pytest's temporary directories exceed on macOS.
    """
    d = Path(tempfile.mkdtemp(prefix="pld-c6-", dir="/tmp"))
    env = {**{k: v for k, v in os.environ.items() if not k.startswith("PALLADION_")}, "PALLADION_RUNTIME_DIR": str(d)}
    try:
        yield str(d)
    finally:
        left = ""
        if ENGINE_CLI.is_file():
            subprocess.run([str(ENGINE_CLI), "daemon", "stop"], env=env, capture_output=True, text=True, timeout=120)
            status = subprocess.run([str(ENGINE_CLI), "daemon", "status"], env=env, capture_output=True, text=True,
                                    timeout=120).stdout
            left = status if status.startswith("running") else ""
        shutil.rmtree(d, ignore_errors=True)
        assert not left, f"the engine tests' daemon outlived them: {left}"
