// xmod Studio — the xmod API database (generated from the official documentation + curated examples)
const API = (() => {
  let db = null, byName = new Map(), kids = new Map();
  const LIB_PREFIX = { nexus: "N", codex: "cx", modcreator: "MC", physics: "P" };   // require("x") whose members are in the db under a fixed prefix
  const GLOBAL_ALIASES = { x: "xmod" };
  const LUA_GLOBALS = new Set(("assert collectgarbage error getmetatable ipairs next pairs pcall print rawequal rawget rawlen rawset require select " +
    "setmetatable tonumber tostring type xpcall warn _G _ENV _VERSION string table math utf8 os load").split(" "));
  const XMOD_GLOBALS = new Set(["xmod", "x", "plugin"]);
  const CLIENT_GLOBALS = new Set(["nx", "draw", "draw3d", "view", "ent", "input", "sound", "fx", "storage", "ui"]);
  const LUA_STD = {
    string: "byte char find format gmatch gsub len lower match rep reverse sub upper pack unpack packsize",
    table: "concat insert move pack remove sort unpack", math: "abs ceil cos deg exp floor fmod huge log max maxinteger min mininteger modf pi rad random randomseed sin sqrt tan tointeger type ult atan asin acos",
    os: "clock date time", utf8: "char charpattern codepoint codes len offset",
  };
  async function load() {
    const r = await fetch("data/xmod_api.json");
    db = await r.json();
    for (const it of db.items) {
      byName.set(it.name, it);
      const i = it.name.lastIndexOf(".");
      const parent = i < 0 ? "" : it.name.slice(0, i);
      if (!kids.has(parent)) kids.set(parent, []);
      kids.get(parent).push(it);
    }
    // Lua standard library (for completion / not flagging as unknown)
    for (const [lib, names] of Object.entries(LUA_STD)) {
      for (const n of names.split(" ")) {
        const it = { name: lib + "." + n, kind: "function", sig: lib + "." + n + "(...)", doc: "Lua standard library.", pkg: "lua" };
        byName.set(it.name, it);
        if (!kids.has(lib)) kids.set(lib, []);
        kids.get(lib).push(it);
      }
    }
    return db;
  }
  // which db prefix a local alias stands for, from the file's text
  function aliases(text) {
    const a = { ...GLOBAL_ALIASES };
    const re = /local\s+([A-Za-z_]\w*)\s*=\s*require\s*\(?\s*["']([\w.]+)["']\s*\)?[ \t]*(?=$|;|--|\r)/gm;
    let m;
    while ((m = re.exec(text))) { const lib = m[2]; a[m[1]] = LIB_PREFIX[lib] || ("lib:" + lib); }
    // "x" means xmod only when the file does not use x for something else (coordinates!)
    if (/\blocal\s+(?:[\w\s]*,\s*)?x\b|function\s*[\w.:]*\s*\([^)]*\bx\b|\bfor\s+[^=\n]*\bx\b/.test(text) && !/\blocal\s+x\s*=\s*xmod\b/.test(text)) delete a.x;
    // local P, E = xmod.player, xmod.ent   /   local C = xmod.codex   /   local U, menu = require("util"), require("menu")
    const re2 = /local\s+([A-Za-z_]\w*(?:\s*,\s*[A-Za-z_]\w*)*)\s*=\s*([^\n;]+)/g;
    while ((m = re2.exec(text))) {
      const names = m[1].split(",").map(s => s.trim());
      const vals = m[2].replace(/--.*$/, "").split(/,(?![^(]*\))/).map(s => s.trim());
      names.forEach((n, i) => {
        const v = vals[i] || "";
        let r;
        if (/^(?:xmod|x)(?:\.[A-Za-z_]\w*)+$/.test(v)) a[n] = v.replace(/^x\./, "xmod.");
        else if ((r = /^require\s*\(?\s*["']([\w.]+)["']\s*\)?$/.exec(v))) a[n] = LIB_PREFIX[r[1]] || ("lib:" + r[1]);
        else if ((r = /^([A-Za-z_]\w*)\.C$/.exec(v)) && a[r[1]] && /codex/.test(a[r[1]])) a[n] = "xmod.codex";
      });
    }
    return a;
  }
  // "N.text" with N = require("nexus") -> "N.text"; "C.func" with C = xmod.codex -> "xmod.codex.func"
  function canonical(path, al) {
    const parts = path.split(".");
    const head = parts[0];
    if (al && al[head] && !al[head].startsWith("lib:")) return [al[head], ...parts.slice(1)].join(".");
    if (al && al[head] && al[head].startsWith("lib:")) {
      const lib = al[head].slice(4);
      const alias = db.libraries && db.libraries[lib] && db.libraries[lib].alias;
      if (alias) return [alias, ...parts.slice(1)].join(".").replace(/^cx\.C(\.|$)/, "xmod.codex$1");
    }
    if (head === "x" && (!al || al.x)) return ["xmod", ...parts.slice(1)].join(".");
    return path.replace(/^cx\.C(\.|$)/, "xmod.codex$1");
  }
  function get(name) { return byName.get(name); }
  function members(prefix) { return kids.get(prefix) || []; }
  function isKnownPrefix(prefix) { return kids.has(prefix); }
  function allEvents() {
    const ev = db.events.map(e => ({ ...e, kind: "event" }));
    for (const h of db.ham) ev.push({ name: "ham:" + h.name + ":<classname>", args: "this, " + h.args, ret: h.ret, doc: "Ham virtual hook. Add :post for after the original.", pkg: "core", kind: "ham", fn: h.name });
    for (const h of db.reapi) ev.push({ name: h.name, args: h.args, ret: h.ret, doc: "ReAPI hookchain (needs ReGameDLL). Add :post for after the original.", pkg: "core", kind: "reapi" });
    for (const m of db.messages) ev.push({ name: "message:" + m, args: "name, dest, ent, args", doc: "User message " + m + " (observe or block with return true).", pkg: "core", kind: "message" });
    return ev;
  }
  function levenshtein(a, b) {
    if (Math.abs(a.length - b.length) > 3) return 9;
    const d = Array.from({ length: a.length + 1 }, (_, i) => [i]);
    for (let j = 1; j <= b.length; j++) d[0][j] = j;
    for (let i = 1; i <= a.length; i++) for (let j = 1; j <= b.length; j++)
      d[i][j] = Math.min(d[i - 1][j] + 1, d[i][j - 1] + 1, d[i - 1][j - 1] + (a[i - 1] === b[j - 1] ? 0 : 1));
    return d[a.length][b.length];
  }
  function suggest(word, list) {
    let best = null, bd = 99;
    for (const c of list) { const dd = levenshtein(word.toLowerCase(), c.toLowerCase()); if (dd < bd) { bd = dd; best = c; } }
    return bd <= Math.max(2, Math.floor(word.length / 4)) ? best : null;
  }
  // a known event? returns {ok, kind, hint}
  function checkEvent(name) {
    if (!db) return { ok: true };
    const core = new Set(db.events.map(e => e.name));
    if (core.has(name)) return { ok: true, kind: "core" };
    let m;
    if ((m = name.match(/^(touch|think):([\w.]+)$/))) return { ok: true, kind: "core" };
    if ((m = name.match(/^message:svc:\d+$/))) return { ok: true, kind: "message" };
    if ((m = name.match(/^message:(\w+)$/))) {
      if (db.messages.includes(m[1])) return { ok: true, kind: "message" };
      const s = suggest(m[1], db.messages);
      return { ok: false, kind: "message", warn: true, hint: s ? "message:" + s : null, what: "unknown_message" };
    }
    if ((m = name.match(/^ham:(\w+):([\w]+)(:post)?$/))) {
      const fns = db.ham.map(h => h.name);
      if (!fns.includes(m[1])) { const s = suggest(m[1], fns); return { ok: false, kind: "ham", hint: s ? `ham:${s}:${m[2]}${m[3] || ""}` : null, what: "unknown_ham" }; }
      return { ok: true, kind: "ham" };
    }
    if (/^ham:/.test(name)) return { ok: false, kind: "ham", what: "ham_format" };
    if ((m = name.match(/^reapi:(\w+)(:post)?$/))) {
      const hooks = db.reapi.map(h => h.name.slice(6));
      if (!hooks.includes(m[1])) { const s = suggest(m[1], hooks); return { ok: false, kind: "reapi", hint: s ? `reapi:${s}${m[2] || ""}` : null, what: "unknown_reapi" }; }
      return { ok: true, kind: "reapi" };
    }
    if (/^(codex|nexus|physics|mc|bot|xbots)[:_]/.test(name)) return { ok: true, kind: "ext" };
    // custom event: fine, but a likely typo of a core event?
    const s = suggest(name, [...core]);
    if (s && s !== name) return { ok: true, custom: true, hint: s, what: "maybe_typo" };
    return { ok: true, custom: true };
  }
  function eventInfo(name) {
    if (!db) return null;
    let m;
    const e = db.events.find(e => e.name === name);
    if (e) return e;
    if ((m = name.match(/^ham:(\w+):([\w]+)(:post)?$/))) {
      const h = db.ham.find(h => h.name === m[1]);
      if (h) return { name, args: "this (" + m[2] + "), " + h.args + (m[3] ? ", return_value" : ""), ret: h.ret, doc: "Ham virtual hook on " + m[2] + (m[3] ? " (after the original)." : " (before the original; return xmod.HC_SUPERCEDE, value to replace it)."), pkg: "core" };
    }
    if ((m = name.match(/^reapi:(\w+)(:post)?$/))) {
      const h = db.reapi.find(h => h.name === "reapi:" + m[1]);
      if (h) return { name, args: h.args + (m[2] ? ", return_value" : ""), ret: h.ret, doc: "ReAPI hookchain (needs ReGameDLL)" + (m[2] ? ", after the original." : ", before the original."), pkg: "core" };
    }
    if ((m = name.match(/^message:(\w+)$/))) return { name, args: "name, dest, ent, args", doc: "User message " + m[1] + ": args is a table of the values in order. Return true to block it.", pkg: "core" };
    if ((m = name.match(/^(touch|think):([\w.]+)$/))) return db.events.find(e => e.name.startsWith(m[1])) || null;
    return null;
  }
  // required parameter count from a signature "f(a, b [, c])"
  function paramInfo(sig) {
    if (!sig) return null;
    const open = sig.indexOf("(");
    if (open < 0 || !/^[\w.:]+\s*$/.test(sig.slice(0, open))) return null;
    let depth = 0, end = -1;
    for (let i = open; i < sig.length; i++) {
      const c = sig[i];
      if (c === "(" || c === "{" || c === "[") depth++;
      else if (c === ")" || c === "}" || c === "]") { depth--; if (depth === 0 && c === ")") { end = i; break; } }
    }
    if (end < 0) return null;
    const inner = sig.slice(open + 1, end).trim();
    if (!inner) return { min: 0, max: 0, names: [] };
    // split on top-level commas; a "[" starts the optional part
    const parts = []; let cur = "", d = 0, optional = false, optStart = -1;
    for (const c of inner) {
      if (c === "[" && d === 0) { if (optStart < 0) optStart = parts.length + (cur.trim() ? 1 : 0); continue; }
      if (c === "]" && d === 0) continue;
      if (c === "(" || c === "{") d++;
      if (c === ")" || c === "}") d--;
      if (c === "," && d === 0) { if (cur.trim()) parts.push(cur.trim()); cur = ""; continue; }
      cur += c;
    }
    if (cur.trim()) parts.push(cur.trim());
    const names = parts.filter(p => !p.startsWith("..."));
    const vararg = parts.some(p => p.startsWith("..."));
    const min = optStart < 0 ? names.length : Math.min(optStart, names.length);
    return { min, max: vararg ? 99 : names.length, names };
  }
  return { load, get, members, isKnownPrefix, aliases, canonical, allEvents, checkEvent, eventInfo, suggest, paramInfo,
    LUA_GLOBALS, XMOD_GLOBALS, CLIENT_GLOBALS, get db() { return db; } };
})();
