// Applies analysis/54540082.toml [[symbols]] (pre-flattened to TSV: addr<TAB>kind<TAB>name) to the program.
// kind = func | data. Names may be "Class::Member"; the class becomes a Ghidra namespace.
// Arg: path to the TSV.
//@category GTASA
import ghidra.app.script.GhidraScript;
import ghidra.app.util.NamespaceUtils;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Function;
import ghidra.program.model.symbol.*;

import java.nio.file.*;
import java.util.List;

public class GtaApplySymbols extends GhidraScript {
    @Override
    public void run() throws Exception {
        List<String> lines = Files.readAllLines(Path.of(getScriptArgs()[0]));
        int ok = 0, made = 0, fail = 0;
        for (String line : lines) {
            if (line.isBlank() || line.startsWith("#")) continue;
            String[] f = line.split("\t");
            Address a = currentProgram.getAddressFactory().getDefaultAddressSpace().getAddress(Long.decode(f[0]));
            String full = f[2];
            int sep = full.lastIndexOf("::");
            Namespace ns = currentProgram.getGlobalNamespace();
            String leaf = full;
            if (sep > 0) {
                ns = NamespaceUtils.createNamespaceHierarchy(full.substring(0, sep), null, currentProgram, SourceType.USER_DEFINED);
                leaf = full.substring(sep + 2);
            }
            try {
                if (f[1].equals("func")) {
                    Function fn = getFunctionAt(a);
                    if (fn == null) { fn = createFunction(a, null); made++; }
                    if (fn == null) { println("FAIL create func " + a + " " + full); fail++; continue; }
                    fn.setParentNamespace(ns);
                    fn.setName(leaf, SourceType.USER_DEFINED);
                } else {
                    Symbol s = currentProgram.getSymbolTable().createLabel(a, leaf, ns, SourceType.USER_DEFINED);
                    s.setPrimary();
                }
                ok++;
            } catch (Exception e) {
                println("FAIL " + a + " " + full + ": " + e.getMessage());
                fail++;
            }
        }
        println("applied=" + ok + " functions_created=" + made + " failed=" + fail);
    }
}
