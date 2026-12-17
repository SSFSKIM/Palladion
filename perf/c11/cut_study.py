"""Charge the original and revision on a closed-part FFV1 timeline. No elapsed times."""
import argparse
from fractions import Fraction
import json

from . import part_prices, parts

LAYOUTS = {"rgba8": 1024, "nv12": 384}  # tight payload of a 64×4 patch
PRODUCER = "f48b0849e"


def _runs(keys):
    return 1 + sum(a != b for a, b in zip(keys, keys[1:]))


def account(before, after, admissions, *, cut, layout, price, startup, reset):
    parts.require(layout in LAYOUTS, "not a lossless readback layout")
    cell = LAYOUTS[layout]
    frame = cell*8100
    work, opened = [], []
    row = parts.replay(before, after, cut=cut, slots=0, admissions=admissions, savings=work)
    plan = part_prices.selected(work, price, startup, reset, opened=opened)
    fresh = (row["piped"]-row["holds"])*frame
    cold = _runs(before)*frame
    selected = fresh - sum(work[i][1] for i in opened)*cell
    # Separate byte streams. Only the explicitly priced model combines paths.
    return dict(cold_readback=cold, cold_pipe=len(before)*frame,
                rewrite_readback=_runs(after)*frame, rewrite_pipe=len(after)*frame,
                cold_parts=row["parts"], edit_parts=row["dirty_parts"],
                output_parts=row["parts"]+row["dirty_parts"], edit_pipe=row["piped"]*frame,
                fresh_readback=fresh, selected_readback=selected,
                decode_bytes=plan.frames*frame, starts=plan.starts, opens=plan.opens,
                stream_buffer=frame if opened else 0,
                part_buffer=max((work[i][0] for i in opened), default=0)*frame,
                pair_fresh_cost=cold+fresh, pair_selected_cost=float(cold+fresh+plan.cost*cell))


def panel(cut, layout, price, startup, reset):
    routes = parts._decisions(PRODUCER)
    shots = {name: account(a, b, admissions=routes[name], cut=cut, layout=layout,
                           price=price, startup=startup, reset=reset)
             for name, (a, b) in parts.inputs().items()}
    totals = {}
    for field in next(iter(shots.values())):
        combine = max if field.endswith("_buffer") else sum
        totals[field] = combine(shot[field] for shot in shots.values())
    return dict(producer=PRODUCER, pack_full=True, layout=layout, cut=cut,
                price=str(price), startup=startup, reset=reset, totals=totals, shots=shots)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--layout", choices=LAYOUTS, default="rgba8")
    parser.add_argument("--cuts", type=int, nargs="+", default=[6, 12, 24, 30])
    parser.add_argument("--price", type=Fraction, required=True)
    parser.add_argument("--startup", type=int, required=True)
    parser.add_argument("--reset", type=int, required=True)
    args = parser.parse_args()
    print(json.dumps([panel(n, args.layout, args.price, args.startup, args.reset)
                      for n in args.cuts], indent=2))
