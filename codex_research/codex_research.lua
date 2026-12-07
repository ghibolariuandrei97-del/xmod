-- ============================================================================================================
--  codex_research.lua 2.0  -  catalog everything Codex can call, hook or read in the game DLL     (Codex 1.2+)
--
--  Server console / rcon:
--      codex_research                 -> scan the game DLL, write the catalog (see below)
--      codex_research CBasePlayer     -> only what contains "CBasePlayer" (a whole class when the class name matches)
--      codex_research +sigs [filter]  -> also a unique signature for every function listed (slower: use a filter)
--
--  Linux   -> addons/xmod/data/codex_gamedata.txt
--     every vtable (vindex of every virtual function), every non-virtual and free function with an "xref" string
--     that finds it on Windows too, the entity classnames, the member variables (pdata, both platforms), the engine
--     function table and the game DLL API.
--  Windows -> addons/xmod/data/codex_gamedata_windows.txt
--     mp.dll has no symbols, but it has RTTI: every vtable is found with its class name. When a Linux
--     codex_gamedata.txt is in data/, every Windows slot gets the Linux name (same class, same slot count) and every
--     non-virtual function with an xref string is found again on Windows: names, addresses, signatures for mp.dll.
--
--  The work is split over several server frames (xmod_script_timeout is 100 ms per call). It only READS.
-- ============================================================================================================
xmod.register("Codex Research", "2.0", "xmod")
local cx = require("codex")
local C = cx.C

local LINUX_OUT, WIN_OUT = "data/codex_gamedata.txt", "data/codex_gamedata_windows.txt"
local BUDGET = 0.03                     -- seconds of Lua work per server frame

local ENG = [[PrecacheModel PrecacheSound SetModel ModelIndex ModelFrames SetSize ChangeLevel GetSpawnParms SaveSpawnParms
VecToYaw VecToAngles MoveToOrigin ChangeYaw ChangePitch FindEntityByString GetEntityIllum FindEntityInSphere FindClientInPVS
EntitiesInPVS MakeVectors AngleVectors CreateEntity RemoveEntity CreateNamedEntity MakeStatic EntIsOnFloor DropToFloor
WalkMove SetOrigin EmitSound EmitAmbientSound TraceLine TraceToss TraceMonsterHull TraceHull TraceModel TraceTexture
TraceSphere GetAimVector ServerCommand ServerExecute ClientCommand ParticleEffect LightStyle DecalIndex PointContents
MessageBegin MessageEnd WriteByte WriteChar WriteShort WriteLong WriteAngle WriteCoord WriteString WriteEntity CVarRegister
CVarGetFloat CVarGetString CVarSetFloat CVarSetString AlertMessage EngineFprintf PvAllocEntPrivateData PvEntPrivateData
FreeEntPrivateData SzFromIndex AllocString GetVarsOfEnt PEntityOfEntOffset EntOffsetOfPEntity IndexOfEdict PEntityOfEntIndex
FindEntityByVars GetModelPtr RegUserMsg AnimationAutomove GetBonePosition FunctionFromName NameForFunction ClientPrintf
ServerPrint Cmd_Args Cmd_Argv Cmd_Argc GetAttachment CRC32_Init CRC32_ProcessBuffer CRC32_ProcessByte CRC32_Final RandomLong
RandomFloat SetView Time CrosshairAngle LoadFileForMe FreeFile EndSection CompareFileTime GetGameDir Cvar_RegisterVariable
FadeClientVolume SetClientMaxspeed CreateFakeClient RunPlayerMove NumberOfEntities GetInfoKeyBuffer InfoKeyValue SetKeyValue
SetClientKeyValue IsMapValid StaticDecal PrecacheGeneric GetPlayerUserId BuildSoundMsg IsDedicatedServer CVarGetPointer
GetPlayerWONId Info_RemoveKey GetPhysicsKeyValue SetPhysicsKeyValue GetPhysicsInfoString PrecacheEvent PlaybackEvent
SetFatPVS SetFatPAS CheckVisibility DeltaSetField DeltaUnsetField DeltaAddEncoder GetCurrentPlayer CanSkipPlayer
DeltaFindField DeltaSetFieldByIndex DeltaUnsetFieldByIndex SetGroupMask CreateInstancedBaseline Cvar_DirectSet ForceUnmodified
GetPlayerStats AddServerCommand Voice_GetClientListening Voice_SetClientListening GetPlayerAuthId SequenceGet
SequencePickSentence GetFileSize GetApproxWavePlayLen IsCareerMatch GetLocalizedStringLength RegisterTutorMessageShown
GetTimesTutorMessageShown ProcessTutorMessageDecayBuffer ConstructTutorMessageDecayBuffer ResetTutorMessageDecayData
QueryClientCvarValue QueryClientCvarValue2 EngCheckParm]]
local DLL = [[GameInit Spawn Think Use Touch Blocked KeyValue Save Restore SetAbsBox SaveWriteFields SaveReadFields
SaveGlobalState RestoreGlobalState ResetGlobalState ClientConnect ClientDisconnect ClientKill ClientPutInServer ClientCommand
ClientUserInfoChanged ServerActivate ServerDeactivate PlayerPreThink PlayerPostThink StartFrame ParmsNewLevel ParmsChangeLevel
GetGameDescription PlayerCustomization SpectatorConnect SpectatorDisconnect SpectatorThink Sys_Error PM_Move PM_Init
PM_FindTextureType SetupVisibility UpdateClientData AddToFullPack CreateBaseline RegisterEncoders GetWeaponData CmdStart
CmdEnd ConnectionlessPacket GetHullBounds CreateInstancedBaselines InconsistentFile AllowLagCompensation
OnFreeEntPrivateData GameShutdown ShouldCollide CvarValue CvarValue2]]

local function out(fmt, ...) xmod.server_print((select("#", ...) > 0 and fmt:format(...) or fmt)) end
local function words(s) local t = {} for w in s:gmatch("%S+") do t[#t + 1] = w end return t end
local function try(f, ...) local ok, r = pcall(f, ...) if ok then return r end end
local function printable(s) return #s >= 6 and #s <= 120 and not s:find("[^\32-\126]") and s:find("%a%a") ~= nil end
local function q(s) return '"' .. s:gsub("\\", "\\\\"):gsub('"', '\\"'):gsub("\n", "\\n") .. '"' end

local job

-- ---------------------------------------------------------------------------------------------------------------
-- the Linux catalog read back (on Windows): class -> { count, slots[i] = name }, and name -> xref text
local function read_linux_catalog()
  local text = xmod.fs.read(LINUX_OUT)
  if not text then return nil end
  local vt, xr, cls = {}, {}, nil
  for line in text:gmatch("[^\n]+") do
    local c, n = line:match("^class (%S+)%s+%((%d+) virtual functions")
    if c then cls = { count = tonumber(n), slots = {} }; vt[c] = cls
    elseif line:match("^class ") or line:match("^=") then cls = nil
    else
      local i, nm = line:match("^  %[%s*(%d+)%] (.-)%s*$")
      if cls and i then cls.slots[tonumber(i)] = nm:gsub("%s+%(inherited%)$", "")
      else
        local fn, x = line:match("^  %+%x+  (.-)   xref (\".*\")%s*$")
        if fn then xr[#xr + 1] = { name = fn, xref = (x:sub(2, -2):gsub("\\(.)", { n = "\n", ['"'] = '"', ["\\"] = "\\" })) } end
      end
    end
  end
  return { vt = vt, xref = xr }
end

-- ---------------------------------------------------------------------------------------------------------------
local phases = {}

phases[#phases + 1] = function(J)                       -- 1. module, symbols, vtables (native, fast)
  J.mod = C.module("game")
  if not J.mod then J.err = "game module not found" return true end
  J.eng = C.module("engine")
  J.status = C.status()
  J.win = J.status.platform ~= "linux" or J.force_windows
  J.vtables = C.vtables("game") or {}
  J.syms = C.symbols("game", { funcs = true }) or {}
  J.byaddr = {}
  for _, s in ipairs(J.syms) do if not J.byaddr[s.addr] then J.byaddr[s.addr] = s end end
  J.virt = {}
  for _, v in ipairs(J.vtables) do for _, p in ipairs(v.slots) do J.virt[p] = true end end
  if J.win then J.lin = read_linux_catalog() end
  J.funcs, J.fi = {}, 1
  for _, s in ipairs(J.syms) do if not J.virt[s.addr] then J.funcs[#J.funcs + 1] = s end end
  J.xcache = {}
  return true
end

-- a string that only this one function uses (so it finds the function on the other platform too)
local function unique_xref(J, fstart, strings)
  for _, s in ipairs(strings or {}) do
    if printable(s) then
      local hit = J.xcache[s]
      if hit == nil then
        local refs = try(C.xref, "game", s, 4) or {}
        local f, one = nil, #refs > 0
        for _, r in ipairs(refs) do if f and r.func ~= f then one = false end; f = f or r.func end
        hit = one and f or false
        J.xcache[s] = hit
      end
      if hit == fstart then return s end
    end
  end
end

phases[#phases + 1] = function(J)                       -- 2. Linux: xref strings for non-virtual functions
  if J.win or J.err then return true end
  local t0 = os.clock()
  while J.fi <= #J.funcs do
    local f = J.funcs[J.fi]; J.fi = J.fi + 1
    if f.name:find("::", 1, true) or f.name:find("(", 1, true) then        -- C++ functions (C exports: entity classnames)
      local a = try(C.analyze, f.addr)
      if a then f.xref = unique_xref(J, f.addr, a.strings) end
    end
    if os.clock() - t0 > BUDGET then return false end
  end
  return true
end

phases[#phases + 1] = function(J)                       -- 3. Windows: names for the RTTI vtables + xref functions
  if not J.win or J.err then return true end
  J.found, J.wi = J.found or {}, J.wi or 1
  if not J.lin then return true end
  if not J.named then
    J.named, J.named_classes, J.diff_classes = 0, 0, 0
    for _, v in ipairs(J.vtables) do
      local L = J.lin.vt[v.class]
      local names = L and L.slots
      if L and L.count > v.count then
        -- GCC has two destructor entries (complete + deleting) where MSVC has one: drop the second of each pair
        local t, extra, j = {}, L.count - v.count, 0
        for i = 0, L.count - 1 do
          local n, p = L.slots[i] or "?", L.slots[i - 1] or ""
          if extra > 0 and i > 0 and n:find("::~", 1, true) and p:find("::~", 1, true) then extra = extra - 1
          else t[j] = n; j = j + 1 end
        end
        if j == v.count then names = t; v.dtor_note = true end
      end
      if L and (L.count == v.count or v.dtor_note) then
        v.names = names; J.named_classes = J.named_classes + 1; J.named = J.named + v.count
      elseif L then v.lin_count = L.count; J.diff_classes = J.diff_classes + 1 end
    end
  end
  local t0 = os.clock()
  while J.wi <= #J.lin.xref do
    local e = J.lin.xref[J.wi]; J.wi = J.wi + 1
    local refs = try(C.xref, "game", e.xref, 4) or {}
    local f, one = nil, #refs > 0
    for _, r in ipairs(refs) do if f and r.func ~= f then one = false end; f = f or r.func end
    if one and f and f ~= 0 then J.found[#J.found + 1] = { name = e.name, addr = f, xref = e.xref } end
    if os.clock() - t0 > BUDGET then return false end
  end
  return true
end

phases[#phases + 1] = function(J)                       -- 4. signatures (+sigs)
  if not J.sigs or J.err then return true end
  J.si = J.si or 1
  if not J.siglist then
    J.siglist = {}
    local function want(name) return not J.filter or (name and name:find(J.filter, 1, true)) end
    for _, v in ipairs(J.vtables) do
      if want(v.class) then for i, p in ipairs(v.slots) do J.siglist[#J.siglist + 1] = p end end
    end
    for _, f in ipairs(J.win and J.found or J.funcs) do if want(f.name) then J.siglist[#J.siglist + 1] = f.addr end end
    J.sigof = {}
  end
  local t0 = os.clock()
  while J.si <= #J.siglist do
    local a = J.siglist[J.si]; J.si = J.si + 1
    if not J.sigof[a] then local s = try(C.sig_make, a); J.sigof[a] = s and s.unique and s.sig or false end
    if os.clock() - t0 > BUDGET then return false end
  end
  return true
end

phases[#phases + 1] = function(J)                       -- 5. engine function table + game DLL API
  J.engt, J.dllt = {}, {}
  for _, n in ipairs(words(ENG)) do J.engt[#J.engt + 1] = { n, try(C.engfunc, n) } end
  for _, n in ipairs(words(DLL)) do J.dllt[#J.dllt + 1] = { n, try(C.dllfunc, n) } end
  return true
end

phases[#phases + 1] = function(J)                       -- 6. write the report
  local L, filt = {}, J.filter
  local sec, secall, secbuf
  local function flush() if secbuf and #secbuf > 2 then for _, x in ipairs(secbuf) do L[#L + 1] = x end end secbuf = nil end
  local function section(title)
    flush()
    if not filt then L[#L + 1] = ""; L[#L + 1] = title return end
    secall = title:find(filt, 1, true) ~= nil; secbuf = { "", title }
  end
  local function add(s)
    if not filt then L[#L + 1] = s return end
    if secbuf then if secall or s:find(filt, 1, true) then secbuf[#secbuf + 1] = s end
    elseif s:find(filt, 1, true) then L[#L + 1] = s end
  end
  local function banner(s) flush(); L[#L + 1] = ""; L[#L + 1] = ("=================================== %s "):format(s) .. ("="):rep(math.max(3, 100 - #s)) end
  local function hex(a) return a and ("%08X"):format(a) or "--------" end
  local function off(a) return a and ("+%06X"):format(a - J.mod.base) or "" end
  local function sig(a) local s = J.sigof and J.sigof[a]; return s and ("   sig \"" .. s .. "\"") or "" end
  local function slotname(p) local s = J.byaddr[p]; if s then return s.name end; local r = try(C.symbol_at, p); return r and r.offset == 0 and r.name or nil end
  local cnt = { classes = 0, virt = 0, funcs = 0, xref = 0, free = 0, ents = 0, fields = 0, named = 0 }

  local db = cx.pdata_db()
  L[#L + 1] = ("Codex gamedata - %s - %s - Codex %s on %s"):format(J.mod.name, os.date("%Y-%m-%d %H:%M:%S"), J.status.version, J.win and "windows" or "linux")
  L[#L + 1] = ("game:   %s  size %d KB  build %s  (offsets \"+XXXXXX\" are relative to the start of %s)"):format(J.mod.path, J.mod.size // 1024, J.mod.build or "?", J.mod.name)
  if filt then L[#L + 1] = "filter: " .. filt end
  if J.win then
    L[#L + 1] = J.lin and ("names:  from the Linux %s in data/ (vtable slots of classes with the same slot count; xref strings)"):format(LINUX_OUT:match("[^/]+$"))
                       or ("names:  put the Linux %s in addons/xmod/data/ and run again: every slot and function gets its name"):format(LINUX_OUT:match("[^/]+$"))
  end
  local SUMMARY = #L + 1
  L[#L + 1] = "SUMMARY"
  L[#L + 1] = ""
  L[#L + 1] = "How to use what is listed here (Codex 1.2):"
  L[#L + 1] = "  [N] virtual : codex.func{ name = \"X\", conv = \"thiscall\", this = \"entity\", vindex = N, args = {...}, ret = ... }"
  L[#L + 1] = "                cx.hook(\"X\", { class = \"player\" })        -- vtable hook, every object of that C++ class"
  L[#L + 1] = "  function    : codex.func{ name = \"X\", conv = \"thiscall\", symbol = \"Class::Method\", xref = \"<the xref below>\", args = {...} }"
  L[#L + 1] = "                cx.hook(\"X\")                                -- detour; symbol finds it on Linux, xref on Windows"
  L[#L + 1] = "  fields      : cx.field(id, \"m_iTeam\")  cx.set_field(id, \"m_iAccount\", 16000)   -- names from MEMBER VARIABLES"
  L[#L + 1] = "  engine/dll  : codex.engfunc(\"Name\") / codex.dllfunc(\"Name\") -> address (most are already xmod events)"

  banner("VIRTUAL FUNCTIONS (vtable hooks, vindex)")
  for _, v in ipairs(J.vtables) do
    cnt.classes = cnt.classes + 1
    local extra = v.lin_count and ("   (Linux has %d slots: names not mapped)"):format(v.lin_count)
               or (v.dtor_note and "   (one destructor slot less than Linux: GCC has two)") or ""
    section(("class %s  (%d virtual functions, vtable %s)%s"):format(v.class, v.count, off(v.addr), extra))
    for i, p in ipairs(v.slots) do
      local nm = (v.names and v.names[i - 1]) or (not J.win and slotname(p)) or "?"
      if v.names then cnt.named = cnt.named + 1 end
      local own = nm:match("^([%w_:]+)::") or ""
      local inh = own ~= "" and own ~= v.class and "   (inherited)" or ""
      if J.win then add(("  [%3d] %s%s   %s%s"):format(i - 1, nm, inh, off(p), sig(p)))
      else add(("  [%3d] %s%s%s"):format(i - 1, nm, inh, sig(p))) end
      cnt.virt = cnt.virt + 1
    end
  end

  if not J.win then
    local members, free, ents = {}, {}, {}
    for _, f in ipairs(J.funcs) do
      if f.name:match("^[%w_:]+::") then members[#members + 1] = f
      elseif f.name == (f.raw or f.name) and f.name:match("^[%l_][%l%d_]+$") then ents[#ents + 1] = f
      else free[#free + 1] = f end
    end
    table.sort(members, function(a, b) return a.name < b.name end)
    table.sort(free, function(a, b) return a.name < b.name end)
    table.sort(ents, function(a, b) return a.name < b.name end)
    banner("CLASS FUNCTIONS (non-virtual, detour hooks; xref = a string only this function uses: finds it on Windows)")
    local last
    for _, f in ipairs(members) do
      local cls = f.name:match("^(.-)::[^:]*%(") or f.name:match("^([%w_]+)::")
      if cls ~= last then section("class " .. cls); last = cls end
      add(("  %s  %s%s%s"):format(off(f.addr), f.name, f.xref and ("   xref " .. q(f.xref)) or "", sig(f.addr)))
      cnt.funcs = cnt.funcs + 1; if f.xref then cnt.xref = cnt.xref + 1 end
    end
    banner("FREE FUNCTIONS (detour hooks)")
    for _, f in ipairs(free) do
      add(("  %s  %s%s%s"):format(off(f.addr), f.name, f.xref and ("   xref " .. q(f.xref)) or "", sig(f.addr)))
      cnt.free = cnt.free + 1; if f.xref then cnt.xref = cnt.xref + 1 end
    end
    banner("ENTITY CLASSNAMES (LINK_ENTITY_TO_CLASS)")
    local row = {}
    for _, f in ipairs(ents) do
      row[#row + 1] = ("%-28s"):format(f.name); cnt.ents = cnt.ents + 1
      if #row == 4 then add("  " .. table.concat(row)); row = {} end
    end
    if #row > 0 then add("  " .. table.concat(row)) end
  else
    banner("FUNCTIONS FOUND ON WINDOWS (by the xref strings of the Linux catalog)")
    table.sort(J.found, function(a, b) return a.name < b.name end)
    for _, f in ipairs(J.found) do add(("  %s  %s   xref %s%s"):format(off(f.addr), f.name, q(f.xref), sig(f.addr))); cnt.funcs = cnt.funcs + 1 end
    if J.lin then L[#L + 1] = ("  (%d of %d Linux xref strings found exactly one function here)"):format(#J.found, #J.lin.xref) end
    banner("ENTITY CLASSNAMES (mp.dll exports)")
    local row = {}
    for _, s in ipairs(J.syms) do
      if s.name:match("^[%l_][%l%d_]+$") then
        row[#row + 1] = ("%-28s"):format(s.name); cnt.ents = cnt.ents + 1
        if #row == 4 then add("  " .. table.concat(row)); row = {} end
      end
    end
    if #row > 0 then add("  " .. table.concat(row)) end
  end

  if db then
    banner(("MEMBER VARIABLES (pdata: byte offsets L = Linux, W = Windows; %s)"):format(db.game))
    local names = {}
    for c in pairs(db.classes) do names[#names + 1] = c end
    table.sort(names)
    for _, c in ipairs(names) do
      local rec = db.classes[c]
      local rows = {}
      for n, f in pairs(rec.f) do rows[#rows + 1] = { n, f } end
      if #rows > 0 then
        table.sort(rows, function(a, b) return a[2][2] < b[2][2] end)
        section(("class %s%s  (size L %d, W %d)"):format(c, rec.base and (" : " .. rec.base) or "", rec.size[1], rec.size[2]))
        for _, r in ipairs(rows) do
          local f = r[2]
          add(("  L%-5d W%-5d %-10s %-30s %s%s"):format(f[2], f[3], f[1], r[1], f[5], f[4] and ("  [" .. f[4] .. "]") or ""))
          cnt.fields = cnt.fields + 1
        end
      end
    end
  end

  banner("ENGINE FUNCTIONS (enginefuncs_t, codex.engfunc)")
  for _, e in ipairs(J.engt) do add(("  %-34s %s"):format(e[1], e[2] and hex(e[2]) or "NULL (not in this engine)")) end
  banner("GAME DLL API (DLL_FUNCTIONS / NEW_DLL_FUNCTIONS, codex.dllfunc)")
  for _, e in ipairs(J.dllt) do add(("  %-34s %s %s"):format(e[1], e[2] and hex(e[2]) or "NULL", e[2] and off(e[2]) or "")) end
  flush()

  local engn = 0 for _, e in ipairs(J.engt) do if e[2] then engn = engn + 1 end end
  local dlln = 0 for _, e in ipairs(J.dllt) do if e[2] then dlln = dlln + 1 end end
  if J.win then
    J.summary = ("SUMMARY: %d classes with vtables (RTTI), %d virtual slots (%d named from Linux), %d functions found by xref, %d entity classnames, %d member variables, %d engine functions, %d game DLL API functions")
      :format(cnt.classes, cnt.virt, cnt.named, cnt.funcs, cnt.ents, cnt.fields, engn, dlln)
  else
    J.summary = ("SUMMARY: %d classes with vtables, %d virtual slots, %d class functions + %d free functions (%d with an xref for Windows), %d entity classnames, %d member variables, %d engine functions, %d game DLL API functions")
      :format(cnt.classes, cnt.virt, cnt.funcs, cnt.free, cnt.xref, cnt.ents, cnt.fields, engn, dlln)
  end
  L[SUMMARY] = J.summary
  J.out = J.win and WIN_OUT or LINUX_OUT
  xmod.fs.write(J.out, table.concat(L, "\n") .. "\n")
  J.lines = #L
  return true
end

-- ---------------------------------------------------------------------------------------------------------------
local function step()
  local J = job
  while J.phase <= #phases do
    local ok, done = pcall(phases[J.phase], J)
    if not ok then J.err = tostring(done) break end
    if not done then return true end
    J.phase = J.phase + 1
  end
  if J.err then out("[codex_research] failed: %s", J.err)
  else
    out("[codex_research] done in %.1f s -> addons/xmod/%s (%d lines)", os.time() - J.t0, J.out, J.lines)
    out("[codex_research] %s", J.summary)
    if J.win and not J.lin then out("[codex_research] tip: copy the Linux %s to addons/xmod/data/ and run again to name every slot", LINUX_OUT:match("[^/]+$")) end
  end
  job = nil
  return false
end

xmod.cmd.server("codex_research", function(args)
  if job then return out("[codex_research] already running (phase %d/%d)", job.phase, #phases) end
  if not cx.available() then return out("[codex_research] Codex is not loaded") end
  local J = { phase = 1, t0 = os.time() }
  for _, w in ipairs(words(args and args.text or "")) do
    if w == "+sigs" then J.sigs = true
    elseif w == "+windows-test" then J.force_windows = true             -- the Windows code path on Linux (tests)
    else J.filter = w end
  end
  job = J
  out("[codex_research] scanning the game DLL%s%s ...", J.filter and (" (filter: " .. J.filter .. ")") or "", J.sigs and " with signatures" or "")
  xmod.timer.every(0.01, step)
end, "codex_research [+sigs] [filter] - catalog of every function / vtable / field Codex can use (data/codex_gamedata*.txt)")
