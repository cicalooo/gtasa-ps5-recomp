#!/usr/bin/env python3
"""Seed vtable-only methods that tools.disasm merged into a neighbour.

usage (from vendor/xboxrecomp, PYTHONPATH=.): python3 /path/to/tools/vtable_seeds.py XBE ANALYSIS_JSON TOML OUT_JSON [SWITCHES_TSV]

tools.disasm finds functions through calls, prologues and jumps. A virtual
method that is only ever reached through its vtable has none of those, so
when it sits right after another function's `ret` the sweep folds it into
that function (0x5FC5B..0x6115A is 1,272 instructions of such methods). The
lifter then has no entry for it, every virtual call to it is skipped with EAX
left as it was, and the title carries on with a garbage result: on the Phase 1
gate run CTask-style GetTaskType slots 0x61154 / 0x7959F were skipped 30,000
times, and after the Big Smoke cutscene that turned into wild virtual calls and
a stack run that overwrote 12.7 MB of guest memory.

func_id's vtable scanner already finds these (method "vtable_thunk"), but its
list is inference, and the disasm help warns against seeding it as is: an
address at an instruction boundary inside a real function clamps that
function's end. So every candidate must clear all of these gates:

  1. it is in an executable code section and not in [lift].not_functions;
  2. its vtable sits in .rdata/.data and at least half of its entries (and
     two or more) are functions the sweep already found -- func_id also
     takes switch tables and data arrays in code sections for vtables;
  3. it is not already a function start, and not a switch arm (a label);
  4. tools.disasm's own probe reads it as a function body;
  5. if it lies inside a function, the instruction ending at it is a ret or
     an unconditional jmp, after any int3/nop padding and MSVC switch tables,
     so nothing falls through into it; and
  6. no jump crosses it inside that function, in either direction, to a
     target that is not a function start -- switch arms included (engine
     tables, plus Ghidra's switch export when given as SWITCHES_TSV) -- so
     splitting there leaves no reachable code on the wrong side.

usage: ... XBE ANALYSIS_JSON TOML OUT_JSON [SWITCHES_TSV]
Prints counts only; writes a seed file in the format --seed-functions reads.
"""
import bisect
import json
import sys
import tomllib
from collections import Counter

from tools.disasm.engine import DisasmEngine
from tools.disasm.loader import DATA_SECTION_NAMES, load_image


def h(v):
    return int(v, 16) if isinstance(v, str) else v


def main():
    xbe, analysis, toml, out = sys.argv[1:5]
    switches_tsv = sys.argv[5] if len(sys.argv) > 5 else None
    lift = tomllib.load(open(toml, "rb"))["lift"]
    not_functions = set(lift["not_functions"])

    funcs = json.load(open("tools/disasm/output/functions.json"))
    funcs = funcs if isinstance(funcs, list) else funcs["functions"]
    bounds = sorted((h(f["start"]), h(f["end"])) for f in funcs)
    starts = [b[0] for b in bounds]
    start_set = set(starts)

    ident = json.load(open("tools/func_id/output/identified_functions.json"))
    vt_of = {h(f["start"]): h(f["vtable_addr"]) for f in ident
             if f.get("method") == "vtable_thunk" and f.get("vtable_addr")}
    cands = sorted(vt_of)

    jumps = [(h(x["from"]), h(x["to"])) for x in json.load(open("tools/disasm/output/xrefs.json"))
             if x["type"] in ("jump", "cond_jump")]

    img = load_image(xbe, analysis)
    eng = DisasmEngine(img)
    code = [s for s in img.sections if s.executable and s.name not in DATA_SECTION_NAMES]
    for s in code:
        eng.linear_sweep(s)
    eng.resync_jump_tables()  # switch tables become data, as in tools.disasm

    # Switch arms are jumps too, and xrefs.json does not hold them: without
    # them a split between a switch and its arms passed gate 5 (0x2A265B cut
    # 0x2A2580 off its arm 0x2A2716 and broke boot). Use the engine's measured
    # tables and, when given, Ghidra's switch export (site<TAB>target,...).
    arms = set()
    for disp, sites in eng._jt_sites.items():
        for t in eng.jump_table_entries(eng._jt_base.get(disp, disp)):
            arms.add(t)
            jumps.extend((s, t) for s, _ in sites)
    if switches_tsv:
        for line in open(switches_tsv):
            site, _, targets = line.strip().partition("\t")
            if site and targets:
                for t in targets.split(","):
                    if t.startswith("EXTERNAL:"):
                        continue  # Ghidra's placeholder for a target outside the image
                    arms.add(h(t))
                    jumps.append((h(site), h(t)))
    jumps.sort()
    jfrom = [j[0] for j in jumps]
    table_at_end = {end: start for start, end in eng.jump_tables.items()}
    # Byte index tables with no bound check the engine could read: their length
    # is unknown, but every byte must be an arm number of the dword table they
    # follow, so a span of such bytes from the table up to a candidate is table.
    open_byte_tables = []
    for t in eng.byte_tables:
        n = eng.index_table_length(t)
        if n:
            table_at_end.setdefault(t + n, t)
        else:
            dword = next((s for s, e in eng.jump_tables.items() if e == t), None)
            if dword is not None:
                open_byte_tables.append((t, (t - dword) // 4))
    open_byte_tables.sort()
    open_starts = [t for t, _ in open_byte_tables]
    by_end = {}
    for insn in eng.instructions.values():
        by_end.setdefault(insn.end_address, insn)

    def real_vtable(vt):
        """func_id also takes switch tables and data arrays in code sections
        for vtables (one in WMADEC had 0 of 4 known entries). A real one sits
        in .rdata/.data and is mostly methods the sweep already knows: the
        tables of 0x61154 and 0x7959F are 41 of 42 and 71 of 74 known."""
        home = img.get_section_at_va(vt)
        if home is None or home.name not in DATA_SECTION_NAMES:
            return False
        ents, p = [], vt
        while len(ents) < 1024:
            d = img.read_u32_at_va(p)
            if d is None or section_of(d) is None:
                break
            ents.append(d)
            p += 4
        known = sum(e in start_set for e in ents)
        return known >= 2 and 2 * known >= len(ents)

    def section_of(va):
        return next((s for s in code if s.virtual_addr <= va < s.virtual_addr + s.virtual_size), None)

    def after_terminator(va, lo):
        """Nothing falls through into va: the code before it ends in ret/jmp,
        possibly followed by int3/nop padding and MSVC switch tables (the
        dword arm table and the byte index table parked after it)."""
        sec = section_of(va)
        data = img.get_section_data(sec)
        base = sec.virtual_addr

        def skip_pad(p):
            while p > base and p not in by_end and data[p - 1 - base] in (0xCC, 0x90):
                p -= 1
            return p

        p = skip_pad(va)
        for _ in range(4):
            if p in by_end:
                return by_end[p].is_terminator  # ret, or a jmp (is_jump excludes jcc)
            if p in table_at_end:
                p = skip_pad(table_at_end[p])
                continue
            k = bisect.bisect_right(open_starts, p - 1) - 1
            if k >= 0:
                t, arms = open_byte_tables[k]
                if p - t <= 1024 and all(b < arms for b in data[t - base:p - base]):
                    p = skip_pad(t)
                    continue
            break
        # Tables the engine did not measure: a run of dwords pointing back into lo..va.
        n = 0
        while p - 4 >= max(lo, base):
            d = int.from_bytes(data[p - 4 - base:p - base], "little")
            if not lo <= d < va:
                break
            p -= 4
            n += 1
        if n < 2:
            return False
        p = skip_pad(p)
        return p in by_end and by_end[p].is_terminator

    def crossed(lo, x, hi, split):
        """A jump inside lo..hi crosses x and lands somewhere that is not a
        function start: splitting at x would cut that function in two."""
        i = bisect.bisect_left(jfrom, lo)
        while i < len(jumps) and jumps[i][0] < hi:
            f, t = jumps[i]
            if ((f < x <= t < hi) or (x <= f and lo <= t < x)) and t not in split:
                return True
            i += 1
        return False

    c = Counter()
    keep = []
    inside_of = {}
    for va in cands:
        if section_of(va) is None:
            c["not in a code section"] += 1
            continue
        if not real_vtable(vt_of[va]):
            c["vtable not in .rdata/.data or mostly unknown"] += 1
            continue
        if va in not_functions:
            c["listed in not_functions"] += 1
            continue
        if va in start_set:
            c["already a function"] += 1
            continue
        if va in arms:
            c["is a switch arm (a label, not a function)"] += 1
            continue
        if not eng.probes_as_function_body(va):
            c["probe failed"] += 1
            continue
        i = bisect.bisect_right(starts, va) - 1
        inside = i >= 0 and bounds[i][0] < va < bounds[i][1]
        if inside:
            if not after_terminator(va, bounds[i][0]):
                c["inside: falls through from code before it"] += 1
                continue
            inside_of[va] = bounds[i]
        else:
            c["kept: in a gap"] += 1
        keep.append(va)

    # Gate 5 to a fixpoint: a jump to another split point is a tail call, but
    # dropping a candidate turns jumps to it back into intra-function ones.
    while True:
        split = start_set | set(keep)
        drop = {va for va, (lo, hi) in inside_of.items() if va in split and crossed(lo, va, hi, split)}
        if not drop:
            break
        keep = [va for va in keep if va not in drop]
        c["inside: a jump crosses it"] += len(drop)
    c["kept: split after ret/jmp"] = sum(1 for va in keep if va in inside_of)

    for k, v in sorted(c.items()):
        print(f"  {k:44s} {v}")
    json.dump([{"start": f"0x{va:08X}", "note": "vtable_seeds.py: func_id vtable_thunk, gated"} for va in keep],
              open(out, "w"), indent=0)
    print(f"vtable seeds: {len(keep)} of {len(cands)} -> {out}")


if __name__ == "__main__":
    main()
