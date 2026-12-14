-- ex_seesaw.lua - joints: a seesaw (hinge), a swinging sign (ball joint) and a crate on a spring, built at the first spawn point
xmod.register("ex_seesaw", "1.0", "example")
local P = require("physics")
P.on("ready", function()
  local sp = xmod.ent.find(0, "info_player_start"); if not sp or sp == 0 then return end
  local x, y, z = xmod.ent.get(sp, "origin"); x = x + 200; z = z - 36   -- floor next to the CT spawn
  -- seesaw: a plank on a hinge, +-20 degrees
  local plank = P.box{ size = { 240, 40, 8 }, origin = { x, y, z + 30 }, mass = 50 }
  P.hinge(plank, nil, { x, y, z + 30 }, { 0, 1, 0 }, { min = -20, max = 20 })
  -- a sign hanging from a ball joint
  local sign = P.box{ size = { 4, 48, 32 }, origin = { x, y + 150, z + 120 }, mass = 5 }
  P.ball(sign, nil, { x, y + 150, z + 140 })
  sign:push(0, 0, 0):spin(0, 300, 0)
  -- a crate bouncing on a spring
  local c = P.box{ size = 24, origin = { x, y - 150, z + 100 }, mass = 10 }
  P.spring(c, nil, { point = { x, y - 150, z + 100 }, point2 = { x, y - 150, z + 180 }, frequency = 1.5, damping = 0.05 })
  c:push(0, 0, -300)
  xmod.timer.every(0.2, function() if plank:valid() then P.draw(plank, { 255, 200, 0 }, 0.25); P.draw(sign, { 0, 255, 0 }, 0.25); P.draw(c, { 0, 150, 255 }, 0.25) else return false end end)
end)
