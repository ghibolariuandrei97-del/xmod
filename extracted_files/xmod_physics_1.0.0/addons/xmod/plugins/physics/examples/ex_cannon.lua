-- ex_cannon.lua - say /cannon: a heavy ball fired where you look; it knocks crates over and hurts players it hits
xmod.register("ex_cannon", "1.0", "example")
local P = require("physics")
P.want("models/w_hegrenade.mdl")
P.impact_damage{ min_speed = 400, scale = 0.1, max = 100 }
xmod.cmd.say("/cannon", "", function(id)
  local ex, ey, ez = P.util.eye(id); local fx, fy, fz = P.util.aim(id)
  local ball = P.prop("models/w_hegrenade.mdl", { ex + fx * 40, ey + fy * 40, ez + fz * 40 },
    { shape = "sphere", radius = 8, mass = 40, restitution = 0.3, layer = "noplayer", solid = "none", velocity = { fx * 1400, fy * 1400, fz * 1400 + 80 } })
  xmod.timer.after(0.3, function() if ball:valid() then ball:set("layer", "prop") end end)   -- do not hit the shooter
  xmod.timer.after(10, function() if ball:valid() then ball:remove() end end)
end, "fire a cannon ball")
