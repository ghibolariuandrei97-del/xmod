// xmod Studio — the application: tabs, explorer, search, library, examples, checker, test runner, install
(() => {
  const $ = (s, r = document) => r.querySelector(s);
  const $$ = (s, r = document) => [...r.querySelectorAll(s)];
  const esc = s => String(s == null ? "" : s).replace(/[&<>"']/g, c => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c]));
  const TEXT_EXT = [".lua", ".txt", ".ini", ".cfg", ".md", ".json"];
  const LS = {
    get(k, d) { try { const v = localStorage.getItem("xs." + k); return v == null ? d : JSON.parse(v); } catch { return d; } },
    set(k, v) { try { localStorage.setItem("xs." + k, JSON.stringify(v)); } catch {} },
  };
  const S = Object.assign({ theme: "dark", fontSize: 14, minimap: true, wrap: false, autosave: false, lintLive: true, reduce: false, serverDir: "", reapi: true },
    LS.get("settings", {}));
  const saveSettings = () => LS.set("settings", S);

  let monaco, editor, worker, info = {}, root = null;
  const tabs = [];            // {path, model, savedVersion, view}
  let active = null;
  const diagByPath = new Map();     // path -> [diags]
  let lastReport = null;

  // ------------------------------------------------------------- small UI helpers
  function toast(msg, kind = "", ms = 3200) {
    const d = document.createElement("div");
    d.className = "toast " + kind; d.innerHTML = msg;
    $("#toasts").appendChild(d);
    setTimeout(() => d.remove(), ms);
  }
  function modal(html, onReady) {
    $("#modal-body").innerHTML = html;
    $("#modal").classList.remove("hidden");
    const close = () => $("#modal").classList.add("hidden");
    $$("[data-close]", $("#modal")).forEach(b => b.onclick = close);
    if (onReady) onReady(close);
    const f = $("#modal input:not([type=checkbox])"); if (f) setTimeout(() => { f.focus(); f.select(); }, 30);
    return close;
  }
  $("#modal").addEventListener("mousedown", e => { if (e.target.id === "modal") $("#modal").classList.add("hidden"); });
  function ask(title, label, value, okText) {
    return new Promise(res => {
      modal(`<h2>${esc(title)}</h2><label class="f">${esc(label)}</label><input class="input" id="ask-in" value="${esc(value || "")}">
        <div class="foot"><button class="btn" data-close>${t("cancel")}</button><button class="btn primary" id="ask-ok">${esc(okText || t("ok"))}</button></div>`, close => {
        const done = v => { close(); res(v); };
        $("#ask-ok").onclick = () => done($("#ask-in").value.trim());
        $("#ask-in").onkeydown = e => { if (e.key === "Enter") done($("#ask-in").value.trim()); if (e.key === "Escape") done(null); };
        $$("[data-close]", $("#modal")).forEach(b => b.onclick = () => done(null));
      });
    });
  }
  function confirmBox(text, okText) {
    return new Promise(res => {
      modal(`<p>${text}</p><div class="foot"><button class="btn" data-close>${t("cancel")}</button><button class="btn primary" id="cf-ok">${esc(okText || t("ok"))}</button></div>`, close => {
        $("#cf-ok").onclick = () => { close(); res(true); };
        $$("[data-close]", $("#modal")).forEach(b => b.onclick = () => { close(); res(false); });
      });
    });
  }
  const debounce = (fn, ms) => { let h; return (...a) => { clearTimeout(h); h = setTimeout(() => fn(...a), ms); }; };
  const rel = p => root && p.startsWith(root + "/") ? p.slice(root.length + 1) : FS.basename(p);
  const extOf = p => (p.match(/\.[^./]+$/) || [""])[0].toLowerCase();
  const langOf = p => ({ ".lua": "lua", ".md": "markdown", ".json": "json", ".ini": "ini", ".cfg": "ini" }[extOf(p)] || "plaintext");

  // ------------------------------------------------------------- worker (real Lua 5.4)
  let wseq = 0; const wpend = new Map();
  function startWorker() {
    worker = new Worker("js/worker.js");
    worker.onmessage = e => { const p = wpend.get(e.data.id); if (!p) return; wpend.delete(e.data.id); e.data.ok ? p.res(e.data.result) : p.rej(new Error(e.data.error)); };
    worker.onerror = e => { console.error("worker", e); };
  }
  function wcall(msg, timeout = 15000) {
    return new Promise((res, rej) => {
      const id = ++wseq; wpend.set(id, { res, rej });
      worker.postMessage({ ...msg, id });
      setTimeout(() => { if (wpend.has(id)) { wpend.delete(id); worker.terminate(); startWorker(); rej(new Error("timeout")); } }, timeout);
    });
  }

  // ------------------------------------------------------------- theme & language
  function applyTheme() {
    document.documentElement.dataset.theme = S.theme;
    $("#btn-theme").innerHTML = `<i class="ic ${S.theme === "dark" ? "ic-sun" : "ic-moon"}"></i>`;
    if (monaco) monaco.editor.setTheme(S.theme === "dark" ? "xmod-dark" : "xmod-light");
  }
  function applyLang() {
    applyI18n();
    $("#btn-lang").textContent = LANG === "ro" ? "EN" : "RO";
    $("#btn-lang").title = LANG === "ro" ? "Switch to English" : "Schimbă în română";
    renderWelcome(); renderExamples(); renderSettings(); renderLibTabs(); renderLibList(); renderTree(); renderStatus();
    if (active) lintNow(active);
    if (lastReport) { renderReport(lastReport); renderChat(lastReport); }
    if ($("#search-input").value) doSearch();
  }

  // ------------------------------------------------------------- tabs & editor
  function tabOf(path) { return tabs.find(x => x.path === path); }
  async function openFile(path, line, col) {
    let tb = tabOf(path);
    if (!tb) {
      let text;
      try { text = await FS.read(path); } catch (e) { toast(esc(e.message), "err"); return; }
      const uri = monaco.Uri.from({ scheme: "file", path: "/" + path.replace(/^\/+/, "") });
      let model = monaco.editor.getModel(uri);
      if (model) model.setValue(text); else model = monaco.editor.createModel(text, langOf(path), uri);
      tb = { path, model, savedVersion: model.getAlternativeVersionId(), view: null };
      model.onDidChangeContent(() => { renderTabs(); if (S.lintLive) lintSoon(tb); if (S.autosave) autosaveSoon(tb); });
      tabs.push(tb);
    }
    activate(tb);
    if (line) { editor.revealLineInCenter(line); editor.setPosition({ lineNumber: line, column: col || 1 }); editor.focus(); }
    rememberTabs();
    return tb;
  }
  function activate(tb) {
    if (active && active !== tb) active.view = editor.saveViewState();
    active = tb;
    $("#welcome").classList.add("hidden"); $("#docview").classList.add("hidden");
    editor.setModel(tb.model);
    if (tb.view) editor.restoreViewState(tb.view);
    editor.focus();
    renderTabs(); renderTreeActive(); lintNow(tb); renderStatus();
  }
  const dirty = tb => tb.model.getAlternativeVersionId() !== tb.savedVersion;
  function renderTabs() {
    const box = $("#tabs");
    box.innerHTML = "";
    for (const tb of tabs) {
      const d = document.createElement("div");
      const errs = (diagByPath.get(tb.path) || []).some(x => x.sev === "error");
      d.className = "tab" + (tb === active && $("#docview").classList.contains("hidden") ? " active" : "") + (dirty(tb) ? " dirty" : "");
      d.title = tb.path;
      d.innerHTML = `<i class="ic ic-lua fi"></i><span class="nm">${esc(FS.basename(tb.path))}</span>${errs ? '<span class="err-dot"></span>' : ""}<span class="x"><i class="ic ic-close"></i></span>`;
      d.onmousedown = e => { if (e.button === 1) { e.preventDefault(); closeTab(tb); } };
      d.onclick = e => { if (e.target.closest(".x")) closeTab(tb); else activate(tb); };
      box.appendChild(d);
    }
    if ($("#docview").dataset.open === "1") {
      const d = document.createElement("div");
      d.className = "tab" + (!$("#docview").classList.contains("hidden") ? " active" : "");
      d.innerHTML = `<i class="ic ic-book fi" style="color:var(--acc)"></i><span class="nm">${t("docs")}</span><span class="x"><i class="ic ic-close"></i></span>`;
      d.onclick = e => { if (e.target.closest(".x")) closeDocs(); else showDocTab(); };
      box.appendChild(d);
    }
  }
  async function closeTab(tb) {
    if (dirty(tb) && !(await confirmBox(t("confirm_close", esc(FS.basename(tb.path))), t("close")))) return;
    const i = tabs.indexOf(tb);
    tabs.splice(i, 1);
    tb.model.dispose();
    diagByPath.delete(tb.path);
    if (active === tb) {
      active = null;
      const next = tabs[i] || tabs[i - 1];
      if (next) activate(next); else { editor.setModel(null); showWelcome(); }
    }
    renderTabs(); rememberTabs(); renderProblems();
  }
  function showWelcome() { if (!tabs.length) { $("#welcome").classList.remove("hidden"); $("#docview").classList.add("hidden"); renderWelcome(); } }
  async function save(tb = active, quiet) {
    if (!tb) return;
    try {
      await FS.write(tb.path, tb.model.getValue());
      tb.savedVersion = tb.model.getAlternativeVersionId();
      renderTabs();
      if (!quiet) toast(t("saved") + ": " + esc(FS.basename(tb.path)), "ok", 1500);
    } catch (e) { toast(t("save_failed") + ": " + esc(e.message), "err"); }
  }
  async function saveAll() { for (const tb of tabs) if (dirty(tb)) await save(tb, true); }
  const autosaveTimers = new WeakMap();
  function autosaveSoon(tb) { clearTimeout(autosaveTimers.get(tb)); autosaveTimers.set(tb, setTimeout(() => { if (dirty(tb)) save(tb, true); }, 1500)); }
  function rememberTabs() { LS.set("tabs", { root, files: tabs.map(x => x.path), active: active && active.path }); }

  // ------------------------------------------------------------- checking (live)
  const lintTimers = new WeakMap();
  function lintSoon(tb) { clearTimeout(lintTimers.get(tb)); lintTimers.set(tb, setTimeout(() => lintNow(tb), 380)); }
  function nearCol(lineText, msg) {
    const m = msg.match(/near '([^']*)'/);
    if (m) { const i = lineText.indexOf(m[1]); if (i >= 0) return [i + 1, i + 1 + Math.max(1, m[1].length)]; }
    const s = lineText.search(/\S/);
    return [s < 0 ? 1 : s + 1, lineText.length + 1];
  }
  async function checkText(path, text) {
    if (extOf(path) !== ".lua") return [];
    const { diags } = Lint.analyze(text, path);
    let syn = null;
    try { syn = (await wcall({ type: "syntax", files: [{ path, text }] }))[0]; } catch (e) { console.warn(e); }
    if (syn && !syn.ok) {
      const ex = Lint.explain(syn.msg);
      const line = Math.max(1, Math.min(syn.line, text.split("\n").length));
      const lineText = text.split("\n")[line - 1] || "";
      const [c1, c2] = nearCol(lineText, syn.msg);
      // when Lua points at the end of the file, a hint line from the explanation is more useful
      const foreign = diags.some(d => d.line === line && d.foreign);
      if (!foreign) diags.unshift({ sev: "error", line, col: c1, endLine: line, endCol: c2, title: ex.title, hint: ex.hint, raw: syn.msg, syntax: true });
      if (ex.line && ex.line !== line) diags.push({ sev: "info", line: ex.line, col: 1, endLine: ex.line, endCol: (text.split("\n")[ex.line - 1] || "").length + 1, title: LANG === "ro" ? "Blocul care nu e închis începe aici" : "The block that is not closed starts here", hint: "" });
      // the AST checks are unreliable past a syntax error: keep only the foreign-syntax hints
      return diags;
    }
    return diags;
  }
  async function lintNow(tb) {
    if (!tb || tb.model.isDisposed()) return;
    const ver = tb.model.getVersionId();
    const diags = await checkText(tb.path, tb.model.getValue());
    if (tb.model.isDisposed() || tb.model.getVersionId() !== ver) return;
    setDiags(tb, diags);
  }
  function setDiags(tb, diags) {
    diagByPath.set(tb.path, diags);
    const sev = { error: monaco.MarkerSeverity.Error, warning: monaco.MarkerSeverity.Warning, info: monaco.MarkerSeverity.Info };
    monaco.editor.setModelMarkers(tb.model, "xmod", diags.map(d => ({
      severity: sev[d.sev], startLineNumber: d.line, startColumn: d.col, endLineNumber: d.endLine || d.line, endColumn: Math.max(d.endCol || d.col + 1, d.col + 1),
      message: d.title + (d.hint ? "\n" + d.hint : ""), source: "xmod Studio",
    })));
    LuaLang.setFixes(tb.model, diags.filter(d => d.fix).map(d => ({ line: d.line, col: d.col, title: d.title, fix: d.fix })));
    renderProblems(); renderTabs(); renderStatus(); renderTreeBadges();
  }
  function renderProblems() {
    const box = $("#panel-problems");
    const list = [];
    for (const [path, ds] of diagByPath) for (const d of ds) list.push({ path, ...d });
    const order = { error: 0, warning: 1, info: 2 };
    list.sort((a, b) => (a.path === (active && active.path) ? -1 : 0) - (b.path === (active && active.path) ? -1 : 0) || a.path.localeCompare(b.path) || order[a.sev] - order[b.sev] || a.line - b.line);
    const ne = list.filter(d => d.sev === "error").length, nw = list.filter(d => d.sev === "warning").length;
    const cnt = $("#problems-count"); cnt.textContent = ne + nw; cnt.classList.toggle("err", ne > 0);
    if (!list.length) { box.innerHTML = `<div class="empty ${tabs.length ? "ok" : ""}">${tabs.length ? "✓ " + t("no_problems") : t("no_file")}</div>`; return; }
    let html = "", lastPath = null;
    const multi = new Set(list.map(d => d.path)).size > 1;
    for (const d of list) {
      if (multi && d.path !== lastPath) { html += `<div class="sr-file"><i class="ic ic-lua" style="color:var(--blue)"></i>${esc(rel(d.path))}</div>`; lastPath = d.path; }
      html += `<div class="prob" data-path="${esc(d.path)}" data-line="${d.line}" data-col="${d.col}"><span class="sev ${d.sev}"></span>
        <div class="msg">${esc(d.title)}${d.hint ? `<div class="hint">${esc(d.hint)}</div>` : ""}</div><span class="where">${esc(FS.basename(d.path))}:${d.line}</span></div>`;
    }
    box.innerHTML = html;
    $$(".prob", box).forEach(p => p.onclick = () => openFile(p.dataset.path, +p.dataset.line, +p.dataset.col));
  }

  // ------------------------------------------------------------- check all (F7)
  async function projectFiles(exts = TEXT_EXT) {
    if (!root) return active ? [{ path: active.path, text: active.model.getValue() }] : [];
    let files = [];
    try { files = await FS.walk(root, exts); } catch (e) { toast(esc(e.message), "err"); }
    // open editors win over the disk
    const map = new Map(files.map(f => [FS.norm(f.path), f.text]));
    for (const tb of tabs) if (exts.includes(extOf(tb.path))) map.set(tb.path, tb.model.getValue());
    return [...map].map(([path, text]) => ({ path, text }));
  }
  async function checkAll() {
    setBusy("#btn-check", true);
    const files = (await projectFiles([".lua"])).slice(0, 300);
    let ne = 0, nw = 0;
    for (const f of files) {
      const ds = await checkText(f.path, f.text);
      diagByPath.set(f.path, ds);
      const tb = tabOf(f.path);
      if (tb) setDiags(tb, ds);
      ne += ds.filter(d => d.sev === "error").length; nw += ds.filter(d => d.sev === "warning").length;
    }
    renderProblems(); renderTreeBadges(); showPanel("problems");
    setBusy("#btn-check", false);
    toast(ne + nw === 0 ? "✓ " + t("check_ok") + ` (${files.length})` : t("check_errors", ne, nw), ne ? "err" : nw ? "warn" : "ok");
  }
  function setBusy(sel, on) { const b = $(sel); b.disabled = on; b.classList.toggle("busy", on); }

  // ------------------------------------------------------------- test (F5)
  function knownTables() {
    if (knownTables.cache) return knownTables.cache;
    const known = {};
    const retKind = sig => {
      const m = /(?:→|->)\s*(.+)$/.exec(sig || ""); if (!m) return "x";
      const r = m[1].toLowerCase();
      if (/^(bool|true|false)/.test(r)) return "b";
      if (/^(int|number|float|seconds|count|id\b|ent\b|0|1|n\b)/.test(r)) return "n";
      if (/^(string|text|name|code)/.test(r)) return "s";
      if (/^(list|table|\{)/.test(r)) return "t";
      return "x";
    };
    for (const it of API.db.items) {
      const last = it.name.split(".").pop();
      known[it.name] = it.kind === "namespace" ? "ns" : (it.kind === "constant" || /^[A-Z][A-Z0-9_]+$/.test(last) && !(it.sig || "").includes("(")) ? "c" : retKind(it.sig);
      const parts = it.name.split(".");
      for (let i = 1; i < parts.length; i++) known[parts.slice(0, i).join(".")] = "ns";
    }
    return (knownTables.cache = { knownNames: Object.keys(known), knownKinds: Object.values(known), eventNames: API.db.events.map(e => e.name) });
  }
  async function runTest() {
    if (!active || extOf(active.path) !== ".lua") { toast(LANG === "ro" ? "Deschide pluginul (.lua) pe care vrei să-l testezi." : "Open the plugin (.lua) you want to test.", "warn"); return; }
    setBusy("#btn-test", true);
    showPanel("output");
    $("#panel-output").innerHTML = `<div class="out-line dim">${t("testing")}</div>`;
    try {
      const files = await projectFiles([".lua", ".txt"]);
      const base = root || FS.dirname(active.path);
      const relp = p => p.startsWith(base + "/") ? p.slice(base.length + 1) : FS.basename(p);
      const main = relp(active.path);
      let client = /(^|\/)client\//.test(main) || /\bnx\.(on|receive)\s*\(/.test(active.model.getValue());
      // syntax first: a plugin that does not compile cannot be tested
      const syn = (await wcall({ type: "syntax", files: [{ path: main, text: active.model.getValue() }] }))[0];
      if (!syn.ok) {
        const ex = Lint.explain(syn.msg);
        lastReport = { syntax: true, file: main, line: syn.line, title: ex.title, hint: ex.hint, raw: syn.msg };
        renderReport(lastReport);
        return;
      }
      if (client) {
        lastReport = { client: true, file: main };
        renderReport(lastReport);
        return;
      }
      const r = await wcall({ type: "test", ...knownTables(), filePaths: files.map(f => relp(f.path)), fileSrcs: files.map(f => f.text), main, lang: LANG, reapi: S.reapi }, 20000);
      r.file = main; r.base = base;
      lastReport = r;
      renderReport(r);
      renderChat(r);
      // the test errors also go into Problems
      const tb = active;
      const extra = r.errors.filter(e => e.file === main).map(e => { const ex = Lint.explain(e.msg); return { sev: "error", line: Math.max(1, e.line), col: 1, endLine: Math.max(1, e.line), endCol: 999, title: "Test: " + ex.title, hint: ex.hint }; });
      if (extra.length) setDiags(tb, [...(diagByPath.get(tb.path) || []).filter(d => !d.title.startsWith("Test: ")), ...extra]);
      toast(r.errors.length ? t("test_fail") + ` (${r.errors.length})` : "✓ " + t("test_ok"), r.errors.length ? "err" : r.warnings.length ? "warn" : "ok");
    } catch (e) {
      $("#panel-output").innerHTML = `<div class="out-line err">${esc(e.message === "timeout" ? (LANG === "ro" ? "Testul a durat prea mult și a fost oprit (buclă infinită la încărcare?)." : "The test took too long and was stopped (an endless loop while loading?).") : e.message)}</div>`;
    } finally { setBusy("#btn-test", false); }
  }
  const STEP_NAMES = {
    en: { load: "loading", precache: "precache", init: "init", config: "config", join: "players join", spawn: "spawn", round: "new round", commands: "commands", menu: "menu", fight: "a kill (Andrew kills Player2)", time: "2 minutes pass", leave: "Player2 leaves", map_end: "map end", frames: "frames" },
    ro: { load: "încărcare", precache: "precache", init: "init", config: "config", join: "intră jucătorii", spawn: "spawn", round: "rundă nouă", commands: "comenzi", menu: "meniu", fight: "un kill (Andrew îl omoară pe Player2)", time: "trec 2 minute", leave: "Player2 iese", map_end: "final de hartă", frames: "cadre" },
  };
  const stepName = s => (STEP_NAMES[LANG] || STEP_NAMES.en)[s] || s;
  function renderReport(r) {
    const box = $("#panel-output");
    const R = LANG === "ro";
    const L = [];
    const line = (cls, html) => L.push(`<div class="out-line ${cls}">${html}</div>`);
    const link = (file, ln, text) => `<a data-file="${esc(file)}" data-line="${ln}">${esc(text)}</a>`;
    if (r.syntax) {
      line("head err", "✗ " + (R ? "Pluginul nu se poate încărca: greșeală de scriere" : "The plugin cannot load: syntax error"));
      line("err", link(r.file, r.line, r.file + ":" + r.line) + "  " + esc(r.title));
      if (r.hint) line("dim", esc(r.hint));
      line("dim", "Lua: " + esc(r.raw));
    } else if (r.client) {
      line("head", "ℹ " + (R ? "Acesta e un script de client (NexusScript)" : "This is a client script (NexusScript)"));
      line("dim", R ? "Rulează pe PC-ul jucătorului, nu pe server. Sintaxa e corectă. Testează fișierul de server care îl trimite (N.lua.file)." : "It runs on the player's PC, not on the server. The syntax is correct. Test the server file that sends it (N.lua.file).");
    } else {
      const ok = r.errors.length === 0;
      line("head " + (ok ? "ok" : "err"), (ok ? "✓ " + t("test_ok") : "✗ " + t("test_fail")) + `  —  ${esc(r.plugin.name || r.file)}${r.plugin.version ? " " + esc(r.plugin.version) : ""}  <span class="dim">(${r.ms} ms)</span>`);
      line("dim", R ? "Server simulat: de_dust2, 3 jucători (Andrew = admin, Player2, BOT Rusty), un kill, 2 minute de joc, fiecare comandă rulată." : "Simulated server: de_dust2, 3 players (Andrew = admin, Player2, BOT Rusty), one kill, 2 minutes of play, every command run.");
      if (r.errors.length) {
        line("head err", (R ? "Erori" : "Errors") + ` (${r.errors.length})`);
        for (const e of r.errors) {
          const ex = Lint.explain(e.msg);
          line("err", link(e.file, e.line, e.file + ":" + e.line) + "  " + esc(ex.title) + (e.count > 1 ? `  ×${e.count}` : "") + `  <span class="dim">· ${esc(stepName(e.step))}</span>`);
          if (ex.hint) line("dim", "    " + esc(ex.hint));
          if (ex.title !== e.msg) line("dim", "    Lua: " + esc(e.msg));
        }
      }
      if (r.warnings.length) {
        line("head warn", (R ? "Atenție" : "Warnings") + ` (${r.warnings.length})`);
        for (const e of r.warnings) line("warn", link(e.file, e.line, e.file + ":" + e.line) + "  " + esc(e.msg) + (e.count > 1 ? `  ×${e.count}` : ""));
      }
      if (r.infos.length) {
        line("head", R ? "Note" : "Notes");
        for (const e of r.infos) line("dim", (e.line ? link(e.file, e.line, e.file + ":" + e.line) + "  " : "") + esc(e.msg));
      }
      line("head", R ? "Ce face pluginul" : "What the plugin does");
      if (r.commands.length) line("", (R ? "Comenzi: " : "Commands: ") + r.commands.map(c => `<b>${esc(c.name)}</b>${c.flags ? ` <span class="dim">[${esc(c.flags)}]</span>` : ""}`).join(", "));
      if (r.events.length) line("", (R ? "Evenimente: " : "Events: ") + r.events.map(e => `${esc(e.name)}${e.fired ? ` <span class="dim">×${e.fired}</span>` : ` <span class="dim">(${R ? "nu a pornit în test" : "not fired in the test"})</span>`}`).join(", "));
      if (r.cvars.length) line("", "Cvars: " + r.cvars.map(c => `${esc(c.name)} = "${esc(c.value)}"`).join(", "));
      if (r.stats.timers) line("", (R ? "Timere create: " : "Timers created: ") + r.stats.timers + (r.stats.timer_runs ? (R ? ", rulate de " : ", ran ") + r.stats.timer_runs + (R ? " ori" : " times") : ""));
      for (const v of r.vaults) line("", `Vault <b>${esc(v.name)}</b>: ${v.count} ${R ? "intrări" : "entries"}${v.sample ? ` <span class="dim">— ${esc(v.sample.slice(0, 120))}</span>` : ""}`);
      const nchat = r.log.filter(l => ["chat", "hud", "center", "menu"].includes(l.kind)).length;
      line("", (R ? "Mesaje către jucători: " : "Messages to players: ") + nchat + (nchat ? `  <a data-panel="chat">${R ? "vezi jocul simulat →" : "see the simulated game →"}</a>` : ""));
    }
    box.innerHTML = L.join("");
    $$("a[data-file]", box).forEach(a => a.onclick = () => {
      const base = r.base || root || "";
      openFile(a.dataset.file.includes("/") && !base ? a.dataset.file : FS.join(base, a.dataset.file), +a.dataset.line);
    });
    $$("a[data-panel]", box).forEach(a => a.onclick = () => showPanel(a.dataset.panel));
  }
  function colorize(text) {
    // CS chat colour codes -> spans
    let s = esc(text).replace(/\^([1-4])/g, (m, n) => ({ 1: "{y}", 3: "{t}", 4: "{g}" }[n] || ""))
      .replace(/!([ytg])/g, "{$1}");
    let out = "", cls = "c-y";
    const parts = s.split(/(\{(?:y|n|default|t|team|g|green|red|blue|grey)\})/);
    for (const p of parts) {
      const m = p.match(/^\{(\w+)\}$/);
      if (m) { cls = { y: "c-y", n: "c-y", default: "c-y", t: "c-t", team: "c-t", g: "c-g", green: "c-g", red: "c-red", blue: "c-blue", grey: "c-grey" }[m[1]]; continue; }
      if (p) out += `<span class="${cls}">${p}</span>`;
    }
    return out;
  }
  function renderChat(r) {
    const box = $("#panel-chat");
    if (!r || !r.log) { box.innerHTML = `<div class="empty">${t("no_sim")}</div>`; return; }
    const names = { 0: LANG === "ro" ? "toți" : "all", 1: "Andrew", 2: "Player2", 3: "BOT Rusty" };
    let html = `<div class="chatlog">`, last = null;
    for (const l of r.log) {
      if (l.step !== last) { html += `<div class="ln who" style="margin-top:6px">— ${esc(stepName(l.step))} ${l.t ? `(${l.t.toFixed(1)} s)` : ""}</div>`; last = l.step; }
      const who = `<span class="who">→ ${esc(names[l.to] || "#" + l.to)}</span>`;
      if (l.kind === "chat") html += `<div class="ln">${who}${colorize(l.text)}</div>`;
      else if (l.kind === "say") html += `<div class="ln"><span class="c-t">${esc(names[l.to] || "server")}</span><span class="c-y"> :  ${esc(l.text)}</span></div>`;
      else if (l.kind === "cmd") html += `<div class="ln con">] ${esc(l.text)} <span class="who">(${esc(names[l.to] || "server")})</span></div>`;
      else if (l.kind === "center") html += `<div class="ln center">${who}[center] ${esc(l.text)}</div>`;
      else if (l.kind === "hud") html += `<div class="ln hud">${who}[HUD] ${esc(l.text)}</div>`;
      else if (l.kind === "menu") html += `<div class="ln hud" style="white-space:pre">${who}${esc(l.text)}</div>`;
      else if (l.kind === "pick") html += `<div class="ln con">${esc(names[l.to])} ${LANG === "ro" ? "alege" : "picks"} ${esc(l.text)}</div>`;
      else if (l.kind === "deny") html += `<div class="ln c-red">${who}${esc(l.text)}</div>`;
      else html += `<div class="ln con">${l.to ? who : ""}[${esc(l.kind)}] ${esc(l.text)}</div>`;
    }
    if (!r.log.length) html += `<div class="ln con">${LANG === "ro" ? "Pluginul nu a trimis niciun mesaj în test." : "The plugin sent no messages during the test."}</div>`;
    box.innerHTML = html + "</div>";
  }
  function showPanel(name) {
    $$(".btab").forEach(b => b.classList.toggle("active", b.dataset.panel === name));
    $$("#bottom .panel").forEach(p => p.classList.toggle("hidden", p.id !== "panel-" + name));
    $("#bottom").classList.remove("collapsed");
    if (name === "chat" && !$("#panel-chat").innerHTML) renderChat(lastReport);
  }

  // ------------------------------------------------------------- explorer
  const openDirs = new Set(LS.get("openDirs", []));
  async function renderTree() {
    const box = $("#tree");
    $("#project-name").textContent = root ? FS.basename(root) : "";
    if (!root) {
      box.innerHTML = `<div class="tree-empty">${t("tree_empty")}<br><button class="btn primary sm" id="tree-open">${t("choose_folder")}</button> <button class="btn sm" id="tree-new">${t("new_plugin")}</button></div>`;
      $("#tree-open").onclick = openFolder; $("#tree-new").onclick = () => newPlugin();
      return;
    }
    box.innerHTML = "";
    await renderDir(box, root, 0);
    renderTreeActive(); renderTreeBadges();
  }
  async function renderDir(box, dir, depth) {
    let list = [];
    try { list = await FS.list(dir); } catch (e) { box.insertAdjacentHTML("beforeend", `<div class="tree-empty">${esc(e.message)}</div>`); return; }
    list = list.filter(e => !e.name.startsWith(".") && (e.dir || TEXT_EXT.includes(extOf(e.name))));
    list.sort((a, b) => (b.dir - a.dir) || a.name.localeCompare(b.name, undefined, { numeric: true }));
    for (const e of list) {
      const path = FS.join(dir, e.name);
      const n = document.createElement("div");
      n.className = "node" + (e.dir && openDirs.has(path) ? " open" : "");
      n.dataset.path = path; n.dataset.dir = e.dir ? 1 : 0;
      n.style.paddingLeft = (6 + depth * 14) + "px";
      const icon = e.dir ? "ic-folder dir" : extOf(e.name) === ".lua" ? "ic-lua lua" : "ic-files cfg";
      n.innerHTML = `<span class="tw">${e.dir ? '<i class="ic ic-chevron"></i>' : ""}</span><i class="ic fi ${icon}"></i><span class="nm">${esc(e.name)}</span>`;
      box.appendChild(n);
      const kids = document.createElement("div");
      box.appendChild(kids);
      n.onclick = async () => {
        if (e.dir) {
          if (openDirs.has(path)) { openDirs.delete(path); n.classList.remove("open"); kids.innerHTML = ""; }
          else { openDirs.add(path); n.classList.add("open"); await renderDir(kids, path, depth + 1); renderTreeBadges(); }
          LS.set("openDirs", [...openDirs]);
        } else openFile(path);
      };
      n.oncontextmenu = ev => { ev.preventDefault(); treeMenu(ev, path, e.dir); };
      if (e.dir && openDirs.has(path)) await renderDir(kids, path, depth + 1);
    }
  }
  function renderTreeActive() { $$("#tree .node").forEach(n => n.classList.toggle("active", !!active && n.dataset.path === active.path)); }
  function renderTreeBadges() {
    $$("#tree .node").forEach(n => {
      const old = $(".badge", n); if (old) old.remove();
      const ds = diagByPath.get(n.dataset.path); if (!ds) return;
      const ne = ds.filter(d => d.sev === "error").length, nw = ds.filter(d => d.sev === "warning").length;
      if (ne || nw) n.insertAdjacentHTML("beforeend", `<span class="badge ${ne ? "err" : "warn"}">${ne || nw}</span>`);
    });
  }
  function treeMenu(ev, path, isDir) {
    closeMenu();
    const m = document.createElement("div");
    m.id = "ctx"; m.className = "modal-box";
    m.style.cssText = `position:fixed;left:${ev.clientX}px;top:${ev.clientY}px;width:auto;min-width:170px;padding:6px;z-index:70`;
    const items = [];
    if (isDir) items.push(["new_file", () => newFileIn(path)], ["new_folder", () => newFolderIn(path)]);
    else items.push(["open_in_tab", () => openFile(path)]);
    items.push(["rename", () => renamePath(path)], ["delete", () => deletePath(path)]);
    m.innerHTML = items.map((it, i) => `<div class="item" data-i="${i}">${t(it[0])}</div>`).join("");
    document.body.appendChild(m);
    $$(".item", m).forEach(d => d.onclick = () => { closeMenu(); items[+d.dataset.i][1](); });
    setTimeout(() => document.addEventListener("mousedown", closeMenuOutside), 0);
  }
  function closeMenuOutside(e) { if (!e.target.closest("#ctx")) closeMenu(); }
  function closeMenu() { const m = $("#ctx"); if (m) m.remove(); document.removeEventListener("mousedown", closeMenuOutside); }
  async function newFileIn(dir) {
    const name = await ask(t("new_file"), t("file_name"), "new_plugin.lua", t("create"));
    if (!name) return;
    const p = FS.join(dir, /\.[a-z]+$/i.test(name) ? name : name + ".lua");
    if (await FS.exists(p)) return toast(t("file_exists"), "warn");
    const plugin = FS.basename(p).replace(/\.lua$/, "");
    await FS.write(p, extOf(p) === ".lua" ? `-- ${FS.basename(p)}\nxmod.register("${plugin}", "1.0", "me")\n\n` : "");
    openDirs.add(dir); await renderTree(); openFile(p, 3);
  }
  async function newFolderIn(dir) {
    const name = await ask(t("new_folder"), t("folder_name"), "", t("create"));
    if (!name) return;
    await FS.mkdir(FS.join(dir, name)); openDirs.add(dir); renderTree();
  }
  async function renamePath(path) {
    const name = await ask(t("rename"), t("file_name"), FS.basename(path), t("ok"));
    if (!name || name === FS.basename(path)) return;
    const to = FS.join(FS.dirname(path), name);
    await FS.rename(path, to);
    for (const tb of tabs.filter(x => x.path === path || x.path.startsWith(path + "/"))) {
      const text = tb.model.getValue(); const np = to + tb.path.slice(path.length);
      const view = tb === active ? editor.saveViewState() : tb.view;
      const uri = monaco.Uri.from({ scheme: "file", path: "/" + np.replace(/^\/+/, "") });
      const m2 = monaco.editor.createModel(text, langOf(np), uri);
      const wasDirty = dirty(tb);
      tb.model.dispose(); tb.model = m2; tb.path = np; tb.savedVersion = wasDirty ? -1 : m2.getAlternativeVersionId(); tb.view = view;
      m2.onDidChangeContent(() => { renderTabs(); if (S.lintLive) lintSoon(tb); if (S.autosave) autosaveSoon(tb); });
      if (tb === active) { editor.setModel(m2); if (view) editor.restoreViewState(view); }
    }
    renderTree(); renderTabs(); rememberTabs();
  }
  async function deletePath(path) {
    if (!(await confirmBox(t("delete_q", "<b>" + esc(FS.basename(path)) + "</b>"), t("delete")))) return;
    await FS.remove(path);
    for (const tb of tabs.filter(x => x.path === path || x.path.startsWith(path + "/"))) { tb.savedVersion = tb.model.getAlternativeVersionId(); await closeTab(tb); }
    renderTree();
  }

  // ------------------------------------------------------------- projects
  async function setRoot(dir) {
    root = dir ? FS.norm(dir) : null;
    LS.set("root", root);
    if (root) {
      const rec = LS.get("recent", []).filter(x => x !== root); rec.unshift(root); LS.set("recent", rec.slice(0, 8));
    }
    diagByPath.clear();
    await renderTree(); renderProblems(); renderWelcome();
  }
  async function openFolder() {
    if (FS.mode === "local") {
      const p = await FS.pick();
      if (p) { await setRoot(p); showWelcomeIfEmpty(); }
      return;
    }
    // browser mode: list the projects kept in this browser
    const list = (await FS.list("/projects")).filter(e => e.dir);
    modal(`<h2>${t("open_folder")}</h2><p class="small" style="color:var(--fg2)">${t("browser_mode")}</p>
      <div class="pick">${list.map(e => `<div class="opt" data-p="/projects/${esc(e.name)}"><b>${esc(e.name)}</b><span>/projects/${esc(e.name)}</span></div>`).join("") || `<div class="empty">${t("recent_none")}</div>`}</div>
      <div class="foot"><button class="btn" data-close>${t("cancel")}</button></div>`, close => {
      $$(".opt", $("#modal")).forEach(o => o.onclick = async () => { close(); await setRoot(o.dataset.p); });
    });
  }
  function showWelcomeIfEmpty() { if (!tabs.length) showWelcome(); }
  function fillName(text, name) { return text.replaceAll("{NAME}", name); }
  async function createFromTemplate(tpl, name) {
    name = (name || "my_plugin").replace(/[^A-Za-z0-9_-]/g, "_").toLowerCase() || "my_plugin";
    let base = root;
    if (!base) {
      base = FS.join(info.home || "/projects", name);
      await FS.mkdir(base);
      await setRoot(base);
    }
    const created = [];
    for (const [p, src] of Object.entries(tpl.files)) {
      const path = FS.join(base, fillName(p, name));
      if (await FS.exists(path)) { toast(t("file_exists") + " " + esc(rel(path)), "warn"); continue; }
      const d = FS.dirname(path);
      if (d && d !== base) await FS.mkdir(d);
      await FS.write(path, fillName(src, name));
      created.push(path);
      openDirs.add(d);
    }
    LS.set("openDirs", [...openDirs]);
    await renderTree();
    const main = created.find(p => extOf(p) === ".lua" && !/\/(client|lang)\//.test(p)) || created[0];
    for (const p of created.slice().reverse()) if (p !== main && extOf(p) === ".lua") await openFile(p);
    if (main) await openFile(main);
    if (created.length) toast(t("created") + ": " + created.map(p => esc(rel(p))).join(", "), "ok");
  }
  function newPlugin(preselect) {
    let sel = preselect || "empty";
    const T = id => TEMPLATES.find(x => x.id === id);
    modal(`<h2>${t("new_plugin")}</h2><label class="f">${t("plugin_name")}</label><input class="input" id="np-name" placeholder="${t("plugin_name_ph")}" value="${preselect && preselect !== "empty" ? preselect : t("plugin_name_ph")}">
      <label class="f">${t("choose_template")}</label><div class="pick">${TEMPLATES.map(x => `<div class="opt${x.id === sel ? " sel" : ""}" data-id="${x.id}"><b>${x.icon} ${esc(x.title[LANG] || x.title.en)}</b><span>${esc(x.desc[LANG] || x.desc.en)}</span></div>`).join("")}</div>
      <div class="foot"><button class="btn" data-close>${t("cancel")}</button><button class="btn primary" id="np-ok">${t("create")}</button></div>`, close => {
      $$(".pick .opt", $("#modal")).forEach(o => o.onclick = () => { sel = o.dataset.id; $$(".pick .opt", $("#modal")).forEach(x => x.classList.toggle("sel", x === o)); });
      $$(".pick .opt", $("#modal")).forEach(o => o.ondblclick = () => { sel = o.dataset.id; go(); });
      const go = () => { const n = $("#np-name").value.trim(); close(); createFromTemplate(T(sel), n); };
      $("#np-ok").onclick = go;
      $("#np-name").onkeydown = e => { if (e.key === "Enter") go(); };
    });
  }

  // ------------------------------------------------------------- install into the server
  async function install() {
    if (!active) return toast(LANG === "ro" ? "Deschide pluginul pe care vrei să-l instalezi." : "Open the plugin you want to install.", "warn");
    if (FS.mode !== "local") return toast(t("browser_mode"), "warn", 5000);
    if (!S.serverDir) { showView("settings"); return toast(t("install_need"), "warn"); }
    await saveAll();
    let base = FS.norm(S.serverDir);
    if (await FS.exists(FS.join(base, "addons/xmod/plugins"))) base = FS.join(base, "addons/xmod");
    else if (!(await FS.exists(FS.join(base, "plugins")))) return toast((LANG === "ro" ? "Nu găsesc addons/xmod/plugins în " : "Cannot find addons/xmod/plugins in ") + esc(S.serverDir), "err", 5000);
    const prj = root || FS.dirname(active.path);
    const r = active.path.startsWith(prj + "/") ? active.path.slice(prj.length + 1) : FS.basename(active.path);
    // copy the plugin, the files next to it (its folder) and lib/, lang/, client/ of the project
    const files = await projectFiles(TEXT_EXT);
    let n = 0;
    const entry = r.replace(/^plugins\//, "");
    for (const f of files) {
      const fr = f.path.slice(prj.length + 1);
      let dest = null;
      if (/^(lib|lang|client|configs|data)\//.test(fr)) dest = FS.join(base, fr);
      else if (fr === r || (entry.includes("/") && fr.startsWith(FS.dirname(r) + "/"))) dest = FS.join(base, "plugins", fr.replace(/^plugins\//, ""));
      if (!dest) continue;
      await FS.mkdir(FS.dirname(dest)).catch(() => {});
      await FS.write(dest, f.text); n++;
    }
    // enable it in configs/plugins.ini
    const ini = FS.join(base, "configs/plugins.ini");
    let txt = "";
    try { txt = await FS.read(ini); } catch {}
    const lines = txt.split(/\r?\n/).map(l => l.trim());
    if (!lines.some(l => l === entry || l.replace(/^;\s*/, "") === entry && false)) {
      const commented = lines.findIndex(l => l.replace(/^[;#]\s*/, "") === entry);
      if (commented >= 0) { const arr = txt.split(/\r?\n/); arr[commented] = entry; txt = arr.join("\r\n"); }
      else txt = (txt && !/\n$/.test(txt) ? txt + "\r\n" : txt) + entry + "\r\n";
      await FS.write(ini, txt);
    }
    toast("✓ " + t("install_ok", esc(entry)) + `<br><span class="small" style="color:var(--fg2)">${n} ${LANG === "ro" ? "fișiere copiate în" : "files copied to"} ${esc(base)}. ${LANG === "ro" ? "Schimbă harta sau scrie <b>xmod reload</b> în consola serverului." : "Change map or type <b>xmod reload</b> in the server console."}</span>`, "ok", 7000);
  }

  // ------------------------------------------------------------- search across the project
  async function doSearch() {
    const qv = $("#search-input").value;
    const box = $("#search-results");
    if (!qv) { box.innerHTML = ""; return; }
    const re = searchRegex(qv);
    const files = await projectFiles();
    let total = 0, nf = 0, html = "";
    for (const f of files) {
      const lines = f.text.split("\n");
      let fh = "";
      lines.forEach((l, i) => {
        re.lastIndex = 0;
        if (!re.test(l)) return;
        total++;
        re.lastIndex = 0;
        const shown = l.trim().slice(0, 160);
        const hl = esc(shown).replace(searchRegex(esc(qv).replace(/[.*+?^${}()|[\]\\]/g, "\\$&"), true), m => `<mark>${m}</mark>`);
        fh += `<div class="sr-line" data-p="${esc(f.path)}" data-l="${i + 1}"><span class="ln">${i + 1}</span>${hl}</div>`;
      });
      if (fh) { nf++; html += `<div class="sr-file"><i class="ic ic-lua" style="color:var(--blue)"></i>${esc(rel(f.path))}</div>` + fh; }
      if (total > 2000) break;
    }
    box.innerHTML = `<div class="group-title">${t("results", total, nf)}</div>` + (html || `<div class="empty">${t("search_none")}</div>`);
    $$(".sr-line", box).forEach(d => d.onclick = () => openFile(d.dataset.p, +d.dataset.l));
  }
  function searchRegex(qv, escaped) {
    const src = escaped ? qv : qv.replace(/[.*+?^${}()|[\]\\]/g, "\\$&");
    const word = $("#search-word").checked;
    return new RegExp(word ? "\\b" + src + "\\b" : src, $("#search-case").checked ? "g" : "gi");
  }
  async function replaceAll() {
    const qv = $("#search-input").value, rv = $("#replace-input").value;
    if (!qv) return;
    const re = searchRegex(qv);
    let n = 0;
    for (const f of await projectFiles()) {
      const c = (f.text.match(re) || []).length;
      if (!c) continue;
      n += c;
      const nt = f.text.replace(re, () => rv);
      const tb = tabOf(f.path);
      if (tb) tb.model.pushEditOperations([], [{ range: tb.model.getFullModelRange(), text: nt }], () => null);
      else await FS.write(f.path, nt);
    }
    toast(t("replaced", n), "ok");
    doSearch();
  }

  // ------------------------------------------------------------- library browser & docs
  const LIB_TABS = [["all", "all"], ["core", "Core"], ["events", "events"], ["nexus", "Nexus"], ["nexusscript", "NexusScript"], ["codex", "Codex"], ["mc", "ModCreator"],
    ["physics", "Physics"], ["query", "Query"], ["lib", "Libraries"], ["ham", "ham"], ["reapi", "reapi"], ["messages", "messages"]];
  let libTab = "all";
  function renderLibTabs() {
    $("#lib-tabs").innerHTML = LIB_TABS.map(([k, label]) => `<span class="chip${k === libTab ? " active" : ""}" data-k="${k}">${I18N.en[label] ? t(label) : label}</span>`).join("");
    $$("#lib-tabs .chip").forEach(c => c.onclick = () => { libTab = c.dataset.k; renderLibTabs(); renderLibList(); });
  }
  function libItems() {
    const db = API.db;
    if (libTab === "events") return API.allEvents().filter(e => e.kind === "event" || !e.kind).map(e => ({ ...e, _ev: true }));
    if (libTab === "ham") return db.ham.map(h => ({ name: "ham:" + h.name + ":<classname>", sig: null, args: "this, " + h.args, ret: h.ret, doc: LANG === "ro" ? "Hook Ham virtual. Adaugă :post pentru după original." : "Ham virtual hook. Add :post for after the original.", _ev: true }));
    if (libTab === "reapi") return db.reapi.map(h => ({ ...h, doc: LANG === "ro" ? "Hookchain ReAPI (cere ReGameDLL)." : "ReAPI hookchain (needs ReGameDLL).", _ev: true }));
    if (libTab === "messages") return db.messages.map(m => ({ name: "message:" + m, args: "name, dest, ent, args", doc: LANG === "ro" ? "User message " + m + ": args = valorile în ordine. return true îl blochează." : "User message " + m + ": args = the values in order. Return true to block it.", _ev: true }));
    let list = db.items.filter(it => it.kind !== "namespace");
    if (libTab !== "all") list = list.filter(it => it.pkg === libTab || (libTab === "lib" && ["lib", "util", "menu", "vote", "json", "translator", "metalog"].includes(it.pkg)));
    return list;
  }
  function renderLibList() {
    if (!API.db) return;
    const f = $("#lib-filter").value.trim().toLowerCase();
    let list = libItems();
    if (f) {
      const words = f.split(/\s+/);
      list = list.filter(it => words.every(w => (it.name + " " + (it.doc || "")).toLowerCase().includes(w)));
      list.sort((a, b) => (b.name.toLowerCase().includes(f) - a.name.toLowerCase().includes(f)) || ((b.doc && b.doc !== "(see the documentation)") - (a.doc && a.doc !== "(see the documentation)")));
    } else list = list.slice().sort((a, b) => ((b.example ? 1 : 0) - (a.example ? 1 : 0)) || a.name.localeCompare(b.name));
    const shown = list.slice(0, 400);
    $("#lib-list").innerHTML = shown.map((it, i) => {
      const i2 = it.name.lastIndexOf(".");
      const nm = it._ev ? esc(it.name) : `<span class="ns">${esc(it.name.slice(0, i2 + 1))}</span>${esc(it.name.slice(i2 + 1))}`;
      return `<div class="item" data-i="${i}"><span class="k">${esc(it._ev ? (LANG === "ro" ? "eveniment" : "event") : it.pkg || "")}</span><div class="t">${nm}</div><div class="d">${esc(it.doc && it.doc !== "(see the documentation)" ? it.doc : it.args || it.sig || "")}</div></div>`;
    }).join("") + (list.length > shown.length ? `<div class="empty">+${list.length - shown.length}…</div>` : "");
    $$("#lib-list .item").forEach(d => d.onclick = () => { $$("#lib-list .item").forEach(x => x.classList.toggle("active", x === d)); showApiDoc(shown[+d.dataset.i]); });
  }
  function apiCard(it) {
    const R = LANG === "ro";
    let html = `<div class="api-card"><div class="sig">${esc(it.sig || it.name)}<span class="pk">${esc(it._ev ? (R ? "eveniment" : "event") : it.pkg || "core")}</span></div>`;
    if (it.doc) html += `<div class="ds">${esc(it.doc === "(see the documentation)" ? (R ? "Vezi documentația completă." : "See the full documentation.") : it.doc)}</div>`;
    if (it.args) html += `<div class="ds"><b>${R ? "Argumentele funcției tale" : "Your handler gets"}:</b> <code>${esc(it.args)}</code>${it.ret ? `  ·  <b>return</b>: <code>${esc(it.ret)}</code>` : ""}</div>`;
    let ex = it.example;
    if (!ex && it._ev) {
      const evn = it.name.replace("<classname>", "player");
      const args = (it.args || "").replace(/\(.*?\)|—.*$|see .*/g, "").split(",").map(s => s.trim().split(/\s+/)[0]).filter(a => /^[A-Za-z_]\w*$/.test(a)).join(", ");
      ex = `xmod.on("${evn}", function(${args})\n  \nend)`;
    }
    if (ex) html += `<div class="md"><pre><code>${esc(ex)}</code><button class="btn sm copy" data-copy>${t("copy")}</button></pre></div>
      <button class="btn primary sm" data-insert>${t("insert_example")}</button>`;
    html += `</div>`;
    return { html, ex };
  }
  function showApiDoc(it) {
    const { html, ex } = apiCard(it);
    let sib = "";
    if (!it._ev) {
      const parent = it.name.slice(0, it.name.lastIndexOf("."));
      const kids = API.members(parent).filter(k => k.name !== it.name && k.kind !== "namespace").slice(0, 60);
      if (kids.length) sib = `<h3>${esc(parent)}</h3><div class="results" style="padding:0">${kids.map((k, i) => `<div class="item" data-k="${i}"><div class="t">${esc(k.sig || k.name)}</div><div class="d">${esc(k.doc || "")}</div></div>`).join("")}</div>`;
      openDocView(`<div class="doc-head"><button class="btn sm" id="doc-full"><i class="ic ic-book"></i>${t("open_docs")}</button></div>${html}${sib}`);
      $$("#docview [data-k]").forEach(d => d.onclick = () => showApiDoc(kids[+d.dataset.k]));
    } else openDocView(`<div class="doc-head"><button class="btn sm" id="doc-full"><i class="ic ic-book"></i>${t("open_docs")}</button></div>${html}`);
    $("#doc-full").onclick = () => showFullDocs(it.name);
    const cp = $("#docview [data-copy]"); if (cp) cp.onclick = () => { navigator.clipboard.writeText(ex).then(() => toast(t("copied"), "ok", 1200)); };
    const ins = $("#docview [data-insert]");
    if (ins) ins.onclick = () => {
      if (!active) return toast(t("no_file"), "warn");
      activate(active);
      const sel = editor.getSelection();
      const pos = editor.getPosition();
      const lineText = active.model.getLineContent(pos.lineNumber);
      const text = (lineText.trim() ? "\n" : "") + ex + "\n";
      editor.executeEdits("xs", [{ range: lineText.trim() ? new monaco.Range(pos.lineNumber, lineText.length + 1, pos.lineNumber, lineText.length + 1) : sel, text, forceMoveMarkers: true }]);
      editor.focus();
    };
  }
  function openDocView(html) {
    const dv = $("#docview");
    dv.innerHTML = `<div class="md">${html}</div>`;
    dv.dataset.open = "1";
    showDocTab();
    dv.scrollTop = 0;
  }
  function showDocTab() {
    if (active) active.view = editor.saveViewState();
    $("#welcome").classList.add("hidden");
    $("#docview").classList.remove("hidden");
    renderTabs();
  }
  function closeDocs() {
    const dv = $("#docview"); dv.dataset.open = "0"; dv.classList.add("hidden");
    if (active) activate(active); else showWelcome();
    renderTabs();
  }
  let docsHtml = null;
  async function showFullDocs(focus) {
    if (!docsHtml) {
      const mdText = await (await fetch("data/xmod_docs.md")).text();
      marked.setOptions({ gfm: true, breaks: false });
      docsHtml = marked.parse(mdText);
    }
    openDocView(`<div class="doc-head"><input class="input" id="doc-q" placeholder="${t("docs_search")}"><span id="doc-n" class="small" style="color:var(--fg2)"></span></div><div id="doc-body">${docsHtml}</div>`);
    const body = $("#doc-body");
    $$("h1,h2,h3", body).forEach((h, i) => h.id = "d" + i);
    $$("pre", body).forEach(pre => {
      const b = document.createElement("button"); b.className = "btn sm copy"; b.textContent = t("copy");
      b.onclick = () => navigator.clipboard.writeText(pre.innerText.replace(new RegExp(t("copy") + "$"), "")).then(() => toast(t("copied"), "ok", 1200));
      pre.appendChild(b);
    });
    let hits = [], hi = 0;
    const find = q => {
      $$("mark.dq", body).forEach(m => m.replaceWith(document.createTextNode(m.textContent)));
      body.normalize();
      hits = []; hi = 0;
      if (!q || q.length < 2) { $("#doc-n").textContent = ""; return; }
      const walker = document.createTreeWalker(body, NodeFilter.SHOW_TEXT);
      const nodes = []; while (walker.nextNode()) nodes.push(walker.currentNode);
      const ql = q.toLowerCase();
      for (const n of nodes) {
        const idx = n.nodeValue.toLowerCase().indexOf(ql);
        if (idx < 0 || hits.length > 500) continue;
        const r = document.createRange(); r.setStart(n, idx); r.setEnd(n, idx + q.length);
        const m = document.createElement("mark"); m.className = "dq"; r.surroundContents(m); hits.push(m);
      }
      $("#doc-n").textContent = hits.length ? `1 / ${hits.length}` : t("search_none");
      if (hits[0]) hits[0].scrollIntoView({ block: "center" });
    };
    $("#doc-q").oninput = debounce(e => find(e.target.value.trim()), 250);
    $("#doc-q").onkeydown = e => { if (e.key === "Enter" && hits.length) { hi = (hi + 1) % hits.length; hits[hi].scrollIntoView({ block: "center" }); $("#doc-n").textContent = `${hi + 1} / ${hits.length}`; } };
    if (focus) { $("#doc-q").value = focus.replace(/<classname>/, ""); find($("#doc-q").value); }
  }

  // ------------------------------------------------------------- examples, welcome, settings
  function renderExamples() {
    const box = $("#examples-list");
    let html = "", lastTag = null;
    for (const x of TEMPLATES) {
      if (x.tag !== lastTag) { html += `<div class="group-title">${esc(TEMPLATE_TAGS[x.tag][LANG] || TEMPLATE_TAGS[x.tag].en)}</div>`; lastTag = x.tag; }
      html += `<div class="ex-card" data-id="${x.id}"><div class="h"><span>${x.icon}</span>${esc(x.title[LANG] || x.title.en)}<span class="tag">${Object.keys(x.files).length} ${Object.keys(x.files).length > 1 ? (LANG === "ro" ? "fișiere" : "files") : (LANG === "ro" ? "fișier" : "file")}</span></div><div class="p">${esc(x.desc[LANG] || x.desc.en)}</div></div>`;
    }
    box.innerHTML = html;
    $$(".ex-card", box).forEach(c => c.onclick = () => newPlugin(c.dataset.id));
  }
  function renderWelcome() {
    const w = $("#welcome");
    const rec = LS.get("recent", []);
    w.innerHTML = `<h1>${t("welcome_title")}</h1><div class="sub">${t("welcome_sub")}</div>
      <div class="actions"><button class="btn primary" id="w-new"><i class="ic ic-plus"></i>${t("new_plugin")}</button>
      <button class="btn" id="w-open"><i class="ic ic-folder"></i>${t("open_folder")}</button>
      <button class="btn" id="w-docs"><i class="ic ic-book"></i>${t("open_docs")}</button></div>
      ${FS.mode !== "local" ? `<p class="note" style="color:var(--yellow);margin-top:14px">${t("browser_mode")}</p>` : ""}
      ${rec.length ? `<h3>${t("recent")}</h3><div class="recent">${rec.map(p => `<div class="item" data-p="${esc(p)}"><i class="ic ic-folder" style="color:var(--yellow)"></i><div><div class="t">${esc(FS.basename(p))}</div><div class="d">${esc(p)}</div></div></div>`).join("")}</div>` : ""}
      <h3>${t("templates")}</h3><div class="grid">${TEMPLATES.slice(0, 9).map(x => `<div class="card" data-id="${x.id}"><div class="ct"><span class="emo">${x.icon}</span>${esc(x.title[LANG] || x.title.en)}</div><div class="cd">${esc(x.desc[LANG] || x.desc.en)}</div></div>`).join("")}</div>
      <h3>${t("tips")}</h3><div class="tips">• ${t("tip1")}<br>• ${t("tip2")}<br>• ${t("tip3")}<br>• ${t("tip4")}</div>`;
    $("#w-new").onclick = () => newPlugin();
    $("#w-open").onclick = openFolder;
    $("#w-docs").onclick = () => showFullDocs();
    $$(".recent .item", w).forEach(d => d.onclick = () => setRoot(d.dataset.p));
    $$(".card", w).forEach(c => c.onclick = () => newPlugin(c.dataset.id));
  }
  function renderSettings() {
    const R = LANG === "ro";
    const box = $("#settings-form");
    box.innerHTML = `
      <label>${t("theme")}</label><select id="s-theme"><option value="dark">${t("dark")}</option><option value="light">${t("light")}</option></select>
      <label>${t("language")}</label><select id="s-lang"><option value="ro">Română</option><option value="en">English</option></select>
      <label>${t("font_size")}</label><input type="number" id="s-font" min="10" max="26" value="${S.fontSize}">
      <div class="chk"><input type="checkbox" id="s-lint" ${S.lintLive ? "checked" : ""}><span>${t("lint_live")}</span></div>
      <div class="chk"><input type="checkbox" id="s-auto" ${S.autosave ? "checked" : ""}><span>${t("autosave")}</span></div>
      <div class="chk"><input type="checkbox" id="s-mini" ${S.minimap ? "checked" : ""}><span>${t("minimap")}</span></div>
      <div class="chk"><input type="checkbox" id="s-wrap" ${S.wrap ? "checked" : ""}><span>${t("wordwrap")}</span></div>
      <div class="chk"><input type="checkbox" id="s-reduce" ${S.reduce ? "checked" : ""}><span>${t("reduce")}</span></div>
      <div class="chk"><input type="checkbox" id="s-reapi" ${S.reapi ? "checked" : ""}><span>${R ? "Serverul meu are ReGameDLL (pentru Test)" : "My server has ReGameDLL (for Test)"}</span></div>
      <label>${t("server_folder")}</label><div class="row" style="margin-top:0"><input class="input" id="s-server" value="${esc(S.serverDir)}" placeholder="C:\\HLDS\\cstrike"><button class="btn sm" id="s-pick"><i class="ic ic-folder"></i></button></div>
      <div class="note">${t("server_folder_help")}</div>
      <div class="note">${t("settings_note")}<br>${FS.mode === "local" ? "✓ " + t("local_mode") + (info.version ? " · launcher " + esc(info.version) : "") : t("browser_mode")}</div>
      <div class="note">xmod Studio 1.0 · ${API.db ? API.db.items.length + " " + (R ? "funcții/constante" : "functions/constants") + ", " + (API.db.events.length + API.db.ham.length + API.db.reapi.length) + (R ? " evenimente" : " events") : ""}</div>`;
    $("#s-theme").value = S.theme; $("#s-lang").value = LANG;
    $("#s-theme").onchange = e => { S.theme = e.target.value; saveSettings(); applyTheme(); };
    $("#s-lang").onchange = e => { setLang(e.target.value); };
    $("#s-font").onchange = e => { S.fontSize = Math.max(10, Math.min(26, +e.target.value || 14)); saveSettings(); editorOptions(); };
    $("#s-lint").onchange = e => { S.lintLive = e.target.checked; saveSettings(); };
    $("#s-auto").onchange = e => { S.autosave = e.target.checked; saveSettings(); };
    $("#s-mini").onchange = e => { S.minimap = e.target.checked; saveSettings(); editorOptions(); };
    $("#s-wrap").onchange = e => { S.wrap = e.target.checked; saveSettings(); editorOptions(); };
    $("#s-reduce").onchange = e => { S.reduce = e.target.checked; saveSettings(); editorOptions(); };
    $("#s-reapi").onchange = e => { S.reapi = e.target.checked; saveSettings(); };
    $("#s-server").onchange = e => { S.serverDir = e.target.value.trim(); saveSettings(); };
    $("#s-pick").onclick = async () => { if (FS.mode !== "local") return toast(t("browser_mode"), "warn"); const p = await FS.pick(); if (p) { S.serverDir = p; saveSettings(); $("#s-server").value = p; } };
  }
  function setLang(l) { LANG = l; localStorage.setItem("xs.lang", l); applyLang(); }
  function editorOptions() {
    if (!editor) return;
    editor.updateOptions({ fontSize: S.fontSize, minimap: { enabled: S.minimap && !S.reduce }, wordWrap: S.wrap ? "on" : "off",
      smoothScrolling: !S.reduce, cursorSmoothCaretAnimation: S.reduce ? "off" : "on", cursorBlinking: S.reduce ? "solid" : "smooth",
      renderLineHighlight: "all", bracketPairColorization: { enabled: !S.reduce } });
  }
  function renderStatus() {
    const ds = active ? diagByPath.get(active.path) || [] : [];
    const ne = ds.filter(d => d.sev === "error").length, nw = ds.filter(d => d.sev === "warning").length;
    $("#st-problems").innerHTML = `<span class="e">● ${ne}</span><span class="w">▲ ${nw}</span>`;
    $("#st-mode").textContent = FS.mode === "local" ? t("local_mode") : "Browser";
    $("#st-mode").className = FS.mode === "local" ? "local" : "";
    $("#st-left").textContent = active ? rel(active.path) + (dirty(active) ? " • " + t("unsaved") : "") : "";
    if (editor && active) { const p = editor.getPosition(); if (p) $("#st-pos").textContent = `Ln ${p.lineNumber}, Col ${p.column}`; } else $("#st-pos").textContent = "";
  }

  // ------------------------------------------------------------- views, resizers, keys
  function showView(name) {
    $$(".act").forEach(a => a.classList.toggle("active", a.dataset.view === name));
    $$(".view").forEach(v => v.classList.toggle("hidden", v.id !== "view-" + name));
    $("#side").classList.remove("hidden"); $("#side-resizer").classList.remove("hidden");
    if (name === "search") setTimeout(() => $("#search-input").focus(), 20);
    if (name === "library") setTimeout(() => $("#lib-filter").focus(), 20);
    LS.set("view", name);
    if (editor) setTimeout(() => editor.layout(), 0);
  }
  function resizer(el, onMove) {
    el.addEventListener("mousedown", e => {
      e.preventDefault();
      const move = ev => { onMove(ev); if (editor) editor.layout(); };
      const up = () => { document.removeEventListener("mousemove", move); document.removeEventListener("mouseup", up); LS.set("sizes", { side: $("#side").offsetWidth, bottom: $("#bottom").offsetHeight }); };
      document.addEventListener("mousemove", move); document.addEventListener("mouseup", up);
    });
  }
  function wireUi() {
    $("#btn-new").onclick = () => newPlugin();
    $("#btn-open").onclick = openFolder;
    $("#btn-save").onclick = () => save();
    $("#btn-check").onclick = checkAll;
    $("#btn-test").onclick = runTest;
    $("#btn-install").onclick = install;
    $("#btn-theme").onclick = () => { S.theme = S.theme === "dark" ? "light" : "dark"; saveSettings(); applyTheme(); renderSettings(); };
    $("#btn-lang").onclick = () => setLang(LANG === "ro" ? "en" : "ro");
    $$(".act").forEach(a => a.onclick = () => {
      if (a.classList.contains("active") && !$("#side").classList.contains("hidden")) { $("#side").classList.add("hidden"); $("#side-resizer").classList.add("hidden"); a.classList.remove("active"); editor && editor.layout(); }
      else showView(a.dataset.view);
    });
    $$(".btab").forEach(b => b.onclick = () => showPanel(b.dataset.panel));
    $("#btn-bottom-toggle").onclick = () => { $("#bottom").classList.toggle("collapsed"); editor && editor.layout(); };
    $("#st-problems").onclick = () => showPanel("problems");
    $("#ex-newfile").onclick = () => root ? newFileIn(root) : newPlugin();
    $("#ex-newfolder").onclick = () => root && newFolderIn(root);
    $("#ex-refresh").onclick = () => renderTree();
    $("#search-input").oninput = debounce(doSearch, 300);
    $("#search-case").onchange = doSearch; $("#search-word").onchange = doSearch;
    $("#btn-replace-all").onclick = replaceAll;
    $("#lib-filter").oninput = debounce(renderLibList, 150);
    resizer($("#side-resizer"), e => { $("#side").style.width = Math.max(180, Math.min(window.innerWidth * 0.6, e.clientX - 48)) + "px"; });
    resizer($("#bottom-resizer"), e => { const r = $("#center").getBoundingClientRect(); $("#bottom").style.height = Math.max(34, Math.min(r.height - 100, r.bottom - e.clientY)) + "px"; $("#bottom").classList.remove("collapsed"); });
    const sz = LS.get("sizes", null);
    if (sz) { $("#side").style.width = sz.side + "px"; $("#bottom").style.height = sz.bottom + "px"; }
    window.addEventListener("resize", () => editor && editor.layout());
    document.addEventListener("keydown", e => {
      const k = e.key.toLowerCase();
      if ((e.ctrlKey || e.metaKey) && k === "s") { e.preventDefault(); e.shiftKey ? saveAll() : save(); }
      else if ((e.ctrlKey || e.metaKey) && k === "n") { e.preventDefault(); newPlugin(); }
      else if ((e.ctrlKey || e.metaKey) && k === "o") { e.preventDefault(); openFolder(); }
      else if ((e.ctrlKey || e.metaKey) && e.shiftKey && k === "f") { e.preventDefault(); showView("search"); const s = editor && editor.getModel() && editor.getModel().getValueInRange(editor.getSelection()); if (s && !s.includes("\n")) { $("#search-input").value = s; doSearch(); } }
      else if ((e.ctrlKey || e.metaKey) && e.shiftKey && k === "l") { e.preventDefault(); showView("library"); }
      else if ((e.ctrlKey || e.metaKey) && k === "w") { e.preventDefault(); if (active) closeTab(active); }
      else if (e.key === "F5") { e.preventDefault(); runTest(); }
      else if (e.key === "F7") { e.preventDefault(); checkAll(); }
      else if (e.key === "Escape") { $("#modal").classList.add("hidden"); closeMenu(); }
    });
    window.addEventListener("beforeunload", e => { if (tabs.some(dirty)) { e.preventDefault(); e.returnValue = ""; } });
  }

  // ------------------------------------------------------------- start
  async function seedBrowserProject() {
    if ((await FS.list("/projects")).length) return;
    const tpl = TEMPLATES.find(x => x.id === "chatcmd");
    for (const [p, src] of Object.entries(tpl.files)) await FS.write(FS.join("/projects/demo", fillName(p, "demo")), fillName(src, "demo"));
  }
  async function boot() {
    applyI18n(); applyTheme(); wireUi();
    info = await FS.init();
    if (FS.mode !== "local") await seedBrowserProject();
    await API.load();
    startWorker();
    await new Promise(res => require(["vs/editor/editor.main"], res));
    monaco = window.monaco;
    LuaLang.init(monaco);
    editor = monaco.editor.create($("#editor"), {
      model: null, theme: S.theme === "dark" ? "xmod-dark" : "xmod-light", automaticLayout: false, fontFamily: getComputedStyle(document.body).getPropertyValue("--mono"),
      fontLigatures: false, tabSize: 2, insertSpaces: true, detectIndentation: true, scrollBeyondLastLine: false, padding: { top: 8 },
      suggest: { showStatusBar: true, preview: true, insertMode: "replace", snippetsPreventQuickSuggestions: false }, tabCompletion: "on",
      acceptSuggestionOnEnter: "smart", quickSuggestions: { other: true, comments: false, strings: true }, suggestOnTriggerCharacters: true,
      parameterHints: { enabled: true }, hover: { delay: 350 }, lightbulb: { enabled: "on" }, fixedOverflowWidgets: true, guides: { indentation: true, bracketPairs: false },
      renderWhitespace: "none", stickyScroll: { enabled: false }, mouseWheelZoom: true, "semanticHighlighting.enabled": false,
    });
    editorOptions();
    editor.onDidChangeCursorPosition(renderStatus);
    editor.addCommand(monaco.KeyMod.CtrlCmd | monaco.KeyCode.KeyS, () => save());
    editor.addCommand(monaco.KeyCode.F5, runTest);
    editor.addCommand(monaco.KeyCode.F7, checkAll);
    applyLang();
    renderProblems();
    showView(LS.get("view", "explorer"));
    // restore the last project and tabs
    const last = LS.get("tabs", null);
    let r0 = LS.get("root", null);
    if (!r0 && FS.mode !== "local") r0 = "/projects/demo";
    if (r0 && await FS.exists(r0).catch(() => false)) await setRoot(r0);
    if (last && last.root === root) {
      for (const p of last.files || []) if (await FS.exists(p).catch(() => false)) await openFile(p);
      if (last.active && tabOf(last.active)) activate(tabOf(last.active));
    }
    if (!tabs.length && FS.mode !== "local" && root === "/projects/demo" && !LS.get("seenDemo", false)) { LS.set("seenDemo", true); await openFile("/projects/demo/demo.lua"); }
    if (!tabs.length) showWelcome();
    editor.layout();
    renderStatus();
    document.body.classList.add("ready");
    window.XS = { openFile, runTest, checkAll, setRoot, save, get tabs() { return tabs; }, get report() { return lastReport; }, get editor() { return editor; }, diag: diagByPath, createFromTemplate, showFullDocs, showApiDoc, newPlugin };
  }
  boot().catch(e => { console.error(e); document.body.insertAdjacentHTML("beforeend", `<div class="toast err" style="position:fixed;left:20px;bottom:40px">Start error: ${esc(e.message)}</div>`); });
})();
