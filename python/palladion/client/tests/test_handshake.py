"""The client's handshake against a daemon of another protocol, played over a socket pair
(no daemon; the daemon's side of the same refusal is cpp/daemon/core/tests/py/)."""

import os
import socket
from pathlib import Path

import flatbuffers
import pytest

from palladion.client import BuildMismatch, Client, protocol
from palladion.client import client as client_module
from palladion.client import wire_fb as w

PREDECESSOR = "2d3fa6d745aa92912f4f01fe96870b8cbb2533537e8b8d496e59d04c98e0fc78"
NEW = "b" * 64       # this client's protocol, as after an upgrade
UNKNOWN = "c" * 64   # a protocol neither side knows the age of
BUILD = "a" * 64


@pytest.fixture
def upgraded(monkeypatch, tmp_path):
    """A client of build BUILD speaking NEW, with a palladiond path that is never run."""
    monkeypatch.setattr(protocol, "protocol_id", lambda: NEW)
    monkeypatch.setattr(client_module, "build_id_of", lambda daemon: BUILD)
    binary = tmp_path / "palladiond"
    binary.touch()
    return Client(daemon=binary, socket=Path("/tmp/palladion-handshake-test.sock"), report=lambda line: None)


def _refused(reason: str, build_id: str, proto: str) -> bytes:
    b = flatbuffers.Builder(256)
    r, bid, p = b.CreateString(reason), b.CreateString(build_id), b.CreateString(proto)
    w.RefusedStart(b)
    w.RefusedAddReason(b, r)
    w.RefusedAddBuildId(b, bid)
    w.RefusedAddProtocol(b, p)
    return protocol._message(b, w.Body.Refused, w.RefusedEnd(b))


def _welcome(build_id: str, proto: str) -> bytes:
    b = flatbuffers.Builder(256)
    bid, p = b.CreateString(build_id), b.CreateString(proto)
    w.WelcomeStart(b)
    w.WelcomeAddBuildId(b, bid)
    w.WelcomeAddProtocol(b, p)
    w.WelcomeAddPid(b, os.getpid())
    return protocol._message(b, w.Body.Welcome, w.WelcomeEnd(b))


def _handshake(client: Client, answer: bytes) -> str:
    ours, theirs = socket.socketpair(socket.AF_UNIX, socket.SOCK_STREAM)
    try:
        theirs.sendall(answer)
        with pytest.raises(BuildMismatch) as e:
            client._handshake(ours)
        assert client._sock is None  # refused before any job: the connection is closed
        return str(e.value)
    finally:
        theirs.close()


def test_the_predecessor_ids_value_is_the_one_before_the_upgrade():
    assert client_module.PREDECESSOR_PROTOCOL == PREDECESSOR


# What a daemon of the predecessor build answers this client: its Refused (the old daemon's own
# reason names only the two ids), or a Welcome naming its protocol.
@pytest.mark.parametrize("answer", ["refused-same-build", "refused-other-build", "welcome"])
def test_a_daemon_of_the_predecessor_protocol_is_named_the_older_side(upgraded, answer):
    frame = {"refused-same-build": _refused(f"the client speaks protocol {NEW}; this daemon speaks {PREDECESSOR}",
                                            BUILD, PREDECESSOR),
             "refused-other-build": _refused(f"the client expects build {BUILD}; this daemon is build {'d' * 64}",
                                             "d" * 64, PREDECESSOR),
             "welcome": _welcome(BUILD, PREDECESSOR)}[answer]
    said = _handshake(upgraded, frame)
    assert "the daemon is the older side" in said, said
    assert PREDECESSOR in said and NEW in said, said
    assert "before layout_boxes" in said, said
    assert "rebuild palladiond" in said or "built from this client's checkout" in said, said
    assert "restart" in said, said
    assert "a new Client without a socket override" in said, said  # this Client keeps the old socket
    assert "cannot tell" not in said and "client is the older side" not in said, said
    if answer == "refused-same-build":  # the binary this client runs is itself that older build
        assert f"{upgraded.daemon} is that older build" in said, said


@pytest.mark.parametrize("answer", ["refused", "welcome"])
def test_a_daemon_of_an_unknown_protocol_is_not_given_an_age(upgraded, answer):
    frame = _refused("whatever an unknown daemon says", BUILD, UNKNOWN) if answer == "refused" \
        else _welcome(BUILD, UNKNOWN)
    said = _handshake(upgraded, frame)
    assert "cannot tell which side is older" in said, said
    assert UNKNOWN in said and NEW in said, said
    assert "older side" not in said, said
    assert "same checkout" in said and "restart" in said, said


def test_a_refusal_for_the_build_alone_claims_no_protocol_skew(upgraded):
    said = _handshake(upgraded, _refused(f"the client expects build {BUILD}; this daemon is build {'e' * 64}",
                                         "e" * 64, NEW))
    assert f"refused this client: the client expects build {BUILD}" in said, said
    assert "older" not in said, said
