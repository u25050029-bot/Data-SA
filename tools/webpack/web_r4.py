"""Round 4 website layers (r4_block.js, 29 Nov 2026) for the desktop app: group "r4" of build_web_packs.py.

Reads the website's data/x/r4a, r4geo, r4hex, r4eco, r4mun, r4ovp .json (grid-of-sa/round4/map/) and base.json
(municipality shapes). Every feature carries the website's colour, size and card rows (see web_more.py for the
property names). The Tshwane risk cells carry one colour per mode (rgb_<mode>) and `grp`, the modes they show in.

Also gives muni_blocks(), the finance and deprivation rows the website adds to each municipality card.
No private names: courts, gold lease companies, applications without applicant or address (POPIA).
"""
import math

from web_more import C, clean, n0, pt
from web_more import rows as _rows


def rows(*pairs):
    return _rows(*[(k, v) for k, v in pairs if v is not False and v != []])

SRC = {"scr": "DFFE National Web-based Environmental Screening Tool (government data, shown with attribution).",
       "cgs": "Council for Geoscience (CGS copyright; shown for reference, ask CGS before reuse).",
       "cct": "City of Cape Town open data (attribution).",
       "csir": "CSIR (shown with attribution; ask CSIR before reuse).",
       "gb": "CSIR Green Book 2.0 risk profiles (shown with attribution).",
       "tre": "National Treasury, Municipal Money (municipalmoney.gov.za), public data.",
       "ov": "Overture Maps Foundation places, release 2026-11-18 (CDLA-Permissive-2.0; sources include Meta and Microsoft)."}

NGK = {"ska": ("SKA radio telescope receptor", (150, 90, 240)), "radar": ("Weather radar", (40, 160, 230)),
       "bcast": ("Sentech high-power broadcast mast", (230, 90, 40)), "tel": ("Other telecom facility", (170, 150, 140)),
       "aero1": ("Major airport", (60, 70, 90)), "aero2": ("Airfield", (110, 120, 140))}
HEG = {"I": ("Grade I (national)", (200, 40, 60)), "II": ("Grade II (provincial)", (235, 120, 40)),
       "IIIa": ("Grade IIIa (local, high)", (230, 180, 50)), "IIIb": ("Grade IIIb (local)", (160, 170, 80)),
       "IIIc": ("Grade IIIc (local, low)", (120, 160, 140)), "U": ("Ungraded", (150, 150, 160))}
RAMP = [(255, 245, 200), (253, 200, 110), (245, 140, 60), (220, 70, 45), (150, 25, 50)]
OVN = ["Services and business", "Shops", "Education", "Food and drink", "Travel and transport", "Places to stay", "Personal services",
       "Culture and history", "Health care", "Community and government", "Sport and recreation", "Arts and entertainment"]
MODES = [("heat", "Heat stress"), ("vuln", "Social vulnerability"), ("flood", "Flood hazard"), ("fire", "Fire hazard"), ("drought", "Future drought")]


def ramp(t):
    t = max(0.0, min(1.0, t or 0))
    i = min(3, math.floor(t * 4))
    f = t * 4 - i
    a, b = RAMP[i], RAMP[i + 1]
    return tuple(round(a[j] + (b[j] - a[j]) * f) for j in range(3))


def geo_col(s):
    h = 0
    for ch in str(s or ""):
        h = (h * 31 + ord(ch)) & 0xFFFFFFFF
    hue = h % 360
    c = (1 - abs(2 * 0.62 - 1)) * 0.55
    x = c * (1 - abs((hue / 60) % 2 - 1))
    m = 0.62 - c / 2
    r, g, b = (c, x, 0) if hue < 60 else (x, c, 0) if hue < 120 else (0, c, x) if hue < 180 else (0, x, c) if hue < 240 else (x, 0, c) if hue < 300 else (c, 0, x)
    return tuple(round((v + m) * 255) for v in (r, g, b))


def aud_col(s):
    import re
    s = s or ""
    if re.search("No findings|clean", s, re.I): return (40, 160, 90)
    if re.search("Emphasis|Unqualified", s, re.I): return (150, 200, 90)
    if re.search("Qualified", s, re.I): return (240, 170, 50)
    if re.search("Adverse|Disclaimer", s, re.I): return (215, 50, 45)
    if re.search("Outstanding", s, re.I): return (120, 60, 150)
    return (150, 150, 150)


def m_grp(m):
    import re
    for rx, name, c in [(r"^(Au)", "Gold", (230, 190, 40)), (r"^(Pt|PGM|Pd|Rh)", "Platinum group", (170, 180, 200)),
                        (r"^(C|Coal)$|^C[^ru]", "Coal", (70, 70, 70)), (r"^(Fe|Mn|Cr|V|Ti)", "Iron, manganese, chrome", (180, 90, 60)),
                        (r"^(Cu|Zn|Pb|Ni|Co|Sn|W|Mo)", "Base metals", (60, 150, 170)), (r"^(Dia|D$|DIA)", "Diamonds", (120, 200, 240)),
                        (r"^(U|Th)", "Uranium", (120, 200, 60))]:
        if re.search(rx, m or ""):
            return name, c
    return "Industrial and other", (160, 130, 190)


def pc(v):
    return None if v is None else f"{round(v * 10) / 10:g}%"


def rand_m(v):
    if v is None:
        return None
    a = abs(v)
    return "R " + (f"{v / 1e9:.2f} bn" if a >= 1e9 else f"{v / 1e6:.1f} m" if a >= 1e6 else n0(v))


def lvl(v):
    if not v:
        return None
    r = round(v)
    return ["", "Very low", "Low", "Medium", "High", "Very high"][r] if 0 < r <= 5 else str(v)


def hexagon(lon, lat, r_m, sides=6, angle=90):
    # deck.gl ColumnLayer: `sides` corners at `r_m` metres, turned by `angle` degrees
    k = 1 / (111320 * math.cos(math.radians(lat)))
    ring = []
    for i in range(sides):
        a = math.radians(angle + 360 * i / sides)
        ring.append([round(lon + r_m * math.cos(a) * k, 6), round(lat + r_m * math.sin(a) / 111320, 6)])
    ring.append(ring[0])
    return {"type": "Polygon", "coordinates": [ring]}


def day(n):
    import datetime
    return None if n is None else (datetime.date(1970, 1, 1) + datetime.timedelta(days=n)).isoformat()


def muni_rows(m):
    """The website's r4Muni rows: [(heading, [(label, value), ...]), ...]."""
    f = m.get("mf") or {}
    g = lambda k: f.get(k)
    rate = lambda r: {"good": ", good", "ave": ", average", "bad": ", poor"}.get(r or "", "")
    au = f.get("audit") or []
    fin = [("Audit outcome", au and f"{au[0][1]} ({au[0][0]})"),
           ("Earlier audits", len(au) > 1 and "; ".join(f"{a[0]}: {a[1].replace('Unqualified - ', 'Unqualified, ')}" for a in au[1:5])),
           ("Cash coverage", g("cash_coverage") and f"{g('cash_coverage')[0]:g} months of spending{rate(g('cash_coverage')[2])} ({g('cash_coverage')[1]})"),
           ("Cash at year end", g("cash_balance") and f"{rand_m(g('cash_balance')[0])} ({g('cash_balance')[1]})"),
           ("Bills collected", g("current_debtors_collection_rate") and f"{pc(g('current_debtors_collection_rate')[0])}{rate(g('current_debtors_collection_rate')[2])} ({g('current_debtors_collection_rate')[1]})"),
           ("Repairs and maintenance", g("repairs_maintenance_spending") and f"{pc(g('repairs_maintenance_spending')[0])} of asset value{rate(g('repairs_maintenance_spending')[2])} (Treasury norm 8%)"),
           ("Wasteful and irregular spending", g("uifw_expenditure") and f"{pc(g('uifw_expenditure')[0])} of operating spending ({g('uifw_expenditure')[1]})"),
           ("Capital budget spent", g("capital_budget_spending") and f"{pc(100 + g('capital_budget_spending')[0])} of budget ({g('capital_budget_spending')[1]})"),
           ("Staff costs", g("expenditure_trends_staff") and f"{pc(g('expenditure_trends_staff')[0])} of spending")]
    rv = f.get("rev")
    if rv:
        s = f"{rand_m(rv[1])} in {rv[0]}"
        if rv[2].get("Property rates"): s += f" · rates {round(100 * rv[2]['Property rates'] / rv[1])}%"
        if rv[2].get("Service Charges"): s += f" · service charges {round(100 * rv[2]['Service Charges'] / rv[1])}%"
        fin.append(("Own revenue", s))
    out = [("Municipal finances (Treasury)", [(k, v) for k, v in fin if v])]
    d = m.get("imd")
    if d:
        idx = d[0] is not None and (f"{float(d[0]):.1f}" + (f" · rank {d[1]} of 213 (1 = most deprived)" if d[1] else ""))
        out.append(("Deprivation 2022 (SAIMD)", [(k, v) for k, v in [("Index", idx), ("Material deprivation", pc(d[2])), ("Education", pc(d[3])),
                                                                     ("Employment", pc(d[4])), ("Living environment", pc(d[5]))] if v]))
    e = [x for x in (m.get("eci") or []) if x is not None]
    if e:
        out[-1][1].append(("Economic complexity", f"{e[-1]:.2f} (2019; higher = more varied economy)"))
    return out


def muni_blocks(m):
    """muni_rows as the app's card blocks (kick + dl + src), with the economic complexity sparkline."""
    bl = []
    for h, rs in muni_rows(m):
        bl.append({"t": "kick", "text": h})
        bl.append({"t": "dl", "rows": [{"k": k, "v": v} for k, v in rs]})
    eci = m.get("eci") or []
    vals = [x for x in eci if x is not None]
    if len(vals) >= 2:
        lo, hi = min(vals), max(vals)
        pts, first = [], True
        for i, x in enumerate(eci):
            if x is None:
                first = True
                continue
            pts.append([1 if first else 0, round(0.02 + 0.96 * i / max(1, len(eci) - 1), 4), round(0.85 - 0.7 * ((x - lo) / (hi - lo) if hi > lo else 0.5), 4)])
            first = False
        bl[-1]["rows"].append({"k": "Trend 2009–2019", "spark": {"pts": pts, "a": "2009", "b": "2019"}})
    bl.append({"t": "src", "text": SRC["tre"] + " Deprivation and complexity: " + SRC["csir"]})
    return bl


def r4(load, d):
    a = load(d, "x/r4a.json")
    if a:
        for p, g in ((f["properties"], f["geometry"]) for f in a["ctdx"]):
            fm = p.get("fm") or 0
            c = (215, 50, 45) if fm <= 0 else (240, 150, 45) if fm < 30 else (235, 210, 70) if fm < 50 else (70, 180, 100)
            yield "x_ctcap", clean({"name": p.get("n") or "Substation", "detail": f"Cape Town distribution substation zone · {p.get('kv') or '?'} kV · "
                                    + (f"{n0(p['fm'])} MVA firm" if p.get("fm") is not None else "firm capacity not listed"),
                                    "rgb": C(c), "a": 120, "lrgb": C((255, 255, 255)), "la": 170, "w": 1,
                                    "rows": rows(("Firm capacity", p.get("fm") is not None and f"{n0(p['fm'])} MVA"), ("Installed", p.get("mva") is not None and f"{n0(p['mva'])} MVA"),
                                                 ("Spare feeder breakers", p.get("sb") is not None and n0(p["sb"])), ("Fault level, 3-phase", p.get("f3") is not None and f"{p['f3']} kA"),
                                                 ("Fault level, 1-phase", p.get("f1") is not None and f"{p['f1']} kA"), ("Data year", p.get("y")),
                                                 ("Note", "Firm capacity is what the substation can still supply with its largest transformer out. The City does not publish current load, so this is capacity, not headroom.")),
                                    "src": SRC["cct"]}), g
        for p, g in ((f["properties"], f["geometry"]) for f in a["cttx"]):
            st = {"FP": "Future (planned)", "CO": "Commissioned"}.get(p.get("st"), p.get("st"))
            yield "x_ctcap", clean({"name": p.get("n") or "Substation", "detail": f"Cape Town transmission substation zone · {p.get('kv') or '?'} kV",
                                    "rgb": C((120, 40, 160)), "a": 0, "la": 230, "w": 2.5, "dash": 1,
                                    "rows": rows(("Installed", f"{n0(p['mva'])} MVA" if p.get("mva") else "Not listed"), ("Spare breakers", p.get("sb") is not None and n0(p["sb"])),
                                                 ("Status", st), ("Data year", p.get("y"))), "src": SRC["cct"]}), g
        for p, g in ((f["properties"], f["geometry"]) for f in a["paa"]):
            yield "x_nogo", clean({"name": p.get("n") or "Protected farmland", "detail": "Protected agricultural area", "rgb": C((120, 190, 70)), "a": 70,
                                   "lrgb": C((90, 150, 50)), "la": 200, "w": 1,
                                   "rows": rows(("Sensitivity", p.get("s")), ("Note", "High-value farmland. Rezoning it for solar, wind or housing needs Department of Agriculture approval.")),
                                   "src": SRC["scr"]}), g
        for p, g in ((f["properties"], f["geometry"]) for f in a["raaa"]):
            yield "x_nogo", clean({"name": p.get("n") or "Astronomy area", "detail": "Radio astronomy advantage area", "rgb": C((150, 90, 240)), "a": 35, "la": 220, "w": 2,
                                   "rows": rows(("Protected band", p.get("o")), ("Note", "Declared under the Astronomy Geographic Advantage Act to keep the SKA and MeerKAT radio-quiet. Most new transmitters and some energy projects are restricted.")),
                                   "src": SRC["scr"]}), g
        NOTE = {"ska": "Square Kilometre Array receptor. New wind, solar and power lines near the Karoo Central Astronomy Advantage Areas need radio-frequency interference studies.",
                "radar": "SA Weather Service radar. Wind turbines within about 15–30 km can cause radar clutter, so developers must consult SAWS.",
                "aero": "Civil aviation. Tall structures (turbines, masts, high-voltage towers) near airfields need SACAA approval.",
                "tel": "Telecom or broadcast site. Turbines nearby can block or reflect signals."}
        for r in a["nogo"]:
            k = r[2]
            nm, c = NGK[k]
            note = NOTE["ska"] if k == "ska" else NOTE["radar"] if k == "radar" else NOTE["aero"] if k.startswith("aero") else NOTE["tel"]
            yield "x_nogo", clean({"name": r[3] or nm, "detail": f"Siting constraint · {nm}", "rgb": C(c), "a": 235,
                                   "r": 6 if k == "ska" else 5.5 if k in ("radar", "aero1") else 2.5 if k == "tel" else 4, "minz": 9 if k == "tel" else None,
                                   "rows": rows(("Note", note)), "src": SRC["scr"]}), pt(r[0], r[1])
        GN = {"I": "Of national significance (managed by SAHRA).", "II": "Of provincial significance.", "U": "Recorded but not yet graded."}
        for r in a["her"]:
            gr = r[2]
            nm, c = HEG[gr]
            yield "x_herit", clean({"name": nm, "detail": "Heritage site", "rgb": C(c), "a": 230, "r": 6 if gr == "I" else 4.5 if gr == "II" else 3,
                                    "minz": None if gr in ("I", "II") else 8,
                                    "rows": rows(("Note", GN.get(gr, "Of local significance.") + " Demolishing or altering a building over 60 years old, or disturbing a site, needs a heritage permit.")),
                                    "src": "SAHRIS via " + SRC["scr"]}), pt(r[0], r[1])
        for p, g in ((f["properties"], f["geometry"]) for f in a["mfld"]):
            yield "x_minr", clean({"name": p.get("c") or "Mineral field", "detail": "Mineral field", "rgb": C((200, 160, 60)), "a": 45, "la": 200, "w": 1,
                                   "rows": rows(("Name", p.get("n"))), "src": SRC["cgs"]}), g
        for p, g in ((f["properties"], f["geometry"]) for f in a["gold"]):
            yield "x_minr", clean({"name": p.get("n") or "Gold mine", "detail": f"Gold mine lease · {p.get('b') or ''} basin", "rgb": C((235, 190, 40)), "a": 90,
                                   "lrgb": C((170, 130, 20)), "la": 230, "w": 1.2,
                                   "rows": rows(("Lease holder", p.get("l")), ("Lease holder 1952", p.get("l52")), ("Status", p.get("s")),
                                                ("Note", "Historic Witwatersrand gold lease area. Old workings under it can mean sinkholes, acid mine water and undermining.")),
                                   "src": SRC["cgs"]}), g
        for r in a["mdep"]:
            m, st, sz, dn, mn = r[2] or "", r[3], r[4], r[5], r[6]
            gname, c = m_grp(m)
            yield "x_minr", clean({"name": (mn or dn or m or "Deposit").strip(), "detail": f"Mineral deposit · {gname}", "rgb": C(c), "a": 235, "r": 3 + min(4, sz or 0),
                                   "rows": rows(("Commodity", m), ("Deposit", dn), ("Mine", mn), ("Status code (CGS)", st), ("Size class", sz or None)),
                                   "src": SRC["cgs"]}), pt(r[0], r[1])
        for r in a["courts"]:
            n, t, s, md = r[2], r[3], r[4], r[5]
            c = (150, 40, 60) if "high" in (t or "").lower() else (160, 140, 190) if "place for holding" in (t or "").lower() else (90, 60, 150)
            big = any(x in (t or "").lower() for x in ("high", "regional"))
            yield "x_courts", clean({"name": n or "Court", "label": n, "detail": " · ".join(x for x in (t or "Court", md) if x), "rgb": C(c), "a": 240, "r": 6 if big else 4.5,
                                     "rows": rows(("Seat", s), ("District", md)), "src": "Department of Justice court list (April 2024) via " + SRC["csir"]}), pt(r[0], r[1])
        for r in a["ctdev"]:
            cat, t, st, dd = r[2], r[3], r[4], r[5]
            c = (200, 90, 220) if cat == "LUM" else (220, 40, 40) if "10 000" in (t or "") else (240, 140, 40) if "> 500" in (t or "") else (245, 200, 70)
            yield "x_ctdev", clean({"name": t or "Application", "detail": ("Land-use application" if cat == "LUM" else "Building plan application") + (f" · {st}" if st else ""),
                                    "rgb": C(c), "a": 230, "r": 4 if cat == "LUM" else 4.5 if ("> 500" in (t or "") or "10 000" in (t or "")) else 2.6,
                                    "rows": rows(("Status", st), ("Last updated", day(dd)),
                                                 ("Note", "Applications open in the City's system. The exact address and applicant are not published in this data.")),
                                    "src": SRC["cct"]}), pt(r[0], r[1])
        for p, g in ((f["properties"], f["geometry"]) for f in a["nda"]):
            yield "x_ctdev", clean({"name": p.get("t") or "New development area", "detail": "City spatial plan", "rgb": C((90, 140, 240)), "a": 60, "la": 200, "w": 1,
                                    "rows": rows(("Area", p.get("ha") and f"{n0(round(p['ha']))} ha")), "src": SRC["cct"]}), g
        for p, g in ((f["properties"], f["geometry"]) for f in a["kpaz"]):
            yield "x_ctdev", clean({"name": f"Protective action zone {p.get('z') or ''}", "detail": "Koeberg nuclear emergency planning", "rgb": C((230, 60, 60)), "a": 0, "la": 170, "w": 1.2,
                                    "rows": rows(("People in zone", p.get("pop") is not None and n0(p["pop"]))), "src": SRC["cct"]}), g
        for p, g in ((f["properties"], f["geometry"]) for f in a["krad"]):
            yield "x_ctdev", clean({"name": f"{p.get('d') or ''} km radius", "detail": "Koeberg nuclear emergency planning", "rgb": C((230, 60, 60)), "a": 0, "la": 230, "w": 2, "dash": 1,
                                    "src": SRC["cct"]}), g
        for p, g in ((f["properties"], f["geometry"]) for f in a["avian"]):
            fz = p.get("f") or ""
            c = (110, 80, 60) if "bat" in fz.lower() else (200, 60, 60) if "vulture" in fz.lower() else (230, 140, 40)
            yield "x_avian", clean({"name": fz[:1].upper() + fz[1:] if fz else "Bird or bat zone", "detail": f"Wind farm sensitivity · {p.get('s') or ''}", "rgb": C(c),
                                    "a": 45 if c == (110, 80, 60) else 40 if c == (200, 60, 60) else 38, "la": 200 if c != (230, 140, 40) else 190, "w": 1,
                                    "rows": rows(("Note", "A buffer around nests, roosts or colonies where wind turbines need a specialist bird or bat study. Exact nest sites are not shown.")),
                                    "src": SRC["scr"]}), g
    geo = load(d, "x/r4geo.json")
    if geo:
        for p, g in ((f["properties"], f["geometry"]) for f in geo["geo"]):
            yield "x_geol", clean({"name": p.get("u") or p.get("c") or "Rock unit", "detail": f"Geology · {p.get('c') or ''}", "rgb": C(geo_col(p.get("u") or p.get("c"))), "a": 110,
                                   "lrgb": C((255, 255, 255)), "la": 60, "w": 0.5, "rows": rows(("Rock", p.get("l"))),
                                   "src": "1:1 million geological map, " + SRC["cgs"]}), g
        for p, g in ((f["properties"], f["geometry"]) for f in geo["dyke"]):
            yield "x_geol", clean({"name": p.get("d") or "Dyke", "detail": "Dyke", "rgb": C((90, 40, 40)), "la": 200, "w": 1.2, "minz": 6, "src": SRC["cgs"]}), g
        for p, g in ((f["properties"], f["geometry"]) for f in geo["str"]):
            yield "x_geol", clean({"name": p.get("d") or "Fault or fold", "detail": "Structural line", "rgb": C((30, 30, 30)), "la": 230, "w": 1.6, "src": SRC["cgs"]}), g
    eco = load(d, "x/r4eco.json")
    if eco:
        sec = eco["sec"]
        for p, g in ((f["properties"], f["geometry"]) for f in eco["z"]):
            den = p["J"] / p["a"] if p.get("a") else 0
            top = sorted([(sec[i], v) for i, v in enumerate(p.get("j") or []) if v > 0], key=lambda r: -r[1])
            yield "x_econ", clean({"name": f"{n0(p.get('J') or 0)} jobs", "detail": "Economy of this area, 2021 (CSIR mesozone)" + (f" · {n0(round(den))} jobs per km²" if p.get("a") else ""),
                                   "rgb": C(ramp(math.log10(den + 1) / 2.5)), "a": 165 if den > 0 else 0, "lrgb": C((255, 255, 255)), "la": 50, "w": 0.4,
                                   "rows": rows(("GDP (GVA)", rand_m((p.get("G") or 0) * 1e3)), ("People 2021", p.get("p21") and n0(p["p21"])), ("People 2011", p.get("p11") and n0(p["p11"])),
                                                ("Households 2021", p.get("hh") and n0(p["hh"])), *[("  " + s, n0(v) + " jobs") for s, v in top[:7]],
                                                ("Note", "GVA is the CSIR estimate for 2021, in rand. Jobs include informal work.")),
                                   "src": SRC["csir"]}), g
    hx = load(d, "x/r4hex.json")
    if hx:
        note = ("Note", "Scores run from 1 (very low) to 5 (very high), for settlements only. Heat stress is the share of very hot days under current climate.")
        for r in hx["v"]:
            v, hh, inc, ed, he, ht = r[2:8]
            grp = ",".join(m for m, ok in (("heat", ht is not None and ht > 0.02), ("vuln", v is not None and v > 0)) if ok)
            if not grp:
                continue
            yield "x_gbrisk", clean({"name": "Green Book risk cell", "detail": "City of Tshwane · heat and social vulnerability", "grp": grp,
                                     "rgb": C(ramp(ht or 0)), "rgb_vuln": C(ramp(((v or 1) - 1) / 4)), "a": 200, "la": 0,
                                     "rows": rows(("Heat stress", ht is not None and f"{round(ht * 100)} of 100"), ("Social vulnerability", lvl(v)), ("Household make-up", lvl(hh)),
                                                  ("Income", lvl(inc)), ("Education", lvl(ed)), ("Health", lvl(he)), note), "src": SRC["gb"]}), hexagon(r[0], r[1], hx["vr"] * 1.02)
        for r in hx["f"]:
            fl, ufl, fle, fi, wf, dr, fdr = r[2:9]
            grp = ",".join(m for m, x in (("flood", fl), ("fire", fi), ("drought", fdr)) if x is not None and x > 0)
            if not grp:
                continue
            yield "x_gbrisk", clean({"name": "Green Book risk cell", "detail": "City of Tshwane · flood, fire and drought", "grp": grp,
                                     "rgb": C(ramp(((fl or 1) - 1) / 4)), "rgb_flood": C(ramp(((fl or 1) - 1) / 4)), "rgb_fire": C(ramp(((fi or 1) - 1) / 4)),
                                     "rgb_drought": C(ramp(((fdr or 1) - 1) / 4)), "a": 200, "la": 0,
                                     "rows": rows(("Flood hazard", lvl(fl)), ("Urban flooding", lvl(ufl)), ("Near a floodline", lvl(fle)), ("Fire hazard", lvl(fi)),
                                                  ("Wildfire", lvl(wf)), ("Drought now", lvl(dr)), ("Drought pressure by 2050", lvl(fdr)), note), "src": SRC["gb"]}), hexagon(r[0], r[1], hx["fr"] * 1.02)
        for r in hx["p"]:
            p18, p30, p50 = r[2:5]
            gr = p50 / p18 - 1 if p18 > 0 else 1
            c = ramp(min(1, gr / 1.5)) if gr >= 0 else (90, 140, 220)
            g = None if not p18 else round(100 * gr)
            yield "x_gbpop", clean({"name": "New settlement" if g is None else f"{'+' if g >= 0 else ''}{g}% by 2050", "detail": "Green Book population projection · City of Tshwane",
                                    "rgb": C(c), "a": 200, "la": 0, "rows": rows(("2018", n0(p18)), ("2030", n0(p30)), ("2050", n0(p50))), "src": SRC["gb"]}), hexagon(r[0], r[1], hx["pr"] * 1.02)
    ov = load(d, "x/r4ovp.json")
    if ov:
        mx = math.log10(500)
        half = ov["step"] * 111320 * 0.69
        for r in ov["cells"]:
            v = r[2:]
            n = sum(v)
            if not n:
                continue
            parts = sorted([(OVN[i], x) for i, x in enumerate(v) if x], key=lambda t: -t[1])
            yield "x_biz", clean({"name": f"{n0(n)} places", "detail": "Businesses and places, 2 km cell", "rgb": C(ramp(math.log10(n + 1) / mx)), "a": 170 if n >= 5 else 110, "la": 0,
                                  "maxz": 12,
                                  "rows": rows(*[(k, n0(x)) for k, x in parts], ("Note", "From listings and map data, so informal traders and new shops are undercounted.")),
                                  "src": SRC["ov"]}), hexagon(r[0], r[1], half, 4, 45)
        for r in ov["bpts"]:
            b = ov["brands"][r[2]]
            yield "x_biz", clean({"name": b, "detail": "Chain outlet", "rgb": C(geo_col(b)), "a": 235, "r": 3.5, "minz": 10, "_minzoom": 9, "src": SRC["ov"]}), pt(r[0], r[1])
    mun = load(d, "x/r4mun.json")
    base = load(d, "base.json")
    if mun and base:
        for f in base.get("munis", {}).get("features", []):
            p, g = f.get("properties") or {}, f.get("geometry")
            m = mun.get(p.get("c"))
            if not m or not g:
                continue
            rs = [(k, v) for _, sec_rows in muni_rows(m) for k, v in sec_rows]
            src = SRC["tre"] + " Deprivation and complexity: " + SRC["csir"]
            au = ((m.get("mf") or {}).get("audit") or [None])[0]
            yield "x_mfin", clean({"name": p.get("n"), "detail": f"Municipality · {p.get('c')} · " + (f"{au[1]} ({au[0]})" if au else "no audit data"),
                                   "rgb": C(aud_col(au and au[1])), "a": 170, "lrgb": C((255, 255, 255)), "la": 120, "w": 0.6, "rows": rows(*rs), "src": src}), g
            d0 = (m.get("imd") or [None])[0]
            yield "x_imd", clean({"name": p.get("n"), "detail": f"Municipality · {p.get('c')}" + (f" · deprivation rank {m['imd'][1]} of 213" if m.get("imd") and m["imd"][1] else ""),
                                  "rgb": C(ramp(math.log(max(d0, 10) / 10) / math.log(38)) if d0 is not None else (0, 0, 0)), "a": 175 if d0 is not None else 0,
                                  "lrgb": C((255, 255, 255)), "la": 120, "w": 0.6, "rows": rows(*rs), "src": src}), g
