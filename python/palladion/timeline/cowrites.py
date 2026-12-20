"""Refusal for two object writers on the explicit legacy frame clock."""

from typing import NoReturn


class PlayCoWrite(NotImplementedError):
    code = "PLAY_COWRITE"


def refuse(message: str) -> NoReturn:
    raise PlayCoWrite(message)
