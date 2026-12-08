-- ============================================================================================================
--  lib/codex.lua  -  helper library for the Codex extension (xmod.codex)          local cx = require("codex")
--
--  Codex itself is xmod.codex.* (C++). This library adds the things every plugin would otherwise write by hand:
--    cx.ready(fn)                     run fn once Codex is attached (scripts load BEFORE extensions attach)
--    cx.define(defs [, opts])         define many functions at once (a "gamedata" table), with a summary of failures
--    cx.try / cx.call                 calls that return nil, err instead of raising
--    cx.hook                          hook with a clear log line on failure (handlers stay in YOUR plugin: xmod.on)
--    cx.limit(...) / cx.patch(...)    hard-coded constants and byte patches as handles you can :restore()
--    cx.pdata / cx.set_pdata          AMXX-style private data offsets (get_pdata_int(id, 115, 5))
--    cx.fields{...}                   named, typed private data fields for both platforms
--    cx.field(id, "m_iTeam")          (1.2) any ReGameDLL member variable by name, both platforms (lib/codex_pdata.lua)
--    cx.set_field / cx.field_info / cx.field_list / cx.class_of   (1.2)
--    cx.dump(names)                   print gamedata (signatures of THIS build) to paste into a plugin
--    cx.where(addr), cx.hex(n), cx.vec(x, y, z), cx.platform(), cx.available(), cx.describe(name)
--    cx.wl(win, lin)                  value for this platform (Okapi's wl)
--    cx.find_func{...}                find a function by the strings it uses, what it calls, who calls it, its constants
--    cx.tree(target [, opts])         call tree as text lines (console / logs)
--    cx.report([log]) / cx.check([log])   status + function table / warnings for unresolved or faulted functions
--                                     (log = a metalog logger, or nil for the server console)
--  Codex gamedata entries may use  find = { strings = {...}, calls = {...}, called_by = {...} }  (see cx.define).
--
--  Why handlers are not registered here: xmod gives an event handler to the file that calls xmod.on. A handler
--  registered by this library would belong to the library, not to your plugin (wrong error attribution, and it
--  would stay alive if your plugin is disabled). So always write   xmod.on("codex:<name>", fn)   in your plugin.
-- ============================================================================================================
local M = {}
-- xmod.codex through a proxy: the namespace exists from the start when configs/extensions-codex.ini is installed;
-- without that file it only appears when the extension attaches (after the scripts are loaded)
local C = setmetatable({}, { __index = function(_, k)
  local ns = xmod.codex
  if not ns then error("xmod.codex does not exist: install the Codex package (addons/xmod/configs/extensions-codex.ini and the xmod_codex binary)", 2) end
  return ns[k]
end })
M.C = C
M.VERSION = "1.2.1"

local function log(fmt, ...) xmod.log("codex.lua: " .. (select("#", ...) > 0 and fmt:format(...) or fmt)) end
local function err(fmt, ...) xmod.error("codex.lua: " .. (select("#", ...) > 0 and fmt:format(...) or fmt)) end

-- ------------------------------------------------------------------------------------------------- state
--- true when the xmod_codex extension is loaded and attached (its functions can be called)
function M.available()
  return (pcall(function() return C.status() end))
end

local plat_cache
--- "windows" or "linux" (nil if Codex is not attached yet)
function M.platform()
  if not plat_cache and M.available() then plat_cache = C.status().platform end
  return plat_cache
end

-- ------------------------------------------------------------------------------------------------- ready
local pending, hooked_init = {}, false
local function run_pending()
  local list = pending
  pending = {}
  for _, fn in ipairs(list) do
    local ok, e = pcall(fn, xmod.codex)
    if not ok then err("a codex.ready() callback failed: %s", tostring(e)) end
  end
end
--- Run fn(codex) as soon as Codex is attached: right now if it already is (e.g. after "xmod reload"),
--- otherwise at the next "init" (map start). Call it at the top level of your plugin. Callbacks run in order.
--- If the extension is not installed at all, fn never runs and one line is logged.
function M.ready(fn)
  assert(type(fn) == "function", "codex.ready(fn): function expected")
  if M.available() then
    local ok, e = pcall(fn, xmod.codex)
    if not ok then err("a codex.ready() callback failed: %s", tostring(e)) end
    return true
  end
  pending[#pending + 1] = fn
  if not hooked_init then
    hooked_init = true
    xmod.on("init", function()
      if #pending == 0 then return end
      if M.available() then run_pending()
      else log("the xmod_codex extension is not loaded (metamod plugins.ini line after xmod) - %d plugin callback(s) skipped", #pending); pending = {} end
    end)
  end
  return false
end

-- ------------------------------------------------------------------------------------------------- definitions
--- Define many functions. defs is either a map { Name = {def...}, ... } (the key becomes the name) or an array of defs.
--- opts: { module = "game" (default module for entries without one), prefix = "" (name prefix) }
--- Returns: number defined, table of failures { name = why }. (Codex itself logs every failure, with the reason.)
function M.define(defs, opts)
  opts = opts or {}
  local okn, failed = 0, {}
  local function one(name, d)
    local def, find = {}, nil
    for k, v in pairs(d) do if k == "find" then find = v else def[k] = v end end
    def.name = (opts.prefix or "") .. (def.name or name)
    if def.module == nil and opts.module then def.module = opts.module end
    local has_other = false
    for _, k in ipairs({ "symbol", "sig", "signature", "xref", "callee", "caller", "treemap", "address", "offset", "vindex" }) do
      if def[k] ~= nil then has_other = true end
    end
    local done = has_other and C.func(def)
    if not done and find then                      -- cx.find_func as the last resolver
      local cand, why = M.find_func(setmetatable({ module = find.module or def.module or "game" }, { __index = find }))
      if cand and #cand == 1 then def.address = cand[1].addr; def.replace = true; done = C.func(def)
      elseif cand then failed[def.name] = ("find: %d candidates (%s) - add strings / calls / called_by"):format(#cand, M.where(cand[1].addr)); return
      else failed[def.name] = "find: " .. tostring(why); if not has_other then return end end
    elseif not has_other and not find then
      done = C.func(def)
    end
    if done then okn = okn + 1
    elseif not failed[def.name] then
      local i = C.info(def.name)
      failed[def.name] = (i and i.why) or C.last_error()
    end
  end
  if defs[1] ~= nil then for _, d in ipairs(defs) do one(d.name, d) end
  else
    local names = {}
    for k in pairs(defs) do names[#names + 1] = k end
    table.sort(names)
    for _, k in ipairs(names) do one(k, defs[k]) end
  end
  return okn, failed
end

--- true if the function is defined and resolved
function M.has(name)
  local i = M.available() and C.info(name)
  return i and i.resolved or false
end

--- true if every named function is resolved, otherwise false + list of the missing ones
function M.need(...)
  local missing = {}
  for _, n in ipairs({ ... }) do if not M.has(n) then missing[#missing + 1] = n end end
  if #missing == 0 then return true end
  return false, missing
end

--- one line: "int add(int, int)  OK  cs.so+1A2B0  symbol cx_add  hooks: detour"
function M.describe(name)
  local i = C.info(name)
  if not i then return name .. ": not defined" end
  return ("%s  %s  %s  %s%s%s"):format(i.proto, i.resolved and "OK" or "UNRESOLVED", i.addr and M.where(i.addr) or "-",
    i.how or "", i.why and ("  (" .. i.why .. ")") or "", #i.hooks > 0 and ("  hooks: " .. table.concat(i.hooks, ",")) or "")
end

-- ------------------------------------------------------------------------------------------------- calls / hooks
--- ok, result  |  false, error     (never raises; a crash inside the function is caught by Codex too)
function M.try(name, ...)
  local r = table.pack(pcall(C.call, name, ...))
  if r[1] then return true, r[2] end
  return false, tostring(r[2])
end
--- result  |  nil, error
function M.call(name, ...)
  local ok, r = M.try(name, ...)
  if ok then return r end
  return nil, r
end
--- the same through the hooks (as if the game called it)
function M.callh(name, ...)
  local ok, r = pcall(C.callh, name, ...)
  if ok then return r end
  return nil, tostring(r)
end

--- codex.hook with a log line on failure. Returns true | false, error.  Register the handler yourself:
---   xmod.on("codex:<name>", function(this, ...) end)   /   xmod.on("codex:<name>:post", function(..., ret) end)
function M.hook(name, opts)
  if not M.has(name) then
    local i = C.info(name)
    local why = i and (i.why or "unresolved") or "not defined"
    log("cannot hook '%s': %s", name, why)
    return false, why
  end
  if C.hook(name, opts) then return true end
  return false, C.last_error()                       -- Codex already logged why
end

-- ------------------------------------------------------------------------------------------------- patches as handles
local Handle = {}
Handle.__index = Handle
function Handle:restore()
  for i = #self.ids, 1, -1 do C.unpatch(self.ids[i]) end
  self.ids = {}
  self.active = false
  return true
end
local function handle(ids, extra)
  local h = setmetatable({ ids = ids, active = true }, Handle)
  for k, v in pairs(extra or {}) do h[k] = v end
  return h
end

--- Change a constant baked into a function (a hard-coded limit) everywhere it is used.
---   local h = cx.limit("AddAccount", 16000, 100000, { near = true })   -- near: also 15999 / 16001 ("x >= 16000")
---   h:restore()
--- Returns a handle {ids, sites, active, restore()}  |  nil, error. All sites or none.
function M.limit(func, old, new, opts)
  local sites = C.consts(func, old, opts)
  if not sites then return nil, C.last_error() end
  if #sites == 0 then return nil, ("no instruction of %s uses %s%s"):format(tostring(func), tostring(old), (opts and opts.near) and " (or +-1)" or "") end
  local ids = C.set_const(sites, new)
  if not ids then return nil, C.last_error() end
  return handle(ids, { sites = sites, func = func, old = old, new = new })
end

--- codex.patch as a handle: cx.patch(addr, "90 90", "74 05") -> handle | nil, error
function M.patch(addr, bytes, expect)
  local id = C.patch(addr, bytes, expect)
  if not id then return nil, C.last_error() end
  return handle({ id }, { addr = addr })
end

-- ------------------------------------------------------------------------------------------------- private data
--- AMXX-style: cx.pdata(id, 115, "i32", 5)  ==  get_pdata_int(id, 115, 5)   (offset in 4-byte units, linux diff in units)
--- type defaults to "i32"; linux_diff defaults to 5 for players (use 4 for weapons, as in AMXX).
function M.pdata(id, index, ty, linux_diff)
  ty = ty or "i32"
  linux_diff = linux_diff or 5
  return C.get(id, index * 4, ty, (index + linux_diff) * 4)
end
function M.set_pdata(id, index, value, ty, linux_diff)
  ty = ty or "i32"
  linux_diff = linux_diff or 5
  return C.set(id, index * 4, ty, value, (index + linux_diff) * 4)
end

--- Named fields, byte offsets:  local F = cx.fields{ money = { windows = 460, linux = 480, type = "i32" } }
---   F.get(id, "money")   F.set(id, "money", 20000)   F.offset("money") -> offset for this platform
--- A field may also be given in AMXX units:  money = { index = 115, linux_diff = 5 }
function M.fields(spec)
  local F = {}
  local function off(name)
    local s = spec[name]
    if not s then error("codex fields: unknown field '" .. tostring(name) .. "'", 3) end
    if s.index then return s.index * 4, (s.index + (s.linux_diff or 5)) * 4, s.type or "i32" end
    return s.windows or s.offset, s.linux or s.windows or s.offset, s.type or "i32"
  end
  function F.get(id, name) local w, l, t = off(name); return C.get(id, w, t, l) end
  function F.set(id, name, v) local w, l, t = off(name); return C.set(id, w, t, v, l) end
  function F.offset(name) local w, l = off(name); return M.platform() == "linux" and l or w end
  return F
end

-- ------------------------------------------------------------------------------------------------- named fields (1.2)
-- lib/codex_pdata.lua: every member variable of the ReGameDLL classes with its Linux and Windows byte offset, generated
-- from the ReGameDLL headers (the exact source of the shipped build). Loaded on first use.
local PD, pd_err
local function pdb()
  if PD == nil then
    local ok, r = pcall(require, "codex_pdata")
    if ok and type(r) == "table" then PD = r else PD = false; pd_err = tostring(r) end
  end
  return PD or nil
end

--- C++ class of an entity (or object pointer): "CBasePlayer", "CWeaponBox", "CHalfLifeMultiplay" ...
function M.class_of(obj)
  local ok, r = pcall(C.class_of, obj)
  if ok then return r end
  return nil, tostring(r)
end
local lookup_cache = {}
--- Where a field lives: cx.field_info("CBasePlayer", "m_iTeam") or cx.field_info(id, "m_iTeam")
--- -> { class = "CBasePlayer", name, type, offset (this platform), linux, windows, count, ctype }  or nil, why
--- "Class.field" names a class explicitly: cx.field_info(id, "CBaseMonster.m_flNextAttack")
function M.field_info(cls_or_id, name)
  local db = pdb()
  if not db then return nil, "lib/codex_pdata.lua is missing or broken: " .. tostring(pd_err) end
  local cls = cls_or_id
  local explicit, fname = name:match("^([%w_]+)%.([%w_]+)$")
  if explicit then cls, name = explicit, fname
  elseif type(cls_or_id) == "number" then
    local e; cls, e = M.class_of(cls_or_id)
    if not cls then return nil, e end
  end
  local key = cls .. "." .. name
  local hit = lookup_cache[key]
  if hit then return hit end
  local c, guard = cls, 0
  while c and guard < 32 do
    local rec = db.classes[c]
    if not rec then
      -- ReGameDLL API wrappers (CCSPlayer ...) and unknown classes: no fields of their own
      return nil, ("class '%s' is not in the pdata database (%s)"):format(c, db.game)
    end
    local f = rec.f[name]
    if f then
      local lin = M.platform() == "linux"
      hit = { class = c, name = name, type = f[1], linux = f[2], windows = f[3], offset = lin and f[2] or f[3], count = f[4] or 1, ctype = f[5] }
      lookup_cache[key] = hit
      return hit
    end
    c = rec.base; guard = guard + 1
  end
  return nil, ("'%s' has no field '%s'"):format(cls, name)
end
local function field_addr_type(id, name, index)
  local fi, e = M.field_info(id, name)
  if not fi then error("codex field: " .. e, 3) end
  local ty, step = fi.type, nil
  if ty:sub(1, 7) == "struct:" or ty == "chars" then
    return fi, nil
  end
  local SIZE = { int = 4, uint = 4, float = 4, bool = 1, byte = 1, char = 1, i8 = 1, short = 2, u16 = 2, double = 8, i64 = 8,
                 ptr = 4, string = 4, string_t = 4, vec = 12, ehandle = 8, entity = 4, edict = 4 }
  step = SIZE[ty] or 4
  index = index or 0
  if index < 0 or index >= fi.count then error(("codex field: %s.%s has %d elements (index %d)"):format(fi.class, name, fi.count, index), 3) end
  if ty == "string" then ty = "ptr" end
  return fi, ty, fi.offset + index * step
end
--- Read a member variable by name:  cx.field(id, "m_iTeam")   cx.field(id, "m_rgAmmo", 3)   (arrays: 0-based index)
--- Types: numbers, bool, vectors {x,y,z}, string_t -> Lua string, EHANDLE / CBaseEntity* -> entity index (-1 = none),
--- char[] buffers -> Lua string, structs (CountdownTimer ...) -> their address (read with cx.field(addr, "CountdownTimer.m_timestamp")).
function M.field(id, name, index)
  local fi, ty, off = field_addr_type(id, name, index)
  local base = type(id) == "number" and id < 0x10000 and C.pdata(id) or id
  if not ty then
    if fi.type == "chars" then return C.read(base + fi.offset, "str") end
    return base + fi.offset
  end
  local v = C.get(base, off, ty)
  if fi.type == "bool" then return v ~= 0 end
  return v
end
--- Write a member variable:  cx.set_field(id, "m_iAccount", 16000)
function M.set_field(id, name, value, index)
  local fi, ty, off = field_addr_type(id, name, index)
  if not ty then error(("codex field: %s.%s (%s) cannot be written as one value"):format(fi.class, name, fi.ctype), 2) end
  local base = type(id) == "number" and id < 0x10000 and C.pdata(id) or id
  if fi.type == "bool" then value = (value and value ~= 0) and 1 or 0 end
  return C.set(base, off, ty, value)
end
--- Every field of a class, its own and inherited (base classes first):  { {class, name, type, offset, count, ctype}, ... }
function M.field_list(cls_or_id)
  local db = pdb()
  if not db then return nil, "lib/codex_pdata.lua is missing" end
  local cls = type(cls_or_id) == "number" and M.class_of(cls_or_id) or cls_or_id
  local chain, c = {}, cls
  while c and db.classes[c] and #chain < 32 do table.insert(chain, 1, c); c = db.classes[c].base end
  if #chain == 0 then return nil, ("class '%s' is not in the pdata database"):format(tostring(cls)) end
  local lin, out = M.platform() == "linux", {}
  for _, k in ipairs(chain) do
    local rows = {}
    for n, f in pairs(db.classes[k].f) do rows[#rows + 1] = { class = k, name = n, type = f[1], linux = f[2], windows = f[3], offset = lin and f[2] or f[3], count = f[4] or 1, ctype = f[5] } end
    table.sort(rows, function(a, b) return a.linux < b.linux end)
    for _, r in ipairs(rows) do out[#out + 1] = r end
  end
  return out
end
--- the database itself (classes, game) or nil
function M.pdata_db() return pdb() end

-- ------------------------------------------------------------------------------------------------- gamedata export
--- Gamedata for THIS build, as Lua text: signatures Codex generated for each resolved function. Run it on Windows and on
--- Linux and merge, e.g.   GiveNamedItem = { sig = { windows = "...", linux = "..." } }
--- names: list of function names (default: all). print = true also writes it to the server console.
--- opts.treemap = true adds a treemap to each entry: when a game update breaks the signature, Codex finds the function
--- again by its treemap (what it looks like and what it calls). Returns the text.
function M.dump(names, print, opts)
  names = names or C.list()
  opts = opts or {}
  local p = M.platform() or "?"
  local out = { ("-- codex gamedata for %s, generated %s"):format(p, os and os.date and os.date("%Y-%m-%d") or "") }
  for _, n in ipairs(names) do
    local i = C.info(n)
    if i and i.resolved and i.addr then
      local s = C.sig_make(n)
      if s and s.unique then
        local tm = opts.treemap and C.treemap(n) or nil
        out[#out + 1] = ('%s = { module = "%s", sig = { %s = "%s" }%s },   -- %s, found by %s'):format(n, i.module, p, s.sig,
          tm and (', treemap = { ' .. p .. ' = "' .. tm .. '" }') or "", i.proto, i.how)
      else
        out[#out + 1] = ("-- %s: no unique signature on this build (%s) - use symbol / xref / index"):format(n, s and s.error or C.last_error())
      end
    elseif i and i.vindex then
      out[#out + 1] = ("%s = { vindex = { %s = %d } },   -- %s"):format(n, p, i.vindex, i.proto)
    else
      out[#out + 1] = ("-- %s: not resolved"):format(n)
    end
  end
  local text = table.concat(out, "\n")
  if print then for line in text:gmatch("[^\n]+") do xmod.server_print(line) end end
  return text
end

-- ------------------------------------------------------------------------------------------------- call graph helpers
local function set_of(list) local t = {} for _, v in ipairs(list) do t[v] = true end return t end
local function intersect(cur, new) if not cur then return new end local r = {} for k in pairs(cur) do if new[k] then r[k] = true end end return r end
local function as_list(v) if v == nil then return {} end if type(v) == "table" then return v end return { v } end

--- Find a function by what it does (no signature needed; works on Windows without symbols):
---   cx.find_func{ module = "game",
---     strings   = { "NULL Ent in GiveNamedItem!" },   -- it uses all these strings
---     calls     = { "SomeKnownFunction" },            -- it calls all these (codex names, symbols, "mod:symbol", addresses)
---     called_by = { "CBasePlayer::GiveDefaultItems" },-- all these call it
---     consts    = { 16000 },                          -- it uses these immediate values
---     min_insns = 20, max_insns = 400, max = 8 }
--- Returns a list { {addr, name, insns}, ... } (sorted by address)  |  nil, why
function M.find_func(q)
  local mod = q.module or "game"
  local cand
  for _, s in ipairs(as_list(q.strings)) do
    local t = {}
    for _, r in ipairs(C.xref(mod, s, 64) or {}) do if r.func and r.func ~= 0 then t[r.func] = true end end
    cand = intersect(cand, t)
  end
  for _, who in ipairs(as_list(q.called_by)) do
    local list = C.callees(who, { direct = true, unique = true })
    if not list then return nil, "called_by '" .. tostring(who) .. "': " .. C.last_error() end
    local t = {}
    for _, c in ipairs(list) do if c.to then t[c.to] = true end end
    cand = intersect(cand, t)
  end
  for _, target in ipairs(as_list(q.calls)) do
    local list = C.callers(target, { unique = true, module = q.module })
    if not list then return nil, "calls '" .. tostring(target) .. "': " .. C.last_error() end
    local t = {}
    for _, r in ipairs(list) do if r.func then t[r.func] = true end end
    cand = intersect(cand, t)
  end
  if not cand then return nil, "give at least one of strings / calls / called_by" end
  local consts = as_list(q.consts)
  local out = {}
  for addr in pairs(cand) do
    local a = C.analyze(addr)
    local keep = a ~= nil
    if keep and q.min_insns and a.insns < q.min_insns then keep = false end
    if keep and q.max_insns and a.insns > q.max_insns then keep = false end
    if keep and #consts > 0 then
      local have = set_of(a.consts)
      for _, k in ipairs(consts) do if not have[k] then keep = false end end
    end
    if keep then out[#out + 1] = { addr = addr, name = a.name, insns = a.insns } end
  end
  table.sort(out, function(x, y) return x.addr < y.addr end)
  if #out == 0 then return nil, "no function matches all the conditions" end
  if q.max and #out > q.max then while #out > q.max do out[#out] = nil end end
  return out
end

--- Call tree as text lines:  cx.tree("CBasePlayer::GiveNamedItem", { depth = 2, dir = "down" | "up" })
function M.tree(target, opts)
  local t = C.calltree(target, opts)
  if not t then return { "codex tree: " .. C.last_error() } end
  local lines = {}
  local function walk(n, ind)
    lines[#lines + 1] = ("%s%s  %s%s"):format(ind, M.where(n.addr), n.name or "", n.cycle and "  (cycle)" or (n.truncated and "  ..." or ""))
    for _, c in ipairs(n.children or {}) do walk(c, ind .. "  ") end
  end
  walk(t, "")
  return lines
end

--- value for this platform: cx.wl(windows_value, linux_value)   (Okapi's wl)
function M.wl(win, lin) return M.platform() == "linux" and lin or win end

local function out_to(logger)
  if logger and logger.info then
    return function(s) logger:info("%s", s) end, function(s) logger:warn("%s", s) end
  end
  return xmod.server_print, function(s) xmod.server_print("WARNING " .. s) end
end
--- Codex status + one line per defined function, to a metalog logger (log:info) or the server console
function M.report(logger, names)
  local info, _ = out_to(logger)
  if not M.available() then info("codex: the xmod_codex extension is not loaded"); return false end
  local st = C.status()
  info(("codex %s (%s): %d functions, %d resolved, %d hooks, %d patches, sync hooks %s"):format(st.version, st.platform,
    st.functions, st.resolved, st.hooks, st.patches, tostring(st.sync_hooks)))
  for _, n in ipairs(names or C.list()) do info("  " .. M.describe(n)) end
  return true
end
--- one warning per function that is not defined / not resolved / faulted; returns the number of problems
function M.check(logger, names)
  local _, warn = out_to(logger)
  if not M.available() then return 0 end
  local bad = 0
  for _, n in ipairs(names or C.list()) do
    local i = C.info(n)
    if not i then bad = bad + 1; warn("codex: '" .. tostring(n) .. "' is not defined")
    elseif not i.resolved then bad = bad + 1; warn(("codex: %s NOT resolved: %s"):format(n, tostring(i.why or "?")))
    elseif i.faulted then bad = bad + 1; warn(("codex: %s FAULTED: %s"):format(n, tostring(i.fault or "?"))) end
  end
  return bad
end

-- ------------------------------------------------------------------------------------------------- small helpers
--- "cs.so+1A2B0" for an address (or the hex address if it is in no module)
function M.where(addr)
  if not addr then return "nil" end
  local m = C.module_of(addr)
  return m and ("%s+%X"):format(m.name, addr - m.base) or ("%08X"):format(addr)
end
function M.hex(n) return n and ("%08X"):format(n) or "nil" end
--- a vector table as Codex expects it
function M.vec(x, y, z) return { x = x or 0, y = y or 0, z = z or 0 } end

return M
