#!/usr/bin/env python3
"""Data for the desktop app's Analyse panel, from the website's data folder (website ana_block.js / ana2_block.js).

Usage: python3 build_ana.py WEB_DATA OUT_DIR
Writes into OUT_DIR (the app's packs folder):
  ana.json       service areas (zones) with their substation keys, places of interest counted by Within (category and
                 kind only; names kept for clinics and hospitals, which the If this fails card lists), water, sewage and
                 pump works
  ana-near.json  plots and farms near lines of 220 kV and up (the website's near.json rows)
The facility graph itself (trace.json) comes from scripts/tracegraph.py in the project files.
POPIA: no phone numbers, owners or other personal fields are copied; POI extra tags are dropped.
"""
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from build_cards import load  # noqa: E402


def rnd(c):
    return [round(c[0], 4), round(c[1], 4)]


def main():
    web, out = sys.argv[1], sys.argv[2]
    zones = []
    for f in load(web, "zones.json")["features"]:
        p, g = f["properties"], f["geometry"]
        polys = g["coordinates"] if g["type"] == "MultiPolygon" else [g["coordinates"]]
        rings = [[rnd(c) for c in ring] for poly in polys for ring in poly[:1]]  # outer rings only
        xs = [c[0] for r in rings for c in r]
        ys = [c[1] for r in rings for c in r]
        key = (p.get("t") or "way")[0] + str(p.get("id"))
        u = p.get("u") or {}
        ukey = (u.get("t") or "way")[0] + str(u["id"]) if u.get("id") is not None else None
        zones.append([key, ukey, [min(xs), min(ys), max(xs), max(ys)], rings])
    poi = load(web, "x/poi.json")
    C, S = poi["C"], poi["S"]
    hi = C.index("health")
    health = {k for k, s in enumerate(S) if any(w in s for w in ("hospital", "clinic", "health_centre", "community_day"))}
    pts = []
    for r in poi["p"]:
        name = r[4] if r[2] == hi and r[3] in health else None
        pts.append([r[0], r[1], r[2], r[3]] + ([name] if name else []))
    works = [rnd(o["c"]) for o in load(web, "water.json")["infra"]
             if any(t in (o.get("t") or "") for t in ("water_works", "wastewater_plant", "pumping_station"))]
    ana = {"zones": zones, "poi": {"C": C, "S": S, "p": pts}, "works": works}
    t = json.dumps(ana, separators=(",", ":"), ensure_ascii=False)
    open(os.path.join(out, "ana.json"), "w", encoding="utf-8").write(t)
    near = load(web, "x/near.json")
    n = json.dumps({"cols": near["cols"], "rows": near["rows"]}, separators=(",", ":"), ensure_ascii=False)
    open(os.path.join(out, "ana-near.json"), "w", encoding="utf-8").write(n)
    print(f"ana.json {len(t) / 1e6:.1f} MB: {len(zones)} zones, {len(pts)} places, {len(works)} works; ana-near.json {len(n) / 1e6:.1f} MB: {len(near['rows'])} rows")


if __name__ == "__main__":
    main()
