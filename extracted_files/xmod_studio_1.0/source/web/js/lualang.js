// xmod Studio — Monaco integration: completion (Tab), hover docs, signature help, quick fixes, themes
const LuaLang = (() => {
  const KEYWORDS = "and break do else elseif end false for function goto if in local nil not or repeat return then true until while".split(" ");
  const fixes = new Map();          // model uri -> [{range, fix, title}]
  let monaco;

  // ------------------------------------------------------------- helpers
  function md(it, opts = {}) {
    const L = [];
    if (it.sig) L.push("```lua\n" + it.sig + "\n```");
    const pkg = it.pkg && it.pkg !== "core" && it.pkg !== "lua" ? `*${it.pkg}*  ` : "";
    if (it.doc) L.push(pkg + it.doc);
    if (it.args && !it.sig) L.push("**" + (LANG === "ro" ? "Argumente" : "Arguments") + ":** `" + it.args + "`" + (it.ret ? "  ·  **return:** " + it.ret : ""));
    if (it.example && !opts.noExample) L.push("**" + t("example") + "**\n```lua\n" + it.example + "\n```");
    return L.join("\n\n");
  }
  // the dotted expression that ends at column `col` of `line` ("xmod.player.na" -> "xmod.player.na")
  function exprBefore(line, col) {
    const s = line.slice(0, col);
    const m = s.match(/([A-Za-z_][\w]*(?:\s*[.:]\s*[A-Za-z_][\w]*)*\s*[.:]?\s*)$/);
    return m ? m[1].replace(/\s+/g, "") : "";
  }
  // the dotted expression under the cursor (whole word, both directions)
  function exprAt(line, col) {
    let a = col - 1, b = col - 1;
    while (a > 0 && /[\w.:]/.test(line[a - 1])) a--;
    while (b < line.length && /\w/.test(line[b])) b++;
    const e = line.slice(a, b).replace(/:/g, ".").replace(/^\.+|\.+$/g, "");
    return { expr: e, start: a + 1, end: b + 1 };
  }
  // inside a string literal at col? returns {text before cursor inside string, quote, start col} or null
  function stringAt(line, col) {
    let q = null, start = 0;
    for (let i = 0; i < col - 1; i++) {
      const c = line[i];
      if (q) { if (c === "\\") { i++; continue; } if (c === q) q = null; }
      else if (c === '"' || c === "'") { q = c; start = i; }
      else if (c === "-" && line[i + 1] === "-") return null;
    }
    return q ? { text: line.slice(start + 1, col - 1), quote: q, start: start + 2 } : null;
  }
  function localsOf(text) {
    const out = new Set();
    const re = /\blocal\s+(?:function\s+)?([A-Za-z_]\w*(?:\s*,\s*[A-Za-z_]\w*)*)/g;
    let m;
    while ((m = re.exec(text))) m[1].split(",").forEach(n => out.add(n.trim()));
    const re2 = /\bfunction\s+([A-Za-z_]\w*)\s*\(/g;
    while ((m = re2.exec(text))) out.add(m[1]);
    const re3 = /function\s*[\w.:]*\s*\(([^)]*)\)/g;
    while ((m = re3.exec(text))) m[1].split(",").forEach(n => { n = n.trim(); if (/^[A-Za-z_]\w*$/.test(n)) out.add(n); });
    const re4 = /\bfor\s+([\w\s,]+?)\s+(?:in|=)/g;
    while ((m = re4.exec(text))) m[1].split(",").forEach(n => out.add(n.trim()));
    return out;
  }
  // display path: replace the canonical prefix with what the user typed ("N.text" stays, "x.player" -> typed)
  function kindOf(it) {
    const K = monaco.languages.CompletionItemKind;
    if (it.kind === "namespace") return K.Module;
    if (it.kind === "constant" || /^[A-Z_][A-Z0-9_]+$/.test(it.name.split(".").pop())) return K.Constant;
    if (it.kind === "field") return K.Field;
    return K.Function;
  }
  function snippetFor(it, insertName) {
    // function call snippet with the required params as tab stops: name(${1:id}, ${2:text})
    if (it.kind === "namespace" || !it.sig || it.kind === "constant") return null;
    const pi = API.paramInfo(it.sig);
    if (!pi || /\{/.test(it.sig.split("(")[0])) return null;
    if (pi.max === 0) return insertName + "()";
    const req = pi.names.slice(0, Math.max(pi.min, 0)).map((n, i) => "${" + (i + 1) + ":" + n.replace(/[}$\\]/g, "").replace(/\s*=.*$/, "").replace(/\|.*$/, "").trim() + "}");
    return insertName + "(" + (req.length ? req.join(", ") : "$1") + ")";
  }

  // ------------------------------------------------------------- snippets (keywords + xmod structures)
  function snippets() {
    const R = LANG === "ro";
    return [
      ["on", "xmod.on(\"${1:client_putinserver}\", function(${2:id})\n\t$0\nend)", R ? "Ascultă un eveniment" : "Listen to an event"],
      ["say", "xmod.cmd.say(\"/${1:cmd}\", \"${2}\", function(id, args)\n\t$0\nend, \"${3:description}\")", R ? "Comandă de chat" : "Chat command"],
      ["cmd", "xmod.cmd.client(\"${1:my_cmd}\", \"${2}\", function(id, args)\n\t$0\nend)", R ? "Comandă în consolă" : "Console command"],
      ["after", "xmod.timer.after(${1:1.0}, function()\n\t$0\nend)", R ? "Rulează o dată după X secunde" : "Run once after X seconds"],
      ["every", "xmod.timer.every(${1:1.0}, function()\n\t$0\nend)", R ? "Rulează la fiecare X secunde" : "Run every X seconds"],
      ["register", "xmod.register(\"${1:name}\", \"${2:1.0}\", \"${3:author}\")", R ? "Numele pluginului" : "Plugin name"],
      ["players", "for _, ${1:id} in ipairs(xmod.player.all()) do\n\t$0\nend", R ? "Pentru fiecare jucător" : "For every player"],
      ["chat", "xmod.msg.chat(${1:id}, \"{g}${2:[Tag]}{y} ${3:text}\")", R ? "Mesaj colorat în chat" : "Coloured chat message"],
      ["function", "function ${1:name}(${2})\n\t$0\nend", "function"],
      ["lfunction", "local function ${1:name}(${2})\n\t$0\nend", "local function"],
      ["if", "if ${1:condition} then\n\t$0\nend", "if"],
      ["ife", "if ${1:condition} then\n\t$2\nelse\n\t$0\nend", "if / else"],
      ["for", "for ${1:i} = ${2:1}, ${3:10} do\n\t$0\nend", "for i = 1, n"],
      ["forp", "for ${1:k}, ${2:v} in pairs(${3:t}) do\n\t$0\nend", "for k, v in pairs"],
      ["fori", "for ${1:i}, ${2:v} in ipairs(${3:t}) do\n\t$0\nend", "for i, v in ipairs"],
      ["while", "while ${1:condition} do\n\t$0\nend", "while"],
      ["ham", "xmod.on(\"ham:${1:takedamage}:${2:player}\", function(this, ${3:...})\n\t$0\nend)", R ? "Hook Ham" : "Ham hook"],
      ["reapi", "xmod.on(\"reapi:${1:CBasePlayer_Spawn}:post\", function(${2:id})\n\t$0\nend)", R ? "Hook ReAPI" : "ReAPI hook"],
      ["menu", "local menu = require(\"menu\")\nmenu.show(${1:id}, { title = \"${2:Menu}\", items = { { \"${3:Option}\", ${4:1} } },\n\ton_select = function(pid, label, value)\n\t\t$0\n\tend })", R ? "Meniu" : "Menu"],
      ["vault", "local vault = xmod.vault.open(\"${1:name}\")", R ? "Deschide un vault (salvare date)" : "Open a vault (saved data)"],
    ];
  }

  // ------------------------------------------------------------- completion
  function completion(model, pos) {
    const line = model.getLineContent(pos.lineNumber);
    const text = model.getValue();
    const word = model.getWordUntilPosition(pos);
    const range = new monaco.Range(pos.lineNumber, word.startColumn, pos.lineNumber, word.endColumn);
    const K = monaco.languages.CompletionItemKind;
    const isClient = /(^|\/)client\//.test(model.uri.path) || /\bnx\.(on|receive)\s*\(/.test(text);
    const out = [];

    // 1. inside a string
    const str = stringAt(line, pos.column);
    if (str) {
      const before = line.slice(0, str.start - 2);
      const sRange = new monaco.Range(pos.lineNumber, str.start, pos.lineNumber, pos.column);
      if (/\b(?:xmod|x)\.(?:on|off|emit)\s*\(\s*$/.test(before) || /\bon\s*\(\s*$/.test(before) && !isClient) {
        const typed = str.text;
        const evs = API.allEvents();
        const m = typed.match(/^ham:(\w*)(?::(\w*))?/);
        if (m && typed.split(":").length >= 3) {          // ham:fn:<classname>
          for (const c of API.db.classnames) out.push({ label: `ham:${m[1]}:${c}`, kind: K.Event, insertText: `ham:${m[1]}:${c}`, range: sRange, filterText: `ham:${m[1]}:${c}`, detail: c });
          return { suggestions: out };
        }
        if (/^(touch|think):/.test(typed)) {
          const kind = typed.split(":")[0];
          for (const c of API.db.classnames) out.push({ label: `${kind}:${c}`, kind: K.Event, insertText: `${kind}:${c}`, range: sRange, detail: c });
          return { suggestions: out };
        }
        for (const e of evs) {
          const label = e.kind === "ham" ? "ham:" + e.fn + ":" : e.name;
          out.push({ label: { label, description: e.args || "" }, kind: K.Event, insertText: label, range: sRange, filterText: label,
            documentation: { value: md(e) }, sortText: (e.kind === "event" || !e.kind ? "0" : e.kind === "ham" ? "2" : e.kind === "reapi" ? "3" : "4") + label,
            command: e.kind === "ham" ? { id: "editor.action.triggerSuggest" } : undefined });
        }
        out.push({ label: "touch:<classname>", kind: K.Event, insertText: "touch:", range: sRange, sortText: "1touch", command: { id: "editor.action.triggerSuggest" }, documentation: LANG === "ro" ? "Două entități se ating (filtrat pe clasă)." : "Two entities touch (filtered by class)." });
        out.push({ label: "think:<classname>", kind: K.Event, insertText: "think:", range: sRange, sortText: "1think", command: { id: "editor.action.triggerSuggest" }, documentation: LANG === "ro" ? "O entitate gândește (filtrat pe clasă)." : "An entity thinks (filtered by class)." });
        return { suggestions: out };
      }
      if (/\brequire\s*\(?\s*$/.test(before)) {
        for (const [lib, info] of Object.entries(API.db.libraries || {}))
          out.push({ label: { label: lib, description: info.alias ? "→ " + info.alias : "" }, kind: K.Module, insertText: lib, range: sRange, documentation: info.doc });
        return { suggestions: out };
      }
      if (/\b(?:give_item|create|find_by_class|find_all|find_sphere)\s*\([^"']*$/.test(before)) {
        for (const c of API.db.classnames) out.push({ label: c, kind: K.Value, insertText: c, range: sRange });
        return { suggestions: out };
      }
      return { suggestions: [] };
    }
    if (/--/.test(line.slice(0, pos.column - 1).replace(/"(?:[^"\\]|\\.)*"|'(?:[^'\\]|\\.)*'/g, ""))) return { suggestions: [] };

    // 2. member access: a.b.|
    const expr = exprBefore(line, pos.column);
    const dot = Math.max(expr.lastIndexOf("."), expr.lastIndexOf(":"));
    if (dot > 0) {
      const base = expr.slice(0, dot).replace(/:/g, ".");
      const isMethod = expr[dot] === ":";
      const al = API.aliases(text);
      const canon = API.canonical(base, al);
      const members = API.members(canon);
      for (const it of members) {
        const short = it.name.split(".").pop();
        const snip = snippetFor(it, short);
        out.push({ label: { label: short, detail: it.kind === "namespace" ? "" : "", description: it.sig ? it.sig.replace(it.name, "").slice(0, 60) : "" },
          kind: kindOf(it), insertText: snip || short, insertTextRules: snip ? monaco.languages.CompletionItemInsertTextRule.InsertAsSnippet : 0,
          range, detail: it.sig || it.name, documentation: { value: md(it) }, sortText: (it.doc && it.doc !== "(see the documentation)" ? "0" : "1") + short,
          command: it.kind === "namespace" ? { id: "editor.action.triggerSuggest" } : (snip ? { id: "editor.action.triggerParameterHints" } : undefined) });
      }
      if (!members.length && !isMethod) {
        // a local table: offer the keys we can see assigned in this file (t.key = ..., { key = ... })
        const re = new RegExp("\\b" + base.replace(/\./g, "\\.") + "\\.([A-Za-z_]\\w*)", "g");
        const seen = new Set(); let m;
        while ((m = re.exec(text))) if (!seen.has(m[1])) { seen.add(m[1]); out.push({ label: m[1], kind: K.Field, insertText: m[1], range }); }
      }
      return { suggestions: out };
    }

    // 3. identifiers
    const add = (label, kind, doc, insert, sort) => out.push({ label, kind, insertText: insert || label, range, documentation: doc ? { value: doc } : undefined, sortText: sort || "5" + label });
    for (const k of KEYWORDS) add(k, K.Keyword, null, null, "6" + k);
    for (const l of localsOf(text)) add(l, K.Variable, null, null, "1" + l);
    const roots = isClient ? [...API.CLIENT_GLOBALS] : ["xmod"];
    for (const r of roots) { const it = API.get(r); add(r, K.Module, it ? md(it) : null, null, "0" + r); }
    for (const g of API.LUA_GLOBALS) add(g, ["string", "table", "math", "os", "utf8", "coroutine"].includes(g) ? K.Module : K.Function, null, null, "4" + g);
    // library aliases already required in this file
    for (const [alias, target] of Object.entries(API.aliases(text))) if (alias !== "x") add(alias, K.Module, "→ " + target, null, "0" + alias);
    // require snippets for libraries not yet required
    for (const [lib, info] of Object.entries(API.db.libraries || {})) {
      if (!info.alias) continue;
      out.push({ label: { label: info.alias, description: `local ${info.alias} = require("${lib}")` }, kind: K.Module, range, sortText: "3" + info.alias,
        insertText: info.alias, documentation: info.doc,
        additionalTextEdits: new RegExp(`require\\s*\\(?\\s*["']${lib}["']`).test(text) ? [] : [{ range: new monaco.Range(requireLine(model), 1, requireLine(model), 1), text: `local ${info.alias} = require("${lib}")\n` }] });
    }
    for (const [label, body, doc] of snippets())
      out.push({ label: { label, description: doc }, kind: K.Snippet, insertText: body, insertTextRules: monaco.languages.CompletionItemInsertTextRule.InsertAsSnippet, range, sortText: "2" + label, documentation: { value: "```lua\n" + body.replace(/\$\{\d+:([^}]*)\}/g, "$1").replace(/\$\d/g, "") + "\n```" } });
    return { suggestions: out };
  }
  // the line after the last require / register at the top (where to add a new require)
  function requireLine(model) {
    let best = 1;
    const n = Math.min(model.getLineCount(), 40);
    for (let i = 1; i <= n; i++) {
      const l = model.getLineContent(i);
      if (/^\s*local\s+\w+\s*=\s*require/.test(l) || /^\s*xmod\.register/.test(l) || /^\s*plugin\s*=/.test(l) || (/^\s*--/.test(l) && best === i)) best = i + 1;
    }
    return best;
  }

  // ------------------------------------------------------------- hover
  function hover(model, pos) {
    const line = model.getLineContent(pos.lineNumber);
    const str = stringAt(line, pos.column);
    if (str) {
      let end = pos.column - 1;
      while (end < line.length && line[end] !== str.quote) end++;
      const full = line.slice(str.start - 1, end);
      const ev = API.eventInfo(full);
      if (ev) return { range: new monaco.Range(pos.lineNumber, str.start, pos.lineNumber, end + 1), contents: [{ value: "**" + (LANG === "ro" ? "Eveniment" : "Event") + "** `" + full + "`" }, { value: md({ ...ev, sig: null }) }] };
      return null;
    }
    const { expr, start, end } = exprAt(line, pos.column);
    if (!expr) return null;
    const al = API.aliases(model.getValue());
    // hover on a middle part ("player" in xmod.player.name) -> that prefix
    let upto = expr;
    const cut = expr.split(".");
    let acc = line.slice(start - 1, pos.column - 1).replace(/:/g, ".").split(".").length;
    upto = cut.slice(0, Math.max(1, acc)).join(".");
    const canon = API.canonical(upto, al);
    let it = API.get(canon);
    if (!it && KEYWORDS.includes(upto)) return null;
    if (!it) return null;
    const contents = [{ value: md(it) }];
    if (it.kind === "namespace") {
      const kids = API.members(canon).slice(0, 14).map(k => "`" + k.name.split(".").pop() + "`").join(" · ");
      if (kids) contents.push({ value: kids + (API.members(canon).length > 14 ? " …" : "") });
    }
    return { range: new monaco.Range(pos.lineNumber, start, pos.lineNumber, end), contents };
  }

  // ------------------------------------------------------------- signature help
  function signature(model, pos) {
    const text = model.getValueInRange(new monaco.Range(Math.max(1, pos.lineNumber - 8), 1, pos.lineNumber, pos.column));
    // walk back to the unmatched "("
    let depth = 0, commas = 0, i = text.length - 1, inStr = null;
    for (; i >= 0; i--) {
      const c = text[i];
      if (inStr) { if (c === inStr && text[i - 1] !== "\\") inStr = null; continue; }
      if (c === '"' || c === "'") { inStr = c; continue; }
      if (c === ")" || c === "}" || c === "]") depth++;
      else if (c === "(" || c === "{" || c === "[") { if (depth === 0) { if (c !== "(") return null; break; } depth--; }
      else if (c === "," && depth === 0) commas++;
      else if (c === "\n" && depth === 0 && /\b(function|end|then|do)\s*$/.test(text.slice(0, i))) { /* keep going */ }
    }
    if (i < 0) return null;
    const m = text.slice(0, i).match(/([A-Za-z_][\w]*(?:[.:][A-Za-z_]\w*)*)\s*$/);
    if (!m) return null;
    const path = m[1].replace(/:/g, ".");
    const it = API.get(API.canonical(path, API.aliases(model.getValue())));
    if (!it || !it.sig) return null;
    const pi = API.paramInfo(it.sig);
    const params = pi ? pi.names.map(n => ({ label: n, documentation: "" })) : [];
    return { value: { signatures: [{ label: it.sig, documentation: { value: it.doc || "" }, parameters: params }], activeSignature: 0, activeParameter: Math.min(commas, Math.max(0, params.length - 1)) }, dispose() {} };
  }

  // ------------------------------------------------------------- themes
  function themes() {
    monaco.editor.defineTheme("xmod-dark", { base: "vs-dark", inherit: true,
      rules: [
        { token: "keyword", foreground: "ff8a3d", fontStyle: "bold" }, { token: "string", foreground: "a5e07a" }, { token: "string.escape", foreground: "ffc857" },
        { token: "number", foreground: "ffc857" }, { token: "comment", foreground: "6b7389", fontStyle: "italic" }, { token: "identifier", foreground: "e8ebf3" },
        { token: "delimiter", foreground: "9aa3b8" }, { token: "operator", foreground: "8fc7ff" }, { token: "type", foreground: "b48cff" },
      ],
      colors: { "editor.background": "#1b1f2a", "editor.foreground": "#e8ebf3", "editorLineNumber.foreground": "#4b5268", "editorLineNumber.activeForeground": "#ffb380",
        "editor.lineHighlightBackground": "#232838", "editor.selectionBackground": "#3a4a6b", "editorCursor.foreground": "#ff8a3d", "editorIndentGuide.background1": "#262b3a",
        "editorWidget.background": "#151821", "editorSuggestWidget.background": "#151821", "editorSuggestWidget.selectedBackground": "#2c3246", "editorHoverWidget.background": "#151821",
        "editorHoverWidget.border": "#323850", "editorSuggestWidget.border": "#323850", "editorError.foreground": "#ff5c6c", "editorWarning.foreground": "#ffc857", "editorInfo.foreground": "#5aa9ff",
        "minimap.background": "#181c26", "scrollbarSlider.background": "#2c324688", "editorBracketMatch.background": "#ff8a3d33", "editorBracketMatch.border": "#ff8a3d88" } });
    monaco.editor.defineTheme("xmod-light", { base: "vs", inherit: true,
      rules: [
        { token: "keyword", foreground: "c8501a", fontStyle: "bold" }, { token: "string", foreground: "2f8a2f" }, { token: "number", foreground: "a05a00" },
        { token: "comment", foreground: "8a93a6", fontStyle: "italic" }, { token: "identifier", foreground: "1b2130" }, { token: "delimiter", foreground: "5a6378" },
      ],
      colors: { "editor.background": "#ffffff", "editorLineNumber.foreground": "#b3bacb", "editorLineNumber.activeForeground": "#e8661a", "editor.lineHighlightBackground": "#f3f6fb",
        "editorCursor.foreground": "#e8661a", "editor.selectionBackground": "#cfe0ff", "editorError.foreground": "#d93448", "editorWarning.foreground": "#b7791f",
        "editorBracketMatch.background": "#e8661a22", "editorBracketMatch.border": "#e8661a88" } });
  }

  // ------------------------------------------------------------- quick fixes ("did you mean")
  function setFixes(model, list) { fixes.set(model.uri.toString(), list); }
  function codeActions(model, range, context) {
    const list = fixes.get(model.uri.toString()) || [];
    const actions = [];
    for (const marker of context.markers) {
      const f = list.find(x => x.line === marker.startLineNumber && x.col === marker.startColumn && x.title === marker.message.split("\n")[0]);
      if (!f || !f.fix) continue;
      // find the bad word on the marker's line, inside or after the marker range
      const lineText = model.getLineContent(marker.startLineNumber);
      const from = f.fix.from, to = f.fix.to;
      let idx = lineText.indexOf(from, marker.startColumn - 1);
      if (idx < 0) idx = lineText.indexOf(from);
      if (idx < 0) continue;
      actions.push({ title: (LANG === "ro" ? "Schimbă în " : "Change to ") + to, kind: "quickfix", diagnostics: [marker], isPreferred: true,
        edit: { edits: [{ resource: model.uri, versionId: model.getVersionId(), textEdit: { range: new monaco.Range(marker.startLineNumber, idx + 1, marker.startLineNumber, idx + 1 + from.length), text: to } }] } });
    }
    return { actions, dispose() {} };
  }

  function init(m) {
    monaco = m;
    themes();
    monaco.languages.setLanguageConfiguration("lua", {
      comments: { lineComment: "--", blockComment: ["--[[", "]]"] },
      brackets: [["{", "}"], ["[", "]"], ["(", ")"]],
      autoClosingPairs: [{ open: "{", close: "}" }, { open: "[", close: "]" }, { open: "(", close: ")" }, { open: '"', close: '"', notIn: ["string"] }, { open: "'", close: "'", notIn: ["string", "comment"] }],
      surroundingPairs: [{ open: "{", close: "}" }, { open: "(", close: ")" }, { open: '"', close: '"' }, { open: "'", close: "'" }],
      indentationRules: {
        increaseIndentPattern: /^((?!(\-\-)).)*((\b(else|function|then|do|repeat)\b((?!\b(end|until)\b).)*)|(\{\s*))$/,
        decreaseIndentPattern: /^\s*((\b(elseif|else|end|until)\b)|(\})|(\)))/,
      },
      onEnterRules: [],
      wordPattern: /(-?\d*\.\d\w*)|([^`~!@#%^&*()\-=+\[{\]}\\|;:'",.<>\/?\s]+)/g,
    });
    monaco.languages.registerCompletionItemProvider("lua", { triggerCharacters: [".", ":", '"', "'"], provideCompletionItems: (model, pos) => completion(model, pos) });
    monaco.languages.registerHoverProvider("lua", { provideHover: (model, pos) => hover(model, pos) });
    monaco.languages.registerSignatureHelpProvider("lua", { signatureHelpTriggerCharacters: ["(", ","], signatureHelpRetriggerCharacters: [","], provideSignatureHelp: (model, pos) => signature(model, pos) });
    monaco.languages.registerCodeActionProvider("lua", { provideCodeActions: codeActions });
  }
  return { init, setFixes, exprAt, stringAt, md };
})();
