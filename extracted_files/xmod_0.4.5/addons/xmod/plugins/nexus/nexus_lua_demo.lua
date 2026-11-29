-- NexusScript demo: the server sends Lua scripts that run on the player's own PC (in a strict sandbox).
--   client/examples/hud.lua    animated HUD + floating damage numbers   (F6)
--   client/examples/radar.lua  mini radar with your team mates only
--   client/examples/shop.lua   a real window: list, buttons, slider      (F7, or say /lshop)
-- The client only draws and asks. Every decision (money, items, who is on the radar) stays on the server.
-- Players without Nexus (or with nexus_lua 0) simply do not get the scripts; nothing breaks.
xmod.register("NexusScript Demo", "1.0", "xmod")
local N = require("nexus")

local ITEMS = { { "ak47", "AK-47", 2700, "weapon_ak47" }, { "m4a1", "M4A1", 3100, "weapon_m4a1" }, { "awp", "AWP", 4750, "weapon_awp" },
  { "deagle", "Desert Eagle", 650, "weapon_deagle" }, { "he", "HE grenade", 300, "weapon_hegrenade" }, { "kevlar", "Kevlar + helmet", 1000, "item_assaultsuit" } }
local BY_ID = {}; for _, it in ipairs(ITEMS) do BY_ID[it[1]] = it end
local kills = {}

if N.lua.available() then
  N.lua.lib("ui")
  N.lua.file("demo_hud", "examples/hud.lua")
  N.lua.file("demo_radar", "examples/radar.lua")
  N.lua.file("demo_shop", "examples/shop.lua")
else
  xmod.on("config", function() xmod.log("nexus_lua_demo: Nexus client scripts are not available (Nexus is not loaded)") end)
end

local function shop_list() local t = {}; for i, it in ipairs(ITEMS) do t[i] = { it[1], it[2], it[3] } end; return t end
local function stats(id)
  if not N.lua.has(id) then return end
  N.lua.send(id, "stats", { hp = xmod.player.alive(id) and math.floor(xmod.player.health(id)) or 0, ap = math.floor(xmod.player.armor(id)),
    money = xmod.player.money(id), kills = kills[id] or 0 })
end
local function team_list(id)
  local t, my = {}, xmod.player.team(id)
  for _, o in ipairs(xmod.player.all()) do if o ~= id and xmod.player.alive(o) and xmod.player.team(o) == my and (my == 1 or my == 2) then t[o] = true end end
  return t
end

-- a script started (or failed) on a client
N.lua.on_status(function(id, script, ok, err)
  if script == "demo_shop" and ok then N.lua.send(id, "shop", { items = shop_list(), money = xmod.player.money(id) }) end
  if not ok then xmod.log(string.format("nexus_lua_demo: %s failed on %s: %s", script, xmod.player.name(id), tostring(err))) end
end)

-- the client asks to buy; the server decides
N.lua.on("buy", function(id, what)
  local it = type(what) == "string" and BY_ID[what]
  if not it then return end
  if not xmod.player.alive(id) then return N.lua.send(id, "denied", "You must be alive") end
  local m = xmod.player.money(id)
  if m < it[3] then return N.lua.send(id, "denied", "Not enough money ($" .. it[3] .. ")") end
  if not xmod.player.give_item(id, it[4]) then return N.lua.send(id, "denied", "Cannot buy that now") end
  xmod.player.set_money(id, m - it[3])
  N.lua.send(id, "bought", it[2]); N.lua.send(id, "money", m - it[3]); stats(id)
end)

-- stats twice a second (tiny messages; the client animates between them), radar team list once a second
local tick = 0
xmod.timer.every(0.5, function()
  tick = tick + 1
  for _, id in ipairs(xmod.player.all()) do
    if N.lua.has(id) then
      stats(id)
      if tick % 2 == 0 then N.lua.send(id, "radar_team", team_list(id)) end
    end
  end
end)

xmod.on("ham:takedamage:player:post", function(victim, _, attacker, dmg)
  if attacker and attacker >= 1 and attacker <= xmod.maxplayers() and attacker ~= victim and N.lua.has(attacker) then
    local x, y, z = xmod.player.origin(victim)
    N.lua.send(attacker, "hit", { x, y, z, math.floor(dmg) })
  end
end)
xmod.on("message:DeathMsg", function(_, _, _, a)
  local killer, victim = a[1], a[2]
  if killer >= 1 and killer ~= victim then kills[killer] = (kills[killer] or 0) + 1; stats(killer) end
end)
xmod.on("client_disconnect", function(id) kills[id] = nil end)
xmod.on("map_end", function() kills = {} end)

xmod.cmd.say("/lshop", "", function(id)
  if N.lua.has(id) then N.lua.send(id, "shop", { items = shop_list(), money = xmod.player.money(id) }); xmod.msg.chat(id, "{g}[nexus] {y}Press {t}F7{y} to open the shop.")
  else xmod.msg.chat(id, "{g}[nexus] {y}You need the Nexus client with {t}nexus_lua 1{y} for this shop.") end
end, "NexusScript shop help")
