import { LuaFactory } from "wasmoon";
import fs from "fs";
import vm from "vm";
const db = JSON.parse(fs.readFileSync("web/data/xmod_api.json", "utf8"));
const ctx = { console }; vm.createContext(ctx);
vm.runInContext(fs.readFileSync("web/js/templates.js", "utf8") + "\nthis.TEMPLATES=TEMPLATES;", ctx);
function retKind(sig) {
  const m = /(?:→|->)\s*(.+)$/.exec(sig || ""); if (!m) return "x";
  const r = m[1].toLowerCase();
  if (/^(bool|true|false)/.test(r)) return "b";
  if (/^(int|number|float|seconds|count|id\b|ent\b|0|1|n\b)/.test(r)) return "n";
  if (/^(string|text|name|code)/.test(r)) return "s";
  if (/^(list|table|\{)/.test(r)) return "t";
  return "x";
}
const known = {};
for (const it of db.items) {
  const last = it.name.split(".").pop();
  known[it.name] = it.kind === "namespace" ? "ns" : (it.kind === "constant" || /^[A-Z][A-Z0-9_]+$/.test(last) && !it.sig.includes("(")) ? "c" : retKind(it.sig);
  // every prefix is a namespace
  const parts = it.name.split(".");
  for (let i = 1; i < parts.length; i++) { const p = parts.slice(0, i).join("."); if (!known[p] || known[p] !== "ns") known[p] = "ns"; }
}
const knownEvents = {}; for (const e of db.events) knownEvents[e.name] = true;
const mock = fs.readFileSync("web/js/mock_xmod.lua", "utf8");
const f = new LuaFactory();
const only = process.argv[2];
for (const t of ctx.TEMPLATES) {
  if (only && t.id !== only) continue;
  const files = {}; let main = null;
  for (const [p, src] of Object.entries(t.files)) { const pp = p.replaceAll("{NAME}", "demo"); files[pp] = src.replaceAll("{NAME}", "demo"); if (!main && !pp.startsWith("client/") && !pp.startsWith("lang/")) main = pp; }
  const L = await f.createEngine();
  L.global.set("KNOWN", known); L.global.set("KNOWN_EVENTS", knownEvents); L.global.set("FILES", files);
  L.global.set("MAIN", main); L.global.set("LANG", "en"); L.global.set("HAS_REAPI", false); L.global.set("MOCK_SRC", mock);
  try {
    const t0 = Date.now();
    const json = await L.doString(`local f, e = load(MOCK_SRC, "@mock", "t"); if not f then error(e) end; return f()`);
    const r = JSON.parse(json);
    console.log(`== ${t.id} (${Date.now() - t0} ms) errors=${r.errors.length} warn=${r.warnings.length} log=${r.log.length} cmds=${r.commands.length} events=${r.events.length}`);
    for (const e of r.errors) console.log("   ERR", e.file + ":" + e.line, e.msg, "@" + e.step);
    for (const e of r.warnings) console.log("   WARN", e.line, e.msg, "@" + e.step);
    for (const e of r.infos) console.log("   INFO", e.line, e.msg);
    if (only) for (const l of r.log) console.log("   ", l.step, l.kind, l.to, JSON.stringify(l.text));
  } catch (e) { console.log("== " + t.id + " CRASH " + e.message); }
  L.global.close();
}
