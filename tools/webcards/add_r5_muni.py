#!/usr/bin/env python3
"""Add the website's round 5 municipality rows (r5Muni: supplier debt with the Eskom trend, customer debt, grants, Census 2022 vs 2011)
to the app's municipality cards.

    python3 add_r5_muni.py WEB_DATA CARDS_M.json

WEB_DATA is the website's data/ folder (x/r5mun.json from grid-of-sa/round5/map/). CARDS_M.json (cards-m.json from
build_cards.py) is changed in place: the blocks go after the round 4 rows, before the news and actions, as on the website.
Running it twice replaces the earlier rows. r5mun.json holds Treasury and Census totals only, nothing personal.
"""
import json, os, sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "webpack"))
import web_r5  # noqa: E402
from build_cards import load  # noqa: E402


def main():
    web, path = sys.argv[1:3]
    mun = load(web, "x/r5mun.json")
    cards = json.load(open(path, encoding="utf-8"))
    n = 0
    for code, blocks in cards.items():
        if not isinstance(blocks, list) or code not in mun:
            continue
        blocks[:] = [b for b in blocks if not b.get("r5")]
        add = web_r5.muni_blocks(mun[code])
        for b in add:
            b["r5"] = 1
        at = next((i for i, b in enumerate(blocks) if b.get("t") in ("news", "acts")), len(blocks))
        blocks[at:at] = add
        n += 1
    json.dump(cards, open(path, "w", encoding="utf-8"), ensure_ascii=False, separators=(",", ":"))
    print(f"r5 rows on {n} municipality cards")


if __name__ == "__main__":
    main()
