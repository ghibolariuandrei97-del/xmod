-- ============================================================================================================
--  codex_research.lua  -  catalog every function of the game DLL that Codex can call or hook
--
--  Server console / rcon:
--      codex_research              -> scan the game DLL, write addons/xmod/data/codex_gamedata.txt
--      codex_research CBasePlayer  -> same, but the file only lists lines that contain "CBasePlayer"
--
--  Linux:   reads the game DLL's symbol tables (.symtab + .dynsym) from disk, names every function with Codex
--           (codex.symbol_at, full C++ names with parameters), walks every vtable in memory (slot = vindex),
--           and lists the entity classnames, the engine function table and the game DLL API.
--  Windows: mp.dll has no symbols, so only the engine function table and the game DLL API are listed.
--
--  The work is split over several server frames (xmod_script_timeout is 100 ms per call), so the server keeps
--  running while it scans. It only READS: nothing is hooked or patched.
-- ============================================================================================================
xmod.register("Codex Research", "1.0", "xmod")
local C = xmod.codex
if not C then error("codex_research needs the Codex extension (xmod_codex)") end

local OUT = "data/codex_gamedata.txt"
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

local job                                -- the running scan (one at a time)

-- "_ZTV11CBasePlayer" -> "CBasePlayer", "_ZTVN3foo3BarE" -> "foo::Bar" (anything else stays as it is)
local function vt_class(raw)
  local s = raw:sub(5)
  local nested = s:sub(1, 1) == "N"
  if nested then s = s:sub(2) end
  local parts, i = {}, 1
  while true do
    local len = s:match("^%d+", i)
    if not len then break end
    i = i + #len
    parts[#parts + 1] = s:sub(i, i + tonumber(len) - 1)
    i = i + tonumber(len)
    if not nested then break end
  end
  if #parts == 0 or (nested and s:sub(i, i) ~= "E") or (not nested and i <= #s) then return raw end
  return table.concat(parts, "::")
end

-- ---------------------------------------------------------------------------------------------------------------
-- phases: each one returns true when finished; it may stop early (time budget) and continue on the next frame
local phases = {}

phases[#phases + 1] = function(J)                       -- 1. find the game DLL and read its file
  J.mod = C.module("game")
  if not J.mod then J.err = "game module not found" return true end
  J.eng = C.module("engine")
  J.status = C.status()
  if J.status.platform ~= "linux" then J.nosyms = "Windows: mp.dll has no symbol table (only engine/DLL tables listed)" return true end
  local rel = J.mod.path:match("[/\\](dlls[/\\].+)$")
  J.file = rel and xmod.fs.read_game((rel:gsub("\\", "/")))
  if not J.file or J.file:sub(1, 4) ~= "\127ELF" then J.nosyms = "could not read " .. J.mod.path .. " from the mod folder" return true end
  local f = J.file
  local etype = string.unpack("<I2", f, 17)
  local shoff, shentsize, shnum = string.unpack("<I4", f, 33), string.unpack("<I2", f, 47), string.unpack("<I2", f, 49)
  J.load = (etype == 3) and J.mod.base or 0
  J.tabs = {}
  for i = 0, shnum - 1 do
    local p = shoff + i * shentsize + 1
    local _, typ, _, _, off, size, link = string.unpack("<I4I4I4I4I4I4I4", f, p)
    if typ == 2 or typ == 11 then                       -- SHT_SYMTAB / SHT_DYNSYM
      local sp = shoff + link * shentsize + 1
      local _, _, _, _, soff = string.unpack("<I4I4I4I4I4", f, sp)
      J.tabs[#J.tabs + 1] = { off = off, count = size // 16, str = soff, k = 0 }
    end
  end
  J.syms, J.seen, J.ti = {}, {}, 1
  return true
end

phases[#phases + 1] = function(J)                       -- 2. raw symbols (functions + vtables)
  if J.nosyms or J.err then return true end
  local f, t0 = J.file, os.clock()
  while J.ti <= #J.tabs do
    local T = J.tabs[J.ti]
    while T.k < T.count do
      local p = T.off + T.k * 16 + 1
      local name, value, size, info, _, shndx = string.unpack("<I4I4I4BBI2", f, p)
      T.k = T.k + 1
      local typ = info & 15
      if shndx ~= 0 and value ~= 0 and (typ == 2 or typ == 1) then
        local nm = string.unpack("z", f, T.str + name + 1)
        local addr = J.load + value
        local key = nm .. "@" .. addr
        if not J.seen[key] and (typ == 2 or nm:sub(1, 4) == "_ZTV") then
          J.seen[key] = true
          J.syms[#J.syms + 1] = { raw = nm, addr = addr, size = size, func = typ == 2 }
        end
      end
      if T.k % 512 == 0 and os.clock() - t0 > BUDGET then return false end
    end
    J.ti = J.ti + 1
  end
  J.file, J.seen = nil, nil                               -- free the file (several MB)
  J.funcs, J.vtables, J.byaddr, J.si = {}, {}, {}, 1
  return true
end

phases[#phases + 1] = function(J)                       -- 3. full C++ names (Codex demangles)
  if J.nosyms or J.err then return true end
  local t0 = os.clock()
  while J.si <= #J.syms do
    local s = J.syms[J.si]; J.si = J.si + 1
    if s.func then
      if not J.byaddr[s.addr] then                      -- aliases (C1/C2 constructors...) share one address
        local r = try(C.symbol_at, s.addr)
        s.name = (r and r.offset == 0 and r.name) or s.raw
        J.byaddr[s.addr] = s
        J.funcs[#J.funcs + 1] = s
      end
    elseif s.size >= 12 then
      s.class = vt_class(s.raw)
      J.vtables[#J.vtables + 1] = s
    end
    if J.si % 256 == 0 and os.clock() - t0 > BUDGET then return false end
  end
  table.sort(J.vtables, function(a, b)                  -- templates (ReGameDLL hook chains) that stay mangled go last
    local ma, mb = a.class:sub(1, 4) == "_ZTV", b.class:sub(1, 4) == "_ZTV"
    if ma ~= mb then return mb end
    return a.class < b.class
  end)
  J.virt, J.vi = {}, 1
  return true
end

phases[#phases + 1] = function(J)                       -- 4. vtables -> slot index (vindex) of every virtual
  if J.nosyms or J.err then return true end
  local t0 = os.clock()
  while J.vi <= #J.vtables do
    local v = J.vtables[J.vi]; J.vi = J.vi + 1
    local n = math.min(v.size // 4 - 2, 1024)             -- [offset-to-top][typeinfo] then the slots
    local ptrs = n > 0 and try(C.read, v.addr + 8, "ptr", n) or {}
    v.slots = {}
    for i, p in ipairs(ptrs) do
      local f = J.byaddr[p]
      local nm = f and f.name
      if not nm then                                    -- a function without its own symbol (or the next sub-vtable)
        local r = p ~= 0 and try(C.symbol_at, p)
        if not r or r.offset ~= 0 or r.name:find("^typeinfo") then break end
        nm = r.name
      end
      v.slots[i - 1] = nm
      J.virt[p] = true
    end
    if os.clock() - t0 > BUDGET then return false end
  end
  return true
end

phases[#phases + 1] = function(J)                       -- 5. engine function table + game DLL API
  J.engt, J.dllt = {}, {}
  for _, n in ipairs(words(ENG)) do J.engt[#J.engt + 1] = { n, try(C.engfunc, "pfn" .. n) } end
  for _, n in ipairs(words(DLL)) do J.dllt[#J.dllt + 1] = { n, try(C.dllfunc, "pfn" .. n) } end
  return true
end

phases[#phases + 1] = function(J)                       -- 6. write the report
  local L, filt = {}, J.filter
  -- filter: a section ("class X") is kept whole when its title matches, otherwise only its matching lines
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
  local function banner(s) flush(); L[#L + 1] = ""; L[#L + 1] = s end
  local function hex(a) return a and ("%08X"):format(a) or "--------" end
  local function off(a) return a and J.mod and ("+%06X"):format(a - J.mod.base) or "" end
  local cnt = { virt = 0, classes = 0, detour = 0, free = 0, ents = 0 }

  L[#L + 1] = ("Codex gamedata - %s - Codex %s on %s"):format(os.date("%Y-%m-%d %H:%M:%S"), J.status.version, J.status.platform)
  L[#L + 1] = ("game:   %s  base %s  size %d KB  build %s"):format(J.mod.path, hex(J.mod.base), J.mod.size // 1024, J.mod.build or "?")
  if J.eng then L[#L + 1] = ("engine: %s  base %s"):format(J.eng.path, hex(J.eng.base)) end
  if filt then L[#L + 1] = "filter: " .. filt end
  if J.nosyms then L[#L + 1] = "NOTE: " .. J.nosyms end
  L[#L + 1] = ""
  L[#L + 1] = "How to use what is listed here:"
  L[#L + 1] = "  virtual   : codex.func{ name = \"X\", conv = \"thiscall\", this = \"entity\", vindex = N, args = {...}, ret = ... }"
  L[#L + 1] = "              codex.hook(\"X\", { class = \"player\" })      -- vtable hook, every object of that class"
  L[#L + 1] = "  function  : codex.func{ name = \"X\", module = \"game\", symbol = \"Class::Method\", conv = ..., args = {...} }"
  L[#L + 1] = "              codex.hook(\"X\")                              -- detour (Linux: symbol; Windows: add sig/xref)"
  L[#L + 1] = "  engine/dll: codex.engfunc(\"Name\") / codex.dllfunc(\"Name\") -> address (most are already xmod events)"
  L[#L + 1] = "  Argument types: see the ReGameDLL / HLSDK headers (the binary has names, not types for C functions)."
  L[#L + 1] = ""

  if J.vtables and #J.vtables > 0 then
    banner("==================================== VIRTUAL FUNCTIONS (vtable hooks, vindex) ====================================")
    for _, v in ipairs(J.vtables) do
      local n = v.slots and #v.slots + (v.slots[0] and 1 or 0) or 0
      if n > 0 then
        cnt.classes = cnt.classes + 1
        section(("class %s  (%d virtual functions, vtable %s)"):format(v.class, n, off(v.addr)))
        for i = 0, n - 1 do
          local nm = v.slots[i]
          local own = nm:match("^([%w_:]+)::") or ""
          add(("  [%3d] %s%s"):format(i, nm, own ~= v.class and own ~= "" and "   (inherited)" or ""))
          cnt.virt = cnt.virt + 1
        end
      end
    end
    flush()
  end

  if J.funcs and #J.funcs > 0 then
    local members, free, ents = {}, {}, {}
    for _, f in ipairs(J.funcs) do
      if not J.virt[f.addr] then
        local cls = f.name:match("^([%w_]+)::[^:]+%(") or f.name:match("^([%w_]+)::")
        if cls then members[#members + 1] = f
        elseif f.raw == f.name and f.raw:match("^[%l_][%l%d_]+$") then ents[#ents + 1] = f
        else free[#free + 1] = f end
      end
    end
    table.sort(members, function(a, b) return a.name < b.name end)
    table.sort(free, function(a, b) return a.name < b.name end)
    table.sort(ents, function(a, b) return a.name < b.name end)

    banner("==================================== CLASS FUNCTIONS (non-virtual, detour hooks) =================================")
    local last
    for _, f in ipairs(members) do
      local cls = f.name:match("^(.-)::[^:]*%(") or f.name:match("^([%w_]+)::")
      if cls ~= last then section("class " .. cls); last = cls end
      add(("  %s  %s"):format(off(f.addr), f.name)); cnt.detour = cnt.detour + 1
    end
    banner("==================================== FREE FUNCTIONS (detour hooks) ===============================================")
    for _, f in ipairs(free) do add(("  %s  %s"):format(off(f.addr), f.name)); cnt.free = cnt.free + 1 end
    banner("==================================== ENTITY CLASSNAMES (LINK_ENTITY_TO_CLASS, create_entity / ham class) ========")
    local row = {}
    for _, f in ipairs(ents) do
      row[#row + 1] = ("%-28s"):format(f.name); cnt.ents = cnt.ents + 1
      if #row == 4 then add("  " .. table.concat(row)); row = {} end
    end
    if #row > 0 then add("  " .. table.concat(row)) end
    flush()
  end

  banner("==================================== ENGINE FUNCTIONS (enginefuncs_t, codex.engfunc) ==============================")
  for _, e in ipairs(J.engt) do add(("  %-34s %s"):format(e[1], e[2] and hex(e[2]) or "NULL (not in this engine)")) end
  banner("==================================== GAME DLL API (DLL_FUNCTIONS / NEW_DLL_FUNCTIONS, codex.dllfunc) ==============")
  for _, e in ipairs(J.dllt) do add(("  %-34s %s %s"):format(e[1], e[2] and hex(e[2]) or "NULL", e[2] and off(e[2]) or "")) end
  flush()

  flush()
  local engn = 0 for _, e in ipairs(J.engt) do if e[2] then engn = engn + 1 end end
  local dlln = 0 for _, e in ipairs(J.dllt) do if e[2] then dlln = dlln + 1 end end
  local sum = ("SUMMARY: %d classes with vtables, %d virtual slots, %d class functions, %d free functions, %d entity classnames, %d engine functions, %d game DLL API functions")
    :format(cnt.classes, cnt.virt, cnt.detour, cnt.free, cnt.ents, engn, dlln)
  table.insert(L, 5, sum)
  xmod.fs.write(OUT, table.concat(L, "\n") .. "\n")
  J.summary, J.lines = sum, #L
  return true
end

-- ---------------------------------------------------------------------------------------------------------------
local function step()
  local J = job
  while J.phase <= #phases do
    local ok, done = pcall(phases[J.phase], J)
    if not ok then J.err = tostring(done) break end
    if not done then return true end                    -- continue on the next frame
    J.phase = J.phase + 1
  end
  if J.err then out("[codex_research] failed: %s", J.err)
  else
    out("[codex_research] done in %.1f s -> addons/xmod/%s (%d lines)", os.clock() - J.t0 + 0.0, OUT, J.lines)
    out("[codex_research] %s", J.summary)
    if J.nosyms then out("[codex_research] note: %s", J.nosyms) end
  end
  job = nil
  return false
end

xmod.cmd.server("codex_research", function(args)
  if job then return out("[codex_research] already running (phase %d/%d)", job.phase, #phases) end
  local filter = args and (args.text or args[1])
  if filter == "" then filter = nil end
  job = { phase = 1, t0 = os.clock(), filter = filter }
  out("[codex_research] scanning the game DLL%s ...", filter and (" (filter: " .. filter .. ")") or "")
  xmod.timer.every(0.01, step)
end, "codex_research [filter] - list every function Codex can call/hook into data/codex_gamedata.txt")
