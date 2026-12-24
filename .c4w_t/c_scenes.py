import palladion as P
def still():
    s=P.Scene(); s.add(P.Circle().at_distance(40), P.Square()); s.camera.travel(5); s.camera.focus=40; s.camera.aperture=.2; return s
def nolayer():
    s=P.Scene(); s.add(P.Circle()); s.camera.travel(5); return s
def aperture_nolayer():
    s=P.Scene(); s.add(P.Circle()); s.play(s.camera.animate.set(aperture=.4)); return s
def group():
    s=P.Scene(); g=P.VGroup(P.Circle(),P.Square()).at_distance(40); s.add(g); s.play(g.animate.shift(P.LEFT), s.camera.animate.travel(5)); return s
def nested():
    s=P.Scene(); c=P.Circle().at_distance(10); g=P.VGroup(c,P.Square()).at_distance(40); s.add(g); return s
def replaced():
    s=P.Scene(); a=P.Circle().at_distance(10); b=P.Square(); s.add(a); s.play(P.ReplacementTransform(a,b)); s.play(s.camera.animate.travel(2)); return s
def morph():
    s=P.Scene(); a=P.Circle().at_distance(10); s.add(a); s.play(P.Transform(a,P.Square().shift(P.RIGHT))); s.play(P.Indicate(a), P.Circumscribe(a)); s.play(s.camera.animate.travel(2)); return s
def brace():
    s=P.Scene(); a=P.Square().at_distance(10); b=P.SurroundingRectangle(a); s.add(a); s.play(P.Create(b)); s.play(s.camera.animate.travel(2)); return s
def follows_apart():
    s=P.Scene(); a=P.Square().at_distance(10); d=P.Dot(); d.always.next_to(a,P.UP); s.add(a,d); s.play(s.camera.animate.travel(2)); return s
def late():
    s=P.Scene(); s.add(P.Dot()); s.play(s.camera.animate.travel(4)); a=P.Square().at_distance(10); s.play(P.FadeIn(a)); s.play(a.animate.move_to_distance(3)); return s
def seen_at():
    s=P.Scene(); s.add(P.Dot()); m=s.camera.animate.travel(4); a=P.Square().at_distance(10, seen_at=m.end); s.add(a); s.play(m); return s
def seen_sec():
    s=P.Scene(); s.add(P.Dot()); m=s.camera.animate.travel(4); a=P.Square().at_distance(10, seen_at=0.5); s.add(a); s.play(m); return s
def flat_line():
    s=P.Scene(); a=P.Square(); s.add(a); s.play(a.animate.shift(P.UP)); a.at_distance(30); s.play(s.camera.animate.travel(4)); return s
def copy():
    s=P.Scene(); a=P.Square().at_distance(10); s.add(a); s.play(a.animate.move_to_distance(5)); b=a.copy().shift(P.LEFT); s.play(P.FadeIn(b)); s.play(s.camera.animate.travel(2)); return s
def flex():
    s=P.Scene(); r=P.Flex(P.Square(),P.Circle()); r[0].at_distance(8); s.add(r); return s
def flexw():
    s=P.Scene(); r=P.Flex(P.Square(),P.Circle()).at_distance(8); s.add(r); return s
def point():
    s=P.Scene(); s.add(P.Square().at_distance(8)); d=P.Dot(); d.always.move_to(s.camera.project((0,40,3))); s.add(d); s.play(s.camera.frame.animate.scale(.5)); return s
def label():
    s=P.Scene(); q=P.Square().at_distance(8); d=P.Circle(radius=.1); s.camera.label(d,at=q); s.add(q,d); s.play(s.camera.animate.travel(1)); return s
def move_flat():
    s=P.Scene(); q=P.Square(); s.play(P.FadeIn(q)); q.move_to_distance(5); return s
def move_early():
    s=P.Scene(); q=P.Square().at_distance(3); q.move_to_distance(5); return s
def anim_at():
    s=P.Scene(); q=P.Square(); s.play(q.animate.at_distance(5)); return s
def dot():
    s=P.Scene(); s.add(P.Sphere(), P.Square().at_distance(3)); return s
def follow():
    s=P.Scene(); t=P.ValueTracker(10); q=P.Square().at_distance(10); s.add(q); s.play(P.Wait()); q.move_to_distance(t.get_value()); s.play(t.animate.set_value(3)); s.camera.focus=q; s.camera.aperture=t.get_value()*.1; s.play(t.animate.set_value(8)); return s
def alwaysd():
    s=P.Scene(); t=P.ValueTracker(10); q=P.Square().at_distance(10); q.always.move_to_distance(t.get_value()); s.add(q); s.play(t.animate.set_value(3)); return s
def lens():
    s=P.Scene(); q=P.Square().at_distance(10); s.add(q); s.camera.lens_shift=(0,1); s.play(s.camera.animate.set(lens_shift=(0,0), fov=.2)); return s
def tl():
    s=P.Scene(); q=P.Square().at_distance(10); s.add(q); s.timeline=P.Sequential(s.camera.animate.travel(3), P.Do(q.fix_in_frame), s.camera.animate.travel(3)); return s
def pushframe():
    s=P.Scene(); q=P.Square().at_distance(10); s.add(q); s.play(s.camera.frame.animate.scale(.5).move_to(q)); return s

names=['still', 'nolayer', 'aperture_nolayer', 'group', 'nested', 'replaced', 'morph', 'brace', 'follows_apart', 'late', 'seen_at', 'seen_sec', 'flat_line', 'copy', 'flex', 'flexw', 'point', 'label', 'move_flat', 'move_early', 'anim_at', 'dot', 'follow', 'alwaysd', 'lens', 'tl', 'pushframe']
def copy_fixed():
    s=P.Scene(); q=P.Square(); s.add(q); s.play(P.Wait()); q.fix_in_frame(); c=q.copy(); s.play(P.FadeIn(c), s.camera.frame.animate.scale(.5)); return s
def copy_flat():
    s=P.Scene(); q=P.Square(); s.add(q); s.play(P.Wait()); q.fix_in_frame(); c=q.copy().make_flat(); s.play(P.FadeIn(c), s.camera.frame.animate.scale(.5)); return s
def zoomed_label():
    s=P.Scene(); q=P.Square().at_distance(30); d=P.Dot(); d.always.move_to(s.camera.project(q)); s.add(q,d); s.play(s.camera.frame.animate.scale(.5).shift(P.RIGHT), s.camera.animate.travel(2, aside=1).orbit(.2)); return s
def orbitlayer():
    s=P.Scene(); q=P.VGroup(P.Square(),P.Dot()).move_to(P.RIGHT*3).at_distance(30); s.add(q); s.play(s.camera.animate.orbit(.2)); return s
def film_fov():
    from palladion.three_d.camera import Camera
    s=P.Scene(camera=P.Camera(fov=45*P.DEGREES)); q=P.Square().at_distance(12); s.add(q); s.play(s.camera.animate.travel(3)); return s
def fade_move():
    s=P.Scene(); q=P.Square().at_distance(12); s.add(q); s.play(P.FadeOut(q, shift=P.UP)); s.play(P.FadeIn(q)); return s
def moments():
    s=P.Scene(); q=P.Square(); s.add(q); q.at_distance(12); s.play(s.camera.animate.travel(3)); q.make_flat(); s.play(s.camera.animate.travel(3)); q.at_distance(30); s.play(s.camera.animate.travel(3)); q.fix_in_frame(); s.play(s.camera.frame.animate.scale(.5)); return s
def morph2():
    s=P.Scene(); a=P.Circle().at_distance(10); s.add(a); s.play(P.Transform(a,P.Square().shift(P.RIGHT))); s.play(P.Indicate(a)); s.play(s.camera.animate.travel(2)); return s
