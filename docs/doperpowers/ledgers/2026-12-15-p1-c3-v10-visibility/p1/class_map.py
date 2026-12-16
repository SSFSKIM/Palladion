"""Maps every class of P2's taxonomy (classes.json) to P1's family-level mirror: (family, mirror id or None, status,
why). status: run, shape, routing (a mirrored admission clause: it sends the scene to the bake), not mirrored, not a
scene refusal.

    python3 class_map.py classes.json class_map.json"""
import collections as C, json, sys

cl = json.load(open(sys.argv[1]))["classes"]
FN = {  # (file tail, function) -> mirror id
    ("bake.py", "_Loop._calls"): "bake:live-copy", ("bake.py", "_Loop._refuse_held"): "bake:hold",
    ("bake.py", "_Loop.run"): "bake:two-writers", ("bake.py", "_Loop._first_write"): None,
    ("bake.py", "_refuse_blocked"): "bake:_refuse_blocked", ("bake.py", "_refuse_under_suspended"): "bake:_refuse_blocked",
    ("updaters.py", "_refuse_transform"): "traced:_refuse_transform", ("updaters.py", "_check_drawn"): "traced:_check_drawn",
    ("updaters.py", "_refuse_call_updater"): "traced:_refuse_call_updater",
    ("updaters.py", "_refuse_frame_clock"): "traced:frame_clock", ("updaters.py", "_refuse_passed"): "traced:_refuse_passed",
    ("updaters.py", "_refuse_stranded"): "traced:_refuse_stranded", ("updaters.py", "_refuse_blocked"): "traced:_refuse_blocked",
    ("updaters.py", "_refuse_stale"): "traced:schedule._refuse_two", ("updaters.py", "_check_writers"): "traced:_check_writers(beside)",
    ("schedule.py", "_refuse_two"): "traced:schedule._refuse_two", ("schedule.py", "_refuse_return"): "traced:schedule._refuse_return",
    ("schedule.py", "_placed"): "traced:schedule._placed",
    ("bake.py", "_animated_reads"): "BAKE_ANIMATED_READ", ("bake.py", "_check"): "BAKE_ANIMATED_READ",
    ("updaters.py", "_admit"): "admission", ("updaters.py", "emit"): "traced",
    ("owners.py", "refuse"): None,
}
NOT_FN = {
    ("bake.py", "_Loop._first_write"): "the value before a bake's late first write (a clip other than the bake writing "
        "it before then) is SDK state: which of the release's writes are clips",
    ("bake.py", "_Loop.run"): None,
    ("bake.py", "_cuts"): "the scene-list cut of a handle's updaters over different spans: SDK's model of the lists",
    ("bake.py", "_refuse_unkeyed"): "a Manim-clock call no run covers: the producer's call records, SDK state",
    ("bake.py", "_refuse_sdk_writes"): "SDK state of a handle a call changed outside the journal: no release counterpart",
    ("bake.py", "_Working._instant_between"): "an instant set inside a frame, whose order Manim makes is not read here",
    ("bake.py", "_play"): "the two builder runs disagreeing: not a scene refusal of the release",
    ("bake.py", "plan"): "a Do: no Manim counterpart", ("bake.py", "_begin"): "a Do under Manim's clock: no Manim counterpart",
    ("bake.py", "record"): "a test entry (record() of a scene with no bake)",
    ("bake.py", "_guards.item"): "a timeline item made in a step: Manim scripts make no SDK items",
    ("updaters.py", "_refuse_followed"): "an expression-valued property: none in a Manim scene",
    ("updaters.py", "_refuse_pending"): "a call at the line left pending (call_updater=True on the handle reading a run "
        "value): the SDK's line-time read, not decided from the release",
    ("updaters.py", "_refuse_unordered"): "the tree's order of pieces, which needs the SDK's tree",
    ("updaters.py", "_refuse_unplaced_hold"): "V3's placement of holds: SDK state", ("updaters.py", "_plan_segment"): "SDK plan state",
    ("schedule.py", "_refuse_stopped"): "V3's scene-list model's stops: SDK model state",
    ("calls.py", "_Loop._refuse_unlisted"): "the Manim-clock producer's own lists: SDK model",
    ("calls.py", "_Loop._unbound"): "the Manim-clock producer's bindings: SDK model",
    ("lowering.py", "_on_plane.refuse"): "a step's write off the plane: SDK lowering", ("lowering.py", "_shear_in_call"): "a shear in a step: SDK lowering",
}
CODE = {"BAKE_MAKES_MOBJECT": "BAKE_MAKES_MOBJECT", "BAKE_EDITS_UPDATERS": "BAKE_EDITS_UPDATERS",
        "BAKE_ANIMATED_READ": "BAKE_ANIMATED_READ", "BAKE_LIVE_OBJECT_WRITE": "BAKE_LIVE_OBJECT_WRITE",
        "STEP_NOT_FINITE": "STEP_NOT_FINITE", "PROPERTY_CONFLICT": "PROPERTY_CONFLICT"}
out = []
for c in cl:
    k, f, fn = c["kind"], c["file"].rsplit("/", 1)[-1], c["function"]
    m, st, why = None, "not mirrored", ""
    if k in ("argument-or-internal", "infrastructure"):
        st, why = "not a scene refusal", f"{k}: not a scene refusal, not mirrored"
    elif k.startswith("updater-admission-clause-"):
        n = k[-1]
        m, st = f"admission:clause-{n}", ("run" if n == "2" else "routing")
        why = ("refuses where clause 1 does not fire first" if n == "2" else
               "at b60c79f4b the admission's refusal makes the scene a bake scene (bake.takes); held4's mirror of the clause")
    elif k == "idiom":
        if f == "regen.py":
            st, why = "not a scene refusal", "the table's generator"
        else:
            m, st, why = "MANIM_IDIOM:*", "run", "per raise row's family: the author's call where a hook sees it, else shape"
    elif k == "engine":
        if c["code"] == "PROPERTY_CONFLICT":
            m, st, why = "PROPERTY_CONFLICT", "run", "two writers of one property: leaves' sampled writes"
        elif c["code"] in ("TIME_VARYING_READ", "BASE_EDIT_AFTER_TIMELINE", "MANIM_IDIOM") or c["code"] in CODE:
            m, st, why = c["code"], "see SDK row", "the registry code the SDK raises; mirrored at its SDK sites"
        else:
            why = "an engine check of the package or the frame: not decided by the release's state"
    elif k.startswith("diagnostic:"):
        code = c["code"] or ""
        if code in CODE:
            m, st = CODE[code], "run"
        elif "TIME_VARYING_READ" in code or code in ("$code", "<case.code>", "<e.code>"):
            m, st, why = "TIME_VARYING_READ:*", "run", ("a concrete use of a time-varying value: a tracker's value as a "
                "number in construct (construct) or a step (routing); a property with clips read as a number inside "
                "the SDK's own lowerings is not seen")
        elif code == "BASE_EDIT_AFTER_TIMELINE":
            if fn == "Builder.run_do":
                why = "a Do: no Manim counterpart"
            else:
                m, st, why = "BASE_EDIT_AFTER_TIMELINE", "run", "a body edit between plays of an object a play named"
        elif code == "RUNTIME_INPUT_READ":
            why = "runtime inputs: none in a Manim scene"
        elif code == "BAKE_NEEDS_RUNNER":
            st, why = "not a scene refusal", "a compile given no samples: the runner's, not the scene's"
        elif code == "BAKE_FIRST_SAMPLE_CONFLICT":
            why = "an item's instant write at the clip's first frame against the bake's first sample: which writes are " \
                  "SDK items, by bytes, is not read from the release"
        else:
            why = f"{code}: an SDK lowering's or the asset system's own check, not decided by the release's state"
    elif k == "updater-refused" or k in ("re-raise", "built-elsewhere", "waits-for-v3"):
        if (f, fn) in FN and FN[(f, fn)] not in (None, "admission", "traced"):
            m, st = FN[(f, fn)], "run"
        elif (f, fn) in FN and FN[(f, fn)] in ("admission", "traced"):
            m, st, why = FN[(f, fn)] + ":*", "see rows", "re-raises a refusal decided by the admission or the traced path"
        elif (f, fn) in NOT_FN and NOT_FN[(f, fn)]:
            why = NOT_FN[(f, fn)]
        elif f == "owners.py" and fn == "refuse":
            t = c["type"]
            if "_later" in t or "_in_play" in t:
                m, st = "scene-list:OwnerRefused", "run"
            elif "_stopped" in t:
                m, st = "scene-list:ModelStopped", "shape"
            else:
                why = "an owner the author edited apart from Manim, or a replacement the model cannot order: SDK model"
        elif k == "waits-for-v3":
            why = "a seam raised only where the compile lacks V3's read: SDK state"
        else:
            why = "a re-raise or a refusal built elsewhere, of SDK state; its own class is mapped where it is built"
    elif k.startswith("scene-list"):
        if "ManimRaises" in c["type"]:
            m, st, why = "release-error", "run", "Manim itself raises (an empty AnimationGroup): the release errors"
        elif fn == "SceneAdd._setup_scene":
            m, st, why = "scene-list:ModelStopped", "shape", "an exact Group added between plays, refused through _stopped"
        else:
            why = "a Remove that does not keep its subjects: SDK item state"
    elif k == "not-implemented":
        why = (f"a lowering not implemented in {c['file']}: whether a scene reaches it depends on the SDK's lowering of "
               "its own spelling, not decidable from release state; grouped by module")
    else:
        why = f"{k}: SDK or asset state, not decided by the release"
    out.append({"id": c["id"], "kind": k, "mirror": m, "status": st, "why": why or c.get("why", "")})
json.dump(out, open(sys.argv[2], "w"), indent=0)
print(C.Counter(x["status"] for x in out))
print(C.Counter(x["mirror"] for x in out if x["mirror"]))
