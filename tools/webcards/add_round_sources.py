#!/usr/bin/env python3
"""Add the website's Round 4 and Round 5 credit lines (patch_r4.py, patch_r5.py) to the app's sources.json, before
"Freight (Nov 2026)" as on the website. Running it twice replaces the earlier lines.

    python3 add_round_sources.py SOURCES.json
"""
import json, sys

R5 = ("Round 5 (Nov 2026)", "Municipal debt to Eskom and water boards, customer debt and national grants: National Treasury Municipal Money "
      "(monthly returns to March 2026). Census 2011 and 2022 by municipality: Stats SA via CSIR. Settlements with population 1996-2021 and "
      "GVA 2021, and the Green Hydrogen Export Atlas: CSIR.")
R4 = ("Round 4 (Nov 2026)", "Cape Town substation capacity, building and land-use applications, new development areas and Koeberg zones: "
      "City of Cape Town open data. Siting constraints (SKA, radar, broadcast, airfields, protected farmland, bird and bat zones) and heritage "
      "grades: DFFE National Environmental Screening Tool. Geology, faults, dykes, mineral deposits and gold mine leases: Council for Geoscience. "
      "Municipal finances and audit outcomes: National Treasury Municipal Money. Deprivation index 2022, economic complexity, jobs and GVA by "
      "mesozone 2021, courts: CSIR. Climate risk and population projections (City of Tshwane pilot): CSIR Green Book 2.0. Businesses: Overture "
      "Maps Foundation places (CDLA-Permissive-2.0).")


def main():
    p = sys.argv[1]
    j = json.load(open(p, encoding="utf-8"))
    src = [s for s in j["sources"] if not (isinstance(s, list) and s and s[0] in (R4[0], R5[0]))]
    at = next((i for i, s in enumerate(src) if s and s[0].startswith("Freight")), len(src))
    src[at:at] = [list(R5), list(R4)]
    j["sources"] = src
    json.dump(j, open(p, "w", encoding="utf-8"), ensure_ascii=False, separators=(",", ":"))
    print("sources:", len(src))


if __name__ == "__main__":
    main()
