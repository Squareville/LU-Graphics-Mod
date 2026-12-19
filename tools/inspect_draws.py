"""Offline candidates only. Use a trusted unpacked LU client and a Ctrl+F12 CSV."""
import argparse
import csv
import struct
from collections import Counter, defaultdict
from pathlib import Path


def database(root):
    data = (root / "cdclient.fdb").read_bytes()

    def u(p):
        return struct.unpack_from("<I", data, p)[0]

    def string(p):
        return data[p:data.index(0, p)].decode("latin1")

    def rows(name):
        for table in range(u(4), u(4) + 8*u(0), 8):
            schema, buckets = u(table), u(table+4)
            if string(u(schema+4)) != name:
                continue
            names = [string(u(u(schema+8)+8*j+4)) for j in range(u(schema))]
            for i in range(u(buckets)):
                node = u(u(buckets+4)+4*i)
                while node != 0xffffffff:
                    row = u(node)
                    p = u(row+4)
                    fields = {}
                    for key in names[:u(row)]:
                        kind, v = u(p), u(p+4)
                        fields[key] = string(v) if kind in (4, 13) else v if kind else None
                        p += 8
                    yield fields
                    node = u(node+4)
            return
        raise ValueError(name)

    return rows


def registry(root):
    rows = database(root)
    components = defaultdict(dict)
    for c in rows("ComponentsRegistry"):
        components[c["id"]][c["component_type"]] = c["component_id"]
    smash = {r["id"] for r in rows("DestructibleComponent") if r["isSmashable"] == 1}
    equipped = {r["id"] for r in rows("ItemComponent") if r["equipLocation"]}
    rockets = {r["id"] for r in rows("ModuleComponent") if r["buildType"] == 3}
    assets = {r["id"]: r["render_asset"] for r in rows("RenderComponent")}
    models = defaultdict(list)
    for obj in rows("Objects"):
        lot = obj["id"]
        c = components[lot]
        asset = assets.get(c.get(2))
        if not asset or not asset.lower().endswith(".nif"):
            continue
        path = Path(asset.lower())
        if path.anchor or ".." in path.parts:
            continue
        label = str(obj["type"])
        if c.get(7) in smash:
            label += "+smash"
        if c.get(11) in equipped:
            label += "+equip"
        if c.get(28) in rockets and c.get(11) in equipped:
            label += "+rocket"
        if 67 in c:
            label += "+launcher"
        models[path].append(f"{lot}:{label}")
    return models


def geometry(path, *, group_id=False):
    # Gamebryo 20.2/20.3, sized blocks and a shared string table.
    data = path.read_bytes()
    pos = data.index(b"\n")+1

    def get(fmt="I"):
        nonlocal pos
        value = struct.unpack_from("<"+fmt, data, pos)[0]
        pos += struct.calcsize("<"+fmt)
        return value

    def string():
        nonlocal pos
        size = get()
        pos += size
        return data[pos-size:pos]

    version = get()
    if version not in (0x14020008, 0x14030009) or get("B") != 1 or get():
        raise ValueError("unsupported header")
    count = get()
    types = [string() for _ in range(get("H"))]
    textured = b"NiTexturingProperty" in types
    blocks = [types[get("H")] for _ in range(count)]
    sizes = [get() for _ in blocks]
    strings = get()
    get()
    for _ in range(strings):
        string()
    groups = get()
    pos += groups*4
    for block, size in zip(blocks, sizes):
        end = pos+size
        if block in (b"NiTriShapeData", b"NiTriStripsData"):
            if group_id or version >= 0x14030009:
                get()
            vertices = get("H")
            get("H")
            if get("B"):
                pos += 12*vertices
            flags = get("H")
            if get("B"):
                pos += (36 if flags & 4096 else 12)*vertices
            pos += 16
            if get("B"):
                pos += 16*vertices
            pos += 8*vertices*(flags & 63)+6
            triangles = get("H")
            if block == b"NiTriStripsData":
                lengths = [get("H") for _ in range(get("H"))]
                if lengths and get("B") and pos+2*sum(lengths) <= end:
                    yield True, vertices, sum(lengths)-2, textured
            elif get() == 3*triangles and get("B") and pos+6*triangles <= end:
                yield False, vertices, triangles, textured
        pos = end


def index(root):
    candidates = defaultdict(list)
    skipped = 0
    for path, lots in registry(root).items():
        try:
            for strip, vertices, primitives, _ in set(geometry(root/path)):
                key = (5 if strip else 4, vertices, primitives)
                candidates[key].append(f"{path.as_posix()} [{','.join(lots)}]")
        except (OSError, ValueError, IndexError, struct.error):
            skipped += 1
    print(f"{len(candidates)} shape sizes, {skipped} missing or unsupported models")
    return candidates


def report(trace, candidates):
    alpha = Counter()
    geometry = defaultdict(list)
    with trace.open(newline="") as src:
        for r in csv.DictReader(src):
            alpha[r["scene"], r["alphaTest"], r["blend"], r["write"], r["kind"]] += 1
            if r["kind"] == "I" and r["type"] in ("4", "5"):
                key = tuple(r[k] for k in ("vb","ib","offset","stride","base","min","start","type","vertices","primitives"))
                geometry[key].append(r)
    print("draw counts by scene, alpha test, blend, depth write, draw kind", alpha)
    out = trace.with_suffix(".candidates.csv")
    with out.open("w", newline="") as dst:
        writer = csv.writer(dst)
        writer.writerow(["firstFrame","lastFrame","draws","origins","category","vb","ib","offset","stride",
                         "base","min","start","type","vertices","primitives","models","candidate assets and LOTs"])
        for key, group in geometry.items():
            hits = candidates.get(tuple(map(int, key[-3:])), [])
            origins = {(r["x"],r["y"],r["z"]) for r in group if r["x"]}
            writer.writerow([group[0]["frame"],group[-1]["frame"],len(group),len(origins),
                             group[0]["category"],*key,len(hits)," | ".join(hits)])
    print(out)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("res", type=Path)
    parser.add_argument("traces", type=Path, nargs="+")
    args = parser.parse_args()
    candidates = index(args.res)
    for trace in args.traces:
        report(trace, candidates)
