-- xmod_physics 1.0 - real rigid-body physics for Counter-Strike 1.6 (Jolt Physics inside the server):  local P = require("physics")
-- Needs the xmod_physics extension (dlls/xmod_physics_mm*.so|dll, namespace xmod.physics).
--
--   P.box / sphere / capsule / cylinder / hull / prop / create   physics objects (with or without a model)
--   P.from_entity(ent)          any map entity (func_breakable crate, func_wall, a studio model) becomes a real object
--   body:impulse / push / force / torque / teleport / move / set / hold / ...   (see the Body section)
--   P.joint / weld / hinge / ball / slider / rope / spring / cone   joints (motors, limits, breakable)
--   P.chain{}                   a hanging chain / rope made of linked pieces, drawn with a beam
--   P.vehicle{}                 a drivable car (players get in with +use, W/S/A/D to drive, jump = handbrake)
--   P.breakable(body, {})       health, gibs, impact damage, shatter
--   P.gravgun{}                 a gravity gun on the knife (right click grab/drop, left click throw)
--   P.raycast / sweep / overlap / explode / field / in_water / world / stats
--   events: P.on("contact"|"player_hit"|"trigger"|"shot"|"explosion"|"joint_break"|"water"|"vehicle"|"removed"|"ready", fn)
-- Units: game units (inches), seconds, kilograms, degrees.  Vectors: {x,y,z}, {x=,y=,z=} or three numbers.
local M = { version = "1.0.0" }
local N = xmod.physics
if not N then
  error("physics: the xmod_physics extension is not loaded. Add it to addons/metamod/plugins.ini AFTER xmod "
     .. "(linux addons/xmod/dlls/xmod_physics_mm_i386.so, windows addons/xmod/dlls/xmod_physics_mm.dll) and keep configs/extensions-physics.ini", 2)
end
M.native = N
local X = xmod
local unpack = table.unpack

-- xmod loads scripts before Metamod attaches the extensions: nothing may call xmod.physics.* while scripts load.
local native_ok, pending = false, {}
local function ready() if not native_ok then native_ok = pcall(function() return N.version() end) end return native_ok end
local function flush() if not ready() then return end local p = pending; pending = {} for _, f in ipairs(p) do local ok, e = pcall(f); if not ok then X.error("[physics] " .. tostring(e)) end end end
local function when_ready(fn) if ready() then fn() else pending[#pending + 1] = fn end end
M.ready, M.when_ready = ready, when_ready
X.on("precache", flush, 1000); X.on("init", flush, 1000)
-- `xmod reload` restarts every script: the objects the old scripts made are gone from Lua, so remove them from the world too
if ready() then local n = N.clear(); if n > 0 then X.log("[physics] removed " .. n .. " objects left by the previous scripts (xmod reload)") end end

local function safe(where, fn, ...)
  if not fn then return end
  local r = table.pack(xpcall(fn, function(e) return debug.traceback(tostring(e), 2) end, ...))
  if not r[1] then X.error("[physics] error in " .. where .. ": " .. tostring(r[2])); return end
  return unpack(r, 2, r.n)
end

-- ------------------------------------------------------------------------------------------------ vectors
local function vec(a, b, c)
  if type(a) == "table" then
    if a.x then return a.x, a.y, a.z end
    return a[1] or 0, a[2] or 0, a[3] or 0
  end
  return a or 0, b or 0, c or 0
end
M.vec = vec
local function v3(t) local x, y, z = vec(t); return { x, y, z } end
local function len(x, y, z) return math.sqrt(x * x + y * y + z * z) end
local function norm(x, y, z) local l = len(x, y, z); if l < 1e-6 then return 0, 0, 0 end return x / l, y / l, z / l end
local function angle_vectors(p, y, r)
  local d = math.pi / 180; local sp, cp, sy, cy = math.sin(p * d), math.cos(p * d), math.sin(y * d), math.cos(y * d)
  return cp * cy, cp * sy, -sp
end
M.util = { vec = vec, len = len, norm = norm, forward = angle_vectors }
local function eye(id)
  local ox, oy, oz = X.player.origin(id)
  local vx, vy, vz = X.ent.get(id, "view_ofs")
  return ox + vx, oy + vy, oz + vz
end
local function aim(id) local p, y = X.ent.get(id, "v_angle"); return angle_vectors(p, y, 0) end
M.util.eye, M.util.aim = eye, aim

-- ------------------------------------------------------------------------------------------------ precache
local precached = {}
function M.precache(model)
  if precached[model] then return precached[model] end
  local idx = X.precache.model(model)
  if idx and idx > 0 then precached[model] = idx; when_ready(function() N.note_precache(model) end) end
  return idx
end
local sprite_beam = 0
X.on("precache", function() sprite_beam = X.precache.model("sprites/laserbeam.spr") or 0; precached = {} ; for m in pairs(M._want or {}) do M.precache(m) end end, 900)
M._want = {}
-- ask for a model to be precached at the next precache (use it at plugin top level)
function M.want(model) M._want[model] = true end

-- ------------------------------------------------------------------------------------------------ bodies
local Body = {}; Body.__index = Body
M.Body = Body
local objects = {}          -- handle -> Body
local function wrap(h)
  if not h or h == 0 then return nil end
  local b = objects[h]; if b then return b end
  b = setmetatable({ h = h, data = {}, _contact = nil }, Body); objects[h] = b; return b
end
M.wrap = wrap
local function H(x) if type(x) == "table" then return x.h or 0 end return x or 0 end
M.handle = H
local function opts_fix(o)
  -- accept vectors in any form + Body objects for joint bodies
  local t = {}
  for k, v in pairs(o) do
    if type(v) == "table" and getmetatable(v) == Body then t[k] = v.h
    elseif type(v) == "table" and (k == "origin" or k == "angles" or k == "velocity" or k == "avelocity" or k == "size" or k == "half" or k == "offset"
        or k == "rotation" or k == "mins" or k == "maxs" or k == "point" or k == "point2" or k == "axis" or k == "visual_offset" or k == "rendercolor" or k == "seat" or k == "dir") then t[k] = v3(v)
    else t[k] = v end
  end
  return t
end
M._fix = opts_fix

--- P.create{ shape="box", size=32, origin={x,y,z}, model="models/x.mdl", mass=50, ... } -> Body
function M.create(o) return wrap(N.create(opts_fix(o))) end
function M.box(o) o.shape = o.shape or "box"; return M.create(o) end
function M.sphere(o) o.shape = "sphere"; return M.create(o) end
function M.capsule(o) o.shape = "capsule"; return M.create(o) end
function M.cylinder(o) o.shape = "cylinder"; return M.create(o) end
function M.hull(o) o.shape = "hull"; return M.create(o) end
--- P.prop("models/x.mdl", origin, {options}) - a model with a box fitted to it
function M.prop(model, origin, o) o = o or {}; o.model = model; o.origin = origin; return M.create(o) end
function M.from_entity(ent, o) return wrap(N.from_entity(ent, o and opts_fix(o) or nil)) end
function M.get(h) if type(h) == "table" then return h end if N.valid(h) then return wrap(h) end end
function M.of_entity(ent) local h = N.body(ent); if h and h ~= 0 then return wrap(h) end end
function M.list() local out = {} for _, h in ipairs(N.list()) do out[#out + 1] = wrap(h) end return out end

function Body:valid() return N.valid(self.h) end
function Body:entity() return N.entity(self.h) end
function Body:pos() return unpack(N.pos(self.h)) end
function Body:angles() return unpack(N.angles(self.h)) end
function Body:velocity() return unpack(N.velocity(self.h)) end
function Body:avelocity() return unpack(N.avelocity(self.h)) end
function Body:com() return unpack(N.com(self.h)) end
function Body:speed() return len(self:velocity()) end
function Body:info() return N.info(self.h) end
function Body:mass() local i = N.info(self.h); return i and i.mass or 0 end
--- teleport(origin [, angles [, stop]])
function Body:teleport(o, a, stop)
  local x, y, z = vec(o); local p, yw, r
  if a then p, yw, r = vec(a) end
  N.teleport(self.h, x, y, z, p, yw, r, stop and true or nil); return self
end
function Body:set_velocity(a, b, c) N.set_velocity(self.h, vec(a, b, c)); return self end
function Body:set_avelocity(a, b, c) N.set_avelocity(self.h, vec(a, b, c)); return self end
--- kinematic bodies: move smoothly to a target (they push dynamic bodies on the way)
function Body:move(o, a) local x, y, z = vec(o); if a then local p, yw, r = vec(a); N.move(self.h, x, y, z, p, yw, r) else N.move(self.h, x, y, z) end return self end
--- impulse(vec [, at_point]) kg*units/s ; push(vec) = velocity change ; force(vec [, at]) for one step ; torque(vec)
function Body:impulse(v, at) local x, y, z = vec(v); if at then local a, b, c = vec(at); N.impulse(self.h, x, y, z, a, b, c) else N.impulse(self.h, x, y, z) end return self end
function Body:push(a, b, c) N.push(self.h, vec(a, b, c)); return self end
function Body:force(v, at) local x, y, z = vec(v); if at then local a, b, c = vec(at); N.force(self.h, x, y, z, a, b, c) else N.force(self.h, x, y, z) end return self end
function Body:torque(a, b, c) N.torque(self.h, vec(a, b, c)); return self end
function Body:spin(a, b, c) N.angular_impulse(self.h, vec(a, b, c)); return self end
function Body:wake() N.wake(self.h); return self end
function Body:sleep() N.sleep(self.h); return self end
function Body:enable(on, hide) N.enable(self.h, on ~= false, hide); return self end
--- set("friction"|"restitution"|"gravity"|"damping"|"angular_damping"|"mass"|"max_speed"|"motion"|"layer"|"group"|"contact"|"buoyancy"|"solid"..., value)
function Body:set(k, v)
  if k == "visual_offset" then v = v3(v) end
  N.set(self.h, k, v); return self
end
function Body:shape(o) N.shape(self.h, opts_fix(o)); return self end
function Body:no_collide(other, on) N.no_collide(self.h, H(other), on ~= false); return self end
function Body:remove(keep_entity) if N.valid(self.h) then N.remove(self.h, keep_entity) end objects[self.h] = nil end
--- hold(player [, distance=80 [, strength=1]]) : the body floats in front of the player's eyes
function Body:hold(player, dist, strength) N.hold(self.h, player, dist or 80, strength or 1); return self end
function Body:release(throw_speed) return N.release(self.h, throw_speed or 0) end
function Body:holder() return N.holder(self.h) end
function Body:on_contact(fn, min_speed) self._contact = fn; N.set(self.h, "contact", fn and (min_speed or 100) or false); return self end
function Body:on_water(fn) self._water = fn; return self end
function Body:on_removed(fn) self._removed = fn; return self end
function Body:on_shot(fn) self._shot = fn; return self end
function Body:joint(other, o) o = o or {}; o.a = self.h; o.b = H(other); return M.joint(o) end
Body.__tostring = function(b) return "physics.Body(" .. b.h .. ")" end

-- ------------------------------------------------------------------------------------------------ joints
local Joint = {}; Joint.__index = Joint
M.Joint = Joint
local joints = {}
local function jwrap(j) if not j or j == 0 then return nil end local o = joints[j]; if o then return o end o = setmetatable({ j = j, data = {} }, Joint); joints[j] = o; return o end
--- P.joint{ type="hinge", a=body, b=body|nil(world), point={}, axis={}, min=, max=, motor=, break_force=, collide=false }
function M.joint(o) return jwrap(N.joint(opts_fix(o))) end
function M.weld(a, b, o) o = o or {}; o.type = "fixed"; o.a = a; o.b = b; return M.joint(o) end
function M.ball(a, b, point, o) o = o or {}; o.type = "point"; o.a = a; o.b = b; o.point = point; return M.joint(o) end
function M.hinge(a, b, point, axis, o) o = o or {}; o.type = "hinge"; o.a = a; o.b = b; o.point = point; o.axis = axis or { 0, 0, 1 }; return M.joint(o) end
function M.slider(a, b, axis, o) o = o or {}; o.type = "slider"; o.a = a; o.b = b; o.axis = axis or { 1, 0, 0 }; return M.joint(o) end
function M.rope(a, b, o) o = o or {}; o.type = "rope"; o.a = a; o.b = b; return M.joint(o) end
function M.spring(a, b, o) o = o or {}; o.type = "spring"; o.a = a; o.b = b; return M.joint(o) end
function M.cone(a, b, point, axis, angle, o) o = o or {}; o.type = "cone"; o.a = a; o.b = b; o.point = point; o.axis = axis; o.angle = angle; return M.joint(o) end
function Joint:valid() return N.joint_valid(self.j) end
function Joint:remove() if N.joint_valid(self.j) then N.joint_remove(self.j) end joints[self.j] = nil end
--- motor("velocity"|"position"|"off", target (deg/s, deg, units/s, units), max_force)
function Joint:motor(mode, target, max_force) N.joint_motor(self.j, mode, target or 0, max_force or 0); return self end
function Joint:limits(mn, mx) N.joint_limits(self.j, mn, mx); return self end
function Joint:info() return N.joint_info(self.j) end
function Joint:value() local i = N.joint_info(self.j); return i and i.value or 0 end
function Joint:on_break(fn) self._break = fn; return self end

-- ------------------------------------------------------------------------------------------------ queries
--- P.raycast(from, to [, {ignore=body, world=true, bodies=true}]) -> {body=Body|nil, entity, world, pos={}, normal={}, fraction} | nil
function M.raycast(from, to, o)
  local a, b, c = vec(from); local d, e, f = vec(to)
  if o and o.ignore then o = opts_fix(o) end
  local r = N.raycast(a, b, c, d, e, f, o); if not r then return nil end
  if r.body and r.body > 0 then r.object = wrap(r.body) end
  return r
end
function M.sweep(from, to, radius, o)
  local a, b, c = vec(from); local d, e, f = vec(to)
  local r = N.sweep(a, b, c, d, e, f, radius or 8, o and opts_fix(o) or nil); if not r then return nil end
  if r.body and r.body > 0 then r.object = wrap(r.body) end
  return r
end
--- what the player is looking at (physics objects and world), up to `range` units
function M.aim(id, range)
  local ex, ey, ez = eye(id); local fx, fy, fz = aim(id); range = range or 4096
  return M.raycast({ ex, ey, ez }, { ex + fx * range, ey + fy * range, ez + fz * range })
end
function M.overlap(center, radius) local x, y, z = vec(center); local out = {} for _, h in ipairs(N.overlap_sphere(x, y, z, radius)) do out[#out + 1] = wrap(h) end return out end
function M.overlap_box(center, half, angles)
  local x, y, z = vec(center); local a, b, c = vec(half); local out = {}
  local list = angles and N.overlap_box(x, y, z, a, b, c, vec(angles)) or N.overlap_box(x, y, z, a, b, c)
  for _, h in ipairs(list) do out[#out + 1] = wrap(h) end return out
end
--- P.explode(origin, radius=256, impulse=20000 [, {up=0.3, falloff=true, los=true}]) -> number of bodies thrown
function M.explode(o, radius, force, opts) local x, y, z = vec(o); return N.explode(x, y, z, radius or 256, force or 20000, opts) end
--- force fields: P.field{type="wind"|"attract"|"repel"|"vortex"|"gravity", origin=, radius=, strength=, dir=, falloff=true, players=false} -> id
function M.field(o) return N.field(opts_fix(o)) end
function M.field_remove(id) return N.field_remove(id) end
function M.field_move(id, o, strength) local x, y, z = vec(o); return N.field_move(id, x, y, z, strength) end
function M.in_water(a, b, c) return N.in_water(vec(a, b, c)) end
function M.world() return N.world() end
function M.stats(reset) return N.stats(reset) end
function M.gravity(g) return N.gravity(g) end
function M.clear() objects = {}; joints = {}; return N.clear() end

-- ------------------------------------------------------------------------------------------------ events
local listeners = {}
--- P.on(name, fn): contact(a, b, speed, pos, normal, began) player_hit(player, body, speed, pos) trigger(sensor, other, entity, entered)
---   shot(player, body, weapon, pos, dir) explosion(pos, count) joint_break(joint, a, b) water(body, inside) vehicle(vehicle, player, entered)
---   removed(body, entity) hold_lost(body, player) ready(triangles, brush_entities)
function M.on(name, fn) listeners[name] = listeners[name] or {}; table.insert(listeners[name], fn); return fn end
function M.off(name, fn) local l = listeners[name]; if not l then return end for i = #l, 1, -1 do if l[i] == fn then table.remove(l, i) end end end
local function fire(name, ...) local l = listeners[name]; if not l then return end for _, fn in ipairs(l) do safe(name, fn, ...) end end
M._fire = fire
X.on("physics:contact", function(a, b, speed, x, y, z, nx, ny, nz, began)
  local A, B = objects[a], objects[b]; local pos, n = { x, y, z }, { nx, ny, nz }
  if A and A._contact then safe("contact", A._contact, A, B or b, speed, pos, n, began) end
  if B and B._contact then safe("contact", B._contact, B, A or a, speed, pos, n, began) end
  fire("contact", A or a, B or b, speed, pos, n, began)
end)
X.on("physics:player_hit", function(p, b, speed, x, y, z) fire("player_hit", p, objects[b] or wrap(b), speed, { x, y, z }) end)
X.on("physics:trigger", function(s, o, ent, entered) fire("trigger", objects[s] or wrap(s), objects[o] or o, ent, entered) end)
X.on("physics:shot", function(p, b, w, x, y, z, dx, dy, dz)
  local B = objects[b] or wrap(b); local pos, dir = { x, y, z }, { dx, dy, dz }
  if B and B._shot then safe("shot", B._shot, B, p, w, pos, dir) end
  fire("shot", p, B, w, pos, dir)
end)
X.on("physics:explosion", function(x, y, z, n) fire("explosion", { x, y, z }, n) end)
X.on("physics:joint_break", function(j, a, b)
  local J = joints[j]; if J and J._break then safe("joint_break", J._break, J, objects[a], objects[b]) end
  joints[j] = nil; fire("joint_break", J or j, objects[a] or a, objects[b] or b)
end)
X.on("physics:water", function(b, inside) local B = objects[b]; if B and B._water then safe("water", B._water, B, inside) end fire("water", B or b, inside) end)
X.on("physics:vehicle", function(v, p, entered) fire("vehicle", M._cars[v] or v, p, entered) end)
X.on("physics:removed", function(b, ent) local B = objects[b]; if B and B._removed then safe("removed", B._removed, B, ent) end objects[b] = nil; fire("removed", B or b, ent) end)
X.on("physics:hold_lost", function(b, p) fire("hold_lost", objects[b] or b, p) end)
X.on("physics:ready", function(t, n) fire("ready", t, n) end)
X.on("map_end", function() objects = {}; joints = {}; M._cars = {}; M._chains = {} end)

-- ------------------------------------------------------------------------------------------------ vehicles
local Car = {}; Car.__index = Car
M.Car = Car
M._cars = {}
--- P.vehicle{ origin=, angles=, model=, size={length,width,height}, mass=1200, wheel_radius=14, wheel_model=, torque=500,
---            wheels={...} (optional: {pos={x,y,z}, steer=, drive=, handbrake=}), seat={x,y,z}, use_key=true } -> Car
function M.vehicle(o)
  local L, W, Hh = vec(o.size or { 112, 56, 28 })
  local r = o.wheel_radius or 14
  local body = M.create({ shape = o.shape or "box", size = { L, W, Hh }, origin = o.origin, angles = o.angles, model = o.model,
    mass = o.mass or 1200, friction = 0.4, solid = o.solid or "bbox", buoyancy = o.buoyancy or 0.6, layer = "prop", damping = 0.05,
    angular_damping = 0.2, offset = o.offset, visual_offset = o.visual_offset, precached = o.precached, classname = o.classname or "phys_vehicle" })
  local wheels = o.wheels
  if not wheels then
    local fx, fy, fz = L * 0.36, W * 0.5 - 2, -Hh * 0.5
    wheels = { { pos = { fx, fy, fz }, steer = true }, { pos = { fx, -fy, fz }, steer = true },
               { pos = { -fx, fy, fz }, handbrake = true }, { pos = { -fx, -fy, fz }, handbrake = true } }
  end
  local ws = {}
  for i, w in ipairs(wheels) do ws[i] = opts_fix(w) end
  local v = N.vehicle({ body = body.h, wheels = ws, wheel_radius = r, wheel_width = o.wheel_width or 8, torque = o.torque or 500,
    max_rpm = o.max_rpm, brake = o.brake, handbrake = o.handbrake, gears = o.gears, four_wd = o.four_wd, max_steer = o.max_steer or 32,
    suspension_min = o.suspension_min or 2, suspension_max = o.suspension_max or 10, suspension_hz = o.suspension_hz or 1.6, suspension_damping = o.suspension_damping or 0.5,
    seat = v3(o.seat or { -8, 12, Hh * 0.5 + 4 }), use_key = o.use_key ~= false, wheel_model = o.wheel_model, precached = o.precached, max_tilt = o.max_tilt })
  local car = setmetatable({ v = v, body = body, data = {} }, Car)
  M._cars[v] = car
  return car
end
function Car:driver() return N.vehicle_driver(self.v) end
function Car:enter(player) return N.vehicle_driver(self.v, player) end
function Car:exit() return N.vehicle_driver(self.v, 0) end
function Car:input(fwd, right, brake, handbrake) return N.vehicle_input(self.v, fwd or 0, right or 0, brake or 0, handbrake or 0) end
function Car:info() return N.vehicle_info(self.v) end
function Car:speed() local i = N.vehicle_info(self.v); return i and i.speed or 0 end
function Car:remove() if N.joint_valid(self.v) then N.joint_remove(self.v) end self.body:remove(); M._cars[self.v] = nil end
-- speedometer for drivers (2x per second)
X.timer.every(0.25, function()
  if not ready() then return end
  for v, car in pairs(M._cars) do
    local info = N.vehicle_info(v)
    if info and info.driver and info.driver > 0 and X.player.connected(info.driver) then
      local kmh = math.abs(info.speed) * 0.0254 * 3.6
      X.msg.hud(info.driver, string.format("%d km/h   gear %d   %d rpm\n[W/S] gas/brake  [A/D] steer  [jump] handbrake  [E] get out", math.floor(kmh + 0.5), info.gear, math.floor(info.rpm)),
        { r = 80, g = 200, b = 255, x = -1, y = 0.8, hold = 0.35, fadein = 0, fadeout = 0, channel = 4 })
    end
  end
end)

-- ------------------------------------------------------------------------------------------------ chains (rope you can see)
M._chains = {}
--- P.chain{ from=body|{x,y,z}, to=body|{x,y,z}|nil, segments=10, length=, radius=2, mass=2, color={200,200,200}, width=8 } -> chain
---   hangs from `from` (a body or a fixed point in the world); `to` (optional) is attached to the last link.
function M.chain(o)
  local fromb = type(o.from) == "table" and getmetatable(o.from) == Body and o.from or nil
  local ax, ay, az; if fromb then ax, ay, az = fromb:pos() else ax, ay, az = vec(o.from) end
  local tob = type(o.to) == "table" and getmetatable(o.to) == Body and o.to or nil
  local bx, by, bz
  if tob then bx, by, bz = tob:pos() elseif o.to then bx, by, bz = vec(o.to) else bx, by, bz = ax, ay, az - (o.length or 160) end
  local n = math.max(2, math.min(40, o.segments or 10))
  local links, prev = {}, fromb
  local px_, py_, pz_ = ax, ay, az
  for i = 1, n do
    local t = i / n
    local x, y, z = ax + (bx - ax) * t, ay + (by - ay) * t, az + (bz - az) * t
    local cx, cy, cz = (px_ + x) * 0.5, (py_ + y) * 0.5, (pz_ + z) * 0.5
    local link = M.create({ shape = "sphere", radius = o.radius or 2, origin = { cx, cy, cz }, mass = o.mass or 2, layer = "debris", group = o.group or 777,
      damping = 0.2, angular_damping = 0.5, buoyancy = 0 })
    M.joint({ type = "point", a = link, b = prev, point = { px_, py_, pz_ }, break_force = o.break_force })
    links[#links + 1] = link; prev = link; px_, py_, pz_ = x, y, z
  end
  if tob then M.joint({ type = "point", a = tob, b = prev, point = { bx, by, bz }, break_force = o.break_force }) end
  local ch = { links = links, from = fromb or { ax, ay, az }, to = tob, color = o.color or { 200, 200, 200 }, width = o.width or 8 }
  function ch.remove() for _, l in ipairs(ch.links) do l:remove() end for i, c in ipairs(M._chains) do if c == ch then table.remove(M._chains, i) break end end end
  M._chains[#M._chains + 1] = ch
  return ch
end
local function beam(x1, y1, z1, x2, y2, z2, col, width)
  if sprite_beam <= 0 then return end
  X.msg.begin(X.msg.BROADCAST, 23)
  X.msg.byte(0); X.msg.coord(x1); X.msg.coord(y1); X.msg.coord(z1); X.msg.coord(x2); X.msg.coord(y2); X.msg.coord(z2)
  X.msg.short(sprite_beam); X.msg.byte(0); X.msg.byte(0); X.msg.byte(2); X.msg.byte(width); X.msg.byte(0)
  X.msg.byte(col[1]); X.msg.byte(col[2]); X.msg.byte(col[3]); X.msg.byte(255); X.msg.byte(0)
  X.msg.finish()
end
X.timer.every(0.15, function()
  if #M._chains == 0 or not ready() then return end
  for _, ch in ipairs(M._chains) do
    local x, y, z
    if getmetatable(ch.from) == Body then if not ch.from:valid() then goto next end x, y, z = ch.from:pos() else x, y, z = vec(ch.from) end
    for _, l in ipairs(ch.links) do
      if not l:valid() then break end
      local a, b, c = l:pos(); beam(x, y, z, a, b, c, ch.color, ch.width); x, y, z = a, b, c
    end
    ::next::
  end
end)

--- P.draw(body [, {r,g,b} [, seconds=0.2]]) : draws the body's box (world bounds) with beams - for invisible bodies / debugging
function M.draw(body, col, life)
  local i = N.info(H(body)); if not i then return end
  col = col or { 0, 255, 120 }; local l = math.max(1, math.floor((life or 0.2) * 10))
  local a, b = i.mins, i.maxs
  local c = { { a[1], a[2], a[3] }, { b[1], a[2], a[3] }, { b[1], b[2], a[3] }, { a[1], b[2], a[3] }, { a[1], a[2], b[3] }, { b[1], a[2], b[3] }, { b[1], b[2], b[3] }, { a[1], b[2], b[3] } }
  local e = { { 1, 2 }, { 2, 3 }, { 3, 4 }, { 4, 1 }, { 5, 6 }, { 6, 7 }, { 7, 8 }, { 8, 5 }, { 1, 5 }, { 2, 6 }, { 3, 7 }, { 4, 8 } }
  if sprite_beam <= 0 then return end
  for _, k in ipairs(e) do
    local p, q = c[k[1]], c[k[2]]
    X.msg.begin(X.msg.BROADCAST, 23); X.msg.byte(0)
    X.msg.coord(p[1]); X.msg.coord(p[2]); X.msg.coord(p[3]); X.msg.coord(q[1]); X.msg.coord(q[2]); X.msg.coord(q[3])
    X.msg.short(sprite_beam); X.msg.byte(0); X.msg.byte(0); X.msg.byte(l); X.msg.byte(4); X.msg.byte(0)
    X.msg.byte(col[1]); X.msg.byte(col[2]); X.msg.byte(col[3]); X.msg.byte(200); X.msg.byte(0); X.msg.finish()
  end
end

-- ------------------------------------------------------------------------------------------------ breakables
local GIBS = {
  wood = { model = "models/woodgibs.mdl", sound = "debris/bustcrate1.wav", parts = 3 },
  metal = { model = "models/metalplategibs.mdl", sound = "debris/bustmetal1.wav", parts = 13 },
  glass = { model = "models/glassgibs.mdl", sound = "debris/bustglass1.wav", parts = 8 },
  concrete = { model = "models/cindergibs.mdl", sound = "debris/bustconcrete1.wav", parts = 9 },
  computer = { model = "models/computergibs.mdl", sound = "debris/bustmetal2.wav", parts = 15 },
}
M.GIBS = GIBS
--- call at plugin top level for the materials you use: P.use_gibs("wood", "metal")
function M.use_gibs(...)
  for _, k in ipairs({ ... }) do local g = GIBS[k]; if g then M.want(g.model); M._sounds = M._sounds or {}; M._sounds[g.sound] = true end end
end
X.on("precache", function() for s in pairs(M._sounds or {}) do X.precache.sound(s) end end, 899)
local WDMG = { knife = 30, glock18 = 25, usp = 34, p228 = 32, deagle = 54, fiveseven = 20, elite = 36, mac10 = 29, tmp = 20, mp5 = 26, ump45 = 30, p90 = 21,
  galil = 30, famas = 30, ak47 = 36, m4a1 = 32, sg552 = 33, aug = 32, scout = 75, awp = 115, g3sg1 = 80, sg550 = 70, m249 = 32, m3 = 120, xm1014 = 100 }
M.WEAPON_DAMAGE = WDMG
local breakables = {}
--- P.breakable(body, { health=100, material="wood"|"metal"|"glass"|"concrete"|"computer", pieces=6, impact=true, impact_speed=500,
---                     explosions=true, on_break=fn(body, attacker) })
function M.breakable(body, o)
  o = o or {}
  local st = { hp = o.health or 100, max = o.health or 100, mat = GIBS[o.material or "wood"], pieces = o.pieces or 6, on_break = o.on_break,
    impact = o.impact ~= false, explosions = o.explosions ~= false, life = o.gib_life or 6 }
  breakables[body.h] = st
  if st.impact then body:on_contact(function(self, other, speed) if speed > (o.impact_speed or 500) then M.damage(self, (speed - (o.impact_speed or 500)) * 0.1) end end, o.impact_speed or 500) end
  return body
end
function M.health(body) local st = breakables[H(body)]; return st and st.hp or nil end
function M.shatter(body, attacker)
  local st = breakables[body.h] or { mat = GIBS.wood, pieces = 6, life = 6 }
  breakables[body.h] = nil
  local x, y, z = body:pos(); local vx, vy, vz = body:velocity()
  local i = body:info(); local mn, mx = i and i.mins or { x - 8, y - 8, z - 8 }, i and i.maxs or { x + 8, y + 8, z + 8 }
  local ent = body:entity()
  if st.mat and st.mat.sound and ent > 0 then X.sound.emit(ent, X.sound.CHAN_AUTO or 0, st.mat.sound, 1, 0.8) end
  if st.on_break then safe("on_break", st.on_break, body, attacker) end
  body:remove()
  local gm = st.mat and st.mat.model
  if not gm or not precached[gm] then return end
  for k = 1, st.pieces do
    local px = mn[1] + math.random() * (mx[1] - mn[1]); local py = mn[2] + math.random() * (mx[2] - mn[2]); local pz = mn[3] + math.random() * (mx[3] - mn[3])
    local g = M.create({ model = gm, shape = "box", size = { 6, 6, 3 }, origin = { px, py, pz }, angles = { math.random(0, 360), math.random(0, 360), 0 },
      mass = 2, layer = "debris", solid = "none", damage = false, body = math.random(0, st.mat.parts - 1), buoyancy = 1.5,
      velocity = { vx + math.random(-150, 150), vy + math.random(-150, 150), vz + math.random(50, 250) }, avelocity = { math.random(-400, 400), math.random(-400, 400), math.random(-400, 400) } })
    if g then X.timer.after(st.life + math.random() * 2, function() if g:valid() then g:remove() end end) end
  end
end
function M.damage(body, dmg, attacker)
  local st = breakables[H(body)]; if not st then return end
  st.hp = st.hp - dmg
  if st.hp <= 0 then M.shatter(objects[H(body)] or wrap(H(body)), attacker) end
end
M.on("shot", function(p, body, weapon) if body and breakables[body.h] then M.damage(body, WDMG[weapon] or 30, p) end end)
M.on("explosion", function(pos)
  for h, st in pairs(breakables) do
    if st.explosions and N.valid(h) then
      local x, y, z = unpack(N.com(h)); local d = len(x - pos[1], y - pos[2], z - pos[3])
      if d < 400 then M.damage(h, (1 - d / 400) * 200) end
    end
  end
end)

-- ------------------------------------------------------------------------------------------------ gravity gun (on the knife)
--- P.gravgun{ range=220, max_mass=250, distance=90, throw=1400, sound=true, admin_flag=nil }
function M.gravgun(o)
  o = o or {}
  local range, maxm, dist, throw = o.range or 220, o.max_mass or 250, o.distance or 90, o.throw or 1400
  local last = {}
  local function has_knife(id) local vm = X.ent.get(id, "viewmodel"); return vm and vm:find("v_knife", 1, true) ~= nil end
  local function allowed(id) return not o.admin_flag or X.player.has_access(id, o.admin_flag) end
  X.on("cmd_start", function(id, buttons)
    local prev = last[id] or 0; last[id] = buttons
    local press2 = (buttons & X.IN_ATTACK2) ~= 0 and (prev & X.IN_ATTACK2) == 0
    local press1 = (buttons & X.IN_ATTACK) ~= 0 and (prev & X.IN_ATTACK) == 0
    if not press1 and not press2 then return end
    if not ready() or not X.player.alive(id) or not has_knife(id) or not allowed(id) then return end
    local held = N.held_by(id)
    if held ~= 0 then
      if press1 then N.release(held, throw) elseif press2 then N.release(held, 0) end
      return
    end
    if press2 then
      local r = M.aim(id, range)
      if r and r.body and r.body > 0 and not r.world then
        local i = N.info(r.body)
        if i and i.motion == "dynamic" and i.mass <= maxm then N.hold(r.body, id, dist, 1) end
      end
    end
  end)
  -- the knife must not stab while the gravity gun is busy
  local function block(w) local owner = X.ent.get(w, "owner"); if owner and owner > 0 and N.held_by(owner) ~= 0 then return X.HC_SUPERCEDE end end
  pcall(X.on, "ham:weapon_primaryattack:weapon_knife", block)
  pcall(X.on, "ham:weapon_secondaryattack:weapon_knife", function(w)
    local owner = X.ent.get(w, "owner"); if not owner or owner <= 0 then return end
    if N.held_by(owner) ~= 0 then return X.HC_SUPERCEDE end
    local r = M.aim(owner, range); if r and r.body and r.body > 0 and not r.world then return X.HC_SUPERCEDE end
  end)
  X.on("client_disconnect", function(id) local h = N.held_by(id); if h ~= 0 then N.release(h, 0) end last[id] = nil end)
end

-- ------------------------------------------------------------------------------------------------ impact damage to players (optional)
--- P.impact_damage{ min_speed=450, scale=0.08, max=100 } : fast heavy objects hurt players they hit
function M.impact_damage(o)
  o = o or {}
  local mn, sc, mx = o.min_speed or 450, o.scale or 0.08, o.max or 100
  M.on("player_hit", function(p, body, speed)
    if speed < mn or not X.player.alive(p) then return end
    local m = body and body.mass and body:mass() or 10
    local dmg = math.min(mx, (speed - mn) * sc * math.min(4, math.max(0.25, m / 40)))
    if dmg < 1 then return end
    local hp = X.player.health(p) - dmg
    if hp <= 0 then X.player.kill(p) else X.player.set_health(p, hp) end
  end)
end

return M
