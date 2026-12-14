-- ex_trigger.lua - a physics sensor: tells who / what enters a rotated box (players are bodies too)
xmod.register("ex_trigger", "1.0", "example")
local P = require("physics")
local zone
P.on("ready", function()
  local sp = xmod.ent.find(0, "info_player_deathmatch"); if not sp or sp == 0 then return end
  local x, y, z = xmod.ent.get(sp, "origin")
  zone = P.create{ shape = "box", size = { 200, 60, 120 }, origin = { x + 250, y, z }, angles = { 0, 45, 0 }, motion = "static", sensor = true }
end)
P.on("trigger", function(sensor, other, ent, entered)
  if sensor ~= zone then return end
  if ent >= 1 and ent <= xmod.maxplayers() then
    xmod.msg.chat(0, "{g}[zone]{y} " .. xmod.player.name(ent) .. (entered and " entered" or " left") .. " the zone")
  elseif entered then
    xmod.log("[zone] an object fell into the zone")
  end
end)
