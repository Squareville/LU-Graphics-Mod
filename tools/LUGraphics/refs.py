"""Check live renderer references against D3D bindings from the same frame."""
from collections import Counter, defaultdict
import argparse
import csv
from pathlib import Path
from match import records, binding


def check(trace):
    def sibling(kind):
        return trace.with_name(trace.name.replace("LU-draws-", f"LU-{kind}-"))
    owners = defaultdict(set)
    with sibling("refs").open() as src:
        for r in csv.DictReader(line for line in src if not line.startswith("#")):
            if r["vb"] != "0" and r["ib"] != "0":
                owners[r["frame"], binding(r)].add((int(r["lot"]), int(r["object"]), r["xyzHash"]))
    hashes = {binding(r): r["xyzHash"] for r in records(sibling("buffers"))}
    draws, validated = Counter(), Counter()
    bindings = defaultdict(set)
    for r in records(trace):
        if r["kind"] != "I" or r["category"] == "unknown":
            continue
        key = binding(r)
        candidates = owners.get((r["frame"], key))
        if not candidates:
            draws["unmatched"] += 1
            continue
        lots = {lot for lot, _, _ in candidates}
        objects = {obj for _, obj, _ in candidates}
        draws["multiple LOTs" if len(lots)>1 else "shared LOT" if len(objects)>1 else "one object"] += 1
        bindings[key].update(lots)
        cpu = {h for _, _, h in candidates if h != "0000000000000000"}
        gpu = hashes.get(key)
        validated["unavailable" if not cpu or not gpu else "agree" if cpu == {gpu} else "disagree"] += 1
    print(trace.name, len(bindings), "distinct direct bindings", dict(draws), "XYZ", dict(validated))
    for key, lots in bindings.items():
        print(*key, "|", *sorted(lots))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("traces", type=Path, nargs="+")
    for trace in parser.parse_args().traces:
        check(trace)
