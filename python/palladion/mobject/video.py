"""`VideoMobject`: a video as an object (C7; package.fbs Footage). How it plays is `Playing` (`paint/videos.py`); its speed and the
second it stands at are values of its own, so that an animation changes them as it changes any other, and the compile writes from
them which second is shown when (`timeline/footage.py`)."""

from __future__ import annotations

import math
from fractions import Fraction

from palladion.expr import Expr, call_site
from palladion.paint.videos import Playing, _finite, script_of
from palladion.sound import under_speech_of
from palladion.timeline.animation import TimePoint
from palladion.video_files import VideoFile, is_video, opened

from .picture import _Picture
from .tracker import ValueTracker


class _Speed(ValueTracker):
    """How fast a video plays."""


class _Second(ValueTracker):
    """The second of its file that a video was last told to go to."""


class _Shown(ValueTracker):
    """The second that a clip would show if it were bought."""


class VideoEnd(TimePoint):
    """The moment at which a video has played to its end, as a point of the timeline. It counts from the first item that brings the
    video on screen, which the compile finds (`timeline/footage.py`): a declared timeline is not there yet when this is made."""

    def __init__(self, video: _Plays):
        super().__init__(None, "start")
        self.video = video
        self.__dict__["_later"] = Fraction(video.duration).limit_denominator(10 ** 9)

    def __repr__(self) -> str:
        after = self.later - Fraction(self.video.duration).limit_denominator(10 ** 9)
        return f"{self.video!r}.end" + (f" {'+' if after > 0 else '-'} {abs(float(after)):g}" if after else "")


class _Plays(_Picture):
    """A picture with a clock of its own: `playing`, and `trackers`, its speed and the second it was last told to go to."""

    def __repr__(self) -> str:
        return f"<{self._what}>"

    # -- how it plays -----------------------------------------------------------------------------------
    def set(self, *, speed=None, time=None, **others) -> _Plays:
        """Plays it at another speed from here on, or from another second of the file, on the timeline over a time:
        `lake.animate.set(speed=0)`."""
        if others:
            super().set(**others)
            if speed is None and time is None:
                return self
        if speed is None and time is None:
            raise TypeError(f"{self._what}.set(speed=) or .set(time=)")
        if speed is not None and time is not None:
            raise ValueError(f"{self._what}.set(speed=, time=): one after the other, in two animations")
        if speed is not None:
            self.trackers[0].set_value(_finite(speed, f"{self._what}: speed"))
        else:
            self.trackers[1].set_value(time if isinstance(time, Expr) else _finite(time, f"{self._what}: time"))
        return self

    @property
    def speed(self):
        """How fast it plays, as it is at each moment."""
        return self.trackers[0].get_value()

    @property
    def time(self):
        """The second of the file that it shows, as it is at each moment."""
        return self.trackers[2].get_value() if len(self.trackers) > 2 else self.node.fill_paint.node.footage.read("value", 0)

    @property
    def duration(self) -> float:
        """How many seconds of the scene it plays for, at the speed it was made with."""
        return self.playing.duration(self._what)

    @property
    def end(self) -> VideoEnd:
        """The moment at which it has played to its end: `P.FadeOut(lake).at(lake.end - 1)`. It counts from where the video comes
        on screen, and its speed must be the one it was made with."""
        if math.isinf(self.duration):
            raise ValueError(f"{self._what}.end: it goes on as long as the scene does, so it has no end: say which seconds it shows, trim=(2, 4)")
        out = VideoEnd(self)
        self.__dict__.setdefault("_end_asked", call_site())
        return out



class VideoMobject(_Plays):
    """A video: `lake = P.VideoMobject("lake.mp4", width=14)`, a file beside the script. A phone's works as it is. Without a size it
    is as large as fits the frame. It begins to play when it comes on screen, with its sound, and is otherwise an object as any
    other: move it, scale it into a corner, cut it to a shape with `P.Layer(lake, clip=shape)`, put it in a group. After its last
    frame it stays on it. Taken off the screen it goes on unseen.

    `trim=(2, 5.5)` plays those seconds of the file, `(2, None)` from there to its end. `speed=.5` is half as fast, -1 backwards.
    `loop=True` plays it over and over, `loop=8` with 8 seconds a round. `delay=1` holds its first frame for a second.
    `sound=False` leaves its sound out, `gain=-6` makes it quieter, in dB. `speech=True` says that somebody speaks in it, an interview:
    music goes under it then as it does under a narration. `under_speech=True` keeps its own sound at least 12 dB quieter than
    who speaks, or by as many as the number says: a street that is shown while someone tells of it.

        scene.play(P.FadeIn(lake)); scene.wait(lake.duration - 1)
        scene.play(lake.animate.set(speed=0))         # it comes to a stop; speed=1 goes on from there, speed=-1 runs back
        scene.play(lake.animate.set(time=3.2))        # to that second of the file, from where it plays on
        lake.set(time=4 + 2*x.value)                  # from here on the second that a value says
        scene.play(P.FadeOut(lake).at(lake.end - 1))  # `end`: the moment at which it has played, `duration` how long that takes

    A cut-out shows what is behind it: a ProRes 4444, a WebM, an HEVC or a PNG video with an alpha as it is, and any other with
    `matte="dancer_matte.mp4"`, a second video in which white is there and black is not. A dark or bright rim about a cut-out says that its
    colours were multiplied by its alpha: `premultiplied=True`.

    A clip of `scene.video`, `P.VideoMobject(shot, width=4)`, stands where you put it in place of filling the frame, its plate until
    it is bought."""

    def __init__(self, video, *, width: float | None = None, height: float | None = None, trim=None, speed=1, loop=False, delay=0,
                 time=None, sound: bool = True, gain: float | None = None, speech: bool = False, under_speech=None, matte=None,
                 premultiplied: bool | None = None, opacity: float = 1, **kwargs):
        if height is not None and width is not None:
            raise ValueError("a video keeps its proportions: give a height or a width, not both; `.stretch(...)` changes them")
        if not is_video(video):
            raise TypeError(f"VideoMobject takes a video's file, or a clip of scene.video, not {type(video).__name__}")
        file, what = opened(video, script_of(call_site()), "VideoMobject", matte, premultiplied)
        self._begin(file, what, width, height, opacity, kwargs,
                    trim=trim, speed=speed, loop=loop, delay=delay, time=time)
        gain = _finite(0 if gain is None else gain, f"{what}: gain, in decibels,")
        if not -100 <= gain <= 40:
            raise ValueError(f"{what}: gain is a number of decibels from -100 to 40, not {gain:g}")
        under = under_speech_of(False if under_speech is None else under_speech, what)
        if not isinstance(speech, bool) or speech and under is not None:
            raise ValueError(f"{what}: speech is True or False, and what is speech doesn't stay under it: speech={speech!r}, under_speech={under_speech!r}")
        self._heard = gain if sound and self.playing.file.media.sound else None
        self._mixed = {"speech": speech, "under_speech": under}

    def _begin(self, file: VideoFile, what: str, width, height, opacity, kwargs, **plays) -> None:
        super().__init__(fill_opacity=opacity, stroke_width=0, stroke_opacity=0, **kwargs)
        self.playing, self._what = Playing.of(file, what, **plays), what
        ratio = file.ratio
        if width is None:
            width = height * ratio if height is not None else min(128 / 9, 8 * ratio)
        x, y = width / 2, width / ratio / 2
        self.set_points_as_corners([(-x, -y, 0), (x, -y, 0), (x, y, 0), (-x, y, 0), (-x, -y, 0)])
        from palladion.core import ImagePaint

        begins = self.playing.time
        self.trackers = (_Speed(self.playing.speed), _Second(0 if begins is None else begins))
        if file.plate is not None:  # it has no footage to say its time yet
            self._shows(ImagePaint(file.plate), 2 * x, 2 * y)
            self.trackers += (_Shown(0),)
            return
        shown = self.playing.footage()
        self._shows(ImagePaint(None, footage=shown, type_name="Video").add(shown), 2 * x, 2 * y)


__all__ = ["VideoMobject"]
