#!/usr/bin/env python3
"""Phase 1.2 lift check: counts only, never prints generated code.

usage: tools/check_lift.py SWITCHES_TSV [BASELINE_SUMMARY_JSON]

SWITCHES_TSV is GtaQuery's `switches:` export (site<TAB>target,target,...).
Reports translation totals, untranslatable instructions per function, unresolved
stubs, and how many Ghidra switch arms exist as labels in generated/gen.
"""
import bisect
import json
import re
import sys
import tomllib
from collections import Counter, defaultdict
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
XBR = REPO / "vendor/xboxrecomp/tools"
GEN = REPO / "generated/gen"


def h(v):
    return int(v, 16) if isinstance(v, str) else v


def main():
    switches = Path(sys.argv[1])
    base = json.load(open(sys.argv[2])) if len(sys.argv) > 2 else None
    s = json.load(open(XBR / "recomp/output/summary.json"))
    fj = json.load(open(XBR / "disasm/output/functions.json"))
    fj = fj if isinstance(fj, list) else fj.get("functions", [])
    lift = tomllib.load(open(REPO / "analysis/54540082.toml", "rb"))["lift"]

    def row(k):
        b = f"  (was {base[k]})" if base and base.get(k) != s.get(k) else ""
        print(f"{k:18s} {s.get(k)}{b}")

    for k in ("total", "translated", "failed", "total_lines", "unresolved_stubs"):
        row(k)

    starts = {h(f["start"]) for f in fj}
    print(f"seeds present      {sum(a in starts for a in lift['seed_functions'])}/{len(lift['seed_functions'])}")
    print(f"not_functions gone {sum(a not in starts for a in lift['not_functions'])}/{len(lift['not_functions'])}")

    funcs = sorted((h(f["start"]), f) for f in fj)
    keys = [a for a, _ in funcs]
    agg = defaultdict(Counter)
    for mnem, sites in s["unimplemented"].items():
        for a in sites:
            st, f = funcs[bisect.bisect_right(keys, a) - 1]
            agg[(st, f.get("section"))][mnem] += 1
    print(f"untranslatable     {sum(sum(c.values()) for c in agg.values())} in {len(agg)} functions")
    for (st, sec), c in sorted(agg.items()):
        print(f"    0x{st:08X} {sec:6s} {dict(c)}")
    unres = GEN / "recomp_stubs_unresolved.c"
    if unres.exists():
        print("unresolved targets", sorted(set(re.findall(r"sub_[0-9A-Fa-f]{8}", unres.read_text()))))

    label = re.compile(rb"^loc_([0-9A-Fa-f]{8}):", re.M)
    locs = set()
    for p in GEN.glob("recomp_0*.c"):
        locs.update(int(m, 16) for m in label.findall(p.read_bytes()))
    total = missing = 0
    gaps = []
    for line in open(switches):
        site, tg = line.rstrip("\n").split("\t")
        ts = [int(t, 16) for t in tg.split(",") if not t.startswith("EXTERNAL")]
        if len(ts) < 2:          # jmp [slot] through a pointer, not a switch
            continue
        m = [t for t in ts if t not in locs and t not in starts]
        total += len(ts)
        missing += len(m)
        if m:
            gaps.append(f"{site}:{len(m)}/{len(ts)}")
    print(f"switch arms        {total - missing}/{total} lifted as labels; sites with gaps: {len(gaps)} {gaps[:10]}")


if __name__ == "__main__":
    main()
