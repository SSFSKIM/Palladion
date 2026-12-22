"""Replay actual decoded chapter edits under hypothetical closed-part boundaries."""
import argparse
from collections import Counter
import gzip
import hashlib
import json
from pathlib import Path

from . import masters

ARCHIVE = "5eca323a50b935fa31b9d13590cc01586141d52836a7528af7a4954753b939e0"


def label(project, before, final):
    """Assign a small integer to each distinct decoded picture within one pair."""
    ids = {}
    row = dict(project=project, digests=[])
    for name, stream in (("before", before), ("final", final)):
        if not stream or any(len(frame) != 32 for frame in stream):
            raise ValueError("need full frame hashes")
        row["digests"].append(hashlib.sha256(b"".join(stream)).hexdigest())
        row[name] = [ids.setdefault(key, len(ids)) for key in stream]
    return row


def selection():
    rows = masters.load()
    return masters.checks(rows) + masters.checks(rows, followup=True)


def collect(root):
    for source in selection():
        folder = root/source["project"]/"source"
        yield label(source["project"], masters.decode(folder/masters.ORIGINAL, source["before"]),
                    masters.decode(folder/masters.REPAIR, source["final"]))


def plan(before, final, cut, mode, *, join=0):
    """Return (output start, length, original start or None for fresh) triples."""
    if not before or not final or cut < 1 or join < 0 or mode not in ("fixed", "relocate", "rephase"):
        raise ValueError("invalid partition request")
    bank = {}
    for i in range(0, len(before), cut):
        bank.setdefault(tuple(before[i:i+cut]), i)
    if mode != "rephase":
        result = []
        for i in range(0, len(final), cut):
            key = tuple(final[i:i+cut])
            source = i if tuple(before[i:i+cut]) == key else None
            if source is None and mode == "relocate":
                source = bank.get(key)
            result.append((i, len(key), source))
        return result

    # Each prefix can end in a fresh part of any length up to cut or
    # a whole old part, including the short tail. A match strictly
    # dominates encoding that same interval. Price each output part,
    # breaking ties by fewer parts then fewer independent fresh starts.
    costs = [(0, 0, 0)]
    last = [None]
    tail = len(before) % cut
    for end in range(1, len(final)+1):
        score = None
        for n in range(min(cut, end), 0, -1):
            start = end-n
            source = bank.get(tuple(final[start:end])) if n == cut or n == tail else None
            cost, parts, fresh = costs[start]
            option = (cost+join+(n if source is None else 0), parts+1, fresh+int(source is None))
            if score is None or option < score:
                score, unit = option, (start, n, source)
        costs.append(score)
        last.append(unit)
    result = []
    end = len(final)
    while end:
        start, n, source = last[end]
        if source is not None and start % cut == 0 and tuple(before[start:start+cut]) == tuple(final[start:end]):
            source = start
        result.append((start, n, source))
        end = start
    return result[::-1]


def account(before, final, cut, units):
    """Check the assembled sequence independently; count work, not elapsed time."""
    end = encoded = fresh = spans = 0
    previous = None
    for start, n, source in units:
        if start != end or not 1 <= n <= cut:
            raise ValueError("invalid output boundary")
        end += n
        if source is None:
            encoded += n
            fresh += 1
            previous = None
        else:
            if (not 0 <= source < len(before) or source % cut or
                    tuple(before[source:source+cut]) != tuple(final[start:end])):
                raise ValueError("not an identical closed part")
            spans += previous != source
            previous = source+n
    if end != len(final):
        raise ValueError("wrong length")
    return dict(encoded=encoded, parts=len(units), fresh_parts=fresh, copied_parts=len(units)-fresh, read_spans=spans)


def contiguous(before, final, cut, units):
    """Minimize forward reads given fixed output boundaries and copy decisions.

    Take the longest matching prefix. Any shorter choice followed by
    more runs can be extended to this boundary by discarding whole
    units from those runs, never increasing their count.
    """
    account(before, final, cut, units)
    bank = {}
    for i in range(0, len(before), cut):
        bank.setdefault(tuple(before[i:i+cut]), set()).add(i)
    result = []
    while len(result) < len(units):
        i = len(result)
        start, n, source = units[i]
        if source is None:
            result.append(units[i])
            continue
        candidates = bank[tuple(final[start:start+n])]
        j = i+1
        while j < len(units) and units[j][2] is not None:
            at, count, _ = units[j]
            positions = bank[tuple(final[at:at+count])]
            extended = {x for x in candidates if x+at-start in positions}
            if not extended:
                break
            candidates = extended
            j += 1
        where = start if start in candidates else min(candidates)
        result.extend((at, count, where+at-start) for at, count, _ in units[i:j])
    return result


def summarize(rows, cut):
    policies = ("fixed", "relocate", "rephase", "priced")
    totals = {name: Counter() for name in policies}
    improved = 0
    for row in rows:
        a, b = row["before"], row["final"]
        record = {}
        for name in policies:
            units = plan(a, b, cut, "rephase", join=1) if name == "priced" else plan(a, b, cut, name)
            record[name] = account(a, b, cut, units)
            if name != "fixed":
                local = contiguous(a, b, cut, units)
                record[name]["local_read_spans"] = account(a, b, cut, local)["read_spans"]
            totals[name].update(record[name])
        improved += record["rephase"]["encoded"] < record["relocate"]["encoded"]
    return dict(cut=cut, chapters=len(rows), positions=sum(len(r["final"]) for r in rows),
                original_positions=sum(len(r["before"]) for r in rows),
                original_parts=sum((len(r["before"])+cut-1)//cut for r in rows), improved=improved, **totals)


def load():
    raw = gzip.decompress(Path(__file__).with_name("ripple.jsonl.gz").read_bytes())
    if hashlib.sha256(raw).hexdigest() != ARCHIVE:
        raise ValueError("different decoded tape")
    return list(map(json.loads, raw.splitlines()))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--collect", type=Path, metavar="REFERENCE_ROOT")
    args = parser.parse_args()
    if args.collect:
        for pair in collect(args.collect):
            print(json.dumps(pair, separators=(",", ":")), flush=True)
    else:
        records = load()
        count = len(masters.checks(masters.load()))
        for group, items in (("primary", records[:count]), ("followup", records[count:])):
            for size in (6, 12):
                print(json.dumps(dict(group=group, **summarize(items, size))))
