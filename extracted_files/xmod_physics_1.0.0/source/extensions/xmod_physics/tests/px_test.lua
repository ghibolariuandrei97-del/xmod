-- px_test.lua - xmod_physics end-to-end test (driven by mock_px: real cs.so + xmod + xmod_physics + a generated map)
xmod.register("px_test", "1.0", "test")
local P = require("physics")
P.want("models/px_crate.mdl")
P.use_gibs("wood")

local pass, fail = 0, 0
local function ok(name, cond, detail)
  if cond then pass = pass + 1; xmod.log("PXT ok   " .. name)
  else fail = fail + 1; xmod.log("PXT FAIL " .. name .. (detail and ("  -- " .. tostring(detail)) or "")) end
end
local function near(a, b, tol) return a and b and math.abs(a - b) <= tol end
local function dist(a, b) return math.sqrt((a[1] - b[1]) ^ 2 + (a[2] - b[2]) ^ 2 + (a[3] - b[3]) ^ 2) end
local function f1(x) return string.format("%.1f", x or -9999) end
local S = {}            -- test state
local ev = {}           -- event counters
for _, n in ipairs({ "contact", "player_hit", "trigger", "shot", "explosion", "joint_break", "water", "vehicle", "removed", "ready" }) do
  ev[n] = 0; P.on(n, function(...) ev[n] = ev[n] + 1; S["last_" .. n] = { ... } end)
end
local function phase(n, fn) xmod.cmd.server("pxt_phase" .. n, function() local ok_, e = pcall(fn); if not ok_ then ok("phase " .. n .. " ran", false, e) end end) end

phase(1, function()
  local w = P.world()
  ok("world loaded", w.loaded, w.map)
  ok("world triangles (water/tool faces skipped)", w.triangles == 12, w.triangles)
  ok("brush entities -> kinematic bodies", w.brush_entities == 2, w.brush_entities)
  ok("ready event", ev.ready >= 1)
  S.boxA = P.box{ size = 32, origin = { 0, 0, 300 }, mass = 50 }
  ok("ghost box created", S.boxA and S.boxA:valid())
  S.crate = P.prop("models/px_crate.mdl", { 100, 0, 300 }, { mass = 40 })
  ok("model prop created with an entity", S.crate and S.crate:entity() > 0)
  S.ball = P.sphere{ radius = 10, origin = { -700, 0, 260 }, mass = 5, friction = 0.8 }
  local okc, err = pcall(P.prop, "models/not_precached.mdl", { 0, 0, 0 })
  ok("unprecached model refused (server safe)", not okc and tostring(err):find("precache"), err)
  local okb, errb = pcall(P.create, { shape = "banana", origin = { 0, 0, 0 } })
  ok("bad shape reports an error", not okb and tostring(errb):find("unknown shape"), errb)
end)

phase(2, function()
  local x, y, z = S.boxA:pos()
  ok("box falls and rests on the floor", near(z, 16, 2.5), f1(z))
  local p, yw, r = S.boxA:angles()
  ok("box rests flat", math.abs(p) < 3 and math.abs(r) < 3, f1(p) .. " " .. f1(r))
  local e = S.crate:entity()
  local ox, oy, oz = xmod.ent.get(e, "origin")
  ok("prop entity follows its body (model origin at its feet)", near(oz, 0, 2.5), f1(oz))
  ok("prop entity is solid", xmod.ent.get(e, "solid") == 2)
  local ax, ay, az = xmod.ent.get(e, "absmin")
  ok("prop bbox follows the body", near(az, 0, 3), f1(az))
  local bx = S.ball:pos()
  ok("ball rolled down the ramp", bx < -950, f1(bx))
  local r1 = P.raycast({ 0, 0, 500 }, { 0, 0, -10 })
  ok("raycast hits the box", r1 and r1.object == S.boxA and near(r1.pos[3], 32, 1.5), r1 and (tostring(r1.body) .. " z=" .. f1(r1.pos[3])))
  local r2 = P.raycast({ 400, 400, 100 }, { 400, 400, -10 })
  ok("raycast hits the world floor", r2 and r2.world and near(r2.pos[3], 0, 0.5) and near(r2.normal[3], 1, 0.01), r2 and f1(r2.pos[3]))
  local list = P.overlap({ 0, 0, 16 }, 40)
  local found = false; for _, b in ipairs(list) do if b == S.boxA then found = true end end
  ok("overlap finds the box", found)
  local sw = P.sweep({ -100, 0, 16 }, { 100, 0, 16 }, 4)
  ok("sphere sweep hits the box side", sw and sw.object == S.boxA and near(sw.pos[1], -16, 2), sw and f1(sw.pos[1]))
  S.maxz = 0
  S.boxA:push(0, 0, 500)
  xmod.timer.times(40, 0.05, function() local _, _, zz = S.boxA:pos(); if zz > S.maxz then S.maxz = zz end end)
end)

phase(3, function()
  ok("push throws the box up", S.maxz > 80, f1(S.maxz))
  local _, _, z = S.boxA:pos(); ok("and it lands again", near(z, 16, 3), f1(z))
  S.light = P.sphere{ radius = 12, origin = { 800, 0, 300 }, density = 200 }
  S.heavy = P.sphere{ radius = 8, origin = { 700, 100, 300 }, density = 4000 }
  S.light:on_water(function(b, inside) S.light_wet = inside end)
end)

phase(4, function()
  local _, _, lz = S.light:pos(); local _, _, hz = S.heavy:pos()
  ok("light ball floats on the water (surface z=128)", lz > 105 and lz < 150, f1(lz))
  ok("heavy ball sinks", hz < 20, f1(hz))
  ok("water event", S.light_wet == true and ev.water >= 1)
  ok("in_water()", P.in_water(800, 0, 50) and not P.in_water(0, 0, 50))
  -- joints
  S.pend = P.box{ size = 16, origin = { -300, 400, 400 }, mass = 10 }
  S.pj = P.ball(S.pend, nil, { -400, 400, 400 })
  S.rb = P.sphere{ radius = 6, origin = { -400, -400, 300 }, mass = 5 }
  S.rope = P.rope(S.rb, nil, { point = { -400, -400, 300 }, point2 = { -400, -400, 400 } })
  S.brk = P.box{ size = 24, origin = { 0, -400, 300 }, mass = 500 }
  S.bj = P.weld(S.brk, nil, { break_force = 1000 })
  local broke = false; S.bj:on_break(function() broke = true; S.broke = true end)
  -- hinge door with a motor
  S.door = P.box{ size = { 4, 64, 96 }, origin = { 1400, 0, 60 }, mass = 30, gravity = 0 }
  S.hj = P.hinge(S.door, nil, { 1400, -32, 60 }, { 0, 0, 1 }, { min = -90, max = 90 })
  S.hj:motor("velocity", 90, 5000)
end)

phase(5, function()
  local px, py, pz = S.pend:pos()
  ok("ball joint keeps its length (pendulum)", near(dist({ px, py, pz }, { -400, 400, 400 }), 100, 4), f1(dist({ px, py, pz }, { -400, 400, 400 })))
  local rx, ry, rz = S.rb:pos()
  ok("rope holds", dist({ rx, ry, rz }, { -400, -400, 400 }) < 104, f1(dist({ rx, ry, rz }, { -400, -400, 400 })))
  ok("overloaded weld breaks", S.broke == true and ev.joint_break >= 1)
  local _, _, bz = S.brk:pos(); ok("and the box falls", bz < 20, f1(bz))
  local hv = S.hj:value()
  ok("hinge motor turns the door to its limit", near(hv, 90, 6), f1(hv))
  -- brush entities
  S.wall = xmod.ent.find(0, "func_wall"); S.brkent = xmod.ent.find(0, "func_breakable")
  S.crate2 = P.from_entity(S.brkent, { mass = 30 })
  ok("func_breakable becomes a physics object", S.crate2 and S.crate2:valid())
  S.onwall = P.sphere{ radius = 8, origin = { -250, 0, 200 }, mass = 2 }
end)

phase(6, function()
  local ox, oy, oz = xmod.ent.get(S.brkent, "origin")
  ok("brush crate falls to the floor (origin -200)", near(oz, -200, 3), f1(oz))
  ok("brush crate keeps SOLID_BSP", xmod.ent.get(S.brkent, "solid") == 4)
  local _, _, z = S.onwall:pos()
  ok("ball rests on top of func_wall (kinematic brush)", near(z, 72, 2.5), f1(z))
  local n = 0
  xmod.timer.times(20, 0.05, function() n = n + 1; xmod.ent.set_origin(S.wall, 0, 0, n * 5) end)
end)

phase(7, function()
  local _, _, z = S.onwall:pos()
  ok("func_wall moving up carries the ball", near(z, 172, 4), f1(z))
  S.car = P.vehicle{ origin = { 0, 1200, 60 }, size = { 112, 56, 28 }, mass = 1200 }
  ok("vehicle created", S.car and S.car.v > 0)
  S.car:input(1, 0, 0, 0)
  S.car_x0 = S.car.body:pos()
end)

phase(8, function()
  local x = S.car.body:pos(); local sp = S.car:speed()
  ok("car drives forward", x - S.car_x0 > 150, f1(x - S.car_x0))
  ok("car has speed", sp > 100, f1(sp))
  local info = S.car:info()
  ok("vehicle info: 4 wheels touching the ground", info and #info.wheels == 4 and info.wheels[1].contact, info and #info.wheels)
  S.car:input(0, 0, 1, 1)
  -- player 2 gets in with +use (stop the car first)
  S.car.body:teleport({ S.car.body:pos() }, { 0, 0, 0 }, true)
  local cx, cy, cz = S.car.body:pos()
  xmod.player.set_origin(2, cx, cy - 90, 36)
  xmod.ent.set(2, "v_angle", 10, 90, 0)
  xmod.ent.set(2, "button", 0)
  xmod.timer.after(0.2, function() xmod.ent.set(2, "button", xmod.IN_USE) end)
  xmod.timer.after(0.5, function() S.drv = S.car:driver(); xmod.ent.set(2, "button", 0) end)
  xmod.timer.after(1.0, function() xmod.ent.set(2, "button", xmod.IN_USE) end)
  xmod.timer.after(1.3, function() S.drv_after = S.car:driver(); xmod.ent.set(2, "button", 0) end)
  -- hold
  xmod.player.set_origin(1, -600, -1200, 36); xmod.ent.set(1, "v_angle", 0, 90, 0)
  S.held = P.box{ size = 16, origin = { -600, -1100, 40 }, mass = 8 }
  S.held:hold(1, 80)
end)

phase(9, function()
  ok("player gets in the car with +use", S.drv == 2, S.drv)
  ok("and out again", S.drv_after == 0, S.drv_after)
  ok("vehicle events", ev.vehicle >= 2, ev.vehicle)
  local ex, ey, ez = xmod.player.origin(1); local vx, vy, vz = xmod.ent.get(1, "view_ofs")
  local t = { ex, ey + 80, ez + vz }
  local hx, hy, hz = S.held:com()
  ok("held object floats in front of the player", dist({ hx, hy, hz }, t) < 12, f1(dist({ hx, hy, hz }, t)))
  ok("holder()", S.held:holder() == 1)
  S.held:release(900)
  -- fields
  S.windball = P.sphere{ radius = 10, origin = { 1500, -1500, 10 }, mass = 5 }
  S.wind = P.field{ type = "wind", origin = { 1500, -1500, 0 }, radius = 600, strength = 600, dir = { 1, 0, 0 }, falloff = false }
  S.zeroball = P.sphere{ radius = 10, origin = { 1500, 1500, 10 }, mass = 5 }
  S.zerog = P.field{ type = "gravity", origin = { 1500, 1500, 0 }, radius = 300, strength = 60, dir = { 0, 0, 1 }, falloff = false }
end)

phase(10, function()
  local _, hy = S.held:pos(); ok("released object was thrown", hy > -1000, f1(hy))
  local wx = S.windball:pos(); ok("wind field pushes", wx > 1650, f1(wx))
  local _, _, gz = S.zeroball:pos(); ok("gravity field lifts", gz > 80, f1(gz))
  P.field_remove(S.wind); P.field_remove(S.zerog)
  -- bullets: the game plays the AK-47 fire event, the extension raycasts it
  xmod.player.set_origin(1, 0, -600, 36)
  S.target = P.box{ size = 32, origin = { 0, -300, 16 }, mass = 20 }
  S.shot_ok = false
  S.target:on_shot(function(b, p, w) S.shot_ok = (p == 1 and w == "ak47") end)
  xmod.timer.after(0.3, function()
    local ex, ey, ez = xmod.player.origin(1); local _, _, vz = xmod.ent.get(1, "view_ofs")
    local pitch = math.deg(math.atan((ez + vz) - 16, 300))
    xmod.ent.set(1, "v_angle", pitch, 90, 0); xmod.ent.set(1, "punchangle", 0, 0, 0)
    xmod.exec("pxt_shoot_ak 1\n")
  end)
  -- explosion
  S.e1 = P.box{ size = 24, origin = { 1000, -1000, 12 }, mass = 20 }
  S.e2 = P.box{ size = 24, origin = { 1080, -1000, 12 }, mass = 20 }
  xmod.timer.after(0.5, function() xmod.exec("pxt_explosion 1040 -1000 2\n") end)
  -- a breakable crate shot to pieces
  S.bcrate = P.prop("models/px_crate.mdl", { 300, -600, 0 }, { mass = 20 })
  P.breakable(S.bcrate, { health = 30, material = "wood", pieces = 4 })
  xmod.timer.after(1.0, function()
    xmod.player.set_origin(1, 300, -900, 36)
    local _, _, ez = xmod.player.origin(1); local _, _, vz = xmod.ent.get(1, "view_ofs")
    xmod.ent.set(1, "v_angle", math.deg(math.atan(ez + vz - 16, 300)), 90, 0)
    xmod.exec("pxt_shoot_ak 1\n")
  end)
end)

phase(11, function()
  ok("bullet hit event (player, weapon)", S.shot_ok and ev.shot >= 1, ev.shot)
  local _, ty = S.target:pos(); ok("bullet pushes the box", ty > -295, f1(ty))
  ok("explosion event", ev.explosion >= 1 and S.last_explosion and S.last_explosion[2] >= 2, S.last_explosion and S.last_explosion[2])
  local x1 = S.e1:pos(); local x2 = S.e2:pos()
  ok("explosion throws both boxes apart", x1 < 990 and x2 > 1090, f1(x1) .. " " .. f1(x2))
  ok("breakable crate shattered", not S.bcrate:valid())
  -- players push solid props (player 2 walks forward into a crate)
  xmod.player.set_origin(2, -1500, 0, 36); xmod.ent.set(2, "v_angle", 0, 90, 0)
  S.pushme = P.prop("models/px_crate.mdl", { -1500, 36, 0 }, { mass = 60 })
  xmod.timer.after(0.1, function() xmod.ent.set(2, "button", xmod.IN_FORWARD) end)
  -- the mock engine does not move players: walk player 2 behind the crate like the real game would
  xmod.timer.times(50, 0.05, function() local _, cy = S.pushme:pos(); xmod.player.set_origin(2, -1500, cy - 16 - 16 - 2, 36) end)
  -- props knocked by a player's body (debris kicked away)
  local ox, oy, oz = xmod.player.origin(1)
  S.kick = P.sphere{ radius = 4, origin = { ox + 40, oy, 6 }, mass = 1, layer = "debris" }
  S.kick_x0 = ox + 40
  xmod.timer.times(20, 0.05, function(n) local x, y, z = xmod.player.origin(1); xmod.player.set_origin(1, x + 6, y, z) end)
  -- chain
  S.chain = P.chain{ from = { -1200, -800, 300 }, segments = 6, length = 120 }
end)

phase(12, function()
  local _, py = S.pushme:pos(); ok("player walking into a crate pushes it", py > 70, f1(py))
  xmod.ent.set(2, "button", 0)
  local kx = S.kick:pos(); local ox = xmod.player.origin(1)
  ok("a walking player kicks debris ahead", kx - S.kick_x0 > 60 and kx > ox + 15, f1(kx - S.kick_x0) .. " ahead " .. f1(kx - ox))
  local last = S.chain.links[#S.chain.links]; local lx, ly, lz = last:pos()
  ok("chain hangs", near(lz, 180, 12), f1(lz))
  -- a prop pushed into a player stops being solid for the engine until he is out (he can never get stuck)
  local ax, ay, az = xmod.player.origin(1)
  S.ghost = P.prop("models/px_crate.mdl", { ax + 20, ay, az - 36 }, { mass = 5, gravity = 0 })
  xmod.timer.after(0.2, function() S.ghost_solid = xmod.ent.get(S.ghost:entity(), "solid"); xmod.player.set_origin(1, ax - 400, ay, az) end)
  xmod.timer.after(0.6, function() S.ghost_solid2 = xmod.ent.get(S.ghost:entity(), "solid") end)
  P.draw(S.boxA)
  -- removal
  local e = S.crate:entity(); S.crate:remove()
  ok("remove() deletes the entity too", not xmod.ent.valid(e))
  local e2 = S.pushme:entity(); xmod.ent.remove(e2)
  S.rm_h = S.pushme.h
  -- stress: 200 boxes
  S.many = {}
  for i = 1, 200 do
    local gx, gy = (i % 20) * 40 - 400, (i // 20) * 40 + 1600
    S.many[i] = P.box{ size = 24, origin = { gx, gy, 100 + (i % 7) * 30 }, mass = 10, angles = { i * 7, i * 13, 0 } }
  end
  P.stats(true)
end)

phase(13, function()
  ok("overlapping prop is not solid while the player is inside", S.ghost_solid == 0, S.ghost_solid)
  ok("and solid again once he left", S.ghost_solid2 == 2, S.ghost_solid2)
  ok("removed entity -> body removed + event", ev.removed >= 1 and not xmod.physics.valid(S.rm_h))
  local valid, nan, sumz = 0, 0, 0
  for _, b in ipairs(S.many) do
    if b:valid() then valid = valid + 1; local x, y, z = b:pos(); if z ~= z or x ~= x then nan = nan + 1 else sumz = sumz + z end end
  end
  ok("stress: 200 bodies alive", valid == 200, valid)
  ok("stress: no NaN", nan == 0, nan)
  ok("stress: they settled", sumz / 200 < 60, f1(sumz / 200))
  local st = P.stats()
  xmod.log(string.format("PXT stats: bodies %d awake %d joints %d step %.3f ms (max %.3f) steps %d", st.bodies, st.awake, st.joints, st.step_ms, st.step_ms_max, st.steps))
  ok("stress: step time sane", st.step_ms < 8, st.step_ms)
  local n = P.clear()
  ok("clear() removes props", n > 200 and P.stats().props == 0, n)
end)

xmod.cmd.server("pxt_report", function()
  xmod.log(string.format("PX TEST DONE: %d passed, %d failed", pass, fail))
end)
