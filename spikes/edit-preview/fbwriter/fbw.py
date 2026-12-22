"""PRIVATE PROTOTYPE: `install()` puts the C writer under the SDK's emitter, with the generated field functions as C callables."""
import _fbw
done = 0

def install():
    global done
    if not done:
        from palladion.core import scene
        from palladion.ir import schema_fb as fb
        done = _fbw.install(fb)
        class FB:  # the emitter's module alone sees the C builder
            Builder = _fbw.Builder
        scene.flatbuffers = FB
    return done

def install_expr():
    """Expr.__new__ in C, with the nodes made so far entered in its table: without them a scene's node equal to one made at
    import is a second node, and live_tangent's wire changes."""
    import _exprc
    from palladion import expr as X
    o = X.Op
    _exprc.setup(X.Expr, int(o.Time), int(o.Read), int(o.RuntimeInput), int(o.Param), int(o.LoopIndex), int(o.LoopState), int(o.Loop))
    early = 0
    for e in list(X._INTERN.values()):  # those made while the SDK was imported: a scene's equal node is the same node
        assert _exprc.enter(e) is e; early += 1
    X.Expr.__new__ = staticmethod(_exprc.make)
    return early
