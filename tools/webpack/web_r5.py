"""Round 5 website layers (r5_block.js, website Version 100, 29 Nov 2026) for the desktop app: group "r5" of build_web_packs.py.

Reads the website's data/x/r5mun.json and r5set.json (grid-of-sa/round5/map/) and base.json (municipality shapes).
Layers: x_eskdebt (overdue to Eskom), x_debtors (owed by customers per household), x_census (population change
2011-2022) as municipality fills, x_towns (CSIR settlements with population 1996-2021) and x_gh2 (green hydrogen
export suitability, 2.5 km runs). Also gives muni_blocks(), the rows the website adds to each municipality card.
Public Treasury data and CSIR data shown with attribution; nothing personal.
"""
import math

from web_more import C, clean, n0
from web_more import rows as _rows


def rows(*pairs):
    return _rows(*[(k, v) for k, v in pairs if v is not False and v is not None and v != []])


SRC = {"tre": "National Treasury Municipal Money (aged creditors, aged debtors and grants, monthly Section 71 returns), public data.",
       "cs": "Stats SA Census 2011 and 2022, compiled per municipality by CSIR (shown with attribution).",
       "set": "CSIR settlement typology with population 1996-2021 and GVA 2021 (shown with attribution; ask CSIR before reuse).",
       "gh2": "CSIR Green Hydrogen Export Atlas (shown with attribution). Gridded to 2.5 km for the map."}
RAMP = [(255, 245, 210), (253, 205, 120), (245, 145, 60), (220, 70, 45), (140, 20, 45)]
GHC = [None, None, (230, 220, 200), (200, 225, 150), (100, 190, 110), (20, 130, 90)]
GHL = ["", "Unsuitable or restricted", "Less suitable", "Acceptable", "Suitable", "Most suitable"]
MON = ["Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"]


def ramp(t):
    t = max(0.0, min(1.0, t or 0))
    i = min(3, math.floor(t * 4))
    f = t * 4 - i
    a, b = RAMP[i], RAMP[i + 1]
    return tuple(round(a[j] + (b[j] - a[j]) * f) for j in range(3))


def div(g):
    return (170, 170, 170) if g is None else (70, 120, 200) if g < 0 else ramp(min(1, g / 0.8))


def rm(v):
    """rand millions as the website's r5_Rm"""
    if v is None:
        return None
    if not v:
        return "R 0"
    a = abs(v)
    return "R " + (f"{v / 1000:.2f} bn" if a >= 1000 else f"{round(v)} m" if a >= 10 else f"{v:.1f} m")


def pcs(a, b):
    return f"{round(100 * a / b)}%" if a is not None and b else None


def ym(s):
    return f"{MON[int(s[5:]) - 1]} {s[:4]}" if s else ""


def last(o):
    if not o:
        return None
    k = sorted(o)[-1]
    return [k, *o[k]]


def debt_hh(m):
    t = (m.get("db") or {}).get("tot")
    hh = ((m.get("cs") or {}).get("hh") or [None, None])[1]
    return t * 1e6 / hh if t is not None and hh else None


def esk_over(m):
    e = last((m.get("cr") or {}).get("e"))
    return e[2] if e else None


def pop_change(m):
    p = (m.get("cs") or {}).get("pop")
    return p[1] / p[0] - 1 if p and p[0] else None


def spark(vals, a, b):
    vs = [x for x in vals if x is not None]
    if len(vs) < 2:
        return None
    lo, hi = min(vs), max(vs)
    pts, first = [], True
    for i, x in enumerate(vals):
        if x is None:
            first = True
            continue
        pts.append([1 if first else 0, round(0.02 + 0.96 * i / max(1, len(vals) - 1), 4), round(0.85 - 0.7 * ((x - lo) / (hi - lo) if hi > lo else 0.5), 4)])
        first = False
    return {"pts": pts, "a": a, "b": b}


def muni_sections(m):
    """The website's r5Muni: [(heading, [(label, value or {"spark": ...}), ...]), ...]."""
    out = []
    cr = m.get("cr") or {}
    e, w, t = last(cr.get("e")), last(cr.get("w")), last(cr.get("t"))
    if e or w or t:
        es = sorted(cr["e"]) if cr.get("e") else []
        rs = [("Eskom (bulk electricity)", e and rm(e[1]) + (f" · {pcs(e[2], e[1])} over 90 days" if e[1] > 0 else "")),
              ("Water board (bulk water)", w and rm(w[1]) + (f" · {pcs(w[2], w[1])} over 90 days" if w[1] > 0 else "")),
              ("All creditors", t and rm(t[1]))]
        if len(es) > 3 and e and e[1] > 0:
            rs.append(("Eskom trend", {"spark": spark([cr["e"][k][0] for k in es], ym(es[0]), ym(es[-1]))}))
        out.append((f"What the council owes suppliers ({ym((e or t)[0])})", rs))
    db = m.get("db")
    if db:
        sv, cg, ph = db.get("sv") or {}, db.get("cg") or {}, debt_hh(m)
        SN = {"elec": "electricity", "water": "water", "rates": "property rates", "sewer": "sewerage", "refuse": "refuse", "rent": "rentals", "interest": "interest", "other": "other"}
        top = ", ".join(f"{SN.get(k, k)} {rm(v)}" for k, v in sorted(((k, v) for k, v in sv.items() if v > 0), key=lambda x: -x[1])[:4])
        CN = {"households": "homes", "business": "business", "state": "government"}
        out.append((f"What customers owe the council ({ym(db.get('ym'))})", [
            ("Total owed", db.get("tot") is not None and rm(db["tot"]) + (f" · {pcs(db['o90'], db['tot'])} over 90 days" if db.get("o90") is not None else "")),
            ("Per household", ph and "R " + n0(round(ph / 100) * 100)),
            ("By customer", ", ".join(f"{CN[k]} {rm(cg[k])}" for k in ("households", "business", "state") if cg.get(k)) or None),
            ("Largest services", top or None),
            ("Written off as bad debt", db.get("bad") and rm(db["bad"]))]))
    gr = m.get("gr")
    if gr:
        ys = sorted(gr)
        y = ys[-1]
        g = gr[y]
        NM = {"es": "equitable share", "mig": "infrastructure (MIG)", "inep": "electrification (INEP)", "eedsm": "energy efficiency", "smart": "smart meters",
              "water": "water and bulk", "urban": "urban settlement", "transport": "transport and roads", "disaster": "disaster", "other": "other"}
        rs = [("Total", rm(sum(g.values()))),
              ("Biggest", ", ".join(f"{NM.get(k, k)} {rm(v)}" for k, v in sorted(g.items(), key=lambda x: -x[1])[:4]))]
        if any(gr[k].get("inep") for k in ys):
            rs.append(("Electrification (INEP)", "; ".join(f"{int(k) - 1}/{k[2:]}: " + (rm(gr[k]["inep"]) if gr[k].get("inep") else "none") for k in ys)))
        out.append((f"National grants, {int(y) - 1}/{y[2:]}", rs))
    s = m.get("cs")
    if s:
        def ch(k, lab):
            v = s.get(k)
            return (lab, n0(v[1]) + (f" (2011: {n0(v[0])})" if v[0] else "")) if v and v[1] is not None else None

        def share(k, lab):
            v, hh = s.get(k), s.get("hh")
            if not (v and hh and hh[1]):
                return None
            return (lab, pcs(v[1], hh[1]) + (f" (2011: {pcs(v[0], hh[0])})" if hh[0] and v[0] is not None else ""))
        rs = [ch("pop", "People"), ch("hh", "Households"),
              ("Household size", s.get("hhs") and f"{s['hhs'][1]} (2011: {s['hhs'][0]})"),
              share("informal", "Informal dwellings"), share("pipedw", "Water from a scheme"), share("flush", "Flush toilet"),
              share("notoilet", "No toilet"), share("cookel", "Cook with electricity"), share("cookgas", "Cook with gas"), ch("age60", "Aged 60+")]
        out.append(("Census 2022 (vs 2011)", [r for r in rs if r]))
    return [(h, [(k, v) for k, v in rs if v]) for h, rs in out]


def src_text(m):
    return SRC["tre"] + (" " + SRC["cs"] if m.get("cs") else "")


def muni_blocks(m):
    """muni_sections as the app's card blocks (kick + dl + src)."""
    bl = []
    for h, rs in muni_sections(m):
        bl.append({"t": "kick", "text": h})
        bl.append({"t": "dl", "rows": [dict(k=k, **v) if isinstance(v, dict) else {"k": k, "v": v} for k, v in rs]})
    if bl:
        bl.append({"t": "src", "text": src_text(m)})
    return bl


def r5(load, d):
    mun = load(d, "x/r5mun.json")
    base = load(d, "base.json")
    if mun and base:
        for f in base.get("munis", {}).get("features", []):
            p, g = f.get("properties") or {}, f.get("geometry")
            m = mun.get(p.get("c"))
            if not m or not g:
                continue
            rs = [(k, v) for _, sec in muni_sections(m) for k, v in sec if not isinstance(v, dict)]
            name, code = p.get("n"), p.get("c")
            v = esk_over(m)
            c, a = ((120, 170, 120), 120) if v is not None and v <= 0.5 else (ramp(math.log10(v) / 4), 185) if v is not None else ((0, 0, 0), 0)
            yield "x_eskdebt", clean({"name": name, "detail": f"Municipality · {code} · " + ("no return" if v is None else f"{rm(v)} overdue to Eskom"),
                                      "rgb": C(c), "a": a, "lrgb": C((255, 255, 255)), "la": 120, "w": 0.6, "rows": rows(*rs), "src": src_text(m)}), g
            v = debt_hh(m)
            c = ramp(math.log10(max(v, 1000) / 1000) / math.log10(150)) if v is not None else (0, 0, 0)
            yield "x_debtors", clean({"name": name, "detail": f"Municipality · {code} · " + ("no data" if v is None else f"R {n0(round(v / 100) * 100)} owed per household"),
                                      "rgb": C(c), "a": 180 if v is not None else 0, "lrgb": C((255, 255, 255)), "la": 120, "w": 0.6, "rows": rows(*rs), "src": src_text(m)}), g
            v = pop_change(m)
            yield "x_census", clean({"name": name, "detail": f"Municipality · {code} · " + ("no data" if v is None else f"{'+' if v >= 0 else ''}{round(v * 100)}% people since 2011"),
                                     "rgb": C(div(v)), "a": 180 if v is not None else 0, "lrgb": C((255, 255, 255)), "la": 120, "w": 0.6, "rows": rows(*rs), "src": src_text(m)}), g
    st = load(d, "x/r5set.json")
    if st:
        for f in st["set"]["features"]:
            p, g = f["properties"], f["geometry"]
            pp = p.get("p") or [0, 0, 0, 0]
            if pp[3] < 20:
                continue
            gr = pp[3] / pp[2] - 1 if pp[2] > 50 else None
            c = (150, 90, 200) if gr is None else div(gr)
            yrs = ["1996", "2001", "2011", "2021"]
            yield "x_towns", clean({"name": p.get("n") or "Unnamed settlement", "label": p.get("n") or None,
                                    "detail": f"Settlement · {n0(pp[3])} people · " + ("new since 2011" if gr is None else f"{'+' if gr >= 0 else ''}{round(gr * 100)}% since 2011"),
                                    "rgb": C(c), "a": 175, "lrgb": C((255, 255, 255)), "la": 110, "w": 0.5,
                                    "rows": rows(*[(y, n0(pp[i]) if pp[i] else None) for i, y in enumerate(yrs)],
                                                 ("Households 2021", p.get("h") and n0(p["h"])), ("Economic output (GVA) 2021", p.get("g") and rm(p["g"])),
                                                 ("GVA per person", p.get("g") and pp[3] and "R " + n0(round(p["g"] * 1e6 / pp[3]))), ("Area", p.get("a") and f"{p['a']} km²"),
                                                 ("Note", "Population is modelled from census and building data onto settlement outlines, so small places are approximate.")),
                                    "src": SRC["set"]}), g
        gh = st["gh2"]
        s = gh["s"]
        for r in gh["runs"]:
            k = r[3]
            if not GHC[k]:
                continue
            xa, xb = round(gh["x0"] + r[1] * s, 4), round(gh["x0"] + (r[2] + 1) * s, 4)
            ya, yb = round(gh["y1"] - r[0] * s, 4), round(gh["y1"] - (r[0] + 1) * s, 4)
            yield "x_gh2", {"name": GHL[k], "detail": "Green hydrogen export suitability", "rgb": C(GHC[k]), "a": 150, "la": 0,
                            "rows": rows(("Note", "CSIR scored land for making hydrogen to export: renewable resource, water, terrain, protected areas, and distance to ports, pipelines and the grid. Ammonia export hubs are planned at Boegoebaai, Saldanha and Coega.")),
                            "src": SRC["gh2"]}, {"type": "Polygon", "coordinates": [[[xa, ya], [xb, ya], [xb, yb], [xa, yb], [xa, ya]]]}
