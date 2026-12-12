const fs = require("fs"), vm = require("vm");
const ctx = { console, LANG: "en", fetch: async () => ({ json: async () => JSON.parse(fs.readFileSync("web/data/xmod_api.json", "utf8")) }) };
vm.createContext(ctx);
for (const f of ["web/vendor/luaparse.js", "web/js/api.js", "web/js/lint.js", "web/js/templates.js"]) vm.runInContext(fs.readFileSync(f, "utf8").replace(/^const (API|Lint|TEMPLATES|TEMPLATE_TAGS) =/mg, "this.$1 ="), ctx, { filename: f });
(async () => {
  await ctx.API.load();
  const targets = process.argv.slice(2);
  const items = [];
  if (!targets.length) for (const t of ctx.TEMPLATES) for (const [p, src] of Object.entries(t.files)) items.push([t.id + "/" + p, src.replaceAll("{NAME}", "demo"), p]);
  else for (const f of targets) items.push([f, fs.readFileSync(f, "utf8"), f]);
  let n = 0;
  for (const [name, src, p] of items) {
    if (!p.endsWith(".lua")) continue;
    const r = ctx.Lint.analyze(src, p);
    const bad = r.diags.filter(d => d.sev !== "info");
    n += bad.length;
    for (const d of bad) console.log(name + ":" + d.line, d.sev, d.title, "|", d.hint);
  }
  console.log("total", n, "in", items.length);
})();
