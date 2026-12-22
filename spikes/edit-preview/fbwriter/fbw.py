"""PRIVATE PROTOTYPE: `install()` puts the C writer under the SDK's emitter; every generated function whose
body is one builder call becomes a C callable. `uninstall()` undoes it."""
import ast, inspect
import _fbw
KINDS = dict(Bool=0, Uint8=1, Uint16=2, Uint32=3, Uint64=4, Int8=5, Int16=6, Int32=7, Int64=8, Float32=9, Float64=10)
_saved = {}

def _native(fn, py):
    """The C callable for one generated function's AST, or None when it is not a single builder call."""
    if len(fn.body) != 1: return None
    s = fn.body[0]
    c = s.value if isinstance(s, (ast.Return, ast.Expr)) else None
    if not isinstance(c, ast.Call) or not isinstance(c.func, ast.Attribute) or not isinstance(c.func.value, ast.Name) or c.func.value.id != "builder": return None
    n = c.func.attr
    def lit(x): return ast.literal_eval(x)
    if n == "StartObject": return _fbw.Fn(13, lit(c.args[0]), None, 0, py)
    if n == "EndObject": return _fbw.Fn(14, 0, None, 0, py)
    if n == "StartVector": return _fbw.Fn(15, lit(c.args[0]), None, lit(c.args[2]), py) if isinstance(c.args[1], ast.Name) else None
    if n == "PrependUOffsetTRelativeSlot": return _fbw.Fn(11, lit(c.args[0]), None, 0, py)
    if n == "PrependStructSlot": return _fbw.Fn(12, lit(c.args[0]), None, 0, py)
    if n.startswith("Prepend") and n.endswith("Slot") and n[7:-4] in KINDS:
        return _fbw.Fn(KINDS[n[7:-4]], lit(c.args[0]), lit(c.args[2]), 0, py)
    return None

def install():
    from palladion.ir import schema_fb as fb
    import flatbuffers
    if _saved: return len(_saved)
    for node in ast.parse(inspect.getsource(fb)).body:
        if isinstance(node, ast.FunctionDef) and hasattr(fb, node.name):
            f = _native(node, getattr(fb, node.name))
            if f is not None: _saved[node.name] = getattr(fb, node.name); setattr(fb, node.name, f)
    class FB:  # the emitter's module alone sees the C builder
        Builder = staticmethod(lambda n=1024: _fbw.Builder(n))
    from palladion.core import scene
    _saved["_mod"] = scene.flatbuffers; scene.flatbuffers = FB
    return len(_saved)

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
