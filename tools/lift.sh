#!/bin/sh
# Phase 1.1: run the xboxrecomp pipeline on the locked 54540082 XBE.
# Usage: tools/lift.sh /path/to/dump/default.xbe
# Everything game-derived goes to generated/ (gitignored) or vendor/xboxrecomp/tools/*/output (ignored upstream).
set -eu

REPO=$(cd "$(dirname "$0")/.." && pwd)
SRC=${1:?usage: tools/lift.sh /path/to/default.xbe}
LOCK=$(python3 -I -c 'import sys,tomllib; print(tomllib.load(open(sys.argv[1],"rb"))["xbe"]["sha256"])' "$REPO/analysis/54540082.toml")
XBR="$REPO/vendor/xboxrecomp"
GEN="$REPO/generated"
XBE="$GEN/xbe/default.xbe"
LOG="$GEN/logs"

# 0. Refuse anything but the locked XBE.
got=$(sha256sum "$SRC" | cut -d' ' -f1)
[ "$got" = "$LOCK" ] || { echo "refusing: $SRC sha256 $got != locked $LOCK" >&2; exit 1; }
mkdir -p "$GEN/xbe" "$GEN/names" "$GEN/lift" "$LOG"
[ -f "$XBE" ] || { cp "$SRC" "$XBE"; chmod a-w "$XBE"; }

# Phase 1.2 fixes from analysis/54540082.toml [lift] -> xboxrecomp seed file.
python3 -I - "$REPO/analysis/54540082.toml" "$GEN/lift/seeds.json" <<'EOF'
import json, sys, tomllib
lift = tomllib.load(open(sys.argv[1], "rb"))["lift"]
seeds = [{"start": f"0x{a:08X}", "note": "54540082.toml [lift].seed_functions"} for a in lift["seed_functions"]]
seeds += [{"start": f"0x{a:08X}", "not_function": True, "note": "54540082.toml [lift].not_functions"} for a in lift["not_functions"]]
json.dump(seeds, open(sys.argv[2], "w"), indent=1)
EOF
# Phase 1.3: hand-written guest functions from [runtime].manual_functions.
python3 -I -c 'import json, sys, tomllib; json.dump([f"0x{a:08X}" for a in tomllib.load(open(sys.argv[1], "rb"))["runtime"]["manual_functions"]], open(sys.argv[2], "w"))' \
    "$REPO/analysis/54540082.toml" "$GEN/lift/manual.json"

cd "$XBR"
# 1. Parse (the analysis JSON must sit beside the XBE for step 2).
python3 -m tools.xbe_parser "$XBE" --json "$GEN/xbe/default_analysis.json" > "$LOG/01_parse.log" 2>&1
# 2. Disassemble .text + the XDK library code sections. .rdata and DOLBY are flagged executable but are data / DSP code.
python3 -m tools.disasm "$XBE" --text-only --extra-sections D3DX,DSOUND,WMADEC,XMV,XGRPH,D3D,XPP \
    --seed-functions "$GEN/lift/seeds.json" -v --force > "$LOG/02_disasm.log" 2>&1
# 3. Classify library functions.
python3 -m tools.func_id "$XBE" -v > "$LOG/03_func_id.log" 2>&1
# 3b. Virtual methods reached only through a vtable, which the sweep folded into the function before
#     them (Phase 1 gate: GetTaskType-style slots 0x61154 / 0x7959F had no dispatch entry). func_id's
#     vtable scan finds them; tools/vtable_seeds.py keeps only the ones that are safe to split at, as a
#     separate machine-generated seed file. Then disassemble and classify again with both seed files.
#     Switch arms count as jumps there; SWITCHES adds Ghidra's export to the engine's measured tables.
#     (analysis/switches.tsv: Ghidra's switch tables, addresses only, exported in Phase 0.)
SWITCHES=${SWITCHES:-$REPO/analysis/switches.tsv}
PYTHONPATH="$XBR" python3 "$REPO/tools/vtable_seeds.py" "$XBE" "$GEN/xbe/default_analysis.json" \
    "$REPO/analysis/54540082.toml" "$GEN/lift/vtable_seeds.json" $( [ -f "$SWITCHES" ] && echo "$SWITCHES" ) \
    > "$LOG/03b_vtable_seeds.log" 2>&1
python3 -m tools.disasm "$XBE" --text-only --extra-sections D3DX,DSOUND,WMADEC,XMV,XGRPH,D3D,XPP \
    --seed-functions "$GEN/lift/seeds.json" --seed-functions "$GEN/lift/vtable_seeds.json" -v --force \
    > "$LOG/02b_disasm_vtable.log" 2>&1
python3 -m tools.func_id "$XBE" -v > "$LOG/03c_func_id.log" 2>&1
# 4. Recover calling conventions (the lifter falls back to cdecl/0 params without it).
python3 -m tools.abi_analysis "$XBE" -v > "$LOG/04_abi.log" 2>&1
# 5. Names: XbSymbolDatabase XDK functions + analysis/54540082.toml function symbols (ours win).
#    XBSYMDB defaults to analysis/xbsymdb.txt, the CLI output produced in Phase 0.2 (names and
#    addresses only); regenerate it with ghidra-xbe's XbSymbolDatabaseCLI.
XBSYMDB=${XBSYMDB:-$REPO/analysis/xbsymdb.txt}
python3 -I - "$XBSYMDB" "$REPO/analysis/54540082.toml" "$GEN/names/names.json" <<'EOF'
import json, re, sys, tomllib
names = {}
for line in open(sys.argv[1]):
    m = re.match(r"(\w+?)__(\w+) = 0x([0-9a-fA-F]+)", line.strip())
    if m: names[f"0x{int(m.group(3),16):08x}"] = f"{m.group(1)}_{m.group(2)}"
for s in tomllib.load(open(sys.argv[2], "rb"))["symbols"]:
    if s["kind"] == "func": names[f"0x{s['addr']:08x}"] = s["name"].replace("::", "__")
json.dump(names, open(sys.argv[3], "w"), indent=0, sort_keys=True)
EOF
python3 tools/ghidra_naming/merge_names.py --names-json "$GEN/names/names.json" --apply > "$LOG/04b_names.log" 2>&1
# 6. Lift to C. --split 250 keeps translation units near 100 MB (1000 has OOM-killed 15 GB machines).
#    Start from an empty gen dir: recomp does not delete files a previous run wrote (e.g. a stale stubs file).
#    Wrappers: a src/ file that declares "extern void sub_X_gen(void);" and defines sub_X gets the
#    lifted body as sub_X_gen, and every call reaches its sub_X (the lifter scans the sources for these).
#    No --back-edge-yield: it was only needed under the toolkit's DISPATCH gate, which this title no
#    longer turns on (src/main.c).
rm -rf "$GEN/gen"
cat "$REPO"/src/*.c > "$GEN/lift/hand_written.c"
python3 -m tools.recomp "$XBE" --all --split 250 --gen-dir "$GEN/gen" \
    --game-name "GTA San Andreas (54540082)" --manual-functions "$GEN/lift/manual.json" \
    --exclude-manual "$GEN/lift/hand_written.c" > "$LOG/05_recomp.log" 2>&1
echo "lift done: $(ls "$GEN/gen" | wc -l) files in $GEN/gen"
