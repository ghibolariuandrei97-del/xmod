-- xmod Studio test server: a simulated xmod 0.4.5 that runs a plugin through a whole map and reports what happened.
-- Inputs (globals set by the worker): KNOWN (name -> return kind), FILE_PATHS/FILE_SRCS (arrays), MAIN (path), LANG ("en"/"ro")
FILES = {}
for i = 1, #FILE_PATHS do FILES[FILE_PATHS[i]] = FILE_SRCS[i] end
local KN = {}
for i = 1, #KNOWN_NAMES do KN[KNOWN_NAMES[i]] = KNOWN_KINDS[i] end
KNOWN = KN
local KE = {}
for i = 1, #EVENT_NAMES do KE[EVENT_NAMES[i]] = true end
KNOWN_EVENTS = KE
local R = { log = {}, errors = {}, warnings = {}, infos = {}, stats = {}, unknown = {}, steps = {} }
local T_NOW, STEP = 0, "load"
local MAX_STEPS = 2000000                -- instructions per call (xmod's real limit is time: 100 ms)
local function ro(en, rov) return LANG == "ro" and rov or en end

local function caller_line(level)
  for l = level or 3, 12 do
    local info = debug.getinfo(l, "Sl")
    if not info then break end
    if info.source and info.source:sub(1, 1) == "@" and info.source ~= "@mock" and info.currentline and info.currentline > 0 then
      return info.currentline, info.source:sub(2)
    end
  end
  return 0, MAIN
end
local SEEN = {}
local function push(list, msg, line, file)
  local key = tostring(list) .. (file or MAIN) .. ":" .. tostring(line or 0) .. (list == R.errors and "" or msg)
  if SEEN[key] then SEEN[key].count = SEEN[key].count + 1; return end
  local e = { msg = msg, line = line or 0, file = file or MAIN, step = STEP, t = T_NOW, count = 1 }
  SEEN[key] = e
  list[#list + 1] = e
end
local function warn(msg, lvl) local l, f = caller_line(2); push(R.warnings, msg, l, f) end
local function info(msg, lvl) local l, f = caller_line(2); push(R.infos, msg, l, f) end
local function out(kind, to, text) if #R.log >= 600 then return end; R.log[#R.log + 1] = { kind = kind, to = to, text = tostring(text), step = STEP, t = T_NOW } end
local function count(k) R.stats[k] = (R.stats[k] or 0) + 1 end

-- ---------------------------------------------------------------- the simulated world
local players = {
  [1] = { name = "Andrew", steamid = "STEAM_0:1:1111", ip = "192.168.0.10:27005", userid = 1, bot = false, team = 2, alive = true, hp = 100, armor = 0, money = 800, frags = 0, deaths = 0, access = "abcdefghijklmnopqrstu", data = {} },
  [2] = { name = "Player2", steamid = "STEAM_0:0:2222", ip = "192.168.0.11:27005", userid = 2, bot = false, team = 1, alive = true, hp = 100, armor = 0, money = 800, frags = 0, deaths = 0, access = "z", data = {} },
  [3] = { name = "BOT Rusty", steamid = "BOT", ip = "loopback", userid = 3, bot = true, team = 1, alive = true, hp = 100, armor = 0, money = 800, frags = 0, deaths = 0, access = "z", data = {} },
}
local connected = {}
local MAXP = 32
local function P(id, fn)
  if type(id) ~= "number" then error(ro(("xmod.player.%s: the player id must be a number, got %s"):format(fn, type(id)), ("xmod.player.%s: id-ul jucătorului trebuie să fie un număr, nu %s"):format(fn, type(id))), 3) end
  local p = connected[id] and players[id]
  if not p then error(ro(("xmod.player.%s(%s): no player on this slot (check xmod.player.connected(id) first)"):format(fn, tostring(id)), ("xmod.player.%s(%s): niciun jucător pe acest slot (verifică întâi xmod.player.connected(id))"):format(fn, tostring(id))), 3) end
  return p
end
local ents = {}
local function E(e) ents[e] = ents[e] or { classname = e <= MAXP and "player" or "info_target", health = 100, origin = { 100 * e, 50, 36 }, model = "" }; return ents[e] end

-- ---------------------------------------------------------------- events, commands, timers, cvars
local handlers, say_cmds, client_cmds, server_cmds, timers, cvars = {}, {}, {}, {}, {}, {}
local registered, menus_shown, precache_phase = nil, {}, false
local timer_id = 0

local function safe_call(what, fn, ...)
  local steps = 0
  local oh, om, oc = debug.gethook()
  debug.sethook(function() steps = steps + 1; if steps > 1 then error("__XS_TIMEOUT__", 2) end end, "", MAX_STEPS)
  local res = table.pack(xpcall(fn, function(e)
    local msg = tostring(e)
    local tb = debug.traceback("", 2)
    return { msg = msg, tb = tb }
  end, ...))
  if oh then debug.sethook(oh, om, oc) else debug.sethook() end
  if not res[1] then
    local err = res[2]
    local msg = err.msg
    local line, file = 0, MAIN
    local f, l, rest = msg:match("^([^:]+%.lua):(%d+):%s*(.*)$")
    if f then line, file, msg = tonumber(l), f, rest end
    if line == 0 then   -- error raised by the mock (level 3): find the plugin line in the traceback
      for fl, ll in err.tb:gmatch("([^\n\t]+%.lua):(%d+):") do if fl ~= "mock" then line, file = tonumber(ll), fl; break end end
    end
    if msg:find("__XS_TIMEOUT__", 1, true) then
      msg = ro("script call took longer than the limit (endless loop?) in " .. what, "apelul a durat prea mult (buclă infinită?) în " .. what)
    end
    push(R.errors, msg, line, file)
    return false
  end
  return true, table.unpack(res, 2, res.n)
end

local function fire(ev, ...)
  local list = handlers[ev]
  if not list or #list == 0 then return nil end
  count("ev:" .. ev)
  R.steps[#R.steps + 1] = { step = STEP, ev = ev, t = T_NOW }
  local ret
  for _, h in ipairs(list) do
    local ok, r1, r2 = safe_call('xmod.on("' .. ev .. '")', h.fn, ...)
    if ok and r1 ~= nil and ret == nil then ret = { r1, r2 } end
  end
  return ret
end

local function run_timers(seconds)
  local stop = T_NOW + seconds
  local guard = 0
  while true do
    local next_t, next_k = nil, nil
    for k, tm in pairs(timers) do if not next_t or tm.at < next_t then next_t, next_k = tm.at, k end end
    if not next_t or next_t > stop then break end
    guard = guard + 1
    if guard > 400 then info(ro("Stopped running timers after 400 runs in the test (that is fine).", "Am oprit timerele după 400 de rulări în test (e în regulă).")); break end
    T_NOW = next_t
    local tm = timers[next_k]
    local ok, r = safe_call("timer", tm.fn, table.unpack(tm.args, 1, tm.args.n))
    count("timer_runs")
    if tm.every and ok and r ~= false then tm.at = T_NOW + tm.every
    elseif tm.times and ok and r ~= false and tm.times > 1 then tm.times = tm.times - 1; tm.at = T_NOW + tm.secs
    else timers[next_k] = nil end
  end
  T_NOW = stop
end

-- ---------------------------------------------------------------- the generic stub for every documented function
local IMPL = {}
local function default_ret(kind)
  if kind == "b" then return false elseif kind == "n" then return 0 elseif kind == "s" then return "" elseif kind == "t" then return {} end
  return nil
end
local NS_CACHE = {}
local function make_ns(prefix)
  if NS_CACHE[prefix] then return NS_CACHE[prefix] end
  local t = {}
  setmetatable(t, {
    __index = function(_, k)
      if type(k) ~= "string" then return nil end
      local full = prefix .. "." .. k
      local impl = IMPL[full]
      if impl ~= nil then return impl end
      local kind = KNOWN[full]
      if kind == "ns" then return make_ns(full) end
      if kind == "c" then return 0 end
      if kind then
        return function(...)
          count("api:" .. full)
          if select("#", ...) > 0 then for i = 1, select("#", ...) do local a = select(i, ...) end end
          return default_ret(kind)
        end
      end
      local line, file = caller_line(3)
      local key = full .. "@" .. line
      if not R.unknown[key] then R.unknown[key] = true; push(R.errors, ro(full .. " does not exist in xmod", full .. " nu există în xmod"), line, file) end
      return nil
    end,
    __newindex = function(_, k, v) rawset(t, k, v) end,
  })
  NS_CACHE[prefix] = t
  return t
end

-- ---------------------------------------------------------------- core implementation
local function reg(name, fn) IMPL[name] = fn end
reg("xmod.register", function(name, version, author)
  if type(name) ~= "string" or name == "" then warn(ro("xmod.register: the first argument should be the plugin name (text)", "xmod.register: primul argument trebuie să fie numele pluginului (text)")) end
  registered = { name = name, version = version, author = author }
end)
reg("xmod.on", function(ev, fn, prio)
  if type(ev) ~= "string" then error(ro("xmod.on: the event name must be a text", "xmod.on: numele evenimentului trebuie să fie text"), 2) end
  if type(fn) ~= "function" then error(ro('xmod.on("' .. ev .. '"): the second argument must be a function', 'xmod.on("' .. ev .. '"): al doilea argument trebuie să fie o funcție'), 2) end
  handlers[ev] = handlers[ev] or {}
  local l = caller_line(3)
  table.insert(handlers[ev], { fn = fn, prio = prio or 0, line = l })
  table.sort(handlers[ev], function(a, b) return a.prio > b.prio end)
  count("handlers")
end)
reg("xmod.off", function(ev, fn) local l = handlers[ev] or {}; for i = #l, 1, -1 do if l[i].fn == fn then table.remove(l, i) end end end)
reg("xmod.emit", function(ev, ...) local r = fire(ev, ...); return r and r[1] end)
local exports = {}
reg("xmod.export", function(name, fn) exports[name] = fn end)
reg("xmod.call", function(name, ...) if exports[name] then return exports[name](...) end; info(ro('xmod.call("' .. tostring(name) .. '"): no plugin exports it in the test', 'xmod.call("' .. tostring(name) .. '"): niciun plugin nu îl exportă în test')) end)
reg("xmod.has_export", function(name) return exports[name] ~= nil end)
reg("xmod.log", function(s) out("log", 0, s) end)
reg("xmod.error", function(s) out("error", 0, s) end)
reg("xmod.server_print", function(s) out("console", 0, s) end)
reg("xmod.exec", function(s) out("exec", 0, s) end)
reg("xmod.map", function() return "de_dust2" end)
reg("xmod.map_valid", function() return true end)
reg("xmod.maxplayers", function() return MAXP end)
reg("xmod.maxentities", function() return 1380 end)
reg("xmod.time", function() return T_NOW end)
reg("xmod.gametime", function() return T_NOW end)
reg("xmod.is_dedicated", function() return true end)
reg("xmod.flags", function(s) local m = 0; for c in tostring(s):gmatch("%a") do m = m | (1 << (c:lower():byte() - 97)) end; return m end)
reg("xmod.plugins", function() return { { name = registered and registered.name or MAIN, version = "1.0", author = "", file = MAIN, enabled = true } } end)
IMPL["xmod.version"] = "0.4.5"
IMPL["xmod.gamedir"] = "cstrike"
for k, v in pairs({ HC_CONTINUE = 0, HC_SUPERCEDE = 4, HC_BREAK = 5, TEAM_UNASSIGNED = 0, TEAM_T = 1, TEAM_CT = 2, TEAM_SPEC = 3, RENDER_NORMAL = 0, RENDER_TRANSCOLOR = 1,
  RENDER_TRANSTEXTURE = 2, RENDER_GLOW = 3, RENDER_TRANSALPHA = 4, RENDER_TRANSADD = 5, FX_NONE = 0, FX_GLOWSHELL = 19, FL_ONGROUND = 512, FL_DUCKING = 16384,
  FL_FROZEN = 4096, FL_GODMODE = 64, FL_FAKECLIENT = 8192, IN_ATTACK = 1, IN_JUMP = 2, IN_DUCK = 4, IN_USE = 32, IN_ATTACK2 = 2048, IN_RELOAD = 8192,
  MOVETYPE_NONE = 0, MOVETYPE_WALK = 3, MOVETYPE_NOCLIP = 8, MOVETYPE_FLY = 5, MOVETYPE_TOSS = 6, SOLID_NOT = 0, SOLID_TRIGGER = 1, SOLID_BBOX = 2, EF_NODRAW = 128 }) do IMPL["xmod." .. k] = v end

-- players
local function team_name(n) return ({ [0] = "UNASSIGNED", "TERRORIST", "CT", "SPECTATOR" })[n] or "" end
reg("xmod.player.connected", function(id) return type(id) == "number" and connected[id] ~= nil end)
reg("xmod.player.ingame", function(id) return type(id) == "number" and connected[id] ~= nil end)
reg("xmod.player.all", function() local t = {}; for id = 1, MAXP do if connected[id] then t[#t + 1] = id end end; return t end)
reg("xmod.player.count", function() local n = 0; for _ in pairs(connected) do n = n + 1 end; return n end)
for _, f in ipairs({ "name", "ip", "steamid", "userid" }) do reg("xmod.player." .. f, function(id) return P(id, f)[f] end) end
reg("xmod.player.is_bot", function(id) return P(id, "is_bot").bot end)
reg("xmod.player.alive", function(id) return P(id, "alive").alive end)
reg("xmod.player.team", function(id) return P(id, "team").team end)
reg("xmod.player.team_name", function(n) return team_name(n) end)
reg("xmod.player.set_team", function(id, t) P(id, "set_team").team = t end)
local function num_field(get, set, field, lo, hi)
  reg("xmod.player." .. get, function(id) return P(id, get)[field] end)
  reg("xmod.player." .. set, function(id, v)
    if type(v) ~= "number" then error(ro("xmod.player." .. set .. ": the value must be a number, got " .. type(v), "xmod.player." .. set .. ": valoarea trebuie să fie un număr, nu " .. type(v)), 2) end
    local p = P(id, set)
    if hi and v > hi then warn(ro("xmod.player." .. set .. ": " .. v .. " is above the maximum " .. hi .. " (clamped)", "xmod.player." .. set .. ": " .. v .. " e peste maximul " .. hi .. " (limitat)")); v = hi end
    if lo and v < lo then v = lo end
    p[field] = v
    if field == "hp" and v <= 0 then p.alive = false end
  end)
end
num_field("health", "set_health", "hp", nil, 2147483647)
num_field("armor", "set_armor", "armor", 0, 999)
num_field("money", "set_money", "money", 0, 16000)
num_field("frags", "set_frags", "frags")
reg("xmod.player.deaths", function(id) return P(id, "deaths").deaths end)
reg("xmod.player.origin", function(id) P(id, "origin"); local o = E(id).origin; return o[1], o[2], o[3] end)
reg("xmod.player.set_origin", function(id, x, y, z) P(id, "set_origin"); E(id).origin = { x, y, z } end)
reg("xmod.player.velocity", function(id) P(id, "velocity"); return 0, 0, 0 end)
reg("xmod.player.view_angles", function(id) P(id, "view_angles"); return 0, 90, 0 end)
reg("xmod.player.ping", function(id) P(id, "ping"); return 25, 0 end)
reg("xmod.player.kill", function(id) local p = P(id, "kill"); p.alive = false; p.hp = 0; out("game", id, p.name .. " was killed") end)
reg("xmod.player.kick", function(id, reason) local p = P(id, "kick"); out("game", 0, p.name .. " was kicked" .. (reason and (": " .. reason) or "")); connected[id] = nil end)
reg("xmod.player.give_item", function(id, item)
  local p = P(id, "give_item")
  if type(item) ~= "string" or not (item:match("^weapon_") or item:match("^item_") or item:match("^ammo_")) then
    warn(ro('give_item: "' .. tostring(item) .. '" is not a weapon_*, item_* or ammo_* name', 'give_item: "' .. tostring(item) .. '" nu e un nume weapon_*, item_* sau ammo_*'))
    return false
  end
  out("game", id, p.name .. " got " .. item); return true
end)
reg("xmod.player.strip_weapons", function(id) local p = P(id, "strip_weapons"); out("game", id, p.name .. " lost all weapons") end)
reg("xmod.player.access", function(id) return IMPL["xmod.flags"](P(id, "access").access) end)
reg("xmod.player.set_access", function(id, m) P(id, "set_access") end)
reg("xmod.player.has_access", function(id, flags)
  if id == 0 then return true end
  local p = P(id, "has_access")
  if type(flags) == "number" then return (IMPL["xmod.flags"](p.access) & flags) == flags end
  for c in tostring(flags):gmatch("%a") do if not p.access:find(c, 1, true) then return false end end
  return true
end)
reg("xmod.player.infokey", function(id, k) P(id, "infokey"); return k == "name" and players[id].name or "" end)
reg("xmod.player.set_infokey", function(id) P(id, "set_infokey") end)
reg("xmod.player.find", function(key)
  local hit, hits = 0, 0
  for id in pairs(connected) do
    local p = players[id]
    if p.name:lower():find(tostring(key):lower(), 1, true) or ("#" .. p.userid) == key or p.steamid == key then hit = id; hits = hits + 1 end
  end
  return hit, hits
end)
reg("xmod.player.data", function(id)
  if type(id) ~= "number" or not players[id] then error(ro("xmod.player.data: invalid player id", "xmod.player.data: id de jucător invalid"), 2) end
  return players[id].data
end)

-- entities
local next_ent = 100
reg("xmod.ent.valid", function(e) return type(e) == "number" and (e >= 1 and e <= MAXP and connected[e] ~= nil or ents[e] ~= nil and e > MAXP) end)
reg("xmod.ent.create", function(cls) next_ent = next_ent + 1; ents[next_ent] = { classname = cls, health = 0, origin = { 0, 0, 0 } }; count("ents_created"); return next_ent end)
reg("xmod.ent.spawn", function(e) end)
reg("xmod.ent.remove", function(e) if e <= MAXP then error(ro("xmod.ent.remove: you cannot remove a player", "xmod.ent.remove: nu poți șterge un jucător"), 2) end; ents[e] = nil end)
reg("xmod.ent.classname", function(e) return E(e).classname end)
reg("xmod.ent.find", function() return 0 end)
reg("xmod.ent.find_sphere", function() return {} end)
reg("xmod.ent.set_origin", function(e, x, y, z) E(e).origin = { x, y, z } end)
reg("xmod.ent.set_model", function(e, m)
  if type(m) == "string" and m:match("%.mdl$") and not PRECACHED[m] then
    warn(ro('set_model("' .. m .. '"): this model was not precached - on a real server this crashes the map. Precache it in xmod.on("precache").', 'set_model("' .. m .. '"): modelul nu e precache-uit - pe un server real asta dă crash. Fă precache în xmod.on("precache").'))
  end
  E(e).model = m
end)
reg("xmod.ent.set_size", function() end)
local VEC = { origin = 1, velocity = 1, angles = 1, v_angle = 1, mins = 1, maxs = 1, rendercolor = 1, avelocity = 1, view_ofs = 1, punchangle = 1, basevelocity = 1, oldorigin = 1, absmin = 1, absmax = 1, size = 1, movedir = 1 }
local STR = { classname = 1, targetname = 1, target = 1, model = 1, netname = 1, message = 1, viewmodel = 1, weaponmodel = 1, globalname = 1, noise = 1 }
reg("xmod.ent.get", function(e, field)
  if type(field) ~= "string" then error(ro("xmod.ent.get: the field name must be a text", "xmod.ent.get: numele câmpului trebuie să fie text"), 2) end
  local d = E(e)
  if e >= 1 and e <= MAXP and players[e] then
    if field == "health" then return players[e].hp end
    if field == "armorvalue" then return players[e].armor end
    if field == "netname" then return players[e].name end
    if field == "weaponmodel" then return "models/p_knife.mdl" end
    if field == "viewmodel" then return "models/v_knife.mdl" end
  end
  local v = d[field]
  if VEC[field] then v = v or { 0, 0, 0 }; return v[1], v[2], v[3] end
  if v == nil then return STR[field] and "" or 0 end
  return v
end)
reg("xmod.ent.set", function(e, field, v, y, z)
  local d = E(e)
  if VEC[field] then d[field] = { v, y, z } else d[field] = v end
  if e >= 1 and e <= MAXP and players[e] and field == "health" then players[e].hp = v end
end)

-- messages
local function to_name(id) if id == 0 then return "ALL" end; return players[id] and players[id].name or ("#" .. tostring(id)) end
local function check_to(fn, id)
  if type(id) ~= "number" then error(ro(fn .. ": the first argument must be a player id (or 0 for everybody)", fn .. ": primul argument trebuie să fie id-ul jucătorului (sau 0 pentru toți)"), 3) end
  if id ~= 0 and not connected[id] then warn(ro(fn .. "(" .. id .. "): this player is not connected (the message goes nowhere)", fn .. "(" .. id .. "): jucătorul nu e conectat (mesajul nu ajunge nicăieri)"), 5) end
end
reg("xmod.msg.chat", function(id, text, sender)
  check_to("xmod.msg.chat", id)
  text = tostring(text)
  if #text > 186 then warn(ro("Chat message longer than 186 bytes: the end will be cut in game", "Mesaj de chat mai lung de 186 bytes: finalul va fi tăiat în joc")) end
  out("chat", id, text); count("chat")
end)
reg("xmod.msg.print", function(id, where, text)
  check_to("xmod.msg.print", id)
  if where ~= "chat" and where ~= "console" and where ~= "center" then warn(ro('xmod.msg.print: the 2nd argument must be "chat", "console" or "center"', 'xmod.msg.print: al 2-lea argument trebuie să fie "chat", "console" sau "center"')) end
  out(where == "center" and "center" or where == "console" and "console" or "chat", id, text)
end)
reg("xmod.msg.hud", function(id, text, opts)
  check_to("xmod.msg.hud", id)
  if type(text) == "table" then warn(ro("xmod.msg.hud(id, text, opts): the text comes before the options table", "xmod.msg.hud(id, text, opts): textul vine înaintea tabelului de opțiuni")); text = opts end
  out("hud", id, text)
end)
reg("xmod.msg.fade", function(id) check_to("xmod.msg.fade", id); out("effect", id, "screen fade") end)
reg("xmod.msg.shake", function(id) check_to("xmod.msg.shake", id); out("effect", id, "screen shake") end)
reg("xmod.msg.show_menu", function(id, keys, secs, text) out("menu", id, text) end)
reg("xmod.msg.block", function() end)

-- commands
local function check_flags(fn, flags)
  if type(flags) == "function" then error(ro(fn .. ': the 2nd argument must be the access flags, e.g. "" for everybody', fn .. ': al 2-lea argument trebuie să fie flag-urile de acces, de ex. "" pentru toți'), 3) end
end
reg("xmod.cmd.say", function(trigger, flags, fn, desc)
  check_flags("xmod.cmd.say", flags)
  if type(fn) ~= "function" then error(ro("xmod.cmd.say: the 3rd argument must be a function", "xmod.cmd.say: al 3-lea argument trebuie să fie o funcție"), 2) end
  say_cmds[#say_cmds + 1] = { name = trigger, flags = flags or "", fn = fn, desc = desc, line = caller_line(3) }
end)
reg("xmod.cmd.client", function(name, flags, fn, desc)
  check_flags("xmod.cmd.client", flags)
  if type(fn) ~= "function" then error(ro("xmod.cmd.client: the 3rd argument must be a function", "xmod.cmd.client: al 3-lea argument trebuie să fie o funcție"), 2) end
  client_cmds[#client_cmds + 1] = { name = name, flags = flags or "", fn = fn, desc = desc, line = caller_line(3) }
end)
reg("xmod.cmd.server", function(name, fn, desc)
  if type(fn) ~= "function" then error(ro("xmod.cmd.server(name, fn): the 2nd argument must be a function", "xmod.cmd.server(name, fn): al 2-lea argument trebuie să fie o funcție"), 2) end
  server_cmds[#server_cmds + 1] = { name = name, fn = fn, desc = desc }
end)

-- cvars
reg("xmod.cvar.create", function(name, def)
  if type(name) ~= "string" then error(ro("xmod.cvar.create: the name must be a text", "xmod.cvar.create: numele trebuie să fie text"), 2) end
  if cvars[name] == nil then cvars[name] = tostring(def == nil and "" or def) end
  count("cvars")
end)
local function cv(name, fn)
  if cvars[name] == nil then
    local stock = { mp_friendlyfire = "0", mp_timelimit = "30", sv_gravity = "800", mp_roundtime = "3", hostname = "Test server", mp_freezetime = "6" }
    if stock[name] then return stock[name] end
    warn(ro('xmod.cvar.' .. fn .. '("' .. tostring(name) .. '"): this cvar was never created (xmod.cvar.create) - it reads as empty/0', 'xmod.cvar.' .. fn .. '("' .. tostring(name) .. '"): cvar-ul nu a fost creat (xmod.cvar.create) - se citește gol/0'), 5)
    return ""
  end
  return cvars[name]
end
reg("xmod.cvar.get", function(n) return cv(n, "get") end)
reg("xmod.cvar.num", function(n) return tonumber(cv(n, "num")) or 0 end)
reg("xmod.cvar.int", function(n) return math.floor(tonumber(cv(n, "int")) or 0) end)
reg("xmod.cvar.set", function(n, v) cvars[n] = tostring(v) end)
reg("xmod.cvar.exists", function(n) return cvars[n] ~= nil end)
reg("xmod.cvar.watch", function() end)

-- timers
local function add_timer(kind, secs, fn, ...)
  if type(secs) ~= "number" then error(ro("xmod.timer." .. kind .. ": the first argument must be the number of seconds", "xmod.timer." .. kind .. ": primul argument trebuie să fie numărul de secunde"), 3) end
  if type(fn) ~= "function" then error(ro("xmod.timer." .. kind .. ": the 2nd argument must be a function", "xmod.timer." .. kind .. ": al 2-lea argument trebuie să fie o funcție"), 3) end
  if kind == "every" and secs < 0.1 then warn(ro("xmod.timer.every(" .. secs .. "): very fast timer - it runs " .. math.floor(1 / secs) .. " times per second", "xmod.timer.every(" .. secs .. "): timer foarte rapid - rulează de " .. math.floor(1 / secs) .. " ori pe secundă"), 5) end
  timer_id = timer_id + 1
  timers[timer_id] = { at = T_NOW + secs, fn = fn, args = table.pack(...), every = kind == "every" and math.max(secs, 0.1) or nil, secs = secs }
  count("timers")
  return timer_id
end
reg("xmod.timer.after", function(s, f, ...) return add_timer("after", s, f, ...) end)
reg("xmod.timer.every", function(s, f, ...) return add_timer("every", s, f, ...) end)
reg("xmod.timer.times", function(n, s, f, ...) local id = add_timer("after", s, f, ...); timers[id].times = n; return id end)
reg("xmod.timer.cancel", function(id) timers[id] = nil end)

-- storage
local kv = {}
reg("xmod.kv.get", function(s, k, d) local t = kv[s] or {}; local v = t[k]; if v == nil then return d end; return v end)
reg("xmod.kv.set", function(s, k, v) kv[s] = kv[s] or {}; kv[s][k] = tostring(v) end)
reg("xmod.kv.del", function(s, k) if kv[s] then kv[s][k] = nil end end)
reg("xmod.kv.save", function() end)
reg("xmod.kv.keys", function(s) local o = {}; for k in pairs(kv[s] or {}) do o[#o + 1] = k end; table.sort(o); return o end)
local vaults = {}
local Vault = {}
Vault.__index = Vault
function Vault:set(k, v, ts)
  if type(v) == "function" then error(ro("vault:set: functions cannot be saved", "vault:set: funcțiile nu pot fi salvate"), 2) end
  if k == nil then error(ro("vault:set: the key is nil (a player's steamid?)", "vault:set: cheia e nil (steamid-ul jucătorului?)"), 2) end
  self.d[tostring(k)] = v; self.ts[tostring(k)] = ts or os.time(); count("vault_writes")
end
function Vault:get(k, def)
  local v = self.d[tostring(k)]
  if v == nil then
    if type(def) == "table" then local c = {}; for a, b in pairs(def) do c[a] = b end; return c, 0 end
    return def, 0
  end
  return v, self.ts[tostring(k)]
end
function Vault:has(k) return self.d[tostring(k)] ~= nil end
function Vault:remove(k) self.d[tostring(k)] = nil end
function Vault:touch(k, ts) self.ts[tostring(k)] = ts or os.time() end
function Vault:timestamp(k) return self.ts[tostring(k)] or 0 end
function Vault:count() local n = 0; for _ in pairs(self.d) do n = n + 1 end; return n end
function Vault:clear() self.d, self.ts = {}, {} end
function Vault:save() end
function Vault:incr(k, by) local v = (tonumber(self.d[tostring(k)]) or 0) + (by or 1); self.d[tostring(k)] = v; return v end
function Vault:keys(prefix) local o = {}; for k in pairs(self.d) do if not prefix or k:sub(1, #prefix) == prefix then o[#o + 1] = k end end; table.sort(o); return o end
function Vault:each(fn, prefix) for _, k in ipairs(self:keys(prefix)) do if fn(k, self.d[k], self.ts[k]) == false then break end end end
function Vault:prune() return 0 end
reg("xmod.vault.open", function(name)
  if type(name) ~= "string" or not name:match("^[A-Za-z0-9_%-]+$") or #name > 48 then
    error(ro("xmod.vault.open: the name must be 1..48 letters, digits, _ or -", "xmod.vault.open: numele trebuie să aibă 1..48 litere, cifre, _ sau -"), 2)
  end
  vaults[name] = vaults[name] or setmetatable({ d = {}, ts = {}, name = name }, Vault)
  return vaults[name]
end)
reg("xmod.vault.list", function() local o = {}; for k in pairs(vaults) do o[#o + 1] = k end; return o end)
reg("xmod.fs.read", function(rel) return FILES[rel] end)
reg("xmod.fs.read_game", function(rel) if rel == "mapcycle.txt" then return "de_dust2\nde_inferno\nde_nuke\n" end end)
reg("xmod.fs.write", function(rel, text)
  if not (tostring(rel):match("^data/") or tostring(rel):match("^configs/")) then error(ro("xmod.fs.write: only data/... and configs/... can be written", "xmod.fs.write: se poate scrie doar în data/... și configs/..."), 2) end
  count("files_written")
end)
reg("xmod.fs.exists", function(rel) return FILES[rel] ~= nil end)

-- precache
PRECACHED = {}
local function precache(kind)
  return function(path)
    if not precache_phase then
      warn(ro("xmod.precache." .. kind .. '("' .. tostring(path) .. '") outside xmod.on("precache", ...) does nothing (returns 0)', "xmod.precache." .. kind .. '("' .. tostring(path) .. '") în afara xmod.on("precache", ...) nu face nimic (întoarce 0)'))
      return 0
    end
    PRECACHED[path] = true; count("precached"); return 1
  end
end
reg("xmod.precache.model", precache("model")); reg("xmod.precache.sound", precache("sound")); reg("xmod.precache.generic", precache("generic"))

-- hooks
reg("xmod.hook.set_arg", function(n, v) out("hook", 0, "argument " .. tostring(n) .. " changed to " .. tostring(v)) end)
reg("xmod.hook.set_ret", function(v) out("hook", 0, "return value changed to " .. tostring(v)) end)
reg("xmod.reapi.available", function() return HAS_REAPI end)
reg("xmod.ext.available", function(name) return false end)
reg("xmod.trace.line", function(x1, y1, z1, x2, y2, z2) return { fraction = 0.5, ent = 0, x = (x1 + x2) / 2, y = (y1 + y2) / 2, z = (z1 + z2) / 2, nx = 0, ny = 0, nz = 1 } end)

-- ---------------------------------------------------------------- libraries (require)
local LIB = {}
local function lib_stub(prefix, name)
  local ns = make_ns(prefix)
  if not LIB_NOTED[name] then LIB_NOTED[name] = true; info(ro('"' .. name .. '" needs an extension that is not part of the test: its calls are accepted but do nothing here.', '"' .. name .. '" are nevoie de o extensie care nu e în test: apelurile sunt acceptate dar nu fac nimic aici.'), 5) end
  return ns
end
LIB_NOTED = {}
-- util
reg("U.cmd", function(name, flags, fn, desc)
  check_flags("U.cmd", flags)
  client_cmds[#client_cmds + 1] = { name = "amx_" .. tostring(name), flags = flags or "", fn = fn, desc = desc, util = true, line = caller_line(3) }
end)
reg("U.reply", function(id, text) out(id == 0 and "console" or "console", id, text) end)
reg("U.say", function(text) out("chat", 0, text) end)
reg("U.activity", function(id, text) out("chat", 0, "ADMIN " .. to_name(id) .. ": " .. tostring(text)) end)
reg("U.target", function(caller, arg, opts)
  opts = opts or {}
  if arg == nil then return nil, ro("No target given", "Nicio țintă") end
  local list = {}
  for id in pairs(connected) do
    local p = players[id]
    local ok = arg == "@all" or (arg == "@t" and p.team == 1) or (arg == "@ct" and p.team == 2) or (arg == "@me" and id == caller) or (arg == "@bots" and p.bot)
      or p.name:lower():find(tostring(arg):lower(), 1, true) ~= nil or ("#" .. p.userid) == arg
    if ok and opts.alive and not p.alive then ok = false end
    if ok and opts.nobots and p.bot then ok = false end
    if ok then list[#list + 1] = id end
  end
  table.sort(list)
  if #list == 0 then return nil, ro("No player matches " .. tostring(arg), "Niciun jucător nu se potrivește cu " .. tostring(arg)) end
  if #list > 1 and not opts.multi then return nil, ro("More than one player matches " .. tostring(arg), "Mai mulți jucători se potrivesc cu " .. tostring(arg)) end
  return list
end)
reg("U.target1", function(caller, arg, opts) local l, e = IMPL["U.target"](caller, arg, opts); if not l then return nil, e end; return l[1] end)
LIB.util = function() return make_ns("U") end
-- menu
reg("menu.show", function(id, m)
  if type(m) ~= "table" then error(ro("menu.show(id, {title=..., items=..., on_select=...}): the 2nd argument must be a table", "menu.show(id, {title=..., items=..., on_select=...}): al 2-lea argument trebuie să fie un tabel"), 2) end
  if type(m.items) ~= "table" or #m.items == 0 then warn(ro("menu.show: the menu has no items", "menu.show: meniul nu are opțiuni")) end
  if m.on_select ~= nil and type(m.on_select) ~= "function" then warn(ro("menu.show: on_select must be a function", "menu.show: on_select trebuie să fie o funcție")) end
  local lines = { tostring(m.title or "") }
  for i, it in ipairs(m.items or {}) do lines[#lines + 1] = i .. ". " .. tostring(type(it) == "table" and it[1] or it) end
  out("menu", id, table.concat(lines, "\n"))
  menus_shown[#menus_shown + 1] = { id = id, m = m }
  count("menus")
end)
reg("menu.close", function() end)
LIB.menu = function() return make_ns("menu") end
LIB.vote = function() return make_ns("vote") end
-- json
local function jstr(s)
  return '"' .. s:gsub('[%c"\\]', function(c)
    local m = { ['"'] = '\\"', ['\\'] = '\\\\', ['\n'] = '\\n', ['\r'] = '\\r', ['\t'] = '\\t' }
    return m[c] or string.format("\\u%04x", c:byte())
  end) .. '"'
end
local function jenc(v, pretty)
  local tv = type(v)
  if tv == "table" then
    if #v > 0 or next(v) == nil then local o = {}; for i = 1, #v do o[i] = jenc(v[i]) end; return "[" .. table.concat(o, ",") .. "]" end
    local o = {}; for k, x in pairs(v) do o[#o + 1] = jstr(tostring(k)) .. ":" .. jenc(x) end; return "{" .. table.concat(o, ",") .. "}"
  elseif tv == "string" then return jstr(v)
  elseif tv == "number" then if v ~= v or v == math.huge or v == -math.huge then return "0" end; return tostring(v)
  elseif tv == "boolean" then return tostring(v) end
  return "null"
end
reg("json.encode", jenc)
reg("json.decode", function(s) return {} end)
LIB.json = function() return make_ns("json") end
-- translator
local function parse_dict(text)
  local langs, cur = {}, nil
  for line in (text or ""):gmatch("[^\r\n]+") do
    local sec = line:match("^%s*%[([%w_%-]+)%]%s*$")
    if sec then cur = sec:lower(); langs[cur] = langs[cur] or {}
    elseif cur then local k, v = line:match("^%s*([%w_%.%-]+)%s*=%s?(.*)$"); if k then langs[cur][k] = v end end
  end
  return langs
end
local function tr_format(tpl, ...)
  local a = { ... }
  if type(a[1]) == "table" then return (tpl:gsub("{(%w+)}", function(k) return a[1][k] ~= nil and tostring(a[1][k]) or "{" .. k .. "}" end)) end
  local ok, s = pcall(string.format, tpl, ...)
  return ok and s or tpl
end
reg("T.load", function(name, file)
  local path = "lang/" .. tostring(file or name) .. ".txt"
  local src
  for p, s in pairs(FILES) do if p == path or p:sub(-#path - 1) == "/" .. path then src = s end end
  if not src then info(ro("T.load: " .. path .. " is not in the project - the keys will show as their names in the test", "T.load: " .. path .. " nu e în proiect - cheile apar ca nume în test")) end
  local langs = parse_dict(src)
  local d = { name = name, langs = langs }
  local function get(_, id, key, ...)
    local lang = (id == 2) and "en" or (LANG == "ro" and "ro" or "en")
    local tpl = (langs[lang] and langs[lang][key]) or (langs.en and langs.en[key])
    if not tpl then
      for _, l in pairs(langs) do if l[key] then tpl = l[key]; break end end
      if not tpl then warn(ro('translator: the key "' .. tostring(key) .. '" is missing in ' .. path, 'translator: cheia "' .. tostring(key) .. '" lipsește din ' .. path), 5); tpl = key end
    end
    return tr_format(tpl, ...)
  end
  setmetatable(d, { __call = get })
  d.get = get
  d.in_lang = function(self, code, key, ...) local tpl = langs[code] and langs[code][key] or key; return tr_format(tpl, ...) end
  d.chat = function(self, id, key, ...) out("chat", id, get(self, id, key, ...)) end
  d.print = function(self, id, where, key, ...) out(where == "center" and "center" or where, id, get(self, id, key, ...)) end
  d.hud = function(self, id, opts, key, ...) out("hud", id, get(self, id, key, ...)) end
  d.console = function(self, id, key, ...) out("console", id, get(self, id, key, ...)) end
  d.plural = function(self, id, key, n, ...) return get(self, id, key, n, ...) end
  d.add = function(self, code, t) langs[code] = langs[code] or {}; for k, v in pairs(t) do langs[code][k] = v end; return self end
  d.set = function(self, code, k, v) langs[code] = langs[code] or {}; langs[code][k] = v end
  d.has = function(self, k) return langs.en and langs.en[k] ~= nil end
  d.keys = function() return {} end
  d.missing = function() return {} end
  d.reload = function() end
  return d
end)
LIB.translator = function() return make_ns("T") end
-- extensions
LIB.nexus = function() return lib_stub("N", "nexus") end
LIB.codex = function() return lib_stub("cx", "codex") end
LIB.modcreator = function() return lib_stub("MC", "modcreator") end
LIB.physics = function() return lib_stub("P", "physics") end
LIB.query = function() return lib_stub("xmod.query", "query") end
LIB.metalog = function() return make_ns("ML") end
reg("N.has", function() return false end)
reg("N.on_ready", function(fn) count("nexus_ready_handlers") end)
reg("cx.ready", function(fn) end)
reg("cx.try", function() return false, "codex is not loaded (test)" end)
reg("cx.field", function() return 0 end)
reg("P.aim", function() return nil end)
reg("MC.ready", function() return false end)
reg("MC.spawns.random", function() return nil end)
reg("MC.teams.alive", function() return 1 end)

-- ---------------------------------------------------------------- sandbox
local loading = {}
local env
local function plugin_require(name)
  if type(name) ~= "string" then error("require: the name must be a text", 2) end
  if LIB[name] then return LIB[name]() end
  for _, cand in ipairs({ "lib/" .. name .. ".lua", name .. ".lua", "lib/" .. name:gsub("%.", "/") .. ".lua" }) do
    for p, src in pairs(FILES) do
      if p == cand or p:sub(-#cand - 1) == "/" .. cand then
        if loading[p] then error("require: " .. name .. " requires itself (loop)", 2) end
        loading[p] = true
        local chunk, err = load(src, "@" .. p, "t", env)
        if not chunk then error(err, 0) end
        local r = chunk(name)
        loading[p] = nil
        return r == nil and true or r
      end
    end
  end
  error(ro('require("' .. name .. '"): this library does not exist (not an xmod library and not in lib/ of the project)', 'require("' .. name .. '"): această librărie nu există (nu e librărie xmod și nu e în lib/ din proiect)'), 2)
end
local xmod_t = make_ns("xmod")
env = {
  xmod = xmod_t, x = xmod_t, require = plugin_require,
  print = function(...) local t = {}; for i = 1, select("#", ...) do t[i] = tostring(select(i, ...)) end; out("console", 0, table.concat(t, "\t")) end,
  assert = assert, error = error, ipairs = ipairs, pairs = pairs, next = next, pcall = pcall, xpcall = xpcall, select = select, tonumber = tonumber, tostring = tostring,
  type = type, unpack = table.unpack, rawget = rawget, rawset = rawset, rawequal = rawequal, rawlen = rawlen, setmetatable = setmetatable, getmetatable = getmetatable,
  string = string, table = table, math = math, utf8 = utf8, coroutine = coroutine, collectgarbage = function() return 0 end, load = function(s, n, m, e) return load(s, n, "t", e or env) end,
  os = { time = os.time, clock = os.clock, date = os.date, difftime = os.difftime },
  _VERSION = _VERSION,
}
env._G = env
setmetatable(env, { __index = function(_, k)
  if k == "io" or k == "debug" or k == "package" or k == "dofile" or k == "loadfile" then
    local l, f = caller_line(3); push(R.errors, ro(k .. " is blocked by the xmod sandbox", k .. " e blocat de sandbox-ul xmod"), l, f); return nil
  end
  return nil
end })

-- ---------------------------------------------------------------- the scenario
local function run()
  STEP = "load"
  local src = FILES[MAIN]
  local chunk, err = load(src, "@" .. MAIN, "t", env)
  if not chunk then
    local l, m = err:match(":(%d+):%s*(.*)$")
    push(R.errors, m or err, tonumber(l) or 0, MAIN)
    return
  end
  if not safe_call(ro("loading the plugin", "încărcarea pluginului"), chunk) then return end
  if not registered and not env.plugin then info(ro('No xmod.register("name", "1.0", "author") - the plugin is listed by its file name', 'Lipsește xmod.register("nume", "1.0", "autor") - pluginul apare cu numele fișierului'), 0) end

  STEP = "precache"; precache_phase = true; fire("precache"); precache_phase = false
  STEP = "init"; fire("init", MAXP)
  STEP = "config"; fire("config")

  STEP = "join"
  for id = 1, 3 do
    connected[id] = true
    fire("client_connect", id, players[id].name, players[id].ip)
    fire("client_putinserver", id)
  end
  STEP = "spawn"
  fire("reapi:CBasePlayer_Spawn:post", 1); fire("ham:spawn:player:post", 1); fire("ham:spawn:player:post", 2)
  STEP = "round"
  fire("message:HLTV", "HLTV", 0, 0, { 0, 0 })
  fire("reapi:CSGameRules_RestartRound", nil); fire("reapi:CSGameRules_RestartRound:post", nil)
  fire("message:RoundTime", "RoundTime", 0, 0, { 180 })
  run_timers(5)

  -- chat commands: the admin (Andrew) and a normal player (Player2)
  STEP = "commands"
  local function args_of(list) local a = { n = #list, text = table.concat(list, " ") }; for i, v in ipairs(list) do a[i] = v end; return a end
  local function sample_args(c)
    local d = tostring(c.desc or "")
    if d:find("target") or d:find("<name") or c.util then return args_of({ "Player2", "50" }) end
    return args_of({})
  end
  for _, c in ipairs(say_cmds) do
    STEP = 'say ' .. tostring(c.name)
    out("say", 1, tostring(c.name)); count("say_runs")
    local chat_ret = fire("chat", 1, c.name, false)
    safe_call('xmod.cmd.say("' .. tostring(c.name) .. '")', c.fn, 1, sample_args(c))
    if c.flags ~= "" then
      out("say", 2, tostring(c.name))
      if IMPL["xmod.player.has_access"](2, c.flags) then safe_call('xmod.cmd.say("' .. tostring(c.name) .. '")', c.fn, 2, sample_args(c))
      else out("deny", 2, ro("No access (needs flag \"" .. c.flags .. "\")", "Fără acces (trebuie flag-ul \"" .. c.flags .. "\")")) end
    else
      out("say", 2, tostring(c.name)); safe_call('xmod.cmd.say("' .. tostring(c.name) .. '")', c.fn, 2, sample_args(c))
    end
    run_timers(1)
  end
  for _, c in ipairs(client_cmds) do
    STEP = 'console ' .. tostring(c.name)
    out("cmd", 1, tostring(c.name) .. (c.util and " Player2 50" or "")); count("cmd_runs")
    safe_call('command "' .. tostring(c.name) .. '"', c.fn, 1, sample_args(c))
    if c.util then out("cmd", 0, tostring(c.name) .. " (server console)"); safe_call('command "' .. tostring(c.name) .. '"', c.fn, 0, sample_args(c)) end
    run_timers(1)
  end
  for _, c in ipairs(server_cmds) do
    STEP = 'server ' .. tostring(c.name)
    out("cmd", 0, tostring(c.name)); safe_call('xmod.cmd.server("' .. tostring(c.name) .. '")', c.fn, args_of({}))
  end
  -- menus: pick the first item
  STEP = "menu"
  local done = 0
  while #menus_shown > 0 and done < 10 do
    local m = table.remove(menus_shown, 1); done = done + 1
    if type(m.m.on_select) == "function" and type(m.m.items) == "table" and m.m.items[1] then
      local it = m.m.items[1]
      local label, value = type(it) == "table" and it[1] or it, type(it) == "table" and it[2] or 1
      out("pick", m.id, "1. " .. tostring(label))
      safe_call("menu on_select", m.m.on_select, m.id, label, value)
    end
  end

  -- gameplay events
  STEP = "fight"
  fire("prethink", 1); fire("postthink", 1); fire("cmd_start", 1, 0, 0, 0, 0, 0)
  fire("ham:takedamage:player", 2, 1, 1, 30.0, 2); fire("ham:takedamage:player:post", 2, 1, 1, 30.0, 2, 1)
  fire("reapi:CBasePlayer_TakeDamage", 2, 1, 1, 30.0, 2); fire("reapi:CBasePlayer_TakeDamage:post", 2, 1, 1, 30.0, 2)
  players[2].hp = 0; players[2].alive = false; players[2].deaths = 1; players[1].frags = 1
  fire("ham:killed:player", 2, 1, 0); fire("ham:killed:player:post", 2, 1, 0)
  fire("reapi:CBasePlayer_Killed", 2, 1, 0); fire("reapi:CBasePlayer_Killed:post", 2, 1, 0)
  fire("message:DeathMsg", "DeathMsg", 0, 0, { 1, 2, 1, "ak47" })
  -- every other event the plugin listens to, with sample arguments
  local fired = {}
  for _, s in ipairs(R.steps) do fired[s.ev] = true end
  local later = { client_disconnect = 1, map_end = 1, shutdown = 1, frame = 1 }
  for ev in pairs(handlers) do
    if not fired[ev] and not later[ev] then
      STEP = "event " .. ev
      local kind, a = ev:match("^(%w+):(.*)$")
      if kind == "touch" then fire(ev, 101, 1)
      elseif kind == "think" then fire(ev, 101)
      elseif kind == "ham" then fire(ev, 1, 1, 1, 1, 1)
      elseif kind == "reapi" then fire(ev, 1, 1, 1)
      elseif kind == "message" then fire(ev, a, 0, 0, { 1, 2, 3 })
      elseif kind == "codex" or kind == "nexus" then -- extension events do not fire without the extension
      elseif ev == "chat" then fire(ev, 1, "hello", false)
      elseif ev == "client_command" then fire(ev, 1, "say", "hello")
      elseif ev == "client_infochanged" then fire(ev, 1, "Andrew", "Andrew")
      elseif ev == "touch" then fire(ev, 101, 1)
      elseif ev == "think" or ev == "spawn" then fire(ev, 101, "info_target")
      elseif ev == "emit_sound" then fire(ev, 1, 0, "player/pl_step1.wav", 1, 0.8, 0, 100)
      elseif ev == "add_to_full_pack" or ev == "add_to_full_pack:post" then fire(ev, 2, 1, 1, 1)
      elseif ev:match("^nexus_") then
      else
        local known = false
        for _, h in ipairs(handlers[ev]) do end
        if KNOWN_EVENTS[ev] then fire(ev, 1) end
      end
    end
  end
  if handlers.frame then STEP = "frames"; for i = 1, 30 do fire("frame") end end

  STEP = "time"
  run_timers(130)
  STEP = "leave"
  fire("client_disconnect", 2); connected[2] = nil
  STEP = "map_end"; fire("map_end")
end
run()

-- ---------------------------------------------------------------- report
local cmdlist = {}
for _, c in ipairs(say_cmds) do cmdlist[#cmdlist + 1] = { kind = "say", name = tostring(c.name), flags = c.flags, desc = c.desc and tostring(c.desc) or "" } end
for _, c in ipairs(client_cmds) do cmdlist[#cmdlist + 1] = { kind = "console", name = tostring(c.name), flags = c.flags, desc = c.desc and tostring(c.desc) or "" } end
for _, c in ipairs(server_cmds) do cmdlist[#cmdlist + 1] = { kind = "server", name = tostring(c.name), flags = "", desc = c.desc and tostring(c.desc) or "" } end
local evlist = {}
for ev, l in pairs(handlers) do evlist[#evlist + 1] = { name = ev, n = #l, fired = R.stats["ev:" .. ev] or 0 } end
table.sort(evlist, function(a, b) return a.name < b.name end)
local cv = {}
for k, v in pairs(cvars) do cv[#cv + 1] = { name = k, value = v } end
table.sort(cv, function(a, b) return a.name < b.name end)
local vlist = {}
for name, v in pairs(vaults) do vlist[#vlist + 1] = { name = name, count = v:count(), sample = (function() for k, val in pairs(v.d) do return k .. " = " .. jenc(val) end; return "" end)() } end
R.plugin = registered or { name = MAIN }
R.commands, R.events, R.cvars, R.vaults = cmdlist, evlist, cv, vlist
R.unknown = nil
return jenc(R)
