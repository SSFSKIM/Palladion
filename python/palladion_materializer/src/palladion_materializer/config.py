"""Configuration under ``$PALLADION_HOME``: account labels and the blob remote.

``$PALLADION_HOME/config.json`` (optional), read with the strict JSON reader::

    {
      "accounts": {"elevenlabs": "studio", "openrouter": "main"},
      "credentials": {"openrouter": "<key file>", "elevenlabs": "<key file>"},
      "secrets": "<folder>",
      "relay": {"url": "https://palladion-relay.<subdomain>.workers.dev", "token_file": "<file>"},
      "remote": {"kind": "s3", "bucket": "palladion-blobs", "endpoint": "https://…",
                 "region": "auto", "access_key_id_file": "…", "secret_access_key_file": "…"},
      "card": {"reach": "<ssh's name for a machine>", "folder": "~/palladion-card", "per_hour": "0.64", "unit": "USD",
               "lanes": [{"kinds": ["image", "skeleton"], "run": "queue --limit {minutes} --share --", "minutes": 15, "card_gb": "6.5"},
                         {"kinds": ["mesh"], "run": "queue --limit {minutes} --", "minutes": 20}]}
    }

(``endpoint_file`` may stand for ``endpoint``.) A provider's adapter is registered
only when its key file is configured (``credentials``, or
``PALLADION_<PROVIDER>_KEY_FILE``); keys are read from the file at each use. The
services that make meshes have keys with names of their own, HI3D_ACCESS_KEY and
HI3D_SECRET_KEY, TRIPO_API_KEY: each is read from the environment, else from the file
of that name in ``secrets`` (or ``PALLADION_SECRETS``). The relay: ``PALLADION_RELAY_URL`` and ``PALLADION_RELAY_TOKEN_FILE``.

``card`` is the machine for the models that we run ourselves (``adapters.open_models``; without it they aren't offered).
``reach`` is ``null`` for this machine; ``folder`` is where the models and the jobs lie there (``palladion-materializer
card setup`` fills it, about 48 GB); ``per_hour`` and ``unit`` are the machine's price, from which each job's cost is
booked. A lane is one way of getting at the card, with one worker at most: for which ``kinds``, the command line that
``run`` puts before it (a queue's, or nothing), how many ``minutes`` it lasts at most, all told (a job that
isn't done by then is stopped and fails; a mesh takes 2 to 4), and how many GB of the card it may take
(``card_gb``, a decimal string or a whole number; all of it when unsaid). A queue that asks for the machine's own memory
is told 24 GB for ``image``: that is what the model holds there that takes the light out of a picture. ``run``,
``minutes`` and ``card_gb`` beside the others, without ``lanes``, are one lane for everything. ``idle_s`` (20) is how
long a worker waits for more work, ``poll_s`` (3) how often a job is asked after.

``remote`` may also be ``{"kind": "dir", "path": "…"}``. The environment overrides
the file: ``PALLADION_REMOTE`` is ``file:///path``, ``s3://bucket`` (with
``PALLADION_S3_ENDPOINT`` or ``PALLADION_S3_ENDPOINT_FILE``, ``PALLADION_S3_REGION``, ``PALLADION_S3_ACCESS_KEY_ID_FILE``,
``PALLADION_S3_SECRET_ACCESS_KEY_FILE``; otherwise boto3's own credential chain) or
``none``. Nothing that identifies an account (endpoints, key fingerprints) has a
committed default: the repository is public (C6-D9).
"""

from __future__ import annotations

import os
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any, Mapping
from urllib.parse import urlparse

from .blobstore.local import default_home
from .codes import LOCK_INVALID
from .formats._check import DECIMAL_RE
from .formats.jsonio import loads


_KINDS = ("image", "mesh", "skeleton")  # what the models of ``card`` make


class ConfigError(Exception):
    """Configuration that cannot be used (exit status 2 at the CLI)."""


@dataclass(frozen=True)
class Lane:
    """One way of getting at the card."""

    name: str
    kinds: tuple[str, ...] | None  # None: every kind
    run: str = ""
    minutes: int = 30
    card_gb: float = 0  # 0: all of it


@dataclass(frozen=True)
class Card:
    """The machine for the models that we run ourselves."""

    reach: str | None
    folder: str
    per_hour: str
    unit: str
    lanes: tuple[Lane, ...]
    idle_s: float = 20
    poll_s: float = 3

    def lane(self, kind: str) -> Lane:
        return next(lane for lane in self.lanes if lane.kinds is None or kind in lane.kinds)


@dataclass(frozen=True)
class Config:
    home: Path
    accounts: Mapping[str, str]
    remote: Mapping[str, Any] | None
    credentials: Mapping[str, str] = field(default_factory=dict)  # provider -> key file
    relay: Mapping[str, str] | None = None  # {"url", "token_file"}
    card: Card | None = None
    secrets: Path | None = None  # the folder where a key lies as a file of its name

    def secret(self, name: str) -> str | None:
        """A key by its name, read when it is used."""
        if value := os.environ.get(name, "").strip():
            return value
        try:
            return (self.secrets / name).read_text().strip() or None if self.secrets else None
        except OSError:
            return None

    def account_label(self, provider: str) -> str | None:
        """``"<provider>:<label>"`` when a label is configured."""
        label = self.accounts.get(provider)
        return f"{provider}:{label}" if label else None

    def key_file(self, provider: str) -> Path | None:
        f = self.credentials.get(provider)
        return Path(f).expanduser() if f else None


def load_config(home: str | os.PathLike[str] | None = None, env: Mapping[str, str] | None = None) -> Config:
    env = os.environ if env is None else env
    home = Path(home) if home is not None else default_home(env)
    path = home / "config.json"
    doc: dict = {}
    if path.exists():
        try:
            doc = loads(path.read_bytes(), LOCK_INVALID, str(path))
        except Exception as e:  # noqa: BLE001 - reported as a configuration error
            raise ConfigError(f"{path}: {e}") from None
        if not isinstance(doc, dict):
            raise ConfigError(f"{path}: expected an object")
    accounts = doc.get("accounts", {})
    if not isinstance(accounts, dict) or not all(isinstance(v, str) and v for v in accounts.values()):
        raise ConfigError(f"{path}: accounts must map provider names to non-empty labels")
    remote = doc.get("remote")
    env_remote = env.get("PALLADION_REMOTE")
    if env_remote:
        remote = _remote_from_url(env_remote, env)
    if remote is not None and not isinstance(remote, dict):
        raise ConfigError(f"{path}: remote must be an object")
    credentials = doc.get("credentials", {})
    if not isinstance(credentials, dict) or not all(isinstance(v, str) and v for v in credentials.values()):
        raise ConfigError(f"{path}: credentials must map provider names to key file paths")
    credentials = dict(credentials)
    for var, value in env.items():
        if var.startswith("PALLADION_") and var.endswith("_KEY_FILE") and value and not var.startswith("PALLADION_S3_"):
            credentials[var[len("PALLADION_"):-len("_KEY_FILE")].lower()] = value
    secrets = env.get("PALLADION_SECRETS") or doc.get("secrets")
    if secrets is not None and not isinstance(secrets, str):
        raise ConfigError(f"{path}: secrets is the folder where keys lie as files of their names")
    relay = doc.get("relay")
    if relay is not None and not (isinstance(relay, dict) and set(relay) == {"url", "token_file"}):
        raise ConfigError(f"{path}: relay is {{\"url\", \"token_file\"}}")
    if env.get("PALLADION_RELAY_URL"):
        relay = {"url": env["PALLADION_RELAY_URL"], "token_file": env.get("PALLADION_RELAY_TOKEN_FILE") or (relay or {}).get("token_file", "")}
        if not relay["token_file"]:
            raise ConfigError("PALLADION_RELAY_URL needs PALLADION_RELAY_TOKEN_FILE")
    return Config(home=home, accounts=dict(accounts), remote=remote, credentials=credentials, relay=relay, secrets=Path(secrets).expanduser() if secrets else None,
                  card=_card(doc["card"], str(path)) if doc.get("card") is not None else None)


_LANE = {"run": str, "minutes": int, "card_gb": (int, str)}


def _card(doc: Any, path: str) -> Card:
    def bad(why: str) -> ConfigError:
        return ConfigError(f"{path}: card: {why}")

    def checked(row: Any, where: str, known: Mapping[str, Any], required: tuple[str, ...] = ()) -> dict:
        if not isinstance(row, dict):
            raise bad(f"{where} is an object")
        if unknown := sorted(set(row) - set(known)):
            raise bad(f"{where} has no {', '.join(unknown)}: {', '.join(known)}")
        if missing := [k for k in required if k not in row]:
            raise bad(f"{where} needs {', '.join(missing)}")
        for k, v in row.items():
            if isinstance(v, bool) or not isinstance(v, known[k]):
                raise bad(f"{where}'s {k} can't be {v!r}")
        return row

    def number(value: Any, what: str, above: float = 0) -> float:
        try:
            out = float(value)
        except ValueError:
            out = -1.0
        if not above <= out < 1e6:
            raise bad(f"{what} can't be {value!r}")
        return out

    def lane(row: dict, name: str, kinds: tuple[str, ...] | None) -> Lane:
        return Lane(name, kinds, row.get("run", ""), int(number(row.get("minutes", 30), "minutes", 1)), number(row.get("card_gb", 0), "card_gb"))

    top = {"reach": (str, type(None)), "folder": str, "per_hour": str, "unit": str, "lanes": list,
           "idle_s": (int, str), "poll_s": (int, str), **_LANE}
    checked(doc, "it", top, ("reach", "folder", "per_hour", "unit"))
    if doc["reach"] is not None and (not doc["reach"] or doc["reach"].startswith("-")):
        raise bad("reach is a name that ssh knows, or null for this machine")
    if not DECIMAL_RE.fullmatch(doc["per_hour"]) or doc["per_hour"].startswith("-"):
        raise bad(f"per_hour is a decimal string like \"0.64\", not {doc['per_hour']!r}")
    if not doc["unit"].strip() or not doc["folder"].strip():
        raise bad("unit and folder can't be empty")
    if "lanes" in doc:
        if both := sorted(set(doc) & set(_LANE)):
            raise bad(f"{', '.join(both)} is said by each lane where there are lanes")
        lanes, covered = [], []
        for i, row in enumerate(doc["lanes"]):
            checked(row, f"lanes[{i}]", {"kinds": list, **_LANE}, ("kinds",))
            if not row["kinds"] or [k for k in row["kinds"] if k not in _KINDS or k in covered or row["kinds"].count(k) > 1]:
                raise bad(f"lanes[{i}]'s kinds are some of {', '.join(_KINDS)}, each in one lane")
            covered += row["kinds"]
            lanes.append(lane(row, "-".join(row["kinds"]), tuple(row["kinds"])))
        if left := [k for k in _KINDS if k not in covered]:
            raise bad(f"no lane is for {', '.join(left)}")
    else:
        lanes = [lane(doc, "all", None)]
    return Card(doc["reach"], doc["folder"], doc["per_hour"], doc["unit"], tuple(lanes),
                number(doc.get("idle_s", 20), "idle_s"), number(doc.get("poll_s", 3), "poll_s"))


def _remote_from_url(url: str, env: Mapping[str, str]) -> dict | None:
    if url == "none":
        return None
    u = urlparse(url)
    if u.scheme == "file":
        return {"kind": "dir", "path": u.path}
    if u.scheme == "s3":
        out: dict[str, Any] = {"kind": "s3", "bucket": u.netloc}
        for key, var in (
            ("endpoint", "PALLADION_S3_ENDPOINT"),
            ("endpoint_file", "PALLADION_S3_ENDPOINT_FILE"),
            ("region", "PALLADION_S3_REGION"),
            ("access_key_id_file", "PALLADION_S3_ACCESS_KEY_ID_FILE"),
            ("secret_access_key_file", "PALLADION_S3_SECRET_ACCESS_KEY_FILE"),
        ):
            if env.get(var):
                out[key] = env[var]
        return out
    raise ConfigError(f"PALLADION_REMOTE: expected file:///path, s3://bucket or none, got {url!r}")
