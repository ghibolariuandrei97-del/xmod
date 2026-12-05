-- physics_demo.lua - a physics playground for CS 1.6 (xmod_physics). Turn it on in configs/plugins-physics.ini.
--
--   say /phys        this help                  say /pcrate     a crate where you aim
--   say /pstack      a pyramid of crates        say /pball      a bouncy ball
--   say /pchain      a chain with a crate       say /pseesaw    a seesaw (hinge)
--   say /pcar        a drivable car (+use)      say /pboom      an explosion where you aim
--   say /pwind       wind around you (toggle)   say /pzerog     zero gravity where you aim (15 s)
--   say /pmagnet     a magnet where you aim     say /pclear     remove everything
--   say /pstats      physics stats
--   knife: right click = grab / drop, left click = throw (gravity gun)
--   shoot, throw grenades, walk into things, plant the bomb near them...
xmod.register("physics_demo", "1.0.0", "Andrew & Claude")
local P = require("physics")

local ACCESS = ""                 -- access letters needed for the spawn commands ("" = everybody; e.g. "m" on a public server)
local MAX_PER_PLAYER = 40         -- objects one player may spawn
xmod.cvar.create("physics_demo_car_model", "")      -- e.g. "models/xmod/buggy.mdl" (x forward, z up, origin in the middle)
xmod.cvar.create("physics_demo_wheel_model", "")    -- e.g. "models/xmod/wheel.mdl" (axle along y)
xmod.cvar.create("physics_demo_map_props", "1")     -- small func_breakable / func_pushable crates of the map become physics objects

P.use_gibs("wood", "metal", "glass")
P.want("models/w_backpack.mdl")
P.want("models/w_hegrenade.mdl")
local car_model, wheel_model, spr_boom = "", "", 0
xmod.on("precache", function()
  spr_boom = xmod.precache.model("sprites/zerogxplode.spr") or 0
  car_model = xmod.cvar.get("physics_demo_car_model") or ""; wheel_model = xmod.cvar.get("physics_demo_wheel_model") or ""
  if car_model == "0" then car_model = "" end; if wheel_model == "0" then wheel_model = "" end
  if car_model ~= "" and P.precache(car_model) == 0 then car_model = "" end
  if wheel_model ~= "" and P.precache(wheel_model) == 0 then wheel_model = "" end
end)

P.gravgun{ range = 240, max_mass = 300, distance = 90, throw = 1500 }
P.impact_damage{ min_speed = 500, scale = 0.06, max = 60 }

local owned = {}                  -- player -> list of objects
local function track(id, obj)
  if not obj then return end
  owned[id] = owned[id] or {}
  table.insert(owned[id], obj)
  while #owned[id] > MAX_PER_PLAYER do local o = table.remove(owned[id], 1); if o.remove then o:remove() end end
  return obj
end
local function chat(id, text) xmod.msg.chat(id, "{g}[physics]{y} " .. text) end
local function aim_point(id, dist)
  local r = P.aim(id, dist or 600)
  if r then return r.pos[1] + r.normal[1] * 24, r.pos[2] + r.normal[2] * 24, r.pos[3] + r.normal[3] * 24 end
  local ex, ey, ez = P.util.eye(id); local fx, fy, fz = P.util.aim(id); dist = dist or 600
  return ex + fx * dist, ey + fy * dist, ez + fz * dist
end

-- a crate: a small brush crate of this map if there is one (looks like the map), otherwise the C4 backpack
local crate = nil                 -- { model = "*n", center = {x,y,z}, size = {x,y,z} }
local function find_crate()
  crate = nil
  for _, cls in ipairs({ "func_breakable", "func_pushable", "func_wall" }) do
    local e = xmod.ent.find(0, cls)
    while e and e > 0 do
      local m = xmod.ent.get(e, "model")
      if m and m:sub(1, 1) == "*" then
        local ax, ay, az = xmod.ent.get(e, "absmin"); local bx, by, bz = xmod.ent.get(e, "absmax")
        local sx, sy, sz = bx - ax, by - ay, bz - az
        local ox, oy, oz = xmod.ent.get(e, "origin")
        if sx >= 16 and sy >= 16 and sz >= 16 and sx <= 96 and sy <= 96 and sz <= 96 then
          crate = { model = m, center = { (ax + bx) / 2 - ox, (ay + by) / 2 - oy, (az + bz) / 2 - oz }, size = { sx, sy, sz } }
          return
        end
      end
      e = xmod.ent.find(e, cls)
    end
  end
end
local function spawn_crate(x, y, z, o)
  o = o or {}
  if crate then
    -- a brush model is drawn around its own origin: put the origin so that the crate's center lands on x,y,z
    return P.create{ model = crate.model, origin = { x - crate.center[1], y - crate.center[2], z - crate.center[3] }, mass = o.mass or 40, angles = o.angles, classname = "phys_crate" }
  end
  return P.prop("models/w_backpack.mdl", { x, y, z }, { mass = o.mass or 15, angles = o.angles, classname = "phys_crate" })
end

-- map crates -> physics (breakable ones keep breaking like before, now they also fly)
P.on("ready", function()
  find_crate()
  if xmod.cvar.int("physics_demo_map_props") == 0 then return end
  local n = 0
  for _, cls in ipairs({ "func_breakable", "func_pushable" }) do
    local e = xmod.ent.find(0, cls)
    while e and e > 0 do
      local ax, ay, az = xmod.ent.get(e, "absmin"); local bx, by, bz = xmod.ent.get(e, "absmax")
      local v = (bx - ax) * (by - ay) * (bz - az)
      if v > 0 and v <= 96 * 96 * 96 and (bx - ax) <= 128 and (by - ay) <= 128 and (bz - az) <= 128 and (xmod.ent.get(e, "spawnflags") & 1) == 0 then
        local ok, b = pcall(P.from_entity, e, { mass = math.max(10, v / 1500) })
        if ok and b then n = n + 1 end
      end
      e = xmod.ent.find(e, cls)
    end
  end
  if n > 0 then xmod.log("[physics_demo] " .. n .. " map crates are physics objects now") end
end)

if P.ready() and P.world().loaded then find_crate() end   -- loaded in the middle of a map (xmod reload)

xmod.cmd.say("/phys", "", function(id)
  chat(id, "/pcrate /pstack /pball /pchain /pseesaw /pcar /pboom /pwind /pzerog /pmagnet /pclear /pstats")
  chat(id, "Knife: {t}right click{y} grab/drop, {t}left click{y} throw. Cars: {t}+use{y} to get in/out.")
end, "physics demo help")

xmod.cmd.say("/pcrate", ACCESS, function(id)
  local x, y, z = aim_point(id, 300)
  local b = track(id, spawn_crate(x, y, z, { angles = { 0, math.random(0, 359), 0 } }))
  if b then P.breakable(b, { health = 60, material = "wood" }) end
end, "spawn a crate")

xmod.cmd.say("/pstack", ACCESS, function(id)
  local x, y = aim_point(id, 250)
  local r = P.raycast({ x, y, 4096 }, { x, y, -4096 }, { bodies = false })
  local floor = r and r.pos[3] or select(3, xmod.player.origin(id)) - 36
  local s = crate and math.max(crate.size[1], crate.size[2]) or 32
  local h = crate and crate.size[3] or 16
  for row = 0, 3 do
    for i = 0, 3 - row do
      track(id, spawn_crate(x + (i - (3 - row) / 2) * (s + 1), y, floor + h / 2 + row * (h + 0.5) + 1, { mass = 25 }))
    end
  end
end, "spawn a pyramid of crates")

xmod.cmd.say("/pball", ACCESS, function(id)
  local x, y, z = aim_point(id, 200)
  track(id, P.prop("models/w_hegrenade.mdl", { x, y, z }, { shape = "sphere", radius = 6, mass = 2, restitution = 0.8, friction = 0.3, damping = 0.02 }))
end, "spawn a bouncy ball")

xmod.cmd.say("/pchain", ACCESS, function(id)
  local x, y, z = aim_point(id, 300)
  local top = P.raycast({ x, y, z }, { x, y, z + 2048 }, { bodies = false })
  local tz = top and top.pos[3] - 2 or z + 200
  local len = math.min(220, tz - z + 40)
  local b = spawn_crate(x, y, tz - len - 20, { mass = 20 })
  if not b then return end
  track(id, b)
  local ch = P.chain{ from = { x, y, tz }, to = b, segments = 8, color = { 180, 180, 190 }, width = 6 }
  track(id, ch)
end, "spawn a hanging chain with a crate")

xmod.cmd.say("/pseesaw", ACCESS, function(id)
  local x, y, z = aim_point(id, 250)
  local r = P.raycast({ x, y, z }, { x, y, z - 2048 }, { bodies = false })
  local fz = r and r.pos[3] or z - 40
  local _, yaw = xmod.player.view_angles(id)
  local plank = P.box{ size = { 256, 40, 8 }, origin = { x, y, fz + 34 }, angles = { 0, yaw, 0 }, mass = 60, friction = 0.9 }
  P.hinge(plank, nil, { x, y, fz + 34 }, { -math.sin(math.rad(yaw)), math.cos(math.rad(yaw)), 0 }, { min = -25, max = 25 })
  track(id, plank)
  for _ = 1, 30 do xmod.timer.after(0.1 * _, function() if plank:valid() then P.draw(plank, { 255, 200, 80 }, 0.12) end end) end
  chat(id, "A seesaw (an invisible plank, drawn for 3 s). Drop crates on it, or stand on one end!")
end, "spawn a seesaw")

local cars = {}
xmod.cmd.say("/pcar", ACCESS, function(id)
  local x, y, z = aim_point(id, 250)
  local _, yaw = xmod.player.view_angles(id)
  local car = P.vehicle{ origin = { x, y, z + 40 }, angles = { 0, yaw + 90, 0 }, size = { 112, 56, 28 }, mass = 1100, torque = 600,
    model = car_model ~= "" and car_model or nil, wheel_model = wheel_model ~= "" and wheel_model or nil }
  track(id, car); cars[#cars + 1] = car
  chat(id, "Car ready: look at it and press {t}+use{y} (E). W/S gas and brake, A/D steer, jump = handbrake, E = get out.")
end, "spawn a car")
xmod.timer.every(0.1, function()   -- cars without a model are drawn as a box
  if car_model ~= "" then return end
  for i = #cars, 1, -1 do local c = cars[i]; if not c.body:valid() then table.remove(cars, i) else P.draw(c.body, { 80, 200, 255 }, 0.12) end end
end)

xmod.cmd.say("/pboom", ACCESS, function(id)
  local x, y, z = aim_point(id, 2000)
  P.explode({ x, y, z }, 380, 45000)
  if spr_boom > 0 then   -- TE_EXPLOSION, the sound and the sprite (TE_EXPLFLAG_NONE)
    xmod.msg.begin(xmod.msg.BROADCAST, 23); xmod.msg.byte(3); xmod.msg.coord(x); xmod.msg.coord(y); xmod.msg.coord(z)
    xmod.msg.short(spr_boom); xmod.msg.byte(30); xmod.msg.byte(12); xmod.msg.byte(0); xmod.msg.finish()
  end
end, "explosion where you aim (pushes physics objects)")

local wind = {}
xmod.cmd.say("/pwind", ACCESS, function(id)
  if wind[id] then P.field_remove(wind[id]); wind[id] = nil; chat(id, "Wind off."); return end
  local ox, oy, oz = xmod.player.origin(id); local fx, fy = P.util.aim(id)
  wind[id] = P.field{ type = "wind", origin = { ox, oy, oz }, radius = 500, strength = 900, dir = { fx, fy, 0.15 } }
  chat(id, "Wind on (follows you). Again to stop.")
end, "toggle wind around you")
xmod.timer.every(0.1, function()
  for id, f in pairs(wind) do
    if xmod.player.connected(id) and xmod.player.alive(id) then local x, y, z = xmod.player.origin(id); P.field_move(f, { x, y, z }) else P.field_remove(f); wind[id] = nil end
  end
end)

xmod.cmd.say("/pzerog", ACCESS, function(id)
  local x, y, z = aim_point(id, 600)
  local f = P.field{ type = "gravity", origin = { x, y, z }, radius = 300, strength = 30, dir = { 0, 0, 1 }, falloff = false, players = true }
  xmod.timer.after(15, function() P.field_remove(f) end)
  chat(id, "Zero gravity for 15 seconds where you aimed.")
end, "zero gravity zone")

xmod.cmd.say("/pmagnet", ACCESS, function(id)
  local x, y, z = aim_point(id, 600)
  local f = P.field{ type = "attract", origin = { x, y, z }, radius = 600, strength = 1500 }
  xmod.timer.after(8, function() P.field_remove(f); P.explode({ x, y, z }, 300, 25000) end)
  chat(id, "A magnet for 8 seconds... then it lets go.")
end, "magnet")

xmod.cmd.say("/pclear", ACCESS, function(id)
  for _, f in pairs(wind) do P.field_remove(f) end; wind = {}
  for _, list in pairs(owned) do for _, o in ipairs(list) do if o.remove then pcall(o.remove, o) end end end; owned = {}; cars = {}
  chat(0, "Physics objects removed by " .. xmod.player.name(id) .. ".")
end, "remove the demo objects")

xmod.cmd.say("/pstats", "", function(id)
  local s = P.stats(); local w = P.world()
  chat(id, string.format("bodies %d (awake %d), joints %d, vehicles %d | step %.2f ms (max %.2f) | map: %d triangles, %d brush entities",
    s.bodies, s.awake, s.joints, s.vehicles, s.step_ms, s.step_ms_max, w.triangles, w.brush_entities))
end, "physics stats")

xmod.on("client_disconnect", function(id)
  if wind[id] then P.field_remove(wind[id]); wind[id] = nil end
  for _, o in ipairs(owned[id] or {}) do if o.remove then pcall(o.remove, o) end end
  owned[id] = nil
end)
