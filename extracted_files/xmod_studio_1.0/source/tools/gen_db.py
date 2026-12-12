#!/usr/bin/env python3
"""Builds web/data/xmod_api.json from xmod_ai_doc.md: every function, field, constant and event of xmod and its
ecosystem with a signature, a description taken from the documentation, the package and (when present) an example.
Hand-written entries in tools/curated.json override / complete the generated ones."""
import json, re, sys, os

DOC = sys.argv[1] if len(sys.argv) > 1 else "/home/claude/xmod/xmod_ai_doc.md"
OUT = sys.argv[2] if len(sys.argv) > 2 else "web/data/xmod_api.json"
CUR = os.path.join(os.path.dirname(__file__), "curated.json")
lines = open(DOC, encoding="utf-8").read().split("\n")
text = "\n".join(lines)

def part_range(title_start, title_end=None):
    s = next(i for i, l in enumerate(lines) if l.startswith(title_start))
    e = len(lines)
    if title_end:
        e = next(i for i, l in enumerate(lines) if i > s and l.startswith(title_end))
    return s, e

PARTS = {
    "core":    part_range("# Part 1 ", "# Part 2 "),
    "nexus":   part_range("# Part 2 ", "# Part 3 "),
    "query":   part_range("# Part 3 ", "# Part 4 "),
    "mc":      part_range("# Part 4 ", "# Part 5 "),
    "physics": part_range("# Part 5 ", "# Part 6 "),
    "codex":   part_range("# Part 6 ", "# Part 7 "),
    "bots":    part_range("# Part 7 ", "# Part 8 "),
    "learn":   part_range("# Part 10 ", "# Appendices"),
}
PKG_TITLE = {"core": "xmod core", "nexus": "Nexus", "query": "xmod_query", "mc": "ModCreator", "physics": "xmod_physics",
             "codex": "Codex", "bots": "xbots", "nexusscript": "NexusScript (client)", "lib": "library"}

items = {}          # name -> item
LUA_KW = {"and","break","do","else","elseif","end","false","for","function","goto","if","in","local","nil","not","or","repeat","return","then","true","until","while"}

def clean(s):
    s = re.sub(r"\s+", " ", s).strip(" ·|;")
    return s

def sig_score(sig, doc):
    """how much a signature looks like a reference (param names) instead of an example call"""
    if not sig or "(" not in sig and "{" not in sig:
        return 0
    inner = sig[sig.find("(") + 1:sig.rfind(")")] if "(" in sig else ""
    sc = 5
    if re.search(r'"|\bfunction\b|\d', inner):
        sc -= 3                      # example values
    if sig.rstrip().endswith("(") or sig.count("(") != sig.count(")"):
        sc -= 3
    if "→" in sig or "->" in sig:
        sc += 1
    if len(doc) > 20:
        sc += 1
    return sc

def add(name, sig, doc, pkg, kind="function", ret=None, force=False):
    name = name.strip()
    if not re.match(r"^[A-Za-z_][\w]*(\.[A-Za-z_][\w]*)*$", name):
        return
    if set(name.split(".")) & LUA_KW:
        return
    doc = clean(doc)
    sc = sig_score(sig, doc)
    it = items.get(name)
    if it and not force:
        if sc > it.get("_sc", 0):
            it["sig"], it["_sc"] = sig, sc
            if len(doc) >= 3:
                it["doc"] = doc
        elif len(it["doc"]) < 12 and len(doc) > len(it["doc"]):
            it["doc"] = doc
        return
    items[name] = {"name": name, "kind": kind, "sig": sig or name, "doc": doc, "pkg": pkg, "_sc": sc}
    if ret:
        items[name]["ret"] = ret

# ------------------------------------------------------------------ 1. the authoritative index (Appendix C)
ai = next(i for i, l in enumerate(lines) if l.startswith("## Appendix C"))
ae = next(i for i, l in enumerate(lines) if i > ai and l.startswith("## Appendix D"))
in_const = False
for l in lines[ai:ae]:
    if l.startswith("Constants:"):
        in_const = True
        continue
    m = re.match(r"^- \*\*`([^`]+)`\*\*:? ?(.*)$", l)
    if not m:
        continue
    ns, rest = m.group(1), m.group(2)
    names = re.findall(r"`([^`]+)`", rest)
    if in_const:
        for n in names:
            k, _, v = n.partition("=")
            add(ns + "." + k, ns + "." + k, "constant = " + v, "core", kind="constant")
        continue
    if ns.startswith("require("):
        lib = re.match(r'require\("(\w+)"\) → `?(\w+)', l)
        if not lib:
            continue
        alias = lib.group(2)
        for n in names[1:] if names and names[0].startswith("require") else names:
            if re.match(r"^\w+$", n):
                add(alias + "." + n, None, "", "lib")
        continue
    if ns.startswith("("):
        continue
    for n in names:
        if re.match(r"^\w+$", n):
            add(ns + "." + n, None, "", "core" if not ns.startswith("xmod.query") else "query")

# ------------------------------------------------------------------ 2. descriptions from prose and tables
CALL = re.compile(r"`((?:[A-Za-z_]\w*[.:])*[A-Za-z_]\w*)(?:\(([^`]*)\)|\{([^`]*)\})([^`]*)`")

def section_prefix(heading):
    m = re.search(r"`((?:xmod|N|MC|P|cx|codex|nx|draw|draw3d|view|ent|input|sound|fx|storage|ui)(?:\.[a-z_]+)*)\.\*`", heading)
    if m:
        return m.group(1)
    if "local N = require" in heading:
        return "N"
    return None

def segments(line):
    """split prose into '·'-separated segments, keeping table cells"""
    if line.startswith("|"):
        cells = [c.strip() for c in line.strip().strip("|").split("|")]
        return [(cells[0], " — ".join(c for c in cells[1:] if c and not re.match(r"^-+$", c)))]
    out = []
    for seg in re.split(r" · |^· |\n", line):
        seg = seg.strip()
        if seg:
            out.append((seg, seg))
    return out

CODELINE = re.compile(r"^\s*((?:[A-Za-z_]\w*[.:])+[A-Za-z_]\w*)\(([^)]*)\)\s*(?:(?:→|->)\s*([^-]*?))?\s*(?:--\s*(.*))?$")

def harvest(pkg, rng, prefixes, nsmap=None, default=None):
    s, e = rng
    prefix = default
    incode = False
    for l in lines[s:e]:
        if l.strip().startswith("```"):
            incode = not incode
            continue
        if incode:
            m = CODELINE.match(l)
            if m:
                full = m.group(1).replace(":", ".")
                roots = prefixes + ["nx", "draw", "draw3d", "view", "input", "sound", "fx", "storage", "ui"]
                if any(full.startswith(p + ".") for p in roots) and "=" not in l.split("(")[0]:
                    sig = full + "(" + m.group(2) + ")" + (" → " + m.group(3).strip() if m.group(3) else "")
                    add(full, sig, m.group(4) or "", pkg)
            continue
        if l.startswith("#"):
            p = section_prefix(l)
            prefix = p or default
            continue
        lastns = None
        for head, body in segments(l):
            for m in CALL.finditer(head):
                full, tail = m.group(1).replace(":", "."), m.group(4)
                args = m.group(2) if m.group(2) is not None else "{" + (m.group(3) or "") + "}"
                cands = []
                if any(full.startswith(p + ".") or full == p for p in prefixes):
                    cands.append(full)
                    if full.count(".") >= 1:
                        lastns = full.rsplit(".", 1)[0]
                elif "." not in full and (lastns or prefix):
                    cands.append((lastns or prefix) + "." + full)
                for name in cands:
                    sig = name + ("(" + args + ")" if not args.startswith("{") else args) + tail
                    doc = body
                    if head is body:      # prose: description = text after the call
                        i = body.find(m.group(0))
                        doc = body[i + len(m.group(0)):] if i >= 0 else body
                        doc = doc.strip(" —:-")
                        if len(doc) < 3:
                            doc = body
                    add(name, sig, doc, pkg)
            # "`health/set_health`" pairs inside a prefixed section
            if prefix and l and not l.startswith("|"):
                for pair in re.findall(r"`([a-z_]+)/([a-z_]+)`", head):
                    for n in pair:
                        add(prefix + "." + n, None, head, pkg)

harvest("core", PARTS["core"], ["xmod"])
harvest("core", PARTS["learn"], ["xmod"])
harvest("nexus", PARTS["nexus"], ["N", "xmod.nexus"])
harvest("query", PARTS["query"], ["xmod.query"], default="xmod.query")
harvest("mc", PARTS["mc"], ["MC", "xmod.mc"])
harvest("physics", PARTS["physics"], ["P", "xmod.physics"])
harvest("codex", PARTS["codex"], ["codex", "cx", "xmod.codex", "C"])
harvest("bots", PARTS["bots"], ["xmod.bot", "xbots"])

# Codex has its own, longer knowledge file
CXDOC = "/home/claude/pkg_cx12/xmod_codex_1.2.1/codex_skills.md"
if os.path.exists(CXDOC):
    _saved = lines
    lines = open(CXDOC, encoding="utf-8").read().split("\n")
    harvest("codex", (0, len(lines)), ["codex", "cx", "xmod.codex"])
    lines = _saved

# NexusScript client globals (nx, draw, draw3d, view, ent, input, sound, fx, storage, ui) live in the Nexus part tables
for k, v in list(items.items()):
    root = k.split(".")[0]
    if root in ("nx", "draw", "draw3d", "view", "input", "storage", "ui", "fx") and v["pkg"] == "nexus":
        v["pkg"] = "nexusscript"
s, e = PARTS["nexus"]
for l in lines[s:e]:
    for head, body in segments(l):
        for m in CALL.finditer(head):
            full = m.group(1).replace(":", ".")
            root = full.split(".")[0]
            if root in ("nx", "draw", "draw3d", "view", "input", "sound", "fx", "storage", "ui") and "." in full and m.group(2) is not None:
                add(full, full + "(" + m.group(2) + ")" + m.group(4), body, "nexusscript")

# the real Lua libraries: every exported function (so nothing that exists is ever flagged)
EX = "/home/claude/xmod/extracted_files"
LIBSRC = {"util": ("xmod_0.4.5", "U", "util"), "menu": ("xmod_0.4.5", "menu", "menu"), "vote": ("xmod_0.4.5", "vote", "vote"), "json": ("xmod_0.4.5", "json", "json"),
          "metalog": ("xmod_0.4.5", "ML", "metalog"), "translator": ("xmod_0.4.5", "T", "translator"), "nexus": ("xmod_0.4.5", "N", "nexus"),
          "query": ("xmod_0.4.5", "Q", "query"), "codex": ("xmod_codex_1.2.1", "cx", "codex"), "modcreator": ("modCreator", "MC", "mc"),
          "physics": ("xmod_physics_1.0.0", "P", "physics")}
for lib, (pk, alias, pkgname) in LIBSRC.items():
    f = os.path.join(EX, pk, "addons/xmod/lib", lib + ".lua")
    if not os.path.exists(f):
        continue
    src = open(f, encoding="utf-8", errors="replace").read()
    rets = re.findall(r"^return\s+([A-Za-z_]\w*)\s*$", src, re.M)
    if not rets:
        continue
    M = rets[-1]
    n0 = len(items)
    for m in re.finditer(r"^\s*function\s+" + M + r"((?:\.[A-Za-z_]\w*)+)(?::([A-Za-z_]\w*))?\s*\(([^)]*)\)", src, re.M):
        if m.group(2):
            continue                                    # methods of objects
        path = m.group(1)
        if any(part.startswith("_") for part in path.split(".")[1:]):
            continue
        name = alias + path
        for i in range(2, name.count(".") + 1):
            pass
        add(name, name + "(" + m.group(3).strip() + ")", "", pkgname if pkgname not in ("util", "menu", "vote", "json", "translator", "metalog") else "lib")
    for m in re.finditer(r"^" + M + r"((?:\.[A-Za-z_]\w*)+)\s*=\s*(function\s*\(([^)]*)\)|.+)$", src, re.M):
        path = m.group(1)
        if any(part.startswith("_") for part in path.split(".")[1:]):
            continue
        name = alias + path
        pkg = pkgname if pkgname not in ("util", "menu", "vote", "json", "translator", "metalog") else "lib"
        if m.group(3) is not None:
            add(name, name + "(" + m.group(3).strip() + ")", "", pkg)
        else:
            val = m.group(2).strip()
            if val.startswith("{") or val.startswith("setmetatable"):
                if name not in items:
                    items[name] = {"name": name, "kind": "namespace", "sig": name, "doc": "", "pkg": pkg, "_sc": 0}
            elif re.match(r"^[A-Z][A-Z0-9_]*$", path.split(".")[-1]):
                add(name, name, "constant", pkg, kind="constant")
            else:
                add(name, name, "", pkg, kind="field")
    # M.util.eye, M.util.aim = eye, aim   /   M.ready, M.when_ready = ready, when_ready   /   M.util = { vec = vec, len = len }
    for m in re.finditer(r"^(" + M + r"(?:\.[A-Za-z_]\w*)+(?:\s*,\s*" + M + r"(?:\.[A-Za-z_]\w*)+)+)\s*=", src, re.M):
        for path in re.findall(M + r"((?:\.[A-Za-z_]\w*)+)", m.group(1)):
            name = alias + path
            if name not in items and not any(p.startswith("_") for p in path.split(".")[1:]):
                add(name, name + "(...)", "", pkgname if pkgname not in ("util", "menu", "vote", "json", "translator", "metalog") else "lib")
    for m in re.finditer(r"^" + M + r"((?:\.[A-Za-z_]\w*)+)\s*=\s*\{([^{}\n]*)\}", src, re.M):
        for k in re.findall(r"([A-Za-z_]\w*)\s*=", m.group(2)):
            name = alias + m.group(1) + "." + k
            if name not in items:
                add(name, name + "(...)", "", pkgname if pkgname not in ("util", "menu", "vote", "json", "translator", "metalog") else "lib")
    print("lib", lib, "->", alias, len(items) - n0, "new")

# native functions from the C++ sources (core 0.4.5 + extensions): nothing real is ever flagged as unknown
NATIVE_SRC = [("/home/claude/x041/src", None), ("/home/claude/x041/extensions/xmod_codex", "xmod.codex"), ("/home/claude/x041/extensions/modcreator", "xmod.mc"),
              ("/home/claude/x041/extensions/xmod_physics", "xmod.physics"), ("/home/claude/x041/extensions/xmod_query", "xmod.query"),
              ("/home/claude/xmod_bots/extensions/xmod_bots", "xmod.bot")]
REGARR = re.compile(r"static\s+const\s+(?:luaL_Reg|F|\w+)\s+(\w+)\s*\[\]\s*=\s*\{(.*?)\};", re.S)
PAIR = re.compile(r'\{\s*"([A-Za-z_]\w*)"\s*,\s*[A-Za-z_]\w*')
nnat = 0
for d, ns in NATIVE_SRC:
    if not os.path.isdir(d):
        continue
    for dp, dn, fn in os.walk(d):
        if "/tests" in dp or "/deps" in dp:
            continue
        for f in fn:
            if not f.endswith(".cpp") or "sqlite" in f:
                continue
            src = open(os.path.join(dp, f), encoding="utf-8", errors="replace").read()
            for m in REGARR.finditer(src):
                names = PAIR.findall(m.group(2))
                if not names or any(n in ("_G",) for n in names):
                    continue
                after = src[m.end():m.end() + 400]
                sf = re.search(r'lua_setfield\(\s*\w+\s*,\s*-2\s*,\s*"(\w+)"\s*\)', after)
                if ns:
                    base = ns
                elif sf and ("setfuncs" in after[:sf.start()] or "newlib" in after[:sf.start()] or True):
                    base = "xmod." + sf.group(1)
                else:
                    base = "xmod"
                if m.group(1) in ("core",):
                    base = "xmod"
                for n in names:
                    full = base + "." + n
                    if full not in items:
                        add(full, full + "(...)", "", "core" if not ns else ns.split(".")[1]); nnat += 1
print("natives added", nnat)

# NexusScript client API: the C tables of the Nexus client + the slash lists of the docs (ui.window/panel/...)
NXSRC = "/home/claude/xmod/extracted_files/xmod_0.4.5/nexus/client/nx_lua.inc"
if os.path.exists(NXSRC):
    src = open(NXSRC, encoding="utf-8", errors="replace").read()
    tabs = {m.group(1): PAIR.findall(m.group(2)) for m in re.finditer(r"static const luaL_Reg (\w+)\[\] = \{(.*?)\};", src, re.S)}
    for g, t in re.findall(r'reg\(l, "(\w+)", (\w+)\)', src):
        for n in tabs.get(t, []):
            full = g + "." + n
            if full not in items:
                add(full, full + "(...)", "", "nexusscript")
    if "nx.version" not in items:
        add("nx.version", "nx.version", "The Nexus version (text).", "nexusscript", kind="field")
for line in lines:
    for m in re.finditer(r"`((?:ui|draw|draw3d|view|input|sound|fx|storage|nx)\.[a-z_]+(?:/[a-z_0-9]+)+)`", line):
        parts = m.group(1).split("/")
        root = parts[0].split(".")[0]
        names = [parts[0]] + [root + "." + p for p in parts[1:]]
        for full in names:
            if full not in items:
                add(full, full + "(...)", "", "nexusscript")
    for m in re.finditer(r"\b((?:ui|draw|draw3d|view|input|sound|fx|storage|nx)\.[a-z_]\w*)\s*[({]", line):
        if m.group(1) not in items:
            add(m.group(1), m.group(1) + "(...)", "", "nexusscript")

# catch-all: every call of a known library anywhere in the docs (so real functions are never flagged as unknown)
ROOTPKG = {"xmod": "core", "N": "nexus", "MC": "mc", "P": "physics", "cx": "codex", "T": "translator", "U": "util",
           "menu": "menu", "vote": "vote", "json": "json", "ML": "metalog"}
ANYCALL = re.compile(r"\b((?:xmod|N|MC|P|cx|T|U|menu|vote|json|ML)(?:\.[A-Za-z_]\w*)+)\s*\(([^()]*)\)")
for l in lines:
    for m in ANYCALL.finditer(l):
        name = m.group(1)
        if name in items or name.startswith("xmod.codex") and False:
            continue
        root = name.split(".")[0]
        if root == "xmod" and name.split(".")[1] in ("mc", "codex", "physics", "nexus"):
            pass
        add(name, name + "(" + m.group(2) + ")", "", ROOTPKG[root])
for k, v in list(items.items()):
    if v["doc"] == "" and v.get("_sc", 0) <= 2:
        v["doc"] = "(see the documentation)"

# the codex aliases: cx.* = require("codex"), C = xmod.codex
for k in list(items):
    if k.startswith("C.") and items[k]["pkg"] == "codex":
        it = dict(items.pop(k)); it["name"] = "xmod.codex." + k[2:]; it["sig"] = it["sig"].replace("C.", "xmod.codex.", 1)
        items.setdefault(it["name"], it)

# ------------------------------------------------------------------ 3. events
events = []
def tablerows(start_pred, stop_pred=lambda l: l.startswith("#")):
    s = next(i for i, l in enumerate(lines) if start_pred(l))
    out = []
    started = False
    for l in lines[s + 1:]:
        if l.startswith("|"):
            started = True
            cells = [c.strip() for c in l.strip().strip("|").split("|")]
            if cells and not re.match(r"^-+$", cells[0]) and cells[0] not in ("Event", "Hook", "Function", "event"):
                out.append(cells)
        elif started and (not l.strip() or stop_pred(l)):
            break
    return out

for c in tablerows(lambda l: l.startswith("## 5. Event bus")):
    names = re.findall(r"`([^`]+)`", c[0])
    for n in names:
        events.append({"name": n, "args": c[1] if len(c) > 1 else "", "doc": c[2] if len(c) > 2 else "", "pkg": "core"})
reapi = [{"name": "reapi:" + re.sub(r"`", "", c[0]), "args": c[1], "ret": c[2] if len(c) > 2 else "", "pkg": "core"}
         for c in tablerows(lambda l: l.startswith("## Appendix A"))]
ham = [{"name": re.sub(r"`", "", c[0]), "args": c[1], "ret": c[2] if len(c) > 2 else "", "pkg": "core"}
       for c in tablerows(lambda l: l.startswith("## Appendix B"))]

# Nexus events
for c in tablerows(lambda l: l.startswith("## N5. Events")):
    for n in re.findall(r"`([^`]+)`", c[0]):
        events.append({"name": n, "args": c[1] if len(c) > 1 else "", "doc": c[2] if len(c) > 2 else "", "pkg": "nexus"})

# ------------------------------------------------------------------ 4. curated entries (signatures, plain explanations, examples)
cur = json.load(open(CUR, encoding="utf-8")) if os.path.exists(CUR) else {}
for name, c in cur.get("functions", {}).items():
    it = items.get(name, {"name": name, "kind": "function", "sig": name, "doc": "", "pkg": c.get("pkg", "core")})
    it.update({k: v for k, v in c.items()})
    it["name"] = name
    it["cur"] = 1
    items[name] = it
for ev in cur.get("events", []):
    events = [e for e in events if e["name"] != ev["name"]] + [ev]

# namespaces
ns = {}
for k in items:
    parts = k.split(".")
    for i in range(1, len(parts)):
        n = ".".join(parts[:i])
        ns.setdefault(n, 0)
        ns[n] += 1
for n, cnt in ns.items():
    if n not in items:
        items[n] = {"name": n, "kind": "namespace", "sig": n, "doc": cur.get("namespaces", {}).get(n, "%d members" % cnt),
                    "pkg": "core"}

for it in items.values():
    it.pop("_sc", None)
db = {"version": "xmod 0.4.5 · Nexus 3 · Codex 1.2.1 · ModCreator 1.0 · xmod_physics 1.0 · xbots 1.0.3",
      "items": sorted(items.values(), key=lambda x: x["name"]),
      "events": events, "reapi": reapi, "ham": ham,
      "messages": cur.get("messages", []), "classnames": cur.get("classnames", []),
      "libraries": cur.get("libraries", {}), "packages": PKG_TITLE}
os.makedirs(os.path.dirname(OUT), exist_ok=True)
json.dump(db, open(OUT, "w", encoding="utf-8"), ensure_ascii=False, separators=(",", ":"))
kinds = {}
for it in db["items"]:
    kinds[(it["pkg"], it["kind"])] = kinds.get((it["pkg"], it["kind"]), 0) + 1
print("items", len(db["items"]), "events", len(events), "reapi", len(reapi), "ham", len(ham))
for k in sorted(kinds):
    print("  ", k, kinds[k])
nodoc = [it["name"] for it in db["items"] if it["kind"] == "function" and len(it["doc"]) < 3]
print("functions without doc:", len(nodoc), nodoc[:40])
