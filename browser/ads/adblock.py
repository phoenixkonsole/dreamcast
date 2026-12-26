#!/usr/bin/env python3
"""Makes ads.bin, what the ad blocker of the browser refuses to load.
(c) 2026 Pascal Papara, GPL v2

    browser/ads/adblock.py easylist.txt easyprivacy.txt top-1m.csv

Lists: https://easylist.to (CC BY-SA 3.0), top-1m.csv: https://tranco-list.eu.
Only domains that belong to one of the first 300,000 sites get in, the rest
costs memory and is hardly ever met. The file holds FNV-1a numbers of
"domain" and of "domain/start/of/path", sorted, for a binary search.
"""
import re, struct, sys
from pathlib import Path

RANKS = 300_000

def fnv(s):
    h = 0x811C9DC5
    for c in s.encode():
        h = (h ^ c) * 0x01000193 & 0xFFFFFFFF
    return h

def whole(options):
    """Is the rule about anything a page loads from there?"""
    kinds = set((options or "").split(",")) - {"", "third-party", "important"}
    return not kinds or bool(kinds & {"script", "image", "subdocument", "xmlhttprequest"})

def main(lists, ranking):
    top = set()
    for line in open(ranking):
        rank, name = line.strip().split(",")
        if int(rank) > RANKS:
            break
        top.add(name)
    def known(d):
        p = d.split(".")
        return any(".".join(p[i:]) in top for i in range(len(p) - 1))
    # these two are in EasyList only for certain sites or kinds
    domains, paths, allowed = {"doubleclick.net", "googlesyndication.com"}, set(), set()
    for f in lists:
        for line in open(f, encoding="utf-8"):
            line = line.strip()
            if m := re.fullmatch(r"@@\|\|([a-z0-9.-]+)\^?", line):
                allowed.add(m[1])
            elif (m := re.fullmatch(r"\|\|([a-z0-9.-]+\.[a-z0-9-]+)\^(?:\$([a-z,-]+))?", line)) and whole(m[2]):
                domains.add(m[1])
            elif m := re.fullmatch(r"\|\|([a-z0-9.-]+)(/[^*$^|]{2,})(\$third-party)?", line):
                paths.add((m[1], m[2]))
    domains = {d for d in domains - allowed if known(d)}
    # a domain below another one that is refused adds nothing
    domains = {d for d in domains if not any(".".join(d.split(".")[i:]) in domains for i in range(1, d.count(".")))}
    paths = {d + p for d, p in paths if known(d) and d not in domains}
    a, b = (sorted({fnv(x) for x in s}) for s in (domains, paths))
    out = Path(__file__).with_name("ads.bin")
    out.write_bytes(b"ADB1" + struct.pack(f"<II{len(a) + len(b)}I", len(a), len(b), *a, *b))
    print(len(a), "domains,", len(b), "paths,", out.stat().st_size, "bytes")

main(sys.argv[1:-1], sys.argv[-1])
