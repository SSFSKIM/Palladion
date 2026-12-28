"""The adapters a configuration provides: the mock always, a real provider when its key file is configured. The services that make meshes are there
without their keys, too, so that what is asked of one can be said to lack them by name; a scene asks for them only where its author said so."""

from __future__ import annotations

from typing import Any

from ..blobstore.local import BlobStore
from ..config import Config
from .base import Adapter


def default_adapters(config: Config, store: BlobStore, remote: Any) -> list[Adapter]:
    from .mock import MockAdapter

    out: list[Adapter] = [MockAdapter(store, account_label=config.account_label("mock") or "mock:local")]
    from .recipes import Recipes

    out.append(Recipes(store, config.home))
    from .library import PolyHaven

    out.append(PolyHaven(store))
    if config.card is not None:
        from .open_models import OpenModels

        out.append(OpenModels(store, config.card, config.account_label("open")))
    key = config.key_file("openrouter")
    if key is not None:
        from ..relay import Relay
        from .openrouter import OpenRouterImage, OpenRouterVideo

        relay = Relay(config.relay["url"], config.relay["token_file"]) if config.relay else None
        label = config.account_label("openrouter")
        out.append(OpenRouterVideo(store, key, label, remote=remote, relay=relay))
        out.append(OpenRouterImage(store, key, label, remote=remote))
    key = config.key_file("elevenlabs")
    if key is not None:
        from .elevenlabs import ElevenLabsSound, ElevenLabsSpeech

        out += [of(store, key, config.account_label("elevenlabs")) for of in (ElevenLabsSpeech, ElevenLabsSound)]
    from .services import Hi3D, Tripo

    out += [of(store, config.secret, config.account_label(of.provider)) for of in (Hi3D, Tripo)]
    return out
