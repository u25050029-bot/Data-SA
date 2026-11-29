"""Roll street addresses for plot cards (website Version 102, fb102 rollAddr), as 24 JSON files for the desktop packs.

    python tools/webpack/build_raddr_pack.py grid-of-sa/parcels/parcel_values.csv.gz OUT_DIR

Writes OUT_DIR/raddr00.json .. raddr23.json, each {sg21: address}, keyed like the website: crc32(sg21) % 24.
The back-end serves them at /v1/data/raddrNN. The municipalities the website leaves out (FS184, NC064, NW396,
MP315, KZN223, LIM367) are skipped here too. Only the `address` column is read besides sg21 and muni; rows whose
address looks like a person's name (titles, "estate late") are dropped. POPIA: no owner names or ID numbers.
"""
import csv, gzip, json, os, re, sys, zlib

SKIP = {"FS184", "NC064", "NW396", "MP315", "KZN223", "LIM367"}
NAMEY = re.compile(r"\b(MR|MRS|MISS|ESTATE LATE|EST LATE|TRUSTEES?)\b\.? ", re.I)


def main(src, out):
    os.makedirs(out, exist_ok=True)
    shards = [dict() for _ in range(24)]
    n = dropped = 0
    csv.field_size_limit(1 << 24)
    with gzip.open(src, "rt", encoding="utf-8", newline="") as f:
        for r in csv.DictReader(f):
            sg, a = r["sg21"], (r.get("address") or "").strip()
            if len(sg) != 21 or not a or r["muni"] in SKIP:
                continue
            if NAMEY.search(a):
                dropped += 1
                continue
            shards[zlib.crc32(sg.encode()) % 24][sg] = re.sub(r"\s+", " ", a)
            n += 1
    for i, d in enumerate(shards):
        with open(os.path.join(out, "raddr%02d.json" % i), "w") as f:
            json.dump(d, f, separators=(",", ":"), ensure_ascii=False)
    print(n, "addresses,", dropped, "dropped as name-like")


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
