-- ex_gravgun.lua - a gravity gun on the knife, for everybody (or only admins: admin_flag = "m")
--   right click: grab / drop       left click: throw
xmod.register("ex_gravgun", "1.0", "example")
local P = require("physics")
P.gravgun{ range = 250, max_mass = 200, distance = 90, throw = 1600 }
-- the map's own small crates become objects you can grab
P.on("ready", function()
  local e = xmod.ent.find(0, "func_breakable")
  while e and e > 0 do pcall(P.from_entity, e, { mass = 25 }); e = xmod.ent.find(e, "func_breakable") end
end)
