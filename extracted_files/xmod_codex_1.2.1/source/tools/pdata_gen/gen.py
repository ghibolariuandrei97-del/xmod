#!/usr/bin/env python3
# clang -fdump-record-layouts (Itanium = Linux, MSVC = Windows) of ReGameDLL -> addons/xmod/lib/codex_pdata.lua
import re, sys, json, glob, os

def parse(path):
    recs = {}
    cur = None
    for line in open(path, errors="replace"):
        if line.startswith("*** Dumping AST Record Layout"):
            cur = None; continue
        m = re.match(r"^\s*(\d+)(?::(\d+)-(\d+))?\s\|\s(\s*)(.*)$", line.rstrip("\n"))
        if m:
            off, b0, b1, ind, decl = int(m.group(1)), m.group(2), m.group(3), len(m.group(4)), m.group(5)
            if ind == 0:
                k = re.match(r"^(class|struct|union) (.+)$", decl)
                if k and "(" not in k.group(2) and "<" not in k.group(2):
                    name = k.group(2)
                    cur = None if name in recs else name
                    if cur: recs[cur] = {"kind": k.group(1), "fields": [], "bases": [], "size": 0}
                else:
                    cur = None
                continue
            if cur is None or ind != 2: continue
            if decl.endswith("(base)") or decl.endswith("(primary base)"):
                recs[cur]["bases"].append(re.sub(r"^(class|struct) ", "", decl.rsplit(" (", 1)[0]))
                continue
            if "vftable pointer" in decl or "vtable pointer" in decl or "vbtable pointer" in decl or "(virtual base)" in decl: continue
            fm = re.match(r"^(.*?)\s*(\b[A-Za-z_]\w*)$", decl)
            if not fm: continue
            recs[cur]["fields"].append({"name": fm.group(2), "ctype": fm.group(1).strip(), "off": off, "bit": b0 is not None})
            continue
        s = re.match(r"^\s*\|\s*\[sizeof=(\d+)", line)
        if s and cur: recs[cur]["size"] = int(s.group(1))
    return recs

L = parse(sys.argv[1]); W = parse(sys.argv[2]); want = [x.strip() for x in open(sys.argv[3]) if x.strip()]

# classes to keep: the wanted ones + all their bases
keep, todo = set(), list(want)
while todo:
    c = todo.pop()
    if c in keep or c not in L or c not in W: continue
    keep.add(c); todo += L[c]["bases"]

SCALAR = {"int": "int", "unsigned int": "uint", "short": "short", "unsigned short": "u16", "char": "char", "unsigned char": "byte",
          "signed char": "i8", "bool": "bool", "float": "float", "double": "double", "long": "int", "unsigned long": "uint",
          "BOOL": "int", "qboolean": "int", "string_t": "string_t", "byte": "byte", "uint8": "byte", "int32": "int", "uint32": "uint",
          "int64": "i64", "uint64": "i64", "long long": "i64", "unsigned long long": "i64", "size_t": "uint", "WORD": "u16", "DWORD": "uint",
          "Vector": "vec", "class Vector": "vec", "vec3_t": "vec",
          "_Bool": "bool", "vec_t": "float", "uint8_t": "byte", "int8_t": "i8", "uint16_t": "u16", "int16_t": "short",
          "uint32_t": "uint", "int32_t": "int", "uint64_t": "i64", "int64_t": "i64"}
def is_entity_class(c, depth=0):
    if c == "CBaseEntity": return True
    if depth > 30 or c not in L or not L[c]["bases"]: return False
    return is_entity_class(L[c]["bases"][0], depth + 1)
def ctype_to(ct):
    """-> (codex type, element count)"""
    t = ct.replace("const ", "").replace("volatile ", "").strip()
    n = 1
    a = re.match(r"^(.*?)\s*\[(\d+)\]$", t)
    if a:
        t, n = a.group(1).strip(), int(a.group(2))
        a2 = re.match(r"^(.*?)\s*\[(\d+)\]$", t)
        if a2: t, n = a2.group(1).strip(), n * int(a2.group(2))
    if t.endswith("*"):
        if t.replace(" ", "") in ("char*",): return "string" if n == 1 else "ptr", n
        pt = re.sub(r"^(class|struct) ", "", t[:-1].strip())
        if t.count("*") == 1 and is_entity_class(pt): return "entity", n          # CBaseEntity-derived pointer -> entity index
        if pt in ("edict_t", "edict_s", "struct edict_s"): return "edict", n
        return "ptr", n
    t2 = re.sub(r"^(class|struct|enum|union) ", "", t)
    if t2.startswith("EntityHandle") or t2 in ("EHANDLE", "EntityHandle<>"): return "ehandle", n
    if t2 == "QString": return "string_t", n
    if t2 in ("char", "unsigned char") and n > 1: return "chars", n          # inline text buffer
    if t2 in SCALAR: return SCALAR[t2], n
    if t2 in L or t2 in W: return "struct:" + t2, n
    if "<" in t2 or "::" in t2 or "(" in t2: return "struct:" + t2, n         # templates, std::, member pointers: the address
    return "int", n                                                             # enums (int-sized in this code)

# structs used by the kept classes' fields (CountdownTimer, IntervalTimer, ...)
changed = True
while changed:
    changed = False
    for c in list(keep):
        for f in L[c]["fields"]:
            ty, _ = ctype_to(f["ctype"])
            if ty.startswith("struct:"):
                sn = ty[7:]
                if sn not in keep and sn in L and sn in W: keep.add(sn); changed = True
out = {}
nf = mism = 0
for c in sorted(keep):
    lf = {f["name"]: f for f in L[c]["fields"]}
    wf = {f["name"]: f for f in W[c]["fields"]}
    fields = []
    for f in L[c]["fields"]:
        if f["bit"] or f["name"] not in wf: mism += f["name"] not in wf; continue
        ty, n = ctype_to(f["ctype"])
        fields.append((f["name"], ty, f["off"], wf[f["name"]]["off"], n, f["ctype"]))
        nf += 1
    out[c] = {"base": L[c]["bases"][0] if L[c]["bases"] else None, "size": (L[c]["size"], W[c]["size"]), "fields": fields}

def q(s): return '"' + s.replace("\\", "\\\\").replace('"', '\\"') + '"'
with open(sys.argv[4], "w") as o:
    o.write("-- Codex pdata database: member variables of the ReGameDLL 5.30 classes with their byte offsets on both platforms.\n")
    o.write("-- Generated from the ReGameDLL headers with clang record layouts (Itanium ABI = Linux cs.so, MSVC ABI = Windows mp.dll).\n")
    o.write("-- Each field: { codex type, linux offset, windows offset [, count] [, C++ type] }. Use it through require(\"codex\"): cx.field / cx.set_field.\n")
    o.write("return {\n  game = \"ReGameDLL 5.30.0.814 (cstrike)\",\n  classes = {\n")
    for c in sorted(out):
        e = out[c]
        o.write("    [%s] = { base = %s, size = { %d, %d }, f = {\n" % (q(c), q(e["base"]) if e["base"] else "nil", e["size"][0], e["size"][1]))
        for (name, ty, lo, wo, n, ct) in e["fields"]:
            o.write("      %s = { %s, %d, %d%s, %s },\n" % (name, q(ty), lo, wo, (", %d" % n) if n > 1 else ", nil", q(ct)))
        o.write("    } },\n")
    o.write("  },\n}\n")
print("classes %d, fields %d, missing on windows %d" % (len(out), nf, mism), file=sys.stderr)

# cross-check with Zeus cstrike pdata, if given
if len(sys.argv) > 5:
    agree = dis = 0; bad = []
    for path in glob.glob(os.path.join(sys.argv[5], "*.json")):
        cls = os.path.basename(path)[:-5]
        if cls not in out: continue
        try: z = json.load(open(path))
        except Exception: continue
        zf = z.get("fields", z) if isinstance(z, dict) else {}
        def walk(d):
            for k, v in d.items():
                if isinstance(v, dict) and "windows" in v and "linux" in v: yield k, v
                elif isinstance(v, dict): yield from walk(v)
        mine = {f[0]: f for f in out[cls]["fields"]}
        for k, v in walk(zf):
            if k not in mine: continue
            if mine[k][2] == v["linux"] and mine[k][3] == v["windows"]: agree += 1
            else:
                dis += 1
                if len(bad) < 15: bad.append("%s.%s mine L%d W%d zeus L%s W%s" % (cls, k, mine[k][2], mine[k][3], v["linux"], v["windows"]))
    print("zeus cross-check: %d agree, %d differ" % (agree, dis), file=sys.stderr)
    for b in bad: print("   " + b, file=sys.stderr)
