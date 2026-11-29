#!/usr/bin/env python3
"""Add the website's round 4 municipality rows (r4Muni: Treasury finances, deprivation 2022, economic complexity)
to the app's municipality cards.

    python3 add_r4_muni.py WEB_DATA CARDS_M.json

WEB_DATA is the website's data/ folder (x/r4mun.json from grid-of-sa/round4/map/). CARDS_M.json (cards-m.json from
build_cards.py) is changed in place: the blocks go after "More details", before the news and actions, as on the website.
Running it twice replaces the earlier rows. Officials' names and contacts are not in r4mun.json.
"""
import json, os, sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "webpack"))
import web_r4  # noqa: E402
from build_cards import load  # noqa: E402


def main():
    web, path = sys.argv[1:3]
    mun = load(web, "x/r4mun.json")
    cards = json.load(open(path, encoding="utf-8"))
    n = 0
    for code, blocks in cards.items():
        if not isinstance(blocks, list) or code not in mun:
            continue
        blocks[:] = [b for b in blocks if not b.get("r4")]
        add = web_r4.muni_blocks(mun[code])
        for b in add:
            b["r4"] = 1
        at = next((i for i, b in enumerate(blocks) if b.get("t") in ("news", "acts")), len(blocks))
        blocks[at:at] = add
        n += 1
    json.dump(cards, open(path, "w", encoding="utf-8"), ensure_ascii=False, separators=(",", ":"))
    print(f"r4 rows on {n} municipality cards")


if __name__ == "__main__":
    main()
