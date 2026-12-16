manim 0.20.1

## Transform.__init__

```
Transform.__init__(self, mobject: 'Mobject | None', target_mobject: 'Mobject | None' = None, path_func: 'Callable | None' = None, path_arc: 'float' = 0, path_arc_axis: 'np.ndarray' = array([0., 0., 1.]), path_arc_centers: 'Point3DLike | Point3DLike_Array | None' = None, replace_mobject_with_target_in_scene: 'bool' = False, **kwargs) -> 'None'
Animation.__init__(self, mobject: 'Mobject | OpenGLMobject | None', lag_ratio: 'float' = 0.0, run_time: 'float' = 1.0, rate_func: 'Callable[[float], float]' = <function smooth at 0x7884f67376a0>, reverse_rate_function: 'bool' = False, name: 'str' = None, remover: 'bool' = False, suspend_mobject_updating: 'bool' = True, introducer: 'bool' = False, *, _on_finish: 'Callable[[], None]' = <function Animation.<lambda> at 0x7884f6746e80>, use_override: 'bool' = True) -> 'None'
```

## manim/utils/paths.py

__all__ = ['straight_path', 'path_along_arc', 'clockwise_path', 'counterclockwise_path']

- `clockwise_path() -> 'PathFuncType'`
- `counterclockwise_path() -> 'PathFuncType'`
- `path_along_arc(arc_angle: 'float', axis: 'Vector3DLike' = array([0., 0., 1.])) -> 'PathFuncType'`
- `path_along_circles(arc_angle: 'float', circles_centers: 'Point3DLike_Array', axis: 'Vector3DLike' = array([0., 0., 1.])) -> 'PathFuncType'`
- `spiral_path(angle: 'float', axis: 'Vector3DLike' = array([0., 0., 1.])) -> 'PathFuncType'`
- `straight_path() -> 'PathFuncType'`

## Transform family (manim.Transform subclasses exported by `manim`)

- `ApplyComplexFunction(self, function: 'types.MethodType', mobject: 'Mobject', **kwargs) -> 'None'` (manim.animation.transform)
- `ApplyFunction(self, function: 'types.MethodType', mobject: 'Mobject', **kwargs) -> 'None'` (manim.animation.transform)
- `ApplyMatrix(self, matrix: 'np.ndarray', mobject: 'Mobject', about_point: 'np.ndarray' = array([0., 0., 0.]), **kwargs) -> 'None'` (manim.animation.transform)
- `ApplyMethod(self, method: 'Callable', *args, **kwargs) -> 'None'` (manim.animation.transform)
- `ApplyPointwiseFunction(self, function: 'types.MethodType', mobject: 'Mobject', run_time: 'float' = 3.0, **kwargs) -> 'None'` (manim.animation.transform)
- `ApplyPointwiseFunctionToCenter(self, function: 'types.MethodType', mobject: 'Mobject', **kwargs) -> 'None'` (manim.animation.transform)
- `ClockwiseTransform(self, mobject: 'Mobject', target_mobject: 'Mobject', path_arc: 'float' = -3.141592653589793, **kwargs) -> 'None'` (manim.animation.transform)
- `CounterclockwiseTransform(self, mobject: 'Mobject', target_mobject: 'Mobject', path_arc: 'float' = 3.141592653589793, **kwargs) -> 'None'` (manim.animation.transform)
- `CyclicReplace(self, *mobjects: 'Mobject', path_arc: 'float' = 1.5707963267948966, **kwargs) -> 'None'` (manim.animation.transform)
- `FadeIn(self, *mobjects: 'Mobject', **kwargs: 'Any') -> 'None'` (manim.animation.fading)
- `FadeOut(self, *mobjects: 'Mobject', **kwargs: 'Any') -> 'None'` (manim.animation.fading)
- `FadeToColor(self, mobject: 'Mobject', color: 'str', **kwargs) -> 'None'` (manim.animation.transform)
- `FadeTransform(self, mobject, target_mobject, stretch=True, dim_to_match=1, **kwargs)` (manim.animation.transform)
- `FadeTransformPieces(self, mobject, target_mobject, stretch=True, dim_to_match=1, **kwargs)` (manim.animation.transform)
- `FocusOn(self, focus_point: 'Point3DLike | Mobject', opacity: 'float' = 0.2, color: 'ParsableManimColor' = ManimColor('#888888'), run_time: 'float' = 2, **kwargs: 'Any')` (manim.animation.indication)
- `GrowArrow(self, arrow: 'Arrow', point_color: 'ParsableManimColor | None' = None, **kwargs: 'Any')` (manim.animation.growing)
- `GrowFromCenter(self, mobject: 'Mobject', point_color: 'ParsableManimColor | None' = None, **kwargs: 'Any')` (manim.animation.growing)
- `GrowFromEdge(self, mobject: 'Mobject', edge: 'Vector3DLike', point_color: 'ParsableManimColor | None' = None, **kwargs: 'Any')` (manim.animation.growing)
- `GrowFromPoint(self, mobject: 'Mobject', point: 'Point3DLike', point_color: 'ParsableManimColor | None' = None, **kwargs: 'Any')` (manim.animation.growing)
- `Indicate(self, mobject: 'Mobject', scale_factor: 'float' = 1.2, color: 'ParsableManimColor' = ManimColor('#FFFF00'), rate_func: 'RateFunction' = <function there_and_back at 0x7884f67440e0>, **kwargs: 'Any')` (manim.animation.indication)
- `MoveToTarget(self, mobject: 'Mobject', **kwargs) -> 'None'` (manim.animation.transform)
- `ReplacementTransform(self, mobject: 'Mobject', target_mobject: 'Mobject', **kwargs) -> 'None'` (manim.animation.transform)
- `Restore(self, mobject: 'Mobject', **kwargs) -> 'None'` (manim.animation.transform)
- `Rotate(self, mobject: 'Mobject', angle: 'float' = 3.141592653589793, axis: 'Vector3DLike' = array([0., 0., 1.]), about_point: 'Point3DLike | None' = None, about_edge: 'Vector3DLike | None' = None, **kwargs: 'Any') -> 'None'` (manim.animation.rotation)
- `ScaleInPlace(self, mobject: 'Mobject', scale_factor: 'float', **kwargs) -> 'None'` (manim.animation.transform)
- `ShrinkToCenter(self, mobject: 'Mobject', **kwargs) -> 'None'` (manim.animation.transform)
- `SpinInFromNothing(self, mobject: 'Mobject', angle: 'float' = 1.5707963267948966, point_color: 'ParsableManimColor | None' = None, **kwargs: 'Any')` (manim.animation.growing)
- `Swap(self, *mobjects: 'Mobject', path_arc: 'float' = 1.5707963267948966, **kwargs) -> 'None'` (manim.animation.transform)
- `Transform(self, mobject: 'Mobject | None', target_mobject: 'Mobject | None' = None, path_func: 'Callable | None' = None, path_arc: 'float' = 0, path_arc_axis: 'np.ndarray' = array([0., 0., 1.]), path_arc_centers: 'Point3DLike | Point3DLike_Array | None' = None, replace_mobject_with_target_in_scene: 'bool' = False, **kwargs) -> 'None'` (manim.animation.transform)
- `TransformAnimations(self, start_anim: 'Animation', end_anim: 'Animation', rate_func: 'Callable' = <function squish_rate_func.<locals>.result at 0x7884f46aa200>, **kwargs) -> 'None'` (manim.animation.transform)
- `TransformFromCopy(self, mobject: 'Mobject', target_mobject: 'Mobject', **kwargs) -> 'None'` (manim.animation.transform)
