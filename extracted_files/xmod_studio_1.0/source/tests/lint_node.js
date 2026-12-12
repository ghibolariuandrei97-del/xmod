const fs = require("fs"), vm = require("vm");
const ctx = { console, LANG: "en", fetch: async () => ({ json: async () => JSON.parse(fs.readFileSync("web/data/xmod_api.json", "utf8")) }) };
ctx.window = ctx; vm.createContext(ctx);
for (const f of ["web/vendor/luaparse.js", "web/js/api.js", "web/js/lint.js"]) vm.runInContext(fs.readFileSync(f, "utf8").replace(/^const (API|Lint) =/m, "this.$1 ="), ctx, { filename: f });
(async () => {
  await ctx.API.load();
  const code = process.argv[2] ? fs.readFileSync(process.argv[2], "utf8") : fs.readFileSync(0, "utf8");
  const r = ctx.Lint.analyze(code, process.argv[3] || "test.lua");
  for (const d of r.diags) console.log(d.sev, d.line + ":" + d.col, d.title, "|", d.hint, d.fix ? JSON.stringify(d.fix) : "");
})();
