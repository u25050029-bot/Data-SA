"""Builders for the website layers added after v70 (v71 extras, schools and news, round 2, freight, the year slider).

Used by build_web_packs.py (groups "more", "r2", "freight", "years") and for the `extras` data pack. Features carry
the website's own colours and sizes, so the app draws them the same way:

    rgb    0xRRGGBB fill or point colour          a     fill alpha 0..255 (0: outline only)
    lrgb   outline colour (default rgb)            la    line or outline alpha (default 220)
    w      line width in pixels                    r     point radius in pixels
    dash   1 for a dashed line                     minz  first zoom the feature draws at
    rgb_<v>  colour while the layer's option is v  f_<v>  1 when the feature passes filter v
    y0/y1  first year shown / first year gone (year slider)   grp  part of a layer a set-option toggles
    rows   card rows, "label<TAB>value" per line   src   source line   url   link the card opens

Personal data stays out (POPIA): no owner or holder names of natural persons, no phone numbers, no ID numbers.
"""
import math

MONTHS = ["Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"]


def C(c):
    return (int(c[0]) << 16) | (int(c[1]) << 8) | int(c[2])


def rows(*pairs):
    return "\n".join(f"{k}\t{v}" for k, v in pairs if v not in (None, "", "None"))


def n0(v):
    return f"{v:,.0f}".replace(",", " ") if v is not None else None


def n1(v):
    return (f"{v:,.1f}".replace(",", " ")) if v is not None else None


def clean(p):
    # "ﾊ" in the source names is a broken encoding of "Ê" (PRIMÊRE, SEKONDÊR); put the letter back
    return {k: (v.replace("\uff8a", "\u00ca") if isinstance(v, str) else v) for k, v in p.items() if v is not None and v != ""}


def pt(lon, lat):
    return {"type": "Point", "coordinates": [round(float(lon), 6), round(float(lat), 6)]}


def feats(fc):
    fs = fc.get("features", []) if isinstance(fc, dict) else (fc or [])
    for f in fs:
        if f.get("geometry"):
            yield f.get("properties") or {}, f["geometry"]


def title(s):
    import re
    s = str(s or "").lower()
    s = re.sub(r"\b\w", lambda m: m.group(0).upper(), s)
    return re.sub(r"\b(Of|And|For|The)\b", lambda m: m.group(0).lower(), s)


# ------------------------------------------------------------------ v71: "show all collected data"
GD_BANDS = [(31, (215, 50, 50)), (50, (240, 130, 50)), (80, (240, 210, 80)), (90, (120, 200, 110)), (1e9, (40, 160, 90))]
FIREC = lambda y: (220, 40, 40) if y >= 2015 else (245, 120, 40) if y >= 2000 else (245, 190, 70) if y >= 1980 else (200, 170, 140)
LSC = {"eskom": (250, 170, 40), "municipal": (80, 170, 255)}
POIAC = {"education": (255, 180, 60), "health": (230, 70, 90), "leisure": (90, 190, 90), "industry": (150, 120, 100), "mining": (160, 110, 60),
         "waste": (120, 120, 90), "retail": (220, 120, 200), "government": (0, 170, 180), "safety": (60, 90, 200), "transport": (90, 170, 255),
         "military": (110, 120, 80)}
NAVT = {"VOR": "VOR beacon", "VOR-DME": "VOR/DME beacon", "VORTAC": "VORTAC beacon", "NDB": "NDB beacon", "NDB-DME": "NDB/DME beacon",
        "DME": "DME beacon", "TACAN": "TACAN beacon"}


def gd_col(v):
    if v is None:
        return (160, 160, 170)
    for b, c in GD_BANDS:
        if v < b:
            return c
    return GD_BANDS[-1][1]


def gds(s):
    try:
        return float(str(s or "").replace("%", ""))
    except ValueError:
        return None


def add_mon(ym, n):
    y, m = map(int, ym.split("-"))
    t = y * 12 + m - 1 + n
    return f"{t // 12}-{t % 12 + 1:02d}"


def series_text(vals, y0, unit=""):
    out = [f"{y0 + i}: {n0(v)}{unit}" for i, v in enumerate(vals or []) if v is not None]
    return " · ".join(out[-12:]) if out else None


def v71(load, d):
    w = load(d, "x/v71/wstn.json")
    if w:
        ci = {c: i for i, c in enumerate(w["cols"])}
        for r in w["rows"]:
            g = lambda k: r[ci[k]]
            ann = g("ann") or []
            ok = [x for x in ann if x is not None]
            avg = sum(ok) / len(ok) if ok else None
            last = next((x for x in reversed(ann) if x is not None), None)
            rec = g("recent") or [None, []]
            r12 = sum(rec[1][-12:]) if rec[1] and len(rec[1]) >= 12 and all(x is not None for x in rec[1][-12:]) else None
            t = g("temp") or []
            tl = t[-1] if t else None
            act = (g("y1") or 0) >= 2020
            yield "x_wstn", clean({
                "name": g("name"), "detail": f"Weather station · NOAA GHCN · {g('y0')}–{g('y1')}",
                "rgb": C((60, 170, 255) if act else (150, 160, 180)), "a": 230 if act else 180, "r": 3.5, "f_act": 1 if act else None,
                "rows": rows(("Rain, last 12 months", r12 is not None and f"{n0(r12)} mm to {add_mon(rec[0], len(rec[1]) - 1) if rec[0] else ''}"),
                             ("Records", f"{g('y0')}–{g('y1')}" + (f" · {n0(g('nmonths'))} months of rain" if g("nmonths") else "")),
                             ("Last complete year", last is not None and f"{n0(last)} mm"),
                             ("Average year", avg and f"{n0(avg)} mm ({len(ok)} complete years)"),
                             ("Temperature", tl and ((f"average high {tl[1]} °C" if tl[1] is not None else "") + (f" · low {tl[2]} °C" if tl[2] is not None else "") + f" ({tl[0]})")),
                             ("Height", g("elev") is not None and f"{n0(g('elev'))} m above sea level"), ("Station", g("id")),
                             ("Yearly rain", series_text(ann, g("y0"), " mm"))),
                "src": "Menne et al., Global Historical Climatology Network monthly, NOAA NCEI. Gaps are months the station did not report."}), pt(g("lon"), g("lat"))
    m = load(d, "x/v71/more.json")
    if m:
        for r in m["dws"]:
            ser = "; ".join(f"{a} {b} to {c}" for a, b, c in (s.split("|") for s in (r[9] or "").split(";") if s.count("|") == 2))
            yield "x_dwsx", clean({"name": r[2] or r[4], "detail": f"DWS dam station · no weekly level · {r[3]}", "rgb": C((150, 160, 175)), "a": 220, "r": 4,
                                   "rows": rows(("Site", r[4]), ("Full supply capacity", r[5] is not None and f"{n1(r[5])} million m³"),
                                                ("Surface area", r[6] and f"{n0(r[6])} ha"), ("Catchment", r[7] and f"{n0(r[7])} km²"),
                                                ("Capacity survey", r[8]), ("Records kept", ser)),
                                   "src": "Department of Water and Sanitation (station catalogue). DWS lists this station but does not publish its level in the weekly State of Reservoirs report."}), pt(r[0], r[1])
        base = load(d, "base.json")
        if base:
            for p, g in feats(base.get("munis")):
                ws = m["wsa"].get(p.get("c"))
                if not ws:
                    continue
                gd, nd, cp = ws.get("gd"), ws.get("nd"), ws.get("caps")
                v = gds(gd[0]) if gd else None
                yield "x_wsa", clean({"name": p.get("n"), "detail": "Water services report card · DWS" + (f" · Green Drop {gd[0]}" if gd else ""),
                                      "rgb": C(gd_col(v)), "a": 140 if gd else 50, "lrgb": C((10, 15, 25)), "la": 180, "w": 0.8,
                                      "rows": rows(("Green Drop score", gd and f"{gd[0]} ({'2025 report' if gd[1] == '2025report' else '2022 report'})"),
                                                   ("Water authority", gd and len(gd) > 4 and gd[4] and (gd[4] + (" (district)" if len(gd) > 5 and gd[5] else ""))),
                                                   ("Critical sewage works", gd and gd[2]), ("Disqualified", gd and gd[3] != gd[2] and gd[3]),
                                                   ("Water lost (non-revenue)", nd and f"{nd[2]} of {nd[0]} m³ a year"), ("Physical leaks", nd and nd[1]),
                                                   ("Use per person", nd and f"{nd[3]} litres a day"), ("Green Drop repair plan", cp and cp[0]),
                                                   ("Blue Drop repair plan", cp and cp[1]), ("No Drop repair plan", cp and cp[2])),
                                      "src": "DWS 2025 Green, Blue and No Drop reports to Parliament (9 June 2026). No Drop water balance for metros only."}), g
        for p, g in feats(m["sea"]):
            prev = bool(p.get("prev")) or "Unallocated" in (p.get("h") or "") or "Vacant" in (p.get("h") or "")
            yield "x_seac", clean({"name": f"Area {p.get('c', '')}", "detail": "Offshore concession" + (" · previous holder" if p.get("prev") else "") + (f" · {p['h']}" if p.get("h") else ""),
                                   "rgb": C((150, 150, 170) if prev else (200, 140, 60)), "a": 30 if prev else 70,
                                   "lrgb": C((160, 160, 180) if p.get("prev") else (210, 150, 60)), "la": 160 if p.get("prev") else 220, "w": 1.2,
                                   "rows": rows(("Holder", p.get("h")), ("Area", p.get("km2") and f"{n1(p['km2'])} km²")),
                                   "src": "DMPR Mining Licensing System (sea concessions). Company holders only; natural persons are withheld."}), g
        for r in m["mp"]:
            pop = r[6] or 0
            mz = 0 if pop >= 200000 else 6 if pop >= 50000 else 8 if pop >= 10000 else 10
            popl = f"{pop / 1e6:.1f}M" if pop >= 1e6 else f"{round(pop / 1e3)}k" if pop >= 1e3 else str(pop)
            yield "x_mainp", clean({"name": r[2], "label": f"{r[2]} {popl}", "pop": pop, "detail": f"Main place · {r[3]} · {r[4]}",
                                    "rgb": C((255, 120, 160)), "a": 120, "la": 230, "r": max(3, min(26, math.sqrt(pop) / 40)), "minz": mz,
                                    "rows": rows(("People (2022 estimate)", n0(pop)), ("Households", r[7] and n0(r[7])), ("Suburbs in it", r[5]),
                                                 ("Area", r[8] and f"{n1(r[8])} km²"), ("Density", r[9] and f"{n0(r[9])} people per km²")),
                                    "src": "Statistics South Africa ward estimates 2022, split onto suburbs with HRSL; summed by Stats SA main place. Estimate."}), pt(r[0], r[1])
        for r in m["ls"]:
            yield "x_lsev", clean({"name": (r[2] or "Block").split(",")[0], "detail": f"Loadshedding evidence · {'Eskom schedule' if r[3] == 'eskom' else 'Municipal schedule'}",
                                   "rgb": C(LSC.get(r[3], (200, 200, 200))), "a": 220 if r[5] else 120, "r": 2.5, "minz": 8,
                                   "rows": rows(("Blocks", (r[2] or "").replace(",", ", ")), ("Evidence", (r[4] or "").replace(",", ", ").replace("-", " ")),
                                                ("Sources agree", "Yes" if r[5] else "No"), ("Moved to a substation", "Yes" if r[6] else None)),
                                   "url": r[7], "src": "One of the places used to work out the supply zones: a published schedule names it in this block."}), pt(r[0], r[1])
    rk = load(d, "x/v71/risk.json")
    if rk:
        for p, g in feats(rk["fire"]):
            y = p.get("y") or 0
            yield "x_wcfire", clean({"name": f"{p.get('r') or p.get('c') or 'Veld fire'}" + (f" · {y}" if y else ""), "detail": "Fire on record · Western Cape",
                                     "rgb": C(FIREC(y)), "a": 55, "la": 190, "w": 0.8, "f_2000": 1 if y >= 2000 else None, "f_2015": 1 if y >= 2015 else None,
                                     "rows": rows(("Started", p.get("d")), ("Month", p.get("m") and MONTHS[p["m"] - 1]), ("Area burnt", p.get("ha") and f"about {n0(p['ha'])} ha"),
                                                  ("Reserve or centre", p.get("c")), ("Record", p.get("id"))),
                                     "src": "CapeNature fire history via Western Cape Government (DLG hazard data)."}), g
        for p, g in feats(rk["dolo"]):
            yield "x_doloinv", {"name": f"Report {p.get('f', '')}", "detail": "Dolomite investigation done", "rgb": C((200, 120, 230)), "a": 60, "la": 220, "w": 1.2,
                                "rows": rows(("Note", "The Council for Geoscience holds a dolomite stability report covering this area. Ask CGS for the report before building.")),
                                "src": "Council for Geoscience, dolomite investigation report boundaries."}, g
        for p, g in feats(rk["faults"]):
            yield "x_faults", {"name": f"{p.get('n') or 'Unnamed'} fault", "detail": "Major fault", "rgb": C((230, 60, 90)), "la": 230, "w": 2,
                               "src": "Western Cape Government, DLG hazard data (major faults)."}, g
    po = load(d, "x/v71/poia.json")
    if po:
        for p, g in feats(po):
            c = POIAC.get(p.get("k"), (180, 180, 180))
            yield "x_poia", clean({"name": p.get("n") or "Unnamed", "detail": (p.get("s") or p.get("k") or "Place").replace("_", " "), "rgb": C(c), "a": 90, "la": 220, "w": 1, "minz": 11,
                                   "src": "© OpenStreetMap contributors (ODbL)" if (p.get("src") or "OSM") == "OSM" else p.get("src")}), g
    mv = load(d, "x/v71/move.json")
    if mv:
        for r in mv["nav"]:
            yield "x_aviat", clean({"name": r[3] or r[2], "label": r[2], "detail": f"{NAVT.get(r[4], r[4] or 'Radio beacon')} · {r[2]}" + (f" · {r[6]}" if r[6] else ""),
                                    "rgb": C((160, 120, 255)), "a": 230, "r": 4, "minz": 7,
                                    "rows": rows(("Frequency", r[5] and (f"{r[5] / 1000:.2f} MHz" if r[5] >= 1000 else f"{r[5]} kHz"))),
                                    "src": "OurAirports (public domain). Not for navigation."}), pt(r[0], r[1])
        for p, g in feats(mv["rwy"]):
            yield "x_aviat", clean({"name": f"{p.get('airport')} {p.get('name') or ''}".strip(), "detail": "Runway" + (" · closed" if p.get("closed") else ""),
                                    "rgb": C((150, 150, 150) if p.get("closed") else (90, 170, 255)), "la": 160 if p.get("closed") else 240, "w": 2.5, "minz": 9,
                                    "rows": rows(("Length", p.get("length_m") and f"{n0(p['length_m'])} m"), ("Width", p.get("width_m") and f"{p['width_m']} m"),
                                                 ("Surface", p.get("surface")), ("Lit", "Yes" if p.get("lighted") else "No")),
                                    "src": "OurAirports (public domain). Not for navigation."}), g
        for p, g in feats(mv["lanes"]):
            yield "x_marine", {"name": f"{p.get('c') or 'Main'} route", "detail": "Shipping lane", "rgb": C((40, 150, 230)), "la": 170, "w": 2, "dash": 1,
                               "src": "World Bank / IMF global shipping lanes."}, g
        for p, g in feats(mv["mar"]):
            yield "x_marine", clean({"name": p.get("n") or "Unnamed", "detail": (p.get("k") or "harbour work").replace("_", " "), "rgb": C((120, 160, 200)), "a": 90,
                                     "lrgb": C((120, 170, 220)), "la": 230, "w": 2, "r": 4, "minz": 11, "src": "© OpenStreetMap contributors (ODbL)"}), g
        tsk = mv.get("tsk", {})
        for r in mv["ts"]:
            s = r[2]
            x = r[5] or {}
            yield "x_tsite", clean({"name": r[3] or r[4] or "Count site", "detail": tsk.get(s, "Traffic count site") + (f" · {r[4]}" if r[4] else ""),
                                    "rgb": C((255, 170, 60) if s == "cct" else (220, 80, 200) if s == "nfd" else (60, 200, 160)), "a": 230, "r": 2.5 if s == "cct" else 4.5,
                                    "rows": rows(*[(k.replace("_", " "), ", ".join(map(str, v)) if isinstance(v, list) else v) for k, v in list(x.items())[:8]]),
                                    "src": ("City of Cape Town traffic count sites" if s == "cct" else "CSIR national freight databank count stations" if s == "nfd"
                                            else "SANRAL tender appendices") + ". Where traffic is counted; volumes are not published for this site."}), pt(r[0], r[1])


# ------------------------------------------------------------------ v81: schools and government news
SCHB = [(60, (214, 55, 45)), (80, (240, 140, 45)), (90, (236, 200, 70)), (100, (110, 185, 235)), (1e9, (35, 105, 215))]


def sch_col(p):
    if p is None:
        return (150, 150, 150)
    for b, c in SCHB:
        if p < b:
            return c
    return SCHB[-1][1]


def schools(load, d):
    s = load(d, "x/schools.json")
    if s:
        ci = {c: i for i, c in enumerate(s["cols"])}
        Y, LY = s["yrs"], s["ly"]
        pc = lambda v: None if v is None else f"{v:.1f}%"
        for r in s["rows"]:
            o = {k: r[i] for k, i in ci.items()}
            p25 = o["pct"][-1] if o.get("pct") else None
            L = o.get("L")
            rad = max(2.5, min(14, 1.5 + math.sqrt(L or 1) * 0.22)) * (0.7 if p25 is None else 1)
            yrs = " · ".join(f"{Y[i]}: {v:.1f}%" + (f" of {n0(o['wrote'][i])}" if o.get("wrote") and o["wrote"][i] is not None else "")
                             for i, v in enumerate(o["pct"]) if v is not None) if o.get("pct") else None
            lh = o.get("lh") or []
            lrn = " · ".join(f"{LY[i]}: {n0(v)}" for i, v in enumerate(lh) if v is not None and i < len(LY))
            q = o.get("q")
            sec = o.get("sec")
            yield "x_schools", clean({
                "name": o["n"], "label": o["n"] + (f" {round(p25)}%" if p25 is not None else ""),
                "detail": "School · " + " · ".join(x for x in (sec, o.get("ph"), o.get("town")) if x),
                "rgb": C(sch_col(p25)), "a": 150 if p25 is None else 235, "r": round(rad, 1),
                "f_nsc": 1 if p25 is not None else None, "f_nofee": 1 if o.get("nf") else None, "f_indep": 1 if sec == "Independent" else None,
                "pass": p25, "learners": L,
                "rows": rows(("Passed matric 2025", p25 is not None and f"{p25:.1f}%" + (f" · {n0(o['wrote'][-1])} wrote" if o.get("wrote") and o["wrote"][-1] else "")),
                             ("Learners 2025", L is not None and n0(L)), ("Educators 2025", o.get("E") is not None and n0(o["E"]) + (f" · {L / o['E']:.1f} learners each" if L and o["E"] else "")),
                             ("Quintile", q and ("Independent (no quintile)" if q == "99" else q + (" (poorest areas)" if q <= "3" else " (wealthiest areas)" if q == "5" else ""))),
                             ("No-fee school", "yes" if o.get("nf") else None),
                             ("Maths pass (30%+) 2025", pc(o.get("m"))), ("Physical sciences pass (30%+) 2025", pc(o.get("ps"))),
                             ("Maths literacy pass 2025", pc(o.get("ml"))), ("English FAL pass 2025", pc(o.get("ef"))),
                             ("Rank in province 2025", o.get("rp") and n0(o["rp"]) + (f" of {n0(o['rpn'])}" if o.get("rpn") else "")),
                             ("Rank nationally 2025", o.get("rn") and f"{n0(o['rn'])} of {n0(s['nnat'])}"), ("Rank in district", o.get("rd") and n0(o["rd"])),
                             ("Rank among same quintile", o.get("rq") and n0(o["rq"])), ("National rank, 2023 to 2025", o.get("r3") and n0(o["r3"])),
                             ("Sport rankings 2026", o.get("sp") and "; ".join(f"{x[0]}: {x[1]} of {x[2]}" for x in o["sp"] if len(x) >= 3)),
                             ("Matric by year", yrs), ("Learners by year", lrn and lrn + (f" · 2025: {n0(L)}" if L else "")),
                             ("District", o.get("dist")), ("Municipality", o.get("mun") and title(o["mun"])), ("Ward", o.get("ward")), ("EMIS number", o.get("id"))),
                "src": "Department of Basic Education: Schools Masterlist 2025 and NSC School Performance Reports 2019 to 2025, Schools Subject Report 2025. "
                       "Sport: SA School Sports rankings 2026, matched by name. Ranks use the 2025 pass rate for schools with 20 or more candidates."}), pt(o["lon"], o["lat"])
    n = load(d, "x/news.json")
    if n:
        ci = {c: i for i, c in enumerate(n["cols"])}
        for r in n["rows"]:
            g = lambda k: r[ci[k]]
            yield "x_news", clean({"name": g("title"), "detail": f"Government news · {g('date')} · {g('place') or ''}", "date": g("date"),
                                   "rgb": C((180, 90, 200)), "a": 225, "r": 5, "url": g("url"),
                                   "rows": rows(("Date", g("date")), ("Place", g("place")), ("Names", g("n_places") and g("n_places") > 1 and f"{g('n_places')} places")),
                                   "src": "South African Government (gov.za media statements) and SAnews. Headline, date and link only. Pinned to the place the statement names; "
                                          "matching is automatic, so a person or business sharing a town's name can land in the wrong place."}), pt(g("lon"), g("lat"))


def more(load, d):
    yield from v71(load, d)
    yield from schools(load, d)


# ------------------------------------------------------------------ v86: round 2 (records, Wikidata, GBIF, 2024 vote)
RAMP5 = [(255, 247, 214), (254, 206, 120), (245, 140, 50), (200, 70, 40), (120, 30, 50)]
R2WIKC = [(90, 170, 120), (230, 120, 60), (200, 90, 200), (60, 150, 230), (120, 190, 90), (150, 150, 160)]
R2WIKN = {"settle": "Towns and suburbs", "history": "History and heritage", "leisure": "Leisure and stay", "service": "Schools, clinics, works",
          "nature": "Hills, rivers, nature", "other": "Other"}
PARTY_HEX = {"ANC": "2e9e4f", "DA": "2f78d6", "MK": "c9a227", "IFP": "d9483b", "EFF": "9b2a52", "PA": "9d6ad6", "ActionSA": "38b2a3", "Other": "7d8b97"}
PARTY_SHORT = {"AFRICAN NATIONAL CONGRESS": "ANC", "DEMOCRATIC ALLIANCE": "DA", "ECONOMIC FREEDOM FIGHTERS": "EFF", "INKATHA FREEDOM PARTY": "IFP",
               "UMKHONTO WESIZWE": "MK", "ACTIONSA": "ActionSA", "PATRIOTIC ALLIANCE": "PA"}


def ramp(v, b):
    k = 0
    while k < len(b) and v >= b[k]:
        k += 1
    return RAMP5[k]


def party_rgb(name):
    s = PARTY_SHORT.get((name or "").upper().replace(" PARTY", "") if (name or "").upper() not in PARTY_SHORT else name.upper(), "Other")
    return int(PARTY_HEX.get(s, PARTY_HEX["Other"]), 16), s


def rec_value(r):
    v, u = r["value"], r["unit"]
    if u == "first unit":
        return str(v), "first unit ran"
    if u == "R":
        return f"R {n0(v)}", ""
    return (n0(v) if isinstance(v, int) or float(v).is_integer() else n1(v)), u


R2F = {"pop_est": ("People", ""), "density_per_km2": ("People per km²", ""), "margin_2026_pct": ("2026 winning margin", " points"),
       "unemployment_rate_pct": ("Unemployment (Census 2011)", "%"), "adults20_matric_or_higher_pct": ("Adults with matric (Census 2011)", "%"),
       "pvout_kwh_kwp_yr": ("Solar yield", " kWh/kWp"), "rain_normal_mm": ("Rain in a normal year", " mm"), "t_normal_c": ("Average temperature", " °C"),
       "elev_m": ("Height above sea level", " m"), "murder_per100k": ("Murders per 100 000 (estimated from SAPS precinct figures)", ""),
       "plot_value_median": ("Median plot value (rolls)", "R"), "plot_rpm2_median": ("Median value per m² (rolls)", "R"),
       "substation_km": ("To the nearest substation", " km"), "hospital_km": ("To the nearest hospital", " km"), "cell_mast_km": ("To the nearest cell mast", " km"),
       "winner_2026_pct": ("2026 winner's share", "%"), "turnout_2026_pct": ("2026 turnout", "%"), "pop_growth_1975_2020_pct": ("Growth in people, 1975 to 2020", "%")}


def r2_fv(k, v):
    u = R2F[k][1]
    if v is None:
        return "–"
    if u == "R":
        return f"R {n0(v)}"
    return (n0(round(v)) if abs(v) >= 100 else n1(v)) + u


def ward_r2(r2w, wid, win2026=None):
    """2024 national vote and rank card rows for a 2026 ward (shown on ward cards and the 2024 vote layer)."""
    w = r2w["w"].get(str(wid)) if r2w else None
    if not w:
        return None, None
    out = []
    e = w[2]
    if e and e[4]:
        v = e[1] or 1
        out.append(("2024 national ballot", f"{n0(e[1])} valid votes" + (f" · {e[3]:.1f}% turnout" if e[3] is not None else "")))
        for i in range(0, len(e[4]), 2):
            out.append(("  " + title(r2w["P"][e[4][i]]), f"{100 * e[4][i + 1] / v:.1f}% · {n0(e[4][i + 1])}"))
        if e[5]:
            out.append(("  Other parties", f"{100 * e[5] / v:.1f}% · {n0(e[5])}"))
        w24 = r2w["P"][e[4][0]]
        if win2026:
            same = title(win2026) == title(w24) or party_rgb(win2026)[1] == party_rgb(w24)[1] != "Other"
            out.append(("2026 council vote", "Same party won here" if same else f"{title(win2026)} won here"))
    L = [(k, w[0][i], w[1][i]) for i, k in enumerate(r2w["F"]) if w[0][i] is not None and k in R2F]
    if L:
        top = sorted(L, key=lambda x: -abs(x[1] - 50))[:3]
        out.append(("Rank card", f"{len(L)} measures against every ward · stands out for " + ", ".join(R2F[k][0].split(" (")[0].lower() for k, _, _ in top)))
        for k, pct, val in L:
            out.append(("  " + R2F[k][0], f"{r2_fv(k, val)} · {'higher than ' + str(pct) if pct >= 50 else 'lower than ' + str(100 - pct)}% of wards"))
    return e, out


def r2(load, d):
    j = load(d, "x/r2.json")
    if j:
        for r in j["rec"]:
            v, u = rec_value(r)
            yield "x_rec", clean({"name": r["title"], "label": r["title"].split(" (")[0], "detail": f"South African record · {r['detail']}",
                                  "rgb": C((245, 190, 40)), "a": 240, "lrgb": C((20, 20, 20)), "r": 7,
                                  "rows": rows(("Record", f"{v} {u}".strip()), ("Where", r["detail"]),
                                               ("Note", "Worked out from the map's own data, so it is only as good as that data. Plot values are roll medians, mixed roll years.")),
                                  "src": r.get("source")}), pt(r["lon"], r["lat"])
    p = load(d, "x/r2p.json")
    if p:
        for r in p["R"]:
            k = r[5] if isinstance(r[5], int) and r[5] < len(p["K"]) else len(p["K"]) - 1
            cat = p["K"][k]
            yield "x_wiki", clean({"name": r[2], "detail": f"{R2WIKN.get(cat, 'Place')} · Wikidata" + (f" · {r[3]}" if r[3] else ""),
                                   "rgb": C(R2WIKC[k] if k < len(R2WIKC) else R2WIKC[5]), "a": 235 if r[7] else 170, "r": 4 if r[7] else 2.8,
                                   "minz": 6 if r[7] else 9, f"f_{cat}": 1,
                                   "rows": rows(("Type", r[4]), ("Wikipedia", r[7] and r[7].replace("_", " ")), ("Wikidata", r[6] and f"Q{r[6]}")),
                                   "url": f"https://en.wikipedia.org/wiki/{r[7]}" if r[7] else (f"https://www.wikidata.org/wiki/Q{r[6]}" if r[6] else None),
                                   "src": "Wikidata (CC0). Positions and descriptions are crowd-sourced."}), pt(r[0], r[1])
    g = load(d, "x/r2g.json")
    if g:
        D = g["deg"]
        for r in g["C"]:
            x, y, n, tr, ts, top = r
            sp = []
            for i in range(0, len(top), 2):
                s = g["S"].get(str(top[i]), [str(top[i])])
                sp.append((title(s[1]) + f" ({s[0]})" if len(s) > 1 and s[1] else s[0]) + f": {n0(top[i + 1])}")
            ns = lambda v: f"{abs(v):.2f}° {'S' if v < 0 else 'N'}"
            geo = f"POLYGON(({x} {y},{x + D} {y},{x + D} {y + D},{x} {y + D},{x} {y}))"
            yield "x_gbif", clean({"name": f"{n0(n)} records", "detail": f"Wildlife sightings · 25 km cell · {ns(y)}, {x:.2f}° E",
                                   "rgb": C(ramp(n, [1000, 3000, 10000, 30000])), "rgb_thr": C(ramp(ts, [5, 15, 30, 60])), "a": 150 if n else 30,
                                   "lrgb": C((10, 15, 25)), "la": 120, "w": 0.5,
                                   "rows": rows(("Threatened species seen", f"{n0(ts)}{'+' if ts >= 300 else ''} (IUCN CR, EN or VU)" if ts else "none recorded"),
                                                ("Threatened records", tr and n0(tr)), ("Most recorded threatened species", "; ".join(sp))),
                                   "url": "https://www.gbif.org/occurrence/search?country=ZA&has_geospatial_issue=false&geometry=" + geo.replace(" ", "%20").replace(",", "%2C").replace("(", "%28").replace(")", "%29"),
                                   "src": g.get("credit", "GBIF.org") + ". Counts show where people record wildlife as much as where it lives. Cite GBIF.org."}), \
                {"type": "Polygon", "coordinates": [[[x, y], [x + D, y], [x + D, y + D], [x, y + D], [x, y]]]}
    w = load(d, "x/r2w.json")
    wards = load(d, "wards.json")
    if w and wards:
        for q, geo in feats(wards):
            e, out = ward_r2(w, q.get("id"), q.get("w"))
            if not e or not e[4]:
                continue
            win = w["P"][e[4][0]]
            rgb, short = party_rgb(win)
            share = e[4][1] / (e[1] or 1)
            chg = q.get("w") and party_rgb(q["w"])[1] != short and title(q["w"]).replace(" Party", "") != title(win).replace(" Party", "")
            t = e[3] or 0
            yield "x_npe", clean({"name": f"Ward {q.get('no')}, {q.get('m')}", "detail": f"2024 national vote · {title(win)} won · {n0(e[0])} registered",
                                  "rgb": rgb, "a": round(90 + min(1, max(0, (share - 0.3) / 0.5)) * 150),
                                  "rgb_chg": rgb if chg else C((120, 130, 140)), "rgb_turn": C(ramp(t, [45, 55, 62, 70])),
                                  "lrgb": C((10, 15, 25)), "la": 150, "w": 0.6, "lminz": 8,
                                  "rows": "\n".join(f"{a}\t{b}" for a, b in out),
                                  "src": "Electoral Commission of South Africa, 2024 National and Provincial Elections, national ballot. Voting districts joined to 2026 wards."}), geo

    # plot values x turnout (website x:wvt): wards in thirds of median roll value and of turnout, BIV colours
    wv = load(d, "x/wardval.json")
    if wv and wards:
        BIV = [[(233, 233, 233), (172, 228, 228), (92, 200, 200)], [(223, 176, 214), (165, 173, 211), (86, 152, 185)],
               [(190, 100, 172), (140, 98, 170), (59, 73, 148)]]
        vs, ts = [], []
        for q, _ in feats(wards):
            v = wv["w"].get(str(q.get("id")))
            if v and q.get("reg") and q.get("t"):
                vs.append(v[2])
                ts.append(q["t"] / q["reg"])
        third = lambda a, f: sorted(a)[int(len(a) * f)]
        qv, qt = (third(vs, 1 / 3), third(vs, 2 / 3)), (third(ts, 1 / 3), third(ts, 2 / 3))
        names = ["lowest", "middle", "highest"]
        for q, geo in feats(wards):
            v = wv["w"].get(str(q.get("id")))
            if not v or not q.get("reg") or not q.get("t"):
                continue
            t = q["t"] / q["reg"]
            vi = 0 if v[2] < qv[0] else 1 if v[2] < qv[1] else 2
            ti = 0 if t < qt[0] else 1 if t < qt[1] else 2
            win = q.get("w")
            yield "x_wvt", clean({"name": f"Ward {q.get('no')}, {q.get('m')}",
                                  "detail": f"Values × turnout · median R {n0(v[2])} · turnout {t * 100:.0f}%",
                                  "rgb": C(BIV[vi][ti]), "a": 170, "rgb_lh": C(BIV[vi][ti]) if (vi, ti) == (0, 2) else C((120, 130, 140)),
                                  "lrgb": C((10, 15, 25)), "la": 160, "w": 0.6, "lminz": 8,
                                  "rows": rows(("Median plot value", f"R {n0(v[2])} ({n0(v[0])} valued plots)"), ("Turnout", f"{t * 100:.1f}%"),
                                               ("Winner", (f"{title(win)} {q['wv'] / q['t'] * 100:.1f}%" if win and q.get("wv") else None)),
                                               ("Group", f"{names[vi]} third for value, {names[ti]} third for turnout")),
                                  "src": "Values: municipal rolls joined to SG plots. Turnout: IEC LGE 2026."}), geo


# ------------------------------------------------------------------ freight (railways, corridors, hubs, pipelines, truck limits)
FRK = {"truck_stop": ("Truck stop", (255, 196, 40), "fcor"), "truck_parking": ("Truck parking", (240, 160, 60), "fcor"), "rest_area": ("Rest area", (160, 200, 90), "fcor"),
       "weighbridge": ("Weighbridge", (235, 70, 70), "fcor"), "count_site": ("Freight count site (NFD)", (220, 80, 200), "fcor"),
       "od_survey": ("Driver survey point (NFD)", (170, 110, 235), "fcor"), "border": ("Border post", (40, 200, 215), "hubs"),
       "port": ("Port or terminal", (40, 140, 240), "hubs"), "port_area": ("Port area", (40, 140, 240), "hubs"), "coal_terminal": ("Coal terminal", (110, 110, 110), "hubs"),
       "silo": ("Grain silo", (225, 190, 90), "hubs"), "logistics": ("Logistics or freight yard", (120, 200, 255), "hubs"),
       "warehouse": ("Large warehouse", (150, 170, 200), "hubs"), "depot": ("Depot or wholesaler", (160, 150, 225), "hubs"),
       "rail_yard": ("Rail yard", (230, 120, 50), "hubs"), "rail_freight_terminal": ("Rail freight terminal", (230, 120, 50), "hubs"),
       "pipe_node": ("Pipeline depot", (160, 80, 220), "pipe")}
FRMINZ = {"rest_area": 8, "warehouse": 10, "depot": 10, "truck_parking": 8}


def rail_col(p):
    st = p.get("st")
    if st in ("disused", "abandoned"):
        return (150, 150, 155)
    if st == "construction":
        return (250, 200, 80)
    if st == "preserved":
        return (170, 150, 200)
    if p.get("s") or p.get("u") == "industrial":
        return (175, 140, 115)
    if p.get("u") == "branch":
        return (215, 140, 80)
    return (230, 110, 45)


def freight(load, d):
    f = load(d, "x/frt.json")
    if f:
        for p, g in feats(f["rail"]):
            yield "x_rail", {"name": "Main line" if p.get("k") else "Railway", "detail": "Railway (national overview)", "rgb": C((230, 110, 45) if p.get("k") else (205, 150, 110)),
                             "la": 240 if p.get("k") else 200, "w": 2.6 if p.get("k") else 1.6, "_maxzoom": 8, "src": "© OpenStreetMap contributors (ODbL)"}, g
        for p, g in feats(f["cor"]):
            yield "x_fcor", clean({"name": p.get("n") or p.get("r"), "detail": "Freight corridor", "rgb": C((255, 70, 140)), "la": 120, "w": 4,
                                   "src": "Freight corridors as published by the Department of Transport and SANRAL."}), g
        for p, g in feats(f["coal"]):
            yield "x_fcor", clean({"name": p.get("r") or "Coal haul road", "detail": "Coal haul road · " + (p.get("st") or ""), "rgb": C((120, 80, 50) if p.get("st") == "Existing" else (160, 120, 90)),
                                   "la": 220 if p.get("st") == "Existing" else 150, "w": 2, "minz": 7,
                                   "rows": rows(("Road", p.get("d")), ("Surface", p.get("s")), ("Status", p.get("st"))), "src": "Mpumalanga coal haul road network."}), g
        for p, g in feats(f["pipe"]):
            s = (p.get("s") or p.get("n") or "")
            c = (185, 95, 240) if "gas" in s else (140, 70, 200) if any(k in s for k in ("oil", "fuel", "hydrocarb", "petrol", "diesel")) else \
                (150, 120, 90) if any(k in s for k in ("slurry", "slime", "tail")) else (170, 150, 140)
            yield "x_pipe", clean({"name": (s or "Pipeline").capitalize() + " pipeline", "detail": "Pipeline", "rgb": C(c), "la": 235 if c != (170, 150, 140) else 150, "w": 2,
                                   "src": "© OpenStreetMap contributors (ODbL)"}), g
        for p, g in feats(f["gas"]):
            yield "x_pipe", {"name": p.get("n") or "Gas corridor", "detail": "Strategic gas pipeline corridor", "rgb": C((185, 95, 240)), "a": 18, "la": 140, "w": 1, "dash": 1,
                             "src": "DFFE strategic gas pipeline corridors."}, g
        for r in f["pts"]:
            k = FRK.get(r[2])
            if not k:
                continue
            x = r[4] or {}
            big = r[2] in ("port", "border", "coal_terminal")
            small = r[2] in ("warehouse", "rest_area")
            yield "x_" + k[2], clean({"name": r[3] or k[0], "label": (r[3] or "")[:34], "detail": k[0], "rgb": C(k[1]), "a": 235, "r": 6 if big else 3 if small else 4.5,
                                      "minz": FRMINZ.get(r[2]), "labelz": 10,
                                      "rows": rows(*[(kk.replace("_", " "), ", ".join(map(str, v)) if isinstance(v, list) else v) for kk, v in list(x.items())[:8]]),
                                      "src": "© OpenStreetMap contributors (ODbL), SARS border posts, Transnet ports and CSIR national freight databank."}), pt(r[0], r[1])
    fr = load(d, "x/frt_rail.json")
    for p, g in feats(fr):
        yield "x_rail", clean({"name": p.get("n") or "Railway", "detail": " · ".join(x for x in ("Railway", p.get("u") and p["u"] + " line", p.get("st"), p.get("o"),
                                                                                           p.get("g") and f"{p['g']} mm gauge", p.get("e") and "electrified") if x),
                               "rgb": C(rail_col(p)), "la": 230, "w": 1.2 if (p.get("s") or p.get("u") == "industrial") else 2 if p.get("u") == "branch" else 2.8,
                               "dash": 1 if p.get("st") else None, "_minzoom": 9, "src": "© OpenStreetMap contributors (ODbL)"}), g
    tr = load(d, "x/frt_tr.json")
    for p, g in feats(tr):
        h = p.get("hgv")
        c = (235, 50, 50) if h == "no" else (245, 150, 40) if h and h != "designated" else (60, 190, 90) if h == "designated" else (250, 210, 60)
        yield "x_trule", clean({"name": p.get("n") or (p.get("hw") or "road").replace("_", " "), "detail": "Truck limit",
                                "rgb": C(c), "la": 230, "w": 3.5, "minz": 10, "_minzoom": 9,
                                "rows": rows(("Trucks", h), ("Height limit", p.get("h") and f"{p['h']} m"), ("Weight limit", p.get("w") and f"{p['w']} t"),
                                             ("Length limit", p.get("l") and f"{p['l']} m"), ("Axle load", p.get("a") and f"{p['a']} t"), ("Road", p.get("hw"))),
                                "src": "© OpenStreetMap contributors (ODbL)."}), g


# ------------------------------------------------------------------ year slider ("Through the years")
TLFC = {"coal": (170, 120, 90), "gas": (240, 160, 60), "hydro": (60, 140, 230), "oil": (210, 80, 80), "solar": (250, 210, 60), "wind": (80, 200, 190)}
TLOK = {"operating", "retired", "mothballed"}
TBI = {"Transkei": 1976, "Bophuthatswana": 1977, "Venda": 1979, "Ciskei": 1981}


def years(load, d):
    t = load(d, "x/tl.json")
    if not t:
        return
    units = [dict(c=(r[0], r[1]), f=r[2], p=r[3], u=r[4], mw=r[5] or 0, st=r[6], y0=r[7], y1=r[8]) for r in t["pu"] if r[7] is not None and r[6] in TLOK]
    plants = {}
    for u in units:
        plants.setdefault(u["p"], []).append(u)
    for name, us in plants.items():
        # one feature per stretch of years with the same units running, so the slider shows MW running that year
        cuts = sorted({u["y0"] for u in us} | {u["y1"] for u in us if u["y1"] is not None})
        us.sort(key=lambda u: u["y0"])
        hist = "; ".join(f"{u['u']} {n0(u['mw'])} MW {u['y0']}" + (f"–{u['y1']}" if u["y1"] else " on") for u in us)
        for i, a in enumerate(cuts):
            b = cuts[i + 1] if i + 1 < len(cuts) else None
            run = [u for u in us if u["y0"] <= a and (u["y1"] is None or u["y1"] > a)]
            mw = sum(u["mw"] for u in run)
            if not run or mw <= 0:
                continue
            f = us[0]["f"]
            yield "x_tl", clean({"name": name, "detail": f"Power station · {f} · {n0(mw)} MW running from {a}", "grp": "p", "y0": a, "y1": b, "mw": mw,
                                 "rgb": C(TLFC.get(f, (180, 180, 180))), "a": 220, "r": round(max(3, min(26, math.sqrt(mw) / 2.4)), 1),
                                 "rows": rows(("Running", f"{n0(mw)} MW, {len(run)} of {len(us)} units"), ("Units", hist)),
                                 "src": "Global Energy Monitor, Global Integrated Power Tracker (2026). Units with a known start year."}), pt(*us[0]["c"])
    for r in t["ren"]:
        k = "wind" if r[2] == "w" else "solar"
        y, q, mw, old = r[3], r[4], r[5], r[6]
        yield "x_tl", clean({"name": ("Wind farm" if k == "wind" else "Solar installation"), "detail": "Already there in late 2017" if old else f"First seen {y} Q{q}",
                             "grp": "r", "y0": max(2017, y or 2017), "rgb": C(TLFC[k]), "a": 220, "r": round(max(2.5, min(12, math.sqrt(mw or 0.5) * 1.2)), 1),
                             "rows": rows(("Size", mw and f"about {n1(mw)} MW")),
                             "src": "Global Renewables Watch (Microsoft, Planet, The Nature Conservancy), detections 2017 to 2024. Small rooftop systems are mostly missed."}), pt(r[0], r[1])
    b = t["b"]
    for p, g in feats(b["p1910"]):
        yield "x_tl", {"name": p.get("name"), "label": p.get("name"), "detail": "Province, 1910 to 1994", "grp": "x", "y0": 1910, "y1": 1994,
                       "rgb": C((230, 200, 120)), "a": 0, "la": 230, "w": 2.2, "src": "Historical boundaries (1910 Union provinces)."}, g
    for p, g in feats(b["tbvc"]):
        s = p.get("state")
        y = int(str(p.get("cession_date") or p.get("independence") or "1976")[:4])
        yield "x_tl", clean({"name": s, "label": s, "detail": f"TBVC state · {p.get('independence', '')} to {p.get('ended', '')}", "grp": "x",
                             "y0": max(TBI.get(s, 1976), y), "y1": 1994, "rgb": C((230, 120, 60)), "a": 90, "lrgb": C((240, 140, 70)), "la": 230, "w": 1.4,
                             "rows": rows(("Part added", str(p.get("cession_date") or "")[:10]), ("Legal basis", p.get("descrip")),
                                          ("People in 2022 (today's area)", n0(t["meta"].get("tbvc_people", {}).get(s))),
                                          ("Note", "Declared independent by the apartheid government, never recognised by other countries, and reincorporated on 27 April 1994.")),
                             "src": "Historical boundaries of the TBVC states (proclamations)."}), g
    for p, g in feats(b["p1994"]):
        yield "x_tl", {"name": p.get("name"), "label": p.get("name"), "detail": "Province from 1994", "grp": "x", "y0": 1994,
                       "rgb": C((230, 200, 120)), "a": 0, "la": 230, "w": 2.2, "src": "1994 provincial boundaries."}, g


# ------------------------------------------------------------------ the `extras` data pack (small JSON the app reads once)
def extras(load, d):
    out = {}
    j = load(d, "x/r2.json")
    if j:
        out["facts"] = j["facts"]
        out["p100"] = j["p100"]
        out["records"] = [{"title": r["title"], "lon": r["lon"], "lat": r["lat"], "value": " ".join(rec_value(r)).strip(), "detail": r["detail"]} for r in j["rec"]]
    t = load(d, "x/tl.json")
    if t:
        out["timeline"] = {"natl": t["natl"], "mwyr": t["mwyr"], "built_years": t["meta"]["built"]["years"], "projected": t["meta"]["built"]["projected"]}
    n = load(d, "x/news.json")
    if n:
        out["news_by_muni"] = {k: [{"url": x[0], "date": x[1], "title": x[2], "place": x[3]} for x in v[:8]] for k, v in n["mun"].items()}
        out["news_span"] = [n.get("from"), n.get("to")]
    return out
