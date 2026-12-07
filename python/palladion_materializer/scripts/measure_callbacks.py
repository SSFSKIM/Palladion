"""Measure OpenRouter's video callbacks through the deployed relay (an M3 empirical unknown; it spends).

    uv run python scripts/measure_callbacks.py fail|succeed [--refuse-min N] [--watch-min M]

Registers a fresh client id with the relay, asking it to record and refuse (``503``)
every delivery for ``--refuse-min`` minutes, then submits a 2 s 480p Wan 3.0 job
whose callback names that id: ``fail`` is built to fail after submit (its reference
video is a presigned URL of an object that does not exist), ``succeed`` is a plain
text-only job. Polls the job to a terminal state and watches the relay's deliveries
for ``--watch-min`` minutes, then prints one JSON record (append it to the
evidence file). Keys, the relay URL and the R2 endpoint are read from
``~/.config/claude-secrets`` and never printed; the relay's records for the id are
left for the caller to delete.
"""

from __future__ import annotations

import argparse
import json
import secrets
import sys
import time
from datetime import datetime, timedelta, timezone
from pathlib import Path

from palladion_materializer.adapters.http import request
from palladion_materializer.blobstore.remote import open_remote
from palladion_materializer.relay import Relay

SECRETS = Path("~/.config/claude-secrets").expanduser()
API = "https://openrouter.ai/api/v1"


def iso(t: datetime) -> str:
    return t.strftime("%Y-%m-%dT%H:%M:%S.%f")[:-3] + "Z"


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("mode", choices=("fail", "succeed"))
    ap.add_argument("--refuse-min", type=float, default=30)
    ap.add_argument("--watch-min", type=float, default=45)
    a = ap.parse_args()
    key = (SECRETS / "OPENROUTER_API_KEY").read_text().strip()
    relay = Relay((SECRETS / "PALLADION_RELAY_URL").read_text().strip(), SECRETS / "PALLADION_RELAY_TOKEN")
    cid = "pldn-" + secrets.token_hex(16)
    start = datetime.now(timezone.utc)
    relay.expect(cid, refuse_until=iso(start + timedelta(minutes=a.refuse_min)))
    body = {"model": "alibaba/wan-3.0", "prompt": "A slow push in toward a teal ringed planet, flat vector style.",
            "duration": 2, "resolution": "480p", "aspect_ratio": "16:9", "generate_audio": False,
            "session_id": cid, "callback_url": relay.hook_url(cid)}
    if a.mode == "fail":
        remote = open_remote({"kind": "s3", "bucket": "palladion-blobs", "region": "auto",
                              "endpoint_file": str(SECRETS / "R2_ENDPOINT"),
                              "access_key_id_file": str(SECRETS / "R2_ACCESS_KEY_ID"),
                              "secret_access_key_file": str(SECRETS / "R2_SECRET_ACCESS_KEY")})
        missing = "sha256:" + "0" * 64  # no such object: the provider's fetch gets 404
        body["input_references"] = [{"type": "video_url", "video_url": {"url": remote.presign(missing, 3600)}}]
        remote.close()
    auth = {"Authorization": "Bearer " + key}
    r = request("POST", API + "/videos", headers={**auth, "Content-Type": "application/json"},
                body=json.dumps(body).encode(), timeout=120)
    out: dict = {"mode": a.mode, "client_request_id": cid, "submitted_at": iso(start), "submit_status": r.status,
                 "refuse_until": iso(start + timedelta(minutes=a.refuse_min))}
    reply = json.loads(r.body or b"null")
    if r.status >= 300:
        out["submit_error"] = reply
        print(json.dumps(out))
        return 1
    job = out["job"] = reply["id"]
    deadline = time.monotonic() + a.watch_min * 60
    terminal = None
    while time.monotonic() < deadline:
        if terminal is None:
            p = json.loads(request("GET", f"{API}/videos/{job}", headers=auth).body)
            if p.get("status") in ("completed", "failed", "cancelled", "expired"):
                terminal = p["status"]
                out.update(job_status=terminal, job_error=p.get("error"), terminal_seen_at=iso(datetime.now(timezone.utc)),
                           cost=(p.get("usage") or {}).get("cost"))
        time.sleep(20)
    rec = relay.deliveries(cid)
    out["deliveries"] = [{"received_at": d["received_at"], "answered": d.get("answered", 200),
                          "type": (d["body"] or {}).get("type") if isinstance(d["body"], dict) else None,
                          "status": ((d["body"] or {}).get("data") or {}).get("status") if isinstance(d["body"], dict) else None,
                          "convoy_attempt": d["headers"].get("x-convoy-attempt") or d["headers"].get("X-Convoy-Attempt"),
                          "key": d["key"]} for d in rec["deliveries"]]
    out["header_names"] = sorted(rec["deliveries"][0]["headers"]) if rec["deliveries"] else []
    print(json.dumps(out))
    return 0


if __name__ == "__main__":
    sys.exit(main())
