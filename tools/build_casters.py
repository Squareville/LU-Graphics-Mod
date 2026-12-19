"""Generate rigid caster candidates from the installed client, offline."""
from collections import defaultdict, Counter
from pathlib import Path
import struct
import sys
from inspect_draws import database, registry, geometry


# LU Mailbox, world binoculars and the two story plaque variants.
MISC = {3964, 5026, 6700, 6842, 6958, 7607, 7608, 11221, 12306, 8139, 13054}


def objects(root):
    rows = database(root)
    components = defaultdict(dict)
    for row in rows("ComponentsRegistry"):
        components[row["id"]][row["component_type"]] = row["component_id"]
    equipped = {r["id"] for r in rows("ItemComponent") if r["equipLocation"] and r["equipLocation"] != "0"}
    smash = {r["id"] for r in rows("DestructibleComponent") if r["isSmashable"]}
    assets = {r["id"]: r["render_asset"] for r in rows("RenderComponent")}
    for obj in rows("Objects"):
        lot, kind = obj["id"], obj["type"]
        c = components[lot]
        if 67 in c or lot in MISC:
            category = "Misc"
        elif kind in ("Vehicle", "Vehicles", "vehicles", "Mount") or any(i in c for i in (28, 108)):
            category = "Vehicles"
        elif kind == "NPC" and 23 in c and 40 in c:
            # Collectible spawners can use the NPC type.
            category = "Other"
        elif kind in ("NPC", "UserGeneratedNPCs", "Enemy", "Enemies", "Pet") or 26 in c:
            category = "Characters"
        elif kind == "Smashables" or c.get(7) in smash:
            category = "Smashables"
        elif c.get(11) in equipped:
            category = "Characters"
        else:
            category = "Other"
        yield lot, category, obj["name"] or "-", assets.get(c.get(2)) or "-"



def role(entries):
    labels = [entry.split(":", 1)[1].split("+") for entry in entries]
    # Classify the shared asset before considering its scenery aliases.
    # Different assets with the same counts still have to agree in generate().
    if any("launcher" in parts for parts in labels):
        return "launcher"
    if any("rocket" in parts for parts in labels):
        return "gear"
    if ["Environmental"] in labels:
        return "other"
    if any(parts[0] == "Smashables" or "smash" in parts for parts in labels):
        return "smash"
    if all("equip" in parts for parts in labels):
        return "gear"
    return "other"


def generate(root):
    categories = {lot: cat for lot, cat, *_ in objects(root)}
    owners = defaultdict(set)
    for path, entries in registry(root).items():
        kinds = {categories[int(e.split(":")[0])] for e in entries}
        kind = ("misc" if "Misc" in kinds else "vehicle" if "Vehicles" in kinds
                else "body" if kinds == {"Characters"} and role(entries) != "gear"
                else role(entries))
        if kind == "other" and all(e.endswith(":LEGO brick") or "+equip" in e for e in entries):
            kind = "brick"
        try:
            shapes = list(geometry(root / path))
        except (OSError, ValueError, IndexError, struct.error):
            continue
        for strip, vertices, primitives, textured in shapes:
            if vertices and 0 < primitives <= 65535:
                owners[strip, vertices, primitives].add((kind, textured))
    # Hair is selected by style ID outside RenderComponent. Wonderland also
    # ships numbered variants. The older _real strips include a group ID.
    hair = set()
    for path in (root / "mesh/character_create").glob("*.nif"):
        stem = path.stem.lower()
        if not (stem.startswith("cc_hair_") or stem.split("_")[0].isdigit()):
            continue
        try:
            shapes = list(geometry(path, group_id=True))
        except (OSError, ValueError, IndexError, struct.error):
            continue
        for strip, vertices, primitives, _ in shapes:
            if vertices and 0 < primitives <= 65535:
                hair.add((strip, vertices, primitives))
    for key in sorted(owners.keys() | hair):
        matches = owners[key]
        roles = {kind for kind, _ in matches}
        if key in hair and roles <= {"brick", "gear", "body"}:
            # Loose brick versions share counts. Require the observed hair
            # material for those keys. Preserve existing equipment matches.
            yield key, "hair" if "brick" in roles else "gear" if roles == {"gear"} else "body"
            continue
        matches = {("other" if k == "brick" else k, t) for k, t in matches}
        roles = {kind for kind, _ in matches}
        if len(roles) == 1 and "other" not in roles:
            yield key, roles.pop()
        elif matches == {("other", False), ("smash", True)}:
            yield key, "texturedSmash"


def write_catalog(root):
    # Local metadata for live ownership and the inspector. Never embed client names in the DLL.
    out = Path("build/objects.tsv")
    out.parent.mkdir(exist_ok=True)
    with out.open("w", encoding="utf-8") as f:
        for row in sorted(objects(root)):
            print(*(" ".join(str(field).split()) for field in row), sep="\t", file=f)


if __name__ == "__main__":
    root = Path(sys.argv[1])
    write_catalog(root)
    keys = list(generate(root))
    print(Counter(role for _, role in keys))
    Path("src/generated/caster_signatures.inc").write_text(
        "// Generated by tools/build_casters.py. Strip bit, vertex count, primitive count.\n"
        + "".join(f"    {{0x{int(strip)}{v:04x}{t:04x}ull, Rigid::{kind}}}, // {v}, {t}\n"
                  for (strip, v, t), kind in keys))
