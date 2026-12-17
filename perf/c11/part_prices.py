"""Offline lower envelope for readback vs old-source decode. Not time or a runtime policy."""
import argparse
from fractions import Fraction
import json
from typing import NamedTuple

from . import parts


class Plan(NamedTuple):
    # Lexicographic: incremental cost vs fresh in cells, then less work.
    cost: Fraction = Fraction(0)
    frames: int = 0
    starts: int = 0
    opens: int = 0


def _unit(price, startup, reset):
    parts.require(min(price, startup, reset) >= 0, "negative price")
    return Fraction(price)*8100


def choose(work, price, startup, reset=0):
    """Best contiguous spans. A decoded picture costs price full readbacks.
    Startup per process and reset per opened part are in decoded pictures.
    """
    unit = _unit(price, startup, reset)
    off, on = Plan(), None
    for count, saved in work:
        fresh = min(off, on) if on else off
        start = Plan(off.cost + unit*startup, off.frames, off.starts+1, off.opens)
        prior = min(start, on) if on else start
        on = Plan(prior.cost + unit*(count+reset) - saved, prior.frames+count,
                  prior.starts, prior.opens+1)
        off = fresh
    return min(on, off) if on else off


def selected(work, price, startup, reset=0, *, opened=None):
    """A single ordered request can omit gaps. Pay startup only if the
    combined savings of all individually worthwhile parts cover it.
    """
    unit = _unit(price, startup, reset)
    cost, frames = unit*startup, 0
    chosen = []
    for index, (count, saved) in enumerate(work):
        delta = unit*(count+reset) - saved
        if delta < 0:
            cost += delta
            frames += count
            chosen.append(index)
    if cost >= 0:
        return Plan()
    if opened is not None:
        opened.extend(chosen)
    return Plan(cost, frames, 1, len(chosen))


def current_only(work, price, startup, reset=0):
    """An intentionally short-sighted control with the same per-part information."""
    unit = _unit(price, startup, reset)
    cost = frames = starts = opens = 0
    active = False
    for count, saved in work:
        delta = (count + reset + (0 if active else startup))*unit - saved
        if delta < 0:
            cost += delta
            frames += count
            starts += not active
            opens += 1
        active = delta < 0
    return Plan(cost, frames, starts, opens)


def survey(cut, price, startup, decisions, reset=0):
    price = Fraction(price)
    unit = _unit(price, startup, reset)
    shots = {}
    for name, (a, b) in parts.inputs().items():
        work = []
        row = parts.replay(a, b, cut=cut, slots=0, admissions=decisions[name], savings=work)
        dense = 8100*(row["piped"]-row["holds"])
        parts.require(dense - sum(n for _, n in work) == row["readback_bytes"]//384,
                      "readback and part trace disagree")
        shot = shots[name] = dict(dense_bytes=dense*384)
        for prefix, policy in (("spans", choose), ("myopic", current_only), ("selected", selected)):
            plan = policy(work, price, startup, reset)
            saving = unit*(plan.frames + startup*plan.starts + reset*plan.opens) - plan.cost
            shot[prefix+"_readback_bytes"] = int(dense-saving)*384
            shot[prefix+"_decode"] = plan.frames
            shot[prefix+"_starts"] = plan.starts
            shot[prefix+"_opens"] = plan.opens
            # Readback-byte equivalents; not a sum of actual byte streams.
            shot[prefix+"_cost"] = float((dense+plan.cost)*384)
        old = row["position"]
        shot.update(full_decode=old["decode"], full_starts=old["spans"],
                    full_readback_bytes=row["readback_bytes"])
    total = {k: sum(s[k] for s in shots.values()) for k in next(iter(shots.values()))}
    return dict(cut=cut, price=str(price), startup=startup, reset=reset, totals=total, shots=shots)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--cut", type=int, default=6)
    p.add_argument("--price", type=Fraction, required=True)
    p.add_argument("--startup", type=int, required=True)
    p.add_argument("--reset", type=int, default=0)
    p.add_argument("--producer", choices=parts.PRODUCERS, required=True)
    args = p.parse_args()
    result = survey(args.cut, args.price, args.startup, parts._decisions(args.producer), args.reset)
    print(json.dumps(dict(producer=args.producer, **result), indent=2))
