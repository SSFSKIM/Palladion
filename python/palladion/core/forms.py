"""How forms, their lamps and their light are written, and soft edges (C2; package.fbs Form, FormLamp, FormPaint, FormLight, WideLight, Edge)."""

from __future__ import annotations

from palladion.ir import schema_fb as fb

from . import nodes as N


def _picture(e, piece: N.FormPiece) -> int:
    height, width = piece.heights.shape
    return e.resource(e._flat_resource(fb.ImageDataStart, [
        (fb.ImageDataAddWidth, width), (fb.ImageDataAddHeight, height),
        (fb.ImageDataAddNumbers, piece.heights.reshape(-1)), (fb.ImageDataAddChannels, 1)], fb.ImageDataEnd))


def _numbers(b, start, them) -> int:
    start(b, len(them))
    for v in reversed(them):
        b.PrependUint32(v)
    return b.EndVector()


def _wide(e, n: N.WideLight) -> int:
    b = e.b
    stands = lambda by: e.named(n, by.stands, "stands in")  # noqa: E731
    drawn = lambda by, start, of="nodes": _numbers(b, start, [e.named(n, m, "is the light of") for m in getattr(by, of)])  # noqa: E731
    gives, stoppers = [], []
    for by in n.gives:
        if by.kind == "surface":
            nodes, much, kind = drawn(by, fb.WideSurfaceStartNodesVector), _numbers(b, fb.WideSurfaceStartGivesVector, by.at), fb.WideKind.WideSurface
            if by.within:
                within = drawn(by, fb.WideSurfaceStartWithinVector, "within"), _numbers(b, fb.WideSurfaceStartWithinGivesVector, by.within_at)
            fb.WideSurfaceStart(b)
            fb.WideSurfaceAddNodes(b, nodes)
            fb.WideSurfaceAddGives(b, much)
            if by.within:
                fb.WideSurfaceAddWithin(b, within[0])
                fb.WideSurfaceAddWithinGives(b, within[1])
            made = fb.WideSurfaceEnd(b)
        elif by.kind == "picture":
            nodes, kind = drawn(by, fb.WidePictureStartNodesVector), fb.WideKind.WidePicture
            fb.WidePictureStart(b)
            fb.WidePictureAddNodes(b, nodes)
            fb.WidePictureAddStrength(b, by.at[0])
            made = fb.WidePictureEnd(b)
        else:
            ways, kind = _numbers(b, fb.WideSkyStartWaysVector, by.at), fb.WideKind.WideSky
            fb.WideSkyStart(b)
            fb.WideSkyAddWays(b, ways)
            made = fb.WideSkyEnd(b)
        fb.WideGiverStart(b)
        fb.WideGiverAddKindType(b, kind)
        fb.WideGiverAddKind(b, made)
        if by.stands is not None:
            fb.WideGiverAddStands(b, stands(by))
        gives.append(fb.WideGiverEnd(b))
    for by in n.stoppers:
        nodes = drawn(by, fb.WideStopperStartNodesVector)
        fb.WideStopperStart(b)
        fb.WideStopperAddNodes(b, nodes)
        fb.WideStopperAddStands(b, stands(by))
        stoppers.append(fb.WideStopperEnd(b))
    fb.WideLightStartGivesVector(b, len(gives))
    for v in reversed(gives):
        b.PrependUOffsetTRelative(v)
    gives = b.EndVector()
    if stoppers:
        fb.WideLightStartStoppersVector(b, len(stoppers))
        for v in reversed(stoppers):
            b.PrependUOffsetTRelative(v)
        stoppers = b.EndVector()
    values = e.expr_ref(n.components)
    fb.WideLightStart(b)
    fb.WideLightAddGives(b, gives)
    if stoppers:
        fb.WideLightAddStoppers(b, stoppers)
    fb.WideLightAddValues(b, values)
    fb.WideLightAddFactor(b, n.factor)
    fb.WideLightAddClosed(b, n.closed)
    return fb.WideLightEnd(b)


def write(e, n: N.Node) -> tuple[int, int]:
    """Writes `n` by the emitter `e`: its kind, and where it is."""
    b = e.b
    if isinstance(n, N.FormLamp):
        fb.FormLampStart(b)
        fb.FormLampAddKind(b, fb.FormLampKind.Far if n.far else fb.FormLampKind.Near)
        return n.KIND, fb.FormLampEnd(b)
    if isinstance(n, N.Form):
        pictures = [None if p.heights is None else _picture(e, p) for p in n.pieces]
        pieces = []
        for p, r in zip(n.pieces, pictures, strict=True):
            fb.FormPieceStart(b)
            fb.FormPieceAddShape(b, p.shape)
            fb.FormPieceAddFrom(b, p.ends[0])
            fb.FormPieceAddTo(b, p.ends[1])
            fb.FormPieceAddFlat(b, p.flat)
            if r is not None:
                fb.FormPieceAddPicture(b, fb.CreateResourceRef(b, r))
                if p.place is not None:
                    fb.FormPieceAddPlace(b, fb.CreateAffine2d(b, p.place))
                fb.FormPieceAddWidth(b, p.size[0])
                fb.FormPieceAddHeight(b, p.size[1])
                fb.FormPieceAddLow(b, p.low)
                fb.FormPieceAddHigh(b, p.high)
            pieces.append(fb.FormPieceEnd(b))
        fb.FormStartPiecesVector(b, len(pieces))
        for p in reversed(pieces):
            b.PrependUOffsetTRelative(p)
        pieces, values = b.EndVector(), e.expr_ref(n.components)
        fb.FormStart(b)
        fb.FormAddPieces(b, pieces)
        fb.FormAddValues(b, values)
        return n.KIND, fb.FormEnd(b)
    if isinstance(n, N.FormPaint):
        form, strokes, base = e.named(n, n.form, "lights the form"), e.paint_use(n, n.strokes), e.paint_use(n, n.base_paint)
        ground = None if n.ground is None else e.named(n, n.ground, "has for its ground")
        casters = [(e.named(n, c.node, "is shaded by"), None if c.form is None else e.named(n, c.form, "is shaded by the form"), c.up, c.filled, c.lies,
                    None if c.picture is None else e.named(n, c.picture, "is shaded by the picture"), c.height, c.far, c.inverse,
                    None if c.lamp is None else e.named(n, c.lamp, "is shaded from the lamp")) for c in n.casters]
        for k, (node, own, up, filled, lies, picture, height, far, inverse, lamp) in enumerate(casters):
            c = n.casters[k]
            if c.softer:
                fb.FormCasterStartSofterVector(b, len(c.softer))
                for p in reversed(c.softer):
                    b.PrependUint32(e.named(n, p, "is shaded by the softer picture"))
                softer = b.EndVector()
            fb.FormCasterStart(b)
            fb.FormCasterAddNode(b, node)
            if own is not None:
                fb.FormCasterAddForm(b, own)
            fb.FormCasterAddRaise(b, float(up))
            fb.FormCasterAddFilled(b, filled)
            fb.FormCasterAddLies(b, lies)
            if picture is not None:
                fb.FormCasterAddPicture(b, picture)
            fb.FormCasterAddHeight(b, float(height))
            fb.FormCasterAddFar(b, float(far))
            fb.FormCasterAddInverse(b, inverse)
            if lamp is not None:
                fb.FormCasterAddLamp(b, lamp)
            if c.stands is not None:
                fb.FormCasterAddStands(b, e.named(n, c.stands, "is shaded by what stands on"))
            if c.softer:
                fb.FormCasterAddSofter(b, softer)
            if c.shadow:  # ForceDefaults: keep ordinary casters byte-for-byte
                fb.FormCasterAddShadow(b, True)
            casters[k] = fb.FormCasterEnd(b)
        if casters:
            fb.FormPaintStartCastersVector(b, len(casters))
            for c in reversed(casters):
                b.PrependUOffsetTRelative(c)
            casters = b.EndVector()
        fb.FormPaintStart(b)
        fb.FormPaintAddForm(b, form)
        if n.stands is not None:
            fb.FormPaintAddStands(b, e.named(n, n.stands, "stands on"))
        if n.wide is not None:
            fb.FormPaintAddWide(b, e.named(n, n.wide, "takes the light of"))
        if casters:
            fb.FormPaintAddCasters(b, casters)
            if ground is not None:
                fb.FormPaintAddGround(b, ground)
            for put, v in zip((fb.FormPaintAddShadowReach, fb.FormPaintAddShadowSoftness, fb.FormPaintAddShadowLift, fb.FormPaintAddShadowSpread), n.shadow, strict=True):
                put(b, float(v))
        if strokes is not None:
            fb.FormPaintAddStrokes(b, strokes)
            fb.FormPaintAddStrokeReach(b, n.reach)
            fb.FormPaintAddStrokeShare(b, n.share)
        fb.FormPaintAddTorn(b, n.torn)
        if base is not None:
            fb.FormPaintAddBase(b, base)
        fb.FormPaintAddShadeSheen(b, n.shade_sheen)
        return n.KIND, fb.FormPaintEnd(b)
    if isinstance(n, N.WideLight):
        return n.KIND, _wide(e, n)
    if isinstance(n, N.EdgePlace):
        fb.EdgePlaceStart(b)
        return n.KIND, fb.EdgePlaceEnd(b)
    if isinstance(n, N.Edge):
        stops = next((c for c in n.children if isinstance(c, N.StopList)), None)
        stops = None if stops is None else e.named(n, stops, "takes its colours from")
        grain = e.paint_use(n, n.grain)
        fb.EdgeStart(b)
        if stops is not None:
            fb.EdgeAddStops(b, stops)
            fb.EdgeAddFrom(b, n.ends[0])
            fb.EdgeAddTo(b, n.ends[1])
            fb.EdgeAddInterpolation(b, n.mix)
        if grain is not None:
            fb.EdgeAddGrain(b, grain)
        return n.KIND, fb.EdgeEnd(b)
    lamp = e.named(n, n.lamp, "is lit by")
    stops = e.named(n, n.stop_list(), "takes its colours from")
    fb.FormLightStart(b)
    fb.FormLightAddLamp(b, lamp)
    fb.FormLightAddStops(b, stops)
    fb.FormLightAddFrom(b, n.ends[0])
    fb.FormLightAddTo(b, n.ends[1])
    fb.FormLightAddInterpolation(b, n.mix)
    fb.FormLightAddPremultiplied(b, False)
    fb.FormLightAddCut(b, n.cut)
    fb.FormLightAddRimFrom(b, n.rim[0])
    fb.FormLightAddRimTo(b, n.rim[1])
    fb.FormLightAddGrain(b, n.grain)
    fb.FormLightAddAdd(b, n.add_)
    if n.on_base is not None:
        fb.FormLightAddOnBase(b, True)
        fb.FormLightAddStrength(b, n.on_base[0])
        fb.FormLightAddPower(b, n.on_base[1])
        fb.FormLightAddSheen(b, n.on_base[2])
    return n.KIND, fb.FormLightEnd(b)
