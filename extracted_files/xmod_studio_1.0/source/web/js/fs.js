// xmod Studio — file system layer.
//   "local":   real files through the xmod Studio launcher (http://127.0.0.1:<port>/api/...)
//   "browser": files kept in localStorage (when the page is opened without the launcher)
const FS = (() => {
  let mode = "browser";
  const TOKEN = new URLSearchParams(location.search).get("t") || sessionStorage.getItem("xs.token") || "";
  if (TOKEN) sessionStorage.setItem("xs.token", TOKEN);

  async function api(path, opts = {}) {
    const r = await fetch("/api/" + path, { ...opts, headers: { "X-Token": TOKEN, ...(opts.headers || {}) } });
    if (!r.ok) throw new Error((await r.text()) || r.statusText);
    const ct = r.headers.get("content-type") || "";
    return ct.includes("json") ? r.json() : r.text();
  }
  const q = o => Object.entries(o).map(([k, v]) => k + "=" + encodeURIComponent(v)).join("&");

  // ---------------------------------------------------------------- browser backend
  const KEY = "xs.vfs";
  function vload() { try { return JSON.parse(localStorage.getItem(KEY)) || {}; } catch { return {}; } }
  function vsave(v) { localStorage.setItem(KEY, JSON.stringify(v)); }
  const norm = p => p.replace(/\\/g, "/").replace(/\/+/g, "/").replace(/\/$/, "");
  const V = {
    async info() { return { mode: "browser", home: "/projects", docs: "/projects" }; },
    async list(dir) {
      dir = norm(dir); const v = vload(); const out = new Map();
      for (const p of Object.keys(v)) {
        if (!p.startsWith(dir + "/")) continue;
        const rest = p.slice(dir.length + 1); const i = rest.indexOf("/");
        const name = i < 0 ? rest : rest.slice(0, i);
        if (name === ".keep") continue;
        if (!out.has(name)) out.set(name, { name, dir: i >= 0, size: i < 0 ? v[p].length : 0 });
      }
      return [...out.values()];
    },
    async read(p) { const v = vload(); p = norm(p); if (!(p in v)) throw new Error("not found: " + p); return v[p]; },
    async write(p, text) { const v = vload(); v[norm(p)] = text; vsave(v); return true; },
    async mkdir(p) { const v = vload(); v[norm(p) + "/.keep"] = ""; vsave(v); return true; },
    async remove(p) { const v = vload(); p = norm(p); for (const k of Object.keys(v)) if (k === p || k.startsWith(p + "/")) delete v[k]; vsave(v); return true; },
    async rename(a, b) { const v = vload(); a = norm(a); b = norm(b); for (const k of Object.keys(v)) if (k === a || k.startsWith(a + "/")) { v[b + k.slice(a.length)] = v[k]; delete v[k]; } vsave(v); return true; },
    async exists(p) { const v = vload(); p = norm(p); return Object.keys(v).some(k => k === p || k.startsWith(p + "/")); },
    async pick() { return null; },
    async walk(dir, exts) {
      dir = norm(dir); const v = vload();
      return Object.keys(v).filter(k => k.startsWith(dir + "/") && !k.endsWith("/.keep") && (!exts || exts.some(e => k.endsWith(e)))).map(k => ({ path: k, text: v[k] }));
    },
  };
  // ---------------------------------------------------------------- local backend (launcher)
  const L = {
    async info() { return api("info"); },
    async list(dir) { return api("list?" + q({ path: dir })); },
    async read(p) { return api("read?" + q({ path: p })); },
    async write(p, text) { return api("write?" + q({ path: p }), { method: "POST", body: text }); },
    async mkdir(p) { return api("mkdir?" + q({ path: p }), { method: "POST" }); },
    async remove(p) { return api("remove?" + q({ path: p }), { method: "POST" }); },
    async rename(a, b) { return api("rename?" + q({ from: a, to: b }), { method: "POST" }); },
    async exists(p) { return (await api("exists?" + q({ path: p }))).exists; },
    async pick() { const r = await api("pick", { method: "POST" }); return r.path || null; },
    async walk(dir, exts) { return api("walk?" + q({ path: dir, ext: (exts || []).join(",") })); },
  };
  let B = V;
  return {
    async init() {
      try {
        const info = await (TOKEN ? L.info() : Promise.reject());
        mode = "local"; B = L;
        api("ping").catch(() => {});
        setInterval(() => api("ping").catch(() => {}), 10000);   // the launcher closes itself when the window is gone
        return info;
      } catch { mode = "browser"; B = V; return V.info(); }
    },
    get mode() { return mode; },
    list: (...a) => B.list(...a), read: (...a) => B.read(...a), write: (...a) => B.write(...a), mkdir: (...a) => B.mkdir(...a),
    remove: (...a) => B.remove(...a), rename: (...a) => B.rename(...a), exists: (...a) => B.exists(...a), pick: (...a) => B.pick(...a),
    walk: (...a) => B.walk(...a),
    join: (...p) => norm(p.filter(Boolean).join("/")),
    dirname: p => { p = norm(p); const i = p.lastIndexOf("/"); return i <= 0 ? p.slice(0, i + 1) || "/" : p.slice(0, i); },
    basename: p => norm(p).split("/").pop(),
    norm,
  };
})();
