// xmod Studio — code checker: friendly explanations of Lua errors + xmod-aware static analysis (luaparse AST)
const Lint = (() => {
  const T = (en, ro) => (LANG === "ro" ? ro : en);

  // ---------------------------------------------------------------- Lua error message -> plain words
  function explain(msg) {
    let m;
    const near = (msg.match(/near '([^']*)'/) || msg.match(/near (<eof>)/) || [])[1];
    if (near === "!" || near === "!=")
      return { title: T('Lua has no "!" operator', 'Lua nu are operatorul "!"'), hint: T('Use ~= for "not equal" and not for negation: if a ~= b then / if not ok then', 'Folosește ~= pentru "diferit" și not pentru negație: if a ~= b then / if not ok then') };
    if (near === "&" || near === "&&" || near === "|" || near === "||")
      return { title: T(`Lua writes "and" / "or", not ${near}`, `În Lua se scrie "and" / "or", nu ${near}`), hint: T("if a and b then ... / if a or b then ...", "if a and b then ... / if a or b then ...") };
    if (near === "//" || near === "/")
      return { title: T('Comments in Lua start with "--"', 'Comentariile în Lua încep cu "--"'), hint: T("-- this is a comment (// is integer division in Lua)", "-- acesta e un comentariu (// înseamnă împărțire întreagă în Lua)") };
    if (near === "+" || near === "-" || near === "*" || near === "=" && /'=' expected/.test(msg) === false)
      return { title: T("Lua has no += / -= / ++", "Lua nu are += / -= / ++"), hint: T("Write: x = x + 1", "Scrie: x = x + 1") };
    if ((m = msg.match(/'end' expected \(to close '(\w+)' at line (\d+)\)/)))
      return { title: T(`Missing "end" for the ${m[1]} that starts at line ${m[2]}`, `Lipsește un "end" pentru ${m[1]}-ul început la linia ${m[2]}`),
               hint: T(`Every function, if, for and while must be closed with "end". Check line ${m[2]}.`, `Fiecare function, if, for și while trebuie închis cu "end". Verifică linia ${m[2]}.`), line: +m[2] };
    if (/'end' expected/.test(msg))
      return { title: T('Missing "end"', 'Lipsește un "end"'), hint: T("A block (function, if, for, while, do) is not closed.", "Un bloc (function, if, for, while, do) nu e închis.") };
    if (/<eof> expected near 'end'/.test(msg))
      return { title: T('One "end" too many', 'Un "end" în plus'), hint: T("This end does not close anything. Remove it, or check that the blocks above are opened correctly.", "Acest end nu închide nimic. Șterge-l sau verifică blocurile de deasupra.") };
    if (/'then' expected/.test(msg))
      return { title: T('Missing "then" after the if condition', 'Lipsește "then" după condiția if'), hint: T('Lua writes: if condition then ... end   (not { } and not ":")', 'În Lua se scrie: if condiție then ... end   (nu { } și nu ":")') };
    if (/'do' expected/.test(msg))
      return { title: T('Missing "do" after for / while', 'Lipsește "do" după for / while'), hint: T("for i = 1, 10 do ... end   /   while condition do ... end", "for i = 1, 10 do ... end   /   while condiție do ... end") };
    if ((m = msg.match(/'\)' expected \(to close '\(' at line (\d+)\)/)))
      return { title: T(`A ")" is missing (the "(" is on line ${m[1]})`, `Lipsește o paranteză ")" (cea deschisă e pe linia ${m[1]})`), hint: T("Count the parentheses, or a comma is missing between arguments.", "Numără parantezele, sau lipsește o virgulă între argumente.") };
    if (/'\)' expected/.test(msg))
      return { title: T('A ")" is missing', 'Lipsește o paranteză ")"'), hint: T("Count the parentheses, or a comma is missing between arguments.", "Numără parantezele, sau lipsește o virgulă între argumente.") };
    if ((m = msg.match(/'\}' expected \(to close '\{' at line (\d+)\)/)))
      return { title: T(`A "}" is missing (the table starts at line ${m[1]})`, `Lipsește o acoladă "}" (tabelul începe la linia ${m[1]})`), hint: T("Items in a table are separated by commas: { a = 1, b = 2 }", "Elementele unui tabel se despart prin virgulă: { a = 1, b = 2 }") };
    if (/'\}' expected/.test(msg))
      return { title: T('A "}" or a comma is missing in a table', 'Lipsește o acoladă "}" sau o virgulă în tabel'), hint: T("Items in a table are separated by commas: { a = 1, b = 2 }", "Elementele unui tabel se despart prin virgulă: { a = 1, b = 2 }") };
    if (/unfinished string/.test(msg))
      return { title: T("A text (string) is not closed", "Un text (string) nu e închis"), hint: T('Put the closing quote: "like this"', 'Pune ghilimeaua de final: "așa"') };
    if (/unfinished long (string|comment)/.test(msg))
      return { title: T("A [[ ... ]] text or --[[ comment is not closed", "Un text [[ ... ]] sau comentariu --[[ nu e închis"), hint: T("Close it with ]]", "Închide-l cu ]]") };
    if (/malformed number/.test(msg))
      return { title: T(`"${near}" is not a valid number`, `"${near}" nu e un număr valid`), hint: T("Names cannot start with a digit; decimals use a dot: 1.5", "Numele nu pot începe cu o cifră; zecimalele se scriu cu punct: 1.5") };
    if (near === "{" && /unexpected symbol|'then' expected|'do' expected/.test(msg))
      return { title: T("Lua blocks don't use { }", "Blocurile Lua nu folosesc { }"), hint: T("Write: if ... then ... end, function f() ... end", "Scrie: if ... then ... end, function f() ... end") };
    if ((m = msg.match(/'=' expected near '([^']*)'/)))
      return { title: T(`Lua did not understand "${m[1]}" here`, `Lua nu a înțeles "${m[1]}" aici`), hint: T("A word is probably misspelled, or a line is not finished (missing '(' or '='). Check the line above too.", "Probabil un cuvânt e scris greșit sau o linie nu e terminată (lipsește '(' sau '='). Verifică și linia de deasupra.") };
    if ((m = msg.match(/unexpected symbol near '?([^']*)'?/)))
      return { title: T(`Unexpected "${m[1]}"`, `"${m[1]}" nu are ce căuta aici`), hint: T("Often a missing comma, operator or quote just before it.", "Des lipsește o virgulă, un operator sau o ghilimea chiar înainte.") };
    if (/'<name>' expected/.test(msg))
      return { title: T("A name is expected here", "Aici trebuie un nume"), hint: T("Names use letters, digits and _ and cannot start with a digit.", "Numele au litere, cifre și _ și nu încep cu o cifră.") };
    if (/<eof> expected/.test(msg))
      return { title: T("Something is left after the end of the code", "A rămas ceva după finalul codului"), hint: T("Usually one end too many.", "De obicei un end în plus.") };
    if (/'until' expected/.test(msg)) return { title: T('Missing "until" for repeat', 'Lipsește "until" pentru repeat'), hint: "repeat ... until condition" };
    if (/'in' expected|'=' or 'in' expected/.test(msg)) return { title: T("Wrong for loop", "for scris greșit"), hint: "for i = 1, 10 do ... end   /   for k, v in pairs(t) do ... end" };
    if (/'\]' expected/.test(msg)) return { title: T('A "]" is missing', 'Lipsește un "]"'), hint: "t[key]" };
    if (/goto|label/.test(msg)) return { title: msg, hint: "" };
    // runtime errors
    if ((m = msg.match(/attempt to call a nil value \((field|global|method|local) '([^']+)'\)/)))
      return { title: T(`"${m[2]}" does not exist (you called it as a function)`, `"${m[2]}" nu există (l-ai apelat ca funcție)`), hint: T("Check the spelling, or that the extension/library that provides it is loaded.", "Verifică scrierea, sau că extensia/librăria care îl oferă e încărcată.") };
    if ((m = msg.match(/attempt to index a nil value \((field|global|local|upvalue) '([^']+)'\)/)))
      return { title: T(`"${m[2]}" is nil, so you can't use "${m[2]}.something"`, `"${m[2]}" e nil, deci nu poți folosi "${m[2]}.ceva"`), hint: T("The variable was never set, or the table/player data does not exist yet.", "Variabila nu a fost setată niciodată, sau tabelul/datele jucătorului nu există încă.") };
    if ((m = msg.match(/attempt to (perform arithmetic|concatenate|compare) (on )?(a )?(\w+) value(?: \((\w+) '([^']+)'\))?/)))
      return { title: T(`Can't ${m[1] === "concatenate" ? "join text with" : m[1] === "compare" ? "compare" : "do math with"} a ${m[4]} value${m[6] ? ` ("${m[6]}")` : ""}`, `Nu se poate ${m[1] === "concatenate" ? "lipi text cu" : m[1] === "compare" ? "compara" : "calcula cu"} o valoare ${m[4]}${m[6] ? ` ("${m[6]}")` : ""}`), hint: T("Use tostring(x) / tonumber(x), or check the value is not nil first.", "Folosește tostring(x) / tonumber(x), sau verifică întâi că valoarea nu e nil.") };
    if ((m = msg.match(/bad argument #(\d+) to '([^']+)'(.*)/)))
      return { title: T(`Wrong argument #${m[1]} for ${m[2]}`, `Argumentul #${m[1]} pentru ${m[2]} e greșit`), hint: m[3].trim() };
    if (/script call took longer|timeout|instruction limit/.test(msg))
      return { title: T("The code runs too long (endless loop?)", "Codul rulează prea mult (buclă infinită?)"), hint: T("xmod stops any call longer than 100 ms. Check your while/repeat loops.", "xmod oprește orice apel mai lung de 100 ms. Verifică buclele while/repeat.") };
    return { title: msg, hint: "" };
  }

  // a Lua error string "name:LINE: message" -> {line, msg}
  function parseLuaError(err) {
    const m = String(err).match(/:(\d+):\s*(.*)$/s);
    return m ? { line: +m[1], msg: m[2].trim() } : { line: 1, msg: String(err) };
  }

  // ---------------------------------------------------------------- static analysis
  const BLOCKED = { "io": 1, "debug": 1, "package": 1, "loadfile": 1, "dofile": 1, "coroutine": 1, "collectgarbage": 1 };
  function pathOf(node) {          // MemberExpression chain -> "a.b.c" (null if not a plain chain)
    if (!node) return null;
    if (node.type === "Identifier") return node.name;
    if (node.type === "MemberExpression") { const b = pathOf(node.base); return b ? b + "." + node.identifier.name : null; }
    return null;
  }
  function rootIdent(node) {
    while (node && node.type === "MemberExpression") node = node.base;
    return node && node.type === "Identifier" ? node : null;
  }
  function strArg(n) { return n && n.type === "StringLiteral" ? (n.value != null ? n.value : n.raw.slice(1, -1)) : null; }

  function analyze(code, file) {
    const out = [];
    const isClient = /(^|\/)client\//.test(file || "") || /\bnx\.(on|receive)\s*\(/.test(code);
    const add = (sev, node, title, hint, extra) => {
      const loc = node.loc || { start: { line: 1, column: 0 }, end: { line: 1, column: 1 } };
      out.push({ sev, line: loc.start.line, col: loc.start.column + 1, endLine: loc.end.line, endCol: loc.end.column + 1, title, hint: hint || "", ...extra });
    };
    // quick foreign-syntax scan (gives better messages than the parser for these)
    code.split("\n").forEach((l, i) => {
      const s = l.replace(/"(?:[^"\\]|\\.)*"|'(?:[^'\\]|\\.)*'/g, m => '"' + " ".repeat(Math.max(0, m.length - 2)) + '"').replace(/--.*$/, "");
      let m;
      if ((m = s.match(/(\+\+|--|\+=|-=|\*=|\/=)/)) && !/^\s*--/.test(l))
        out.push({ sev: "error", line: i + 1, col: s.indexOf(m[1]) + 1, endLine: i + 1, endCol: s.indexOf(m[1]) + 3, title: T(`Lua has no "${m[1]}"`, `Lua nu are "${m[1]}"`), hint: T("Write: x = x + 1", "Scrie: x = x + 1"), foreign: true });
      if ((m = s.match(/!=|&&|\|\|/)))
        out.push({ sev: "error", line: i + 1, col: s.indexOf(m[0]) + 1, endLine: i + 1, endCol: s.indexOf(m[0]) + 1 + m[0].length,
          title: T(`Lua writes ${m[0] === "!=" ? "~=" : m[0] === "&&" ? "and" : "or"} instead of ${m[0]}`, `În Lua se scrie ${m[0] === "!=" ? "~=" : m[0] === "&&" ? "and" : "or"} în loc de ${m[0]}`), hint: "", foreign: true });
      if (/^\s*\/\//.test(l))
        out.push({ sev: "error", line: i + 1, col: l.indexOf("//") + 1, endLine: i + 1, endCol: l.length + 1, title: T('Comments in Lua start with "--"', 'Comentariile în Lua încep cu "--"'), hint: "-- ...", foreign: true });
    });

    let ast, src = code;
    // syntax errors come from real Lua 5.4 (worker); to still check the rest, blank the broken line and parse again
    for (let tries = 0; tries < 8 && !ast; tries++) {
      try { ast = luaparse.parse(src, { locations: true, ranges: true, scope: true, luaVersion: "5.3", comments: false }); }
      catch (e) {
        if (!e.line) return { diags: out, ast: null };
        const ls = src.split("\n");
        if (e.line > ls.length || !ls[e.line - 1].trim() || /<eof>/.test(e.message)) {
          // an unclosed block while typing: try closing it so the code above can still be checked
          for (const tail of ["\nend", "\nend)", "\nend\nend", "\nend\nend)", "\nend)\nend)", "\nend\nend\nend)", "\n}", "\n})", "\n)"]) {
            try { ast = luaparse.parse(src + tail, { locations: true, ranges: true, scope: true, luaVersion: "5.3", comments: false }); break; } catch {}
          }
          if (ast) break;
          return { diags: out, ast: null };
        }
        ls[e.line - 1] = ls[e.line - 1].replace(/[^\s]/g, " ");
        src = ls.join("\n");
      }
    }
    const noAst = !ast;

    const al = API.aliases(code);
    const localNames = new Set(), globalAssigned = new Set();
    let registered = false;
    const fnStack = [];                 // event context: names of xmod.on events we are inside

    // first pass: collect global assignments + function declarations
    (function collect(n) {
      if (!n || typeof n !== "object") return;
      if (Array.isArray(n)) return n.forEach(collect);
      if (n.type === "AssignmentStatement") n.variables.forEach(v => { if (v.type === "Identifier" && !v.isLocal) globalAssigned.add(v.name); });
      if (n.type === "FunctionDeclaration" && n.identifier && n.identifier.type === "Identifier" && !n.isLocal) globalAssigned.add(n.identifier.name);
      if (n.type === "LocalStatement") n.variables.forEach(v => localNames.add(v.name));
      for (const k in n) if (k !== "loc" && k !== "range") { const v = n[k]; if (v && typeof v === "object") collect(v); }
    })(ast);

    const knownGlobals = new Set([...API.LUA_GLOBALS, ...(isClient ? API.CLIENT_GLOBALS : API.XMOD_GLOBALS), ...globalAssigned]);

    function checkMemberPath(node, override) {
      const p = override || pathOf(node);
      if (!p || !p.includes(".")) return;
      const canon = API.canonical(p, al);
      const parts = canon.split(".");
      const root = parts[0];
      const head = p.split(".")[0];
      // a library root counts only when this file really got it (P could be a local of anything)
      let watched = false;
      if (root === "xmod") watched = head === "xmod" || head === "x" || !!al[head];
      else if (al[head] !== undefined) watched = API.isKnownPrefix(root);
      else if (isClient && API.CLIENT_GLOBALS.has(root) && head === root) watched = true;
      if (!watched) return;
      if (isClient && root === "xmod") return add("error", node, T("xmod.* does not exist in client scripts", "xmod.* nu există în scripturile de client"), T("Client scripts run on the player's PC: use nx, draw, view, input... and talk to the server with nx.send / nx.receive.", "Scripturile de client rulează pe PC-ul jucătorului: folosește nx, draw, view, input... și vorbește cu serverul prin nx.send / nx.receive."));
      // the longest known prefix
      for (let i = parts.length; i >= 2; i--) {
        const name = parts.slice(0, i).join(".");
        if (API.get(name)) {
          if (i < parts.length && API.get(name).kind === "namespace") {
            const bad = parts[i];
            const kids = API.members(name).map(it => it.name.split(".").pop());
            const sug = API.suggest(bad, kids);
            return add("error", node, T(`"${name}.${bad}" does not exist`, `"${name}.${bad}" nu există`),
              sug ? T(`Did you mean ${name}.${sug}?`, `Ai vrut să scrii ${name}.${sug}?`) : T(`See the members of ${name} in the library panel.`, `Vezi membrii lui ${name} în panoul Librărie.`), { fix: sug ? { from: bad, to: sug } : null });
          }
          return;
        }
        if (API.isKnownPrefix(parts.slice(0, i - 1).join(".")) && i === 2 && root !== "xmod") break;
      }
      if (parts.length >= 2 && API.isKnownPrefix(parts.slice(0, parts.length - 1).join("."))) {
        const ns = parts.slice(0, parts.length - 1).join("."), bad = parts[parts.length - 1];
        const kids = API.members(ns).map(it => it.name.split(".").pop());
        const sug = API.suggest(bad, kids);
        add("error", node, T(`"${ns}.${bad}" does not exist`, `"${ns}.${bad}" nu există`),
          sug ? T(`Did you mean ${ns}.${sug}?`, `Ai vrut să scrii ${ns}.${sug}?`) : T(`See the members of ${ns} in the library panel.`, `Vezi membrii lui ${ns} în panoul Librărie.`), { fix: sug ? { from: bad, to: sug } : null });
      } else if (root === "xmod" && parts.length >= 2 && !API.get("xmod." + parts[1])) {
        const sug = API.suggest(parts[1], API.members("xmod").map(it => it.name.split(".").pop()));
        if (sug) add("error", node, T(`"xmod.${parts[1]}" does not exist`, `"xmod.${parts[1]}" nu există`), T(`Did you mean xmod.${sug}?`, `Ai vrut să scrii xmod.${sug}?`), { fix: { from: parts[1], to: sug } });
        else add("warning", node, T(`"xmod.${parts[1]}" is not part of xmod`, `"xmod.${parts[1]}" nu face parte din xmod`), T("Fine if an extension of yours adds it (configs/extensions.ini); otherwise it is a typo.", "E în regulă dacă o extensie de-a ta îl adaugă (configs/extensions.ini); altfel e o greșeală de scriere."));
      }
    }

    function checkCall(n) {
      const p = pathOf(n.base);
      if (!p) return;
      const canon = API.canonical(p, al);
      const it = API.get(canon);
      const args = n.arguments || (n.argument ? [n.argument] : []);
      if (p === "xmod.register" || canon === "xmod.register") registered = true;
      // event names
      if (canon === "xmod.on" || canon === "xmod.off") {
        const ev = strArg(args[0]);
        if (ev != null) {
          const r = API.checkEvent(ev);
          if (!r.ok) add(r.warn ? "warning" : "error", args[0], T(`Unknown event "${ev}"`, `Eveniment necunoscut "${ev}"`),
            r.hint ? T(`Did you mean "${r.hint}"?`, `Ai vrut "${r.hint}"?`) : r.what === "ham_format" ? T('Ham events are written ham:<function>:<classname>, e.g. "ham:takedamage:player"', 'Evenimentele Ham se scriu ham:<funcție>:<clasă>, de ex. "ham:takedamage:player"') : "", { fix: r.hint ? { from: ev, to: r.hint, quoted: true } : null });
          else if (r.what === "maybe_typo") add("warning", args[0], T(`"${ev}" is not an xmod event (a custom event?)`, `"${ev}" nu e un eveniment xmod (eveniment propriu?)`), T(`Did you mean "${r.hint}"? If it is your own event, fire it with xmod.emit.`, `Ai vrut "${r.hint}"? Dacă e evenimentul tău, îl pornești cu xmod.emit.`), { fix: { from: ev, to: r.hint, quoted: true } });
          if (ev && /^reapi:/.test(ev)) reapiUsed = args[0];
        }
        if (args[1] && ["StringLiteral", "NumericLiteral", "BooleanLiteral", "NilLiteral", "TableConstructorExpression"].includes(args[1].type))
          add("error", args[1], T("The second argument of xmod.on must be a function", "Al doilea argument al lui xmod.on trebuie să fie o funcție"), "xmod.on(\"event\", function(...) ... end)");
      }
      if ((canon === "xmod.cmd.say" || canon === "xmod.cmd.client") && args[1] && args[1].type === "FunctionDeclaration")
        add("error", args[1], T("The 2nd argument must be the access flags", "Al 2-lea argument trebuie să fie flag-urile de acces"), T('Write xmod.cmd.say("/cmd", "", function(id, args) ... end): "" means everybody.', 'Scrie xmod.cmd.say("/cmd", "", function(id, args) ... end): "" înseamnă toată lumea.'));
      if (canon.startsWith("xmod.precache.") && !fnStack.includes("precache"))
        add("warning", n, T("Precache only works inside xmod.on(\"precache\", ...)", "Precache merge doar în xmod.on(\"precache\", ...)"), T("Outside the precache event it returns 0 and the model/sound is not loaded.", "În afara evenimentului precache întoarce 0 și modelul/sunetul nu se încarcă."));
      // argument count
      if (it && it.cur && it.sig && it.kind === "function" && !(it.sig.includes("{") && !it.sig.includes("("))) {
        const pi = API.paramInfo(it.sig);
        const isMethod = n.base.type === "MemberExpression" && n.base.indexer === ":";
        const last = args[args.length - 1];
        const open = last && (last.type === "CallExpression" || last.type === "VarargLiteral" || last.type === "StringCallExpression");
        if (pi && !isMethod && !open && args.length < pi.min && n.type === "CallExpression")
          add("warning", n, T(`${p} needs ${pi.min} argument(s), you gave ${args.length}`, `${p} are nevoie de ${pi.min} argument(e), ai dat ${args.length}`), it.sig);
      }
      if (/^(wait|sleep)$/.test(p)) add("error", n, T(`"${p}" does not exist in xmod`, `"${p}" nu există în xmod`), T("Use xmod.timer.after(seconds, function() ... end) instead.", "Folosește xmod.timer.after(secunde, function() ... end)."));
      if (/^os\.(?!time$|clock$|date$)\w+$/.test(p) && !localNames.has("os"))
        add("error", n, T(`${p} does not exist in xmod (os has only time, clock and date)`, `${p} nu există în xmod (os are doar time, clock și date)`), T("Plugins cannot run programs or touch files outside addons/xmod. Use xmod.fs for files.", "Pluginurile nu pot rula programe sau atinge fișiere în afara addons/xmod. Folosește xmod.fs pentru fișiere."));
    }
    let reapiUsed = null;

    function walk(n, parent) {
      if (!n || typeof n !== "object") return;
      if (Array.isArray(n)) { for (const c of n) walk(c, parent); return; }
      switch (n.type) {
        case "CallExpression": case "StringCallExpression": case "TableCallExpression": {
          checkCall(n);
          const p = pathOf(n.base);
          const canon = p ? API.canonical(p, al) : "";
          if (canon === "xmod.on" && n.arguments) {
            const ev = strArg(n.arguments[0]);
            walk(n.base, n);
            for (const a of n.arguments) { fnStack.push(ev || "?"); walk(a, n); fnStack.pop(); }
            return;
          }
          break;
        }
        case "MemberExpression": {
          if (parent && parent.type === "MemberExpression" && parent.base === n) break;   // check only the full chain
          checkMemberPath(n);
          const r = rootIdent(n);
          if (r && !r.isLocal && BLOCKED[r.name] && !localNames.has(r.name) && !(parent && parent.type === "BinaryExpression"))
            add("error", n, T(`"${r.name}" does not exist in xmod (the sandbox removes it)`, `"${r.name}" nu există în xmod (sandbox-ul îl scoate)`), T("Use xmod.fs for files, xmod.timer for waiting.", "Folosește xmod.fs pentru fișiere, xmod.timer pentru așteptare."));
          break;
        }
        case "Identifier": {
          if (n.isLocal || n.name === "wait" || n.name === "sleep") break;
          if (parent && parent.type === "MemberExpression" && parent.identifier === n) break;
          if (parent && (parent.type === "TableKey" || parent.type === "TableKeyString") && parent.key === n) break;
          if (parent && parent.type === "LabelStatement" || parent && parent.type === "GotoStatement") break;
          if (parent && parent.type === "AssignmentStatement" && parent.variables.includes(n)) {
            if (n.name !== "plugin" && !/^[A-Z_][A-Z0-9_]*$/.test(n.name))
              add("info", n, T(`"${n.name}" is a global variable`, `"${n.name}" e o variabilă globală`), T(`Write "local ${n.name} = ..." unless other files need it.`, `Scrie "local ${n.name} = ..." dacă nu ai nevoie de ea în alte fișiere.`));
            break;
          }
          if (parent && parent.type === "FunctionDeclaration" && parent.identifier === n) break;
          if (!knownGlobals.has(n.name)) {
            if (BLOCKED[n.name]) {
              // reading it (io == nil) is fine; calling or indexing it fails on the server
              if (parent && ((parent.type === "CallExpression" || parent.type === "StringCallExpression") && parent.base === n))
                add("error", n, T(`"${n.name}" does not exist in xmod (the sandbox removes it)`, `"${n.name}" nu există în xmod (sandbox-ul îl scoate)`), T("Use xmod.fs for files, xmod.timer for waiting.", "Folosește xmod.fs pentru fișiere, xmod.timer pentru așteptare."));
              break;
            }
            const sug = API.suggest(n.name, [...localNames, ...knownGlobals]);
            add("warning", n, T(`"${n.name}" is not defined`, `"${n.name}" nu e definit`),
              sug ? T(`Did you mean "${sug}"? (or a "local" is missing)`, `Ai vrut "${sug}"? (sau lipsește un "local")`) : T("A typo, or the variable is declared further down / in another block.", "O greșeală de scriere, sau variabila e declarată mai jos / în alt bloc."), { fix: sug ? { from: n.name, to: sug } : null });
          }
          break;
        }
      }
      for (const k in n) {
        if (k === "loc" || k === "range" || k === "isLocal") continue;
        const v = n[k];
        if (v && typeof v === "object") walk(v, n);
      }
    }
    if (!noAst) walk(ast.body, ast);
    else {
      // the code does not parse yet (being typed): check names and events line by line
      registered = /\bxmod\.register\s*\(/.test(code);
      const lines = code.split("\n");
      let inLong = false;
      lines.forEach((l, i) => {
        if (inLong) { if (l.includes("]]")) inLong = false; return; }
        if (/--\[\[/.test(l) && !l.includes("]]")) { inLong = true; }
        const ev = /\b(?:xmod|x)\.on\s*\(\s*(["'])([^"']*)\1/.exec(l);
        if (ev) {
          const col = ev.index + ev[0].length - ev[2].length - 1;
          checkCall({ type: "CallExpression", base: { type: "MemberExpression", indexer: ".", identifier: { name: "on" }, base: { type: "Identifier", name: "xmod" } },
            arguments: [{ type: "StringLiteral", value: ev[2], raw: ev[1] + ev[2] + ev[1], loc: { start: { line: i + 1, column: col - 1 }, end: { line: i + 1, column: col + ev[2].length + 1 } } }],
            loc: { start: { line: i + 1, column: ev.index }, end: { line: i + 1, column: ev.index + ev[0].length } } });
        }
        const s = l.replace(/"(?:[^"\\]|\\.)*"|'(?:[^'\\]|\\.)*'/g, m => " ".repeat(m.length)).replace(/--.*$/, "");
        const re = /(?<![\w.:])([A-Za-z_]\w*(?:\s*[.:]\s*[A-Za-z_]\w*)+)/g;
        let m;
        while ((m = re.exec(s))) {
          const path = m[1].replace(/\s+/g, "").replace(/:/g, ".");
          checkMemberPath({ loc: { start: { line: i + 1, column: m.index }, end: { line: i + 1, column: m.index + m[1].length } } }, path);
        }
      });
    }
    if (!registered && !isClient && /\bxmod\./.test(code) && !/^\s*plugin\s*=/m.test(code) && !/(^|\/)lib\//.test(file || ""))
      out.push({ sev: "info", line: 1, col: 1, endLine: 1, endCol: 2, title: T("No xmod.register(...) line", "Lipsește linia xmod.register(...)"), hint: 'xmod.register("name", "1.0", "author")  —  ' + T("names the plugin in `xmod plugins`.", "dă numele pluginului în `xmod plugins`.") });
    if (reapiUsed && !/xmod\.reapi\.available\s*\(/.test(code))
      out.push({ sev: "info", line: reapiUsed.loc.start.line, col: reapiUsed.loc.start.column + 1, endLine: reapiUsed.loc.end.line, endCol: reapiUsed.loc.end.column + 1,
        title: T("ReAPI events need ReGameDLL", "Evenimentele ReAPI au nevoie de ReGameDLL"), hint: T("On a server without ReGameDLL this line raises an error. Check xmod.reapi.available() first, or use a Ham event.", "Pe un server fără ReGameDLL linia asta dă eroare. Verifică întâi xmod.reapi.available(), sau folosește un eveniment Ham.") });
    // de-duplicate
    const seen = new Set();
    return { diags: out.filter(d => { const k = d.line + ":" + d.col + ":" + d.title; if (seen.has(k)) return false; seen.add(k); return true; }), ast };
  }
  return { explain, parseLuaError, analyze };
})();
