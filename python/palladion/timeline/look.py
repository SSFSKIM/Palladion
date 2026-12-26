"""`scene.animate`: a scene goes over from one theme into another (`theme.tokens`)."""

from __future__ import annotations

import weakref

from palladion.mobject.animate import AnimationBuilder
from palladion.mobject.handle import is_view
from palladion.mobject.tracker import ValueTracker


class Look(ValueTracker):
    """The scene's theme, for an animation to change: what it changes are the trackers of the theme's tokens."""

    def __init__(self, scene):
        super().__init__(0.0)
        self.__dict__["_scene"] = weakref.ref(scene)

    def set_theme(self, theme=None, **changes):
        here = self._scene()._tokens
        theme = here.turned_into(theme, changes)
        for t, v in here.steps(theme):
            (self._vs.view(t) if is_view(self) else t).set_value(v)
        here.now = theme
        return self

    @property
    def animate(self):
        return SceneAnimate(self)

    def __repr__(self) -> str:
        return "the scene's theme"


class SceneAnimate(AnimationBuilder):
    def __getattr__(self, name: str):
        if not name.startswith("_") and name != "set_theme" and "_views" in self.__dict__:
            raise AttributeError(f"scene.animate.{name}: a scene is animated in its theme, `scene.animate.set_theme(NIGHT)`; "
                                 "`scene.camera.frame.animate` moves the camera", name=name, obj=self)
        return super().__getattr__(name)
