// xmod Studio — background worker: real Lua 5.4 (wasmoon) for syntax checks and the simulated test server
importScripts("../vendor/wasmoon/index.js");
let factory = null, mockSrc = null, known = null, knownEvents = null;

async function lua() {
  if (!factory) factory = new wasmoon.LuaFactory(new URL("../vendor/wasmoon/glue.wasm", self.location.href).href);
  return factory.createEngine({ openStandardLibs: true, injectObjects: false, enableProxy: false, traceAllocations: false });
}

// syntax check of several files with the real Lua parser: load() only compiles, nothing runs
async function syntax(files) {
  const L = await lua();
  try {
    L.global.set("SRC", files.map(f => f.text));
    L.global.set("NAMES", files.map(f => f.path));
    const res = await L.doString(`
      local out = {}
      for i = 1, #SRC do
        local fn, err = load(SRC[i], "@" .. NAMES[i], "t", {})
        out[i] = err or ""
      end
      return table.concat(out, "\\0")`);
    const errs = String(res).split("\0");
    return files.map((f, i) => {
      const e = errs[i];
      if (!e) return { path: f.path, ok: true };
      const m = e.match(/:(\d+):\s*([\s\S]*)$/);
      return { path: f.path, ok: false, line: m ? +m[1] : 1, msg: m ? m[2] : e };
    });
  } finally { L.global.close(); }
}

async function test(msg) {
  if (!mockSrc) mockSrc = await (await fetch("mock_xmod.lua")).text();
  const L = await lua();
  try {
    L.global.set("KNOWN_NAMES", msg.knownNames);
    L.global.set("KNOWN_KINDS", msg.knownKinds);
    L.global.set("EVENT_NAMES", msg.eventNames);
    L.global.set("FILE_PATHS", msg.filePaths);
    L.global.set("FILE_SRCS", msg.fileSrcs);
    L.global.set("MAIN", msg.main);
    L.global.set("LANG", msg.lang);
    L.global.set("HAS_REAPI", !!msg.reapi);
    const t0 = Date.now();
    // run the mock as a named chunk so its own lines never look like plugin lines
    L.global.set("MOCK_SRC", mockSrc);
    const json = await L.doString(`local f, e = load(MOCK_SRC, "@mock", "t"); if not f then error(e) end; return f()`);
    const r = JSON.parse(json);
    r.ms = Date.now() - t0;
    return r;
  } finally { L.global.close(); }
}

self.onmessage = async (ev) => {
  const { id, type } = ev.data;
  try {
    let result;
    if (type === "syntax") result = await syntax(ev.data.files);
    else if (type === "test") result = await test(ev.data);
    else if (type === "ping") result = "pong";
    self.postMessage({ id, ok: true, result });
  } catch (e) {
    self.postMessage({ id, ok: false, error: String(e && e.message || e) });
  }
};
