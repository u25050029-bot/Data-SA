#!/usr/bin/env python3
"""Bundle the website's cards for the desktop app: cards.json (served at /v1/data/cards).

    python3 build_cards.py WEB_DATA EXTRACTED.json UI28_BLOCK.js OUT.json

WEB_DATA is the website's data/ folder (wards.json, x/wsoc.json, x/wpop.json, x/wardval.json).
EXTRACTED.json comes from extract.js (every municipality and ward card as blocks).
UI28_BLOCK.js is the website's field definitions (grid-of-sa/scripts/ui28_block.js).

Adds `wx`, the ward numbers the app ranks, colours and compares wards by (the website's ward Rank,
Find per ward and Compare wards), and `defs`, the field definitions behind each number's tip.
No owner names or ID numbers are in any of these files.
"""
import base64, gzip, json, os, re, subprocess, sys


def load(d, rel):
    j = json.load(open(os.path.join(d, rel), encoding="utf-8"))
    return json.loads(gzip.decompress(base64.b64decode(j))) if isinstance(j, str) else j


SHORT_END = re.compile(r" (Local|Metropolitan) Municipality$")
# ward columns, in order (the app reads them by these names)
WX_COLS = ["no", "mc", "lon", "lat", "pop", "dens", "med", "nval", "un", "inc", "mat", "net", "inf", "wat", "elec", "car", "flush", "own", "mg", "to", "win", "muni", "prov"]


def defs(js_path):
    src = open(js_path, encoding="utf-8").read()
    a = src.index("const DEF=[")
    b = src.index("];", a)
    c11 = re.search(r"const C11='([^']*)'", src).group(1)
    code = "const C11=" + json.dumps(c11) + ";" + src[a:b + 2] + "console.log(JSON.stringify(DEF.map(d=>[d[1],d[2]])));"
    return json.loads(subprocess.check_output(["node", "-e", code]))


def main():
    web, ext, ui28, out = sys.argv[1:5]
    cards = json.load(open(ext, encoding="utf-8"))
    wards = load(web, "wards.json")
    soc = load(web, "x/wsoc.json")
    ci = {k: i for i, k in enumerate(soc["cols"])}
    pop = load(web, "x/wpop.json")
    val = load(web, "x/wardval.json")
    wx = {}
    for f in wards["features"]:
        p = f["properties"]
        wid = str(p["id"])
        s = soc["w"].get(wid)
        sv = (lambda k: s[ci[k]] if s and s[ci[k]] is not None else None)
        pp = pop.get(wid) if isinstance(pop, dict) else None
        v = val["w"].get(wid)
        r0 = p.get("r") and p["r"][0]
        mg = round(100 * (p["wv"] - (r0[1] if r0 else 0)) / p["t"], 2) if p.get("w") and p.get("t") else None
        to = round(100 * p["t"] / p["reg"], 2) if p.get("reg") and p.get("t") else None
        lon, lat = (p.get("lp") or [None, None])[:2]
        wx[wid] = [p.get("no"), p.get("mc"), lon, lat, pp[0] if pp else None, pp[2] if pp else None,
                   v[2] if v and v[0] >= 5 else None, v[0] if v else None,
                   sv("unemployment_rate_pct"), sv("hh_income_median_2011"), sv("adults20_matric_or_higher_pct"),
                   sv("hh_internet_home_pct"), sv("hh_informal_dwelling_pct"), sv("hh_water_scheme_pct"),
                   sv("hh_electric_lighting_pct"), sv("hh_car_pct"), sv("hh_flush_toilet_pct"), sv("hh_owned_pct"), mg, to, p.get("w"), SHORT_END.sub("", p.get("m") or ""), p.get("pr")]
    cards["wx"] = {"cols": WX_COLS, "w": wx}
    # suburbs for Rank: name, municipality, centre, people, people per km², median value (20+ valued plots)
    sx = []
    for f in load(web, "x/suburbs.json")["features"]:
        p = f["properties"]
        g = f["geometry"]
        rings = g["coordinates"] if g["type"] == "Polygon" else [r for poly in g["coordinates"] for r in poly]
        xs = [c[0] for r in rings for c in r]
        ys = [c[1] for r in rings for c in r]
        v = p.get("v")
        sx.append([p.get("n"), p.get("m"), round((min(xs) + max(xs)) / 2, 5), round((min(ys) + max(ys)) / 2, 5), p.get("p"), p.get("d"),
                   v[1] if v and v[0] >= 20 else None, round(min(xs), 5), round(min(ys), 5), round(max(xs), 5), round(max(ys), 5)])
    cards["sx"] = sx
    cards["defs"] = defs(ui28)
    # party colours and short names, as the website's meta.json
    cards["parties"] = [[x[0], x[1], x[3] if len(x) > 3 else x[0]] for x in load(web, "meta.json")["parties"]]
    # strip "ﾊ": a broken encoding of "Ê" in some source names (PRIMÊRE, SEKONDÊR)
    # the card blocks go in their own files so the app loads only what it opens: cards-m (municipalities)
    # and cards-w1 .. cards-w9 (wards by their first digit, the province); cards.json keeps the tables
    dump = lambda o: json.dumps(o, ensure_ascii=False, separators=(",", ":")).replace("ﾊ", "Ê")
    base = os.path.dirname(os.path.abspath(out))
    munis, wards = cards.pop("munis"), cards.pop("wards")
    sizes = []
    for name, part in [("cards-m", munis)] + [(f"cards-w{d}", {k: v for k, v in wards.items() if k[:1] == d}) for d in "123456789"]:
        t = dump(part)
        open(os.path.join(base, name + ".json"), "w", encoding="utf-8").write(t)
        sizes.append(f"{name} {len(t) / 1e6:.1f} MB")
    text = dump(cards)
    open(out, "w", encoding="utf-8").write(text)
    print(f"{out}: {len(munis)} municipalities, {len(wards)} wards, {len(wx)} ward rows, {len(cards['sx'])} suburbs, {len(cards['defs'])} definitions, {len(text) / 1e6:.1f} MB; " + ", ".join(sizes))


if __name__ == "__main__":
    main()
