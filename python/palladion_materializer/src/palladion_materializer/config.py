"""Configuration under ``$PALLADION_HOME``: account labels and the blob remote.

``$PALLADION_HOME/config.json`` (optional), read with the strict JSON reader::

    {
      "accounts": {"elevenlabs": "studio", "openrouter": "main"},
      "credentials": {"openrouter": "<key file>", "elevenlabs": "<key file>"},
      "relay": {"url": "https://palladion-relay.<subdomain>.workers.dev", "token_file": "<file>"},
      "remote": {"kind": "s3", "bucket": "palladion-blobs", "endpoint": "https://…",
                 "region": "auto", "access_key_id_file": "…", "secret_access_key_file": "…"}
    }

(``endpoint_file`` may stand for ``endpoint``.) A provider's adapter is registered
only when its key file is configured (``credentials``, or
``PALLADION_<PROVIDER>_KEY_FILE``); keys are read from the file at each use. The
relay: ``PALLADION_RELAY_URL`` and ``PALLADION_RELAY_TOKEN_FILE``.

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
from .formats.jsonio import loads


class ConfigError(Exception):
    """Configuration that cannot be used (exit status 2 at the CLI)."""


@dataclass(frozen=True)
class Config:
    home: Path
    accounts: Mapping[str, str]
    remote: Mapping[str, Any] | None
    credentials: Mapping[str, str] = field(default_factory=dict)  # provider -> key file
    relay: Mapping[str, str] | None = None  # {"url", "token_file"}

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
    relay = doc.get("relay")
    if relay is not None and not (isinstance(relay, dict) and set(relay) == {"url", "token_file"}):
        raise ConfigError(f"{path}: relay is {{\"url\", \"token_file\"}}")
    if env.get("PALLADION_RELAY_URL"):
        relay = {"url": env["PALLADION_RELAY_URL"], "token_file": env.get("PALLADION_RELAY_TOKEN_FILE") or (relay or {}).get("token_file", "")}
        if not relay["token_file"]:
            raise ConfigError("PALLADION_RELAY_URL needs PALLADION_RELAY_TOKEN_FILE")
    return Config(home=home, accounts=dict(accounts), remote=remote, credentials=credentials, relay=relay)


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
