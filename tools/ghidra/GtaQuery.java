// Headless query helper for the locked 54540082 XBE. Read-only.
// Args are "op:value" pairs, e.g.  summary  func:0x24ed38  xrefs:0x56b78c  str:timecyc  callees:0x24ed38  callers:0x24ed38
//@category GTASA
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.*;
import ghidra.program.model.mem.MemoryBlock;
import ghidra.program.model.symbol.*;

import java.util.*;

public class GtaQuery extends GhidraScript {

    private Address addr(String s) {
        return currentProgram.getAddressFactory().getDefaultAddressSpace().getAddress(Long.decode(s));
    }

    private String fdesc(Address a) {
        Function f = getFunctionContaining(a);
        return f == null ? "<no func>" : f.getName(true) + "@" + f.getEntryPoint();
    }

    @Override
    public void run() throws Exception {
        for (String arg : getScriptArgs()) {
            String[] kv = arg.split(":", 2);
            println("=== " + arg);
            switch (kv[0]) {
                case "summary" -> summary();
                case "func" -> func(addr(kv[1]));
                case "xrefs" -> xrefs(addr(kv[1]), 60);
                case "callers" -> { Function f = getFunctionAt(addr(kv[1])); if (f != null) for (Function c : f.getCallingFunctions(monitor)) println("  " + c.getName(true) + "@" + c.getEntryPoint()); }
                case "callees" -> { Function f = getFunctionContaining(addr(kv[1])); if (f != null) for (Function c : f.getCalledFunctions(monitor)) println("  " + c.getName(true) + "@" + c.getEntryPoint()); }
                case "str" -> str(kv[1]);
                case "wxrefs" -> {   // write references only, grouped by function
                    Map<String, Integer> m = new TreeMap<>();
                    for (Reference r : getReferencesTo(addr(kv[1]))) if (r.getReferenceType().isWrite()) m.merge(fdesc(r.getFromAddress()), 1, Integer::sum);
                    m.forEach((k, v) -> println("  " + k + " x" + v));
                    if (m.isEmpty()) println("  (none)");
                }
                case "decomp" -> {   // decompiled C (for local analysis only; do not publish)
                    Function f = getFunctionAt(addr(kv[1].split(",")[0]));
                    ghidra.app.decompiler.DecompInterface di = new ghidra.app.decompiler.DecompInterface();
                    di.openProgram(currentProgram);
                    ghidra.app.decompiler.DecompileResults res = di.decompileFunction(f, 60, monitor);
                    String c = res.getDecompiledFunction() == null ? res.getErrorMessage() : res.getDecompiledFunction().getC();
                    String[] ls = c.split("\n");
                    int from = kv[1].contains(",") ? Integer.parseInt(kv[1].split(",")[1]) : 0;
                    for (int i = from; i < Math.min(ls.length, from + 80); i++) println("  " + ls[i]);
                    di.dispose();
                }
                case "fconsts" -> {  // float/dword constants a function reads from memory
                    Function f = getFunctionAt(addr(kv[1]));
                    Set<Address> seen = new TreeSet<>();
                    for (Address src : f.getBody().getAddresses(true))
                        for (Reference r : getReferencesFrom(src))
                            if (r.getReferenceType().isRead() && r.getToAddress().isMemoryAddress() && seen.add(r.getToAddress())) {
                                int raw = currentProgram.getMemory().getInt(r.getToAddress());
                                println(String.format("  %s  f32=%-14g u32=0x%08x", r.getToAddress(), Float.intBitsToFloat(raw), raw));
                            }
                }
                case "insn" -> {     // insn:ADDR[,COUNT] instructions starting at ADDR (local analysis only)
                    String[] p = kv[1].split(",");
                    Instruction ins = getInstructionAt(addr(p[0]));
                    for (int i = 0; ins != null && i < (p.length > 1 ? Integer.parseInt(p[1]) : 1); i++, ins = ins.getNext())
                        println("  " + ins.getAddress() + "  " + ins + "   [" + fdesc(ins.getAddress()) + "]");
                    if (getInstructionAt(addr(p[0])) == null) println("  no instruction at " + p[0] + " (in " + fdesc(addr(p[0])) + ")");
                }
                case "igrep" -> {    // igrep:FUNC,TEXT instructions in FUNC whose text contains TEXT (case-insensitive)
                    String[] p = kv[1].split(",", 2);
                    Function f = getFunctionContaining(addr(p[0]));
                    for (Instruction ins : currentProgram.getListing().getInstructions(f.getBody(), true))
                        if (ins.toString().toLowerCase().contains(p[1].toLowerCase())) println("  " + ins.getAddress() + "  " + ins);
                }
                case "audit" -> {    // audit:IN,OUT  classify each hex start address from IN; write TSV to OUT
                    String[] p = kv[1].split(",", 2);
                    Listing l = currentProgram.getListing();
                    Map<String, Integer> tally = new TreeMap<>();
                    try (java.io.PrintWriter w = new java.io.PrintWriter(p[1])) {
                        for (String line : java.nio.file.Files.readAllLines(java.nio.file.Path.of(p[0]))) {
                            if (line.isBlank()) continue;
                            Address a = addr(line.trim());
                            String cls;
                            Instruction ins = l.getInstructionAt(a);
                            Data d = l.getDefinedDataContaining(a);
                            Function f = getFunctionContaining(a);
                            if (ins != null) cls = (f != null && f.getEntryPoint().equals(a)) ? "ghidra_func_entry"
                                    : (f != null ? "ghidra_insn_inside_func" : "ghidra_insn_no_func");
                            else if (l.getInstructionContaining(a) != null) cls = "MID_INSTRUCTION";
                            else if (d != null) cls = "DATA:" + d.getDataType().getName().replaceAll("\\[.*", "[]");
                            else cls = "undefined";
                            tally.merge(cls.startsWith("DATA:") ? "DATA" : cls, 1, Integer::sum);
                            w.println(line.trim() + "\t" + cls + "\t" + (f == null ? "-" : f.getName() + "@" + f.getEntryPoint()));
                        }
                    }
                    println("  " + tally);
                }
                case "switches" -> { // switches:OUT  every computed JMP with its resolved destinations
                    int n = 0;
                    try (java.io.PrintWriter w = new java.io.PrintWriter(kv[1])) {
                        for (Instruction ins : currentProgram.getListing().getInstructions(true)) {
                            if (!ins.getFlowType().isComputed() || !ins.getFlowType().isJump()) continue;
                            StringBuilder sb = new StringBuilder();
                            for (Reference r : ins.getReferencesFrom())
                                if (r.getReferenceType().isFlow()) sb.append(sb.length() == 0 ? "" : ",").append(r.getToAddress());
                            if (sb.length() == 0) continue;
                            w.println(ins.getAddress() + "\t" + sb); n++;
                        }
                    }
                    println("  resolved computed jumps: " + n);
                }
                case "funcs" -> {    // funcs:OUT  entry, body min, body max+1, size, callers, name for every function
                    int n = 0;
                    try (java.io.PrintWriter w = new java.io.PrintWriter(kv[1])) {
                        for (Function f : currentProgram.getFunctionManager().getFunctions(true)) {
                            if (f.isExternal() || f.isThunk() && f.getBody().getNumAddresses() == 0) continue;
                            ghidra.program.model.address.AddressSetView b = f.getBody();
                            w.println(f.getEntryPoint() + "\t" + b.getMinAddress() + "\t" + b.getMaxAddress().add(1) + "\t"
                                    + b.getNumAddresses() + "\t" + f.getCallingFunctions(monitor).size() + "\t" + f.getName(true));
                            n++;
                        }
                    }
                    println("  functions written: " + n);
                }
                case "ebpin" -> {    // ebpin:OUT  functions whose entry straight-line code reads EBP before defining it
                    ghidra.program.model.lang.Register ebp = currentProgram.getRegister("EBP");
                    int n = 0;
                    try (java.io.PrintWriter w = new java.io.PrintWriter(kv[1])) {
                        for (Function f : currentProgram.getFunctionManager().getFunctions(true)) {
                            Instruction ins = getInstructionAt(f.getEntryPoint());
                            for (int i = 0; ins != null && i < 48; i++, ins = ins.getNext()) {
                                String m = ins.getMnemonicString();
                                boolean reads = false, writes = false;
                                for (Object o : ins.getInputObjects()) if (o instanceof ghidra.program.model.lang.Register r && ebp.contains(r)) reads = true;
                                for (Object o : ins.getResultObjects()) if (o instanceof ghidra.program.model.lang.Register r && ebp.contains(r)) writes = true;
                                boolean selfClear = (m.equals("XOR") || m.equals("SUB")) && ins.getNumOperands() == 2
                                        && ins.getDefaultOperandRepresentation(0).equals("EBP") && ins.getDefaultOperandRepresentation(1).equals("EBP");
                                boolean save = m.equals("PUSH") && ins.getDefaultOperandRepresentation(0).equals("EBP");
                                if (reads && !save && !selfClear) { w.println(f.getEntryPoint() + "\t" + ins.getAddress() + "\t" + ins + "\t" + f.getCallingFunctions(monitor).size() + "\t" + f.getName(true)); n++; break; }
                                if (writes) break;
                                if (!ins.getFlowType().isFallthrough() && !ins.getFlowType().isCall()) break;
                            }
                        }
                    }
                    println("  functions reading EBP before defining it: " + n);
                }
                case "ebpargs" -> {  // ebpargs:IN,OUT  for each callee entry in IN: at every call site, the last EBP write before the call
                    String[] p = kv[1].split(",", 2);
                    ghidra.program.model.lang.Register ebp = currentProgram.getRegister("EBP");
                    Map<String, Integer> tally = new TreeMap<>();
                    try (java.io.PrintWriter w = new java.io.PrintWriter(p[1])) {
                        for (String line : java.nio.file.Files.readAllLines(java.nio.file.Path.of(p[0]))) {
                            if (line.isBlank()) continue;
                            Address callee = addr(line.trim());
                            for (Reference r : getReferencesTo(callee)) {
                                if (!r.getReferenceType().isCall()) continue;
                                Instruction ins = getInstructionAt(r.getFromAddress());
                                String cls = "none_in_window";
                                for (int i = 0; ins != null && i < 64; i++) {
                                    ins = ins.getPrevious();
                                    if (ins == null) break;
                                    boolean writes = false;
                                    for (Object o : ins.getResultObjects()) if (o instanceof ghidra.program.model.lang.Register rr && ebp.contains(rr)) writes = true;
                                    if (writes) {
                                        String t = ins.toString();
                                        cls = t.equals("MOV EBP,ESP") ? "frame" : (t.startsWith("POP EBP") ? "pop" : "value");
                                        break;
                                    }
                                    if (ins.getFlowType().isTerminal() || ins.getFlowType().isJump() && ins.getFlowType().isUnConditional()) { cls = "block_start"; break; }
                                }
                                tally.merge(cls, 1, Integer::sum);
                                w.println(callee + "\t" + r.getFromAddress() + "\t" + cls + "\t" + fdesc(r.getFromAddress()));
                            }
                        }
                    }
                    println("  call sites by last EBP write: " + tally);
                }
                case "both" -> {     // functions referencing every listed address: both:A,B[,C]
                    Set<String> acc = null;
                    for (String s : kv[1].split(",")) {
                        Set<String> cur = new TreeSet<>();
                        for (Reference r : getReferencesTo(addr(s))) cur.add(fdesc(r.getFromAddress()));
                        if (acc == null) acc = cur; else acc.retainAll(cur);
                    }
                    acc.remove("<no func>");
                    for (String s : acc) { Function f = getFunctionAt(addr("0x" + s.substring(s.indexOf('@') + 1))); println("  " + s + (f == null ? "" : " body=" + f.getBody().getNumAddresses())); }
                }
                case "sym" -> { for (Symbol s : currentProgram.getSymbolTable().getSymbols(kv[1])) println("  " + s.getAddress() + " " + s.getName(true) + " " + s.getSymbolType()); }
                default -> println("unknown op");
            }
        }
    }

    private void summary() {
        Listing l = currentProgram.getListing();
        println("functions: " + currentProgram.getFunctionManager().getFunctionCount());
        for (MemoryBlock b : currentProgram.getMemory().getBlocks())
            println(String.format("  block %-10s %s-%s %s%s%s init=%b", b.getName(), b.getStart(), b.getEnd(),
                    b.isRead() ? "r" : "-", b.isWrite() ? "w" : "-", b.isExecute() ? "x" : "-", b.isInitialized()));
        Map<String, Integer> bySource = new TreeMap<>();
        Map<String, Integer> byPrefix = new TreeMap<>();
        SymbolIterator it = currentProgram.getSymbolTable().getAllSymbols(true);
        while (it.hasNext()) {
            Symbol s = it.next();
            if (s.getSource() == SourceType.DEFAULT) continue;
            bySource.merge(s.getSource().toString(), 1, Integer::sum);
            String n = s.getName(true);
            int i = n.indexOf("__");
            String pre = i > 0 ? n.substring(0, i) : (s.getParentNamespace().isGlobal() ? "<global>" : s.getParentNamespace().getName(true));
            byPrefix.merge(pre, 1, Integer::sum);
        }
        println("non-default symbols by source: " + bySource);
        println("non-default symbols by prefix/namespace: " + byPrefix);
        int strings = 0;
        DataIterator di = l.getDefinedData(true);
        while (di.hasNext()) if (di.next().hasStringValue()) strings++;
        println("defined strings: " + strings);
    }

    private void func(Address a) {
        Function f = getFunctionContaining(a);
        if (f == null) { println("  no function contains " + a); return; }
        println(String.format("  %s entry=%s body=%d bytes isEntryAt=%b callers=%d callees=%d",
                f.getName(true), f.getEntryPoint(), f.getBody().getNumAddresses(), f.getEntryPoint().equals(a),
                f.getCallingFunctions(monitor).size(), f.getCalledFunctions(monitor).size()));
    }

    private void xrefs(Address a, int max) {
        int n = 0;
        for (Reference r : getReferencesTo(a)) {
            if (n++ >= max) { println("  ..."); break; }
            println("  " + r.getFromAddress() + " " + r.getReferenceType() + " in " + fdesc(r.getFromAddress()));
        }
        if (n == 0) println("  (none)");
    }

    private void str(String needle) {
        String nl = needle.toLowerCase();
        DataIterator di = currentProgram.getListing().getDefinedData(true);
        int hits = 0;
        while (di.hasNext() && hits < 40) {
            Data d = di.next();
            if (!d.hasStringValue()) continue;
            String v = String.valueOf(d.getValue());
            if (!v.toLowerCase().contains(nl)) continue;
            hits++;
            StringBuilder fs = new StringBuilder();
            for (Reference r : getReferencesTo(d.getAddress())) fs.append(" ").append(fdesc(r.getFromAddress()));
            println("  " + d.getAddress() + " \"" + (v.length() > 60 ? v.substring(0, 60) + "..." : v) + "\" <-" + (fs.length() == 0 ? " (no xrefs)" : fs));
        }
        if (hits == 0) println("  (no defined string)");
    }
}
