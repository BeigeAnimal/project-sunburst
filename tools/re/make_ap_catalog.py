"""Build crackdown2/ap/catalog.json from an --ap_probe_dump registry export.

The catalog is the single source of IDs for the in-game bridge (embedded at build time) and the apworld
(archipelago/crackdown2/data/catalog.json is a copy). Location ID = LOCATION_BASE + registry ordinal; the runtime
re-checks each ordinal's type and position against the loaded world before trusting it.
Races come from the probe's <dump>.races.json (race manager [0x83801614], 30 races in save order); a race's
location ID = LOCATION_BASE + 1000 + its ordinal.
Usage: make_ap_catalog.py <probe.json> [--climb crackdown2/ap/climb.csv] crackdown2/ap/catalog.json
       [archipelago/crackdown2/data/catalog.json]
"""
import csv
import hashlib
import json
import os
import sys
from pathlib import Path

VERSION = "crackdown2-ap-5"
LOCATION_BASE = 75_400_000  # Crackdown 1 uses 734xxxxx; distinct so both games can share a multiworld
ITEM_BASE = 75_410_000
SKILLS = ("Agility", "Driving", "Explosives", "Strength", "Firearms")  # native cSkillSet order
# TU 0.0.5.1 (tu/default.xexp) applied to the disc XEX; the only supported image.
XEXP_SHA256 = "a5e49fc1ff7f6f65e6f95a7b5c4b9392bb9e38674d1237ac0e2f0149d05929d7"
KINDS = {0: "agility", 1: "agility", 2: "agility", 3: "agility", 4: "hidden", 9: "audio_log", 10: "online"}
NAMES = {"agility": "Agility Orb", "hidden": "Hidden Orb", "audio_log": "Audio Log", "online": "Online Orb"}
# Logic v1 (docs/plan-archipelago.md "Logic"): native Agility level a pickup needs. The game's own agility orb tier
# (type 0-3, which rises with height: medians 48/56/73/117 m) plus absolute height for the tallest spots.
# Logic v2 adds the measured climb (crackdown2/ap/climb.csv from tools/re/ap_logic_from_sweep.py: the surface the
# teleport sweep landed on, minus the lowest sweep landing within 75 m), banded by CLIMB_BANDS. The level is the
# higher of the two. Playtest corrections go in AGILITY_OVERRIDES (registry ordinal -> level).
AGILITY_OVERRIDES = {}
CLIMB_BANDS = ((15, 1), (30, 2), (50, 3), (80, 4))  # climb below N metres -> level; anything higher -> 5


def agility_needed(p, climb):
    level = p["type"] + 1 if p["type"] <= 3 else 1
    y = p["pos"][1]
    if y >= 300:
        level = max(level, 5)
    elif y >= 150:
        level = max(level, 4)
    if p["n"] in climb:
        level = max(level, next((lv for limit, lv in CLIMB_BANDS if climb[p["n"]] < limit), 5))
    return AGILITY_OVERRIDES.get(p["n"], level)


# Race logic v1 (to tune in playtests): a road race needs Driving 2 (one Progressive Driving), a rooftop race
# Agility 3 (the races run across rooftops).
RACE_NEEDS = {"road": {"driving": 2, "agility": 1}, "rooftop": {"driving": 1, "agility": 3}}


def _require(cond, msg):
    if not cond:
        raise SystemExit(msg)


def races_from(path):
    with open(path, encoding="utf-8") as f:
        races = json.load(f)
    _require([r["n"] for r in races] == list(range(30)) and sorted(r["kind"] for r in races) == ["road"] * 15 + ["rooftop"] * 15,
             f"{path}: unexpected race list")
    counters, out = {}, []
    for r in races:
        counters[r["kind"]] = counters.get(r["kind"], 0) + 1
        out.append({"id": LOCATION_BASE + 1000 + r["n"], "ordinal": r["n"], "kind": r["kind"], "guid": r["guid"],
                    "name": f"{'Road' if r['kind'] == 'road' else 'Rooftop'} Race {counters[r['kind']]:02d}",
                    "position": [round(v, 3) for v in r["pos"]], **RACE_NEEDS[r["kind"]]})
    return out


# Campaign objectives (campaign manager [0x838009CC], vector at +12; <dump>.campaign.json from the probe, same
# order and classes on the 150GS and 370GS saves): classified by the entry's own vtable (the vector holds an
# interface pointer). Location ID = LOCATION_BASE + 2000 + vector index. Logic v1: one Progressive Firearms or
# Explosives (combat). No positions yet (object+0x70 is not one for these classes).
OBJECTIVE_KINDS = {"820073D8": ("tactical", "Tactical Location", 27), "820078E0": ("absorption", "Absorption Unit", 27),
                   "82007210": ("breach", "Freak Breach", 25)}


def objectives_from(path):
    with open(path, encoding="utf-8") as f:
        entries = json.load(f)
    counters, out = {}, []
    for e in entries:
        if e["iface_vt"] not in OBJECTIVE_KINDS:
            continue
        kind, label, _ = OBJECTIVE_KINDS[e["iface_vt"]]
        counters[kind] = counters.get(kind, 0) + 1
        item = {"id": LOCATION_BASE + 2000 + e["n"], "index": e["n"], "kind": kind, "iface_vt": e["iface_vt"],
                "name": f"{label} {counters[kind]:02d}", "combat": 1}
        out.append(item)
    _require(counters == {k: n for k, _, n in OBJECTIVE_KINDS.values()}, f"{path}: unexpected objective counts {counters}")
    return out


EXPECTED = {"agility": 500, "hidden": 300, "audio_log": 52, "online": 80}


def main(src, dsts, climb_path=None):
    _require(bool(dsts), __doc__)
    climb = {}
    if climb_path:
        with open(climb_path, encoding="utf-8", newline="") as cf:
            climb = {int(r["ordinal"]): float(r["climb"]) for r in csv.DictReader(cf)}
    with open(src, "rb") as sf:
        raw = sf.read()
    pickups = json.loads(raw)
    _require([p["n"] for p in pickups] == list(range(len(pickups))) and all(p["reg"] == p["n"] for p in pickups),
             f"{src}: unexpected pickup ordinals")
    counters, entries = {}, []
    for p in pickups:
        _require(p["type"] in KINDS, f"{src}: unknown pickup type {p['type']}")
        kind = KINDS[p["type"]]
        counters[kind] = counters.get(kind, 0) + 1
        entries.append({"id": LOCATION_BASE + p["n"], "ordinal": p["n"], "kind": kind, "type": p["type"],
                        "district": p["district"], "agility": agility_needed(p, climb), "name": f"{NAMES[kind]} {counters[kind]:03d}",
                        "position": [round(v, 3) for v in p["pos"]]})
    _require(counters == EXPECTED, f"{src}: unexpected pickup counts {counters}")
    items = {f"Progressive {name}": ITEM_BASE + i for i, name in enumerate(SKILLS)}
    items["Agency Commendation"] = ITEM_BASE + 1000
    catalog = {
        "version": VERSION, "game": "Crackdown 2", "supported_xexp_sha256": XEXP_SHA256,
        "source": {"file": "ap_probe_dump (crackdown2_003)", "sha256": hashlib.sha256(raw).hexdigest()},
        "location_base": LOCATION_BASE, "item_base": ITEM_BASE, "items": items,
        "skills": [{"index": i, "name": name, "item": ITEM_BASE + i, "starting": 1, "maximum": 5}
                   for i, name in enumerate(SKILLS)],
        "filler_item": ITEM_BASE + 1000,
        "pickups": entries,
        "races": races_from(src + ".races.json"),
        "objectives": objectives_from(src + ".campaign.json"),
    }
    for dst in dsts:
        out = Path(dst)
        out.parent.mkdir(parents=True, exist_ok=True)
        tmp = out.with_suffix(out.suffix + ".tmp")
        try:
            with tmp.open("w", encoding="ascii", newline="\n") as f:
                json.dump(catalog, f, indent=1)
                f.write("\n")
            os.replace(tmp, out)
        except BaseException:
            tmp.unlink(missing_ok=True)
            raise


if __name__ == "__main__":
    if len(sys.argv) < 3:
        raise SystemExit(__doc__)
    args = sys.argv[2:]
    climb_file = None
    if args[:1] == ["--climb"]:
        if len(args) < 3:
            raise SystemExit(__doc__)
        climb_file, args = args[1], args[2:]
    main(sys.argv[1], args, climb_file)
