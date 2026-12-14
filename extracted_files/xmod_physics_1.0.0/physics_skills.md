# xmod_physics 1.0 — complete reference (for scripters and for an AI)

`local P = require("physics")` — the Lua library (`addons/xmod/lib/physics.lua`).
`xmod.physics.*` — the raw native functions (handles are integers). Use the library unless you need speed.

## 1. Rules (read first)
1. **Units**: game units (1 unit = 1 inch), seconds, kilograms, degrees. Speeds in units/s. Gravity = `sv_gravity` (800).
2. **Vectors** may be `{x,y,z}`, `{x=,y=,z=}` or three numbers where a function takes `(a, b, c)`. Functions that return a
   vector return **three numbers** (`local x, y, z = body:pos()`); `info()` / hits return tables `{x,y,z}`.
3. **Angles** are GoldSrc angles `{pitch, yaw, roll}` (pitch positive = nose down, like `v_angle`). Body space: **x forward,
   y left, z up**.
4. **Models must be precached**: call `P.want("models/x.mdl")` at the top level of the plugin (or `P.precache(m)` inside the
   `precache` event). Spawning an unknown model raises a Lua error instead of crashing the server. Brush models `"*n"` are
   always precached.
5. Nothing native exists while scripts load at server start: only create objects in events/commands/timers (`P.on("ready")`,
   `xmod.on("init")`, say commands…). `P.when_ready(fn)` runs `fn` as soon as the extension is attached.
6. Physics events reach Lua **one frame later** (they are queued while the world steps).
7. Objects survive rounds; everything is removed on map change. `xmod reload` removes the objects the old scripts made.
8. Don't create thousands of objects: each with a model is an entity (edict) and costs bandwidth while it moves.

## 2. Creating objects → `Body`
`P.create(opts)` → `Body` (raises an error with a clear message on bad options). Shortcuts:
`P.box(opts)` · `P.sphere(opts)` · `P.capsule(opts)` · `P.cylinder(opts)` · `P.hull(opts)` ·
`P.prop(model, origin, opts)` (a model with a box fitted to it) · `P.from_entity(ent, opts)` (an existing entity becomes physical).

### Options
| key | default | |
|---|---|---|
| `origin` | `{0,0,0}` | position of the body (and of its entity) |
| `angles` | `{0,0,0}` | |
| `velocity`, `avelocity` | 0 | units/s; deg/s around world x y z |
| `shape` | see below | `"box"` `"sphere"` `"capsule"` `"cylinder"` `"hull"` `"compound"` `"model"`, or a table `{type=..., ...}` |
| `size` | 16 | box: full size (number or vector) · sphere: diameter |
| `half` | | box half extents (instead of `size`) |
| `mins`, `maxs` | | box from bounds (relative to origin) |
| `radius`, `height` | 8, 32/16 | sphere/capsule/cylinder; capsule `height` = total height; capsules/cylinders stand along z |
| `points` | | hull: `{{x,y,z},...}` or flat numbers (≥ 4 points) |
| `parts` | | compound: list of shape tables, each with `offset` / `rotation` |
| `offset`, `rotation` | 0 | shape placement inside the body |
| `shape_scale` | 1 | `"model"` shape: scale the fitted box |
| `model` | | `.mdl` path or `"*n"`; creates an entity (classname `phys_prop`). Without a model the body is invisible ("ghost") |
| `entity` | | attach to an existing entity instead of creating one |
| `classname` | `phys_prop` | |
| `solid` | `"bbox"` | engine solidity of the entity: `"bbox"` (blocks players, bullets), `"none"`, `"trigger"`, `"bsp"` (brush models) |
| `damage` | true | entity has `takedamage` (bullets/grenades call TakeDamage; health is huge so the game never removes it) |
| `body`, `skin`, `rendermode`, `renderamt`, `renderfx`, `rendercolor`, `sequence`, `framerate` | | entity look |
| `visual_offset` | 0 | entity origin = body position + this (body space) |
| `motion` | `"dynamic"` | `"dynamic"`, `"kinematic"` (moved by script, pushes others), `"static"` |
| `mass` | from density | kg |
| `density` | 400 | kg/m³ (wood ≈ 400–700, water 1000, steel 7800) |
| `friction` | 0.6 | |
| `restitution` / `bounce` | 0.15 | 0..1 |
| `damping`, `angular_damping` | 0.05, 0.1 | air drag |
| `gravity` | 1 | gravity factor (0 = floats in the air) |
| `ccd` | true | continuous collision (fast objects never pass through thin walls) |
| `sleep` | true | may fall asleep when still (saves CPU) |
| `max_speed` | 4000 | units/s |
| `layer` | `"prop"` | `"prop"` (hits everything), `"debris"` (hits world/props/players, not other debris; not solid for the engine), `"noplayer"` (ignores players), `"sensor"` |
| `sensor` | false | a trigger volume: reports `trigger` events, no collision |
| `group` | 0 | bodies with the same non-zero group never collide |
| `buoyancy` | auto | 1 = neutral, > 1 floats, < 1 sinks (auto = 1000 / density); 0 = water ignores it |
| `water_drag` | 0.5 | |
| `contact` | | min speed: report `contact` events for this body |
| `precached` | false | `true` = you precached the model yourself with `xmod.precache.model` |

### Body methods
| method | |
|---|---|
| `b:valid()` · `b:entity()` · `b.h` (native handle) · `b.data` (your table) | |
| `b:pos()` · `b:angles()` · `b:velocity()` · `b:avelocity()` · `b:com()` → 3 numbers · `b:speed()` · `b:mass()` | |
| `b:info()` → `{mass, friction, restitution, damping, angular_damping, gravity, speed, motion, layer, group, sleeping, enabled, sensor, mins, maxs, com, kind, entity, in_water, buoyancy}` | |
| `b:teleport(origin [, angles [, stop]])` | instant move (stop = zero velocity) |
| `b:set_velocity(v)` · `b:set_avelocity(v)` | |
| `b:move(origin [, angles])` | kinematic bodies: smooth move to a target this frame (pushes what it touches) |
| `b:impulse(v [, at])` | kg·units/s, at a world point (spin) or the center of mass |
| `b:push(v)` | velocity change in units/s (mass independent) |
| `b:force(v [, at])` | kg·units/s², for the next step only (call every frame for a steady force) |
| `b:torque(v)` · `b:spin(v)` | angular force / angular impulse (kg·units²) |
| `b:wake()` · `b:sleep()` · `b:enable(on [, hide])` | `enable(false)` takes it out of the world (keeps it) |
| `b:set(key, value)` | `friction` `restitution` `gravity` `damping` `angular_damping` `max_speed` `mass` `motion` `layer` `group` `contact` (min speed or false) `buoyancy` `water_drag` `visual_offset` `solid` (`"bbox"`/`"none"`/`"trigger"`) `sync` (false = stop moving the entity) `studio_angles` |
| `b:shape(opts)` | change the shape |
| `b:no_collide(other [, on=true])` | |
| `b:hold(player [, dist=80 [, strength=1]])` · `b:release([throw_speed])` · `b:holder()` | gravity gun primitives |
| `b:joint(other, opts)` | = `P.joint{a=b, b=other, ...}` |
| `b:on_contact(fn(self, other, speed, pos, normal, began) [, min_speed=100])` · `b:on_water(fn(self, inside))` · `b:on_shot(fn(self, player, weapon, pos, dir))` · `b:on_removed(fn(self, ent))` | per-body callbacks |
| `b:remove([keep_entity])` | removes the body and its entity |

`P.get(handle)` · `P.of_entity(ent)` → Body or nil · `P.list()` · `P.wrap(handle)` · `P.handle(x)`.

## 3. Joints → `Joint`
`P.joint{type=, a=body, b=body|nil, ...}`; `b = nil` means the world. Shortcuts:
`P.weld(a, b, opts)` · `P.ball(a, b, point, opts)` · `P.hinge(a, b, point, axis, opts)` · `P.slider(a, b, axis, opts)` ·
`P.rope(a, b, opts)` · `P.spring(a, b, opts)` · `P.cone(a, b, point, axis, angle, opts)` · `body:joint(other, opts)`.

| type | what | options |
|---|---|---|
| `fixed`/`weld` | glued | |
| `point`/`ball` | rotates freely around `point` | `point` (world) |
| `hinge` | door / wheel / fan | `point`, `axis`, `min`/`max` (deg), `friction` (N·m), `frequency`/`damping` (soft limits) |
| `slider` | piston / lift | `axis`, `min`/`max` (units), `friction` (N) |
| `distance`/`rope`/`spring` | | `point` (on a), `point2` (on b), `length`, `min`/`max`; rope = 0..length, spring = fixed length with `frequency` (Hz, default 2) and `damping` |
| `cone` | ragdoll shoulder | `point`, `axis`, `angle` (half cone, deg) |
| all | | `collide=false` (connected bodies don't collide), `break_force` (newtons; the joint breaks → `joint_break` event), `motor` (velocity, hinge/slider) + `motor_force` |

`j:motor("velocity"|"position"|"off", target, max_force)` — hinge: deg/s or deg, max N·m; slider: units/s or units, max N.
`j:limits(min, max)` · `j:info()` → `{type, a, b, value (angle/position), force, enabled}` · `j:value()` · `j:on_break(fn(j, a, b))` · `j:remove()` · `j:valid()`.

## 4. Vehicles → `Car`
```lua
local car = P.vehicle{ origin = pos, angles = {0, yaw, 0}, size = {112, 56, 28}, mass = 1200, model = "models/x/car.mdl",
  wheel_model = "models/x/wheel.mdl", wheel_radius = 14, torque = 500, max_rpm = 6000, gears = 5, brake = 1500, handbrake = 4000,
  four_wd = false, max_steer = 32, suspension_min = 2, suspension_max = 10, suspension_hz = 1.6, suspension_damping = 0.5,
  seat = {-8, 12, 18}, use_key = true, max_tilt = 60,
  wheels = nil }   -- default: 4 wheels at the corners; or {{pos={x,y,z}, steer=, drive=, handbrake=, radius=}, ...} in body space
```
Players look at the car and press **+use** to get in/out; W/S throttle/brake (reverse when stopped), A/D steer, jump = handbrake;
the driver sees a speedometer. `car:driver()` · `car:enter(player)` · `car:exit()` · `car:input(fwd, right, brake, handbrake)`
(for bots / scripts; values -1..1 / 0..1) · `car:info()` → `{speed, rpm, gear, driver, body, wheels={{pos, angles, contact, rpm}}}` ·
`car:speed()` · `car.body` (a Body) · `car:remove()`. Event `vehicle(car, player, entered)`.

## 5. Queries
- `P.raycast(from, to [, {ignore=body, world=true, bodies=true, sensors=false}])` → `{body, object, entity, world, pos, normal, fraction}` or nil
- `P.sweep(from, to, radius [, {ignore=, world=}])` → same (a moving sphere)
- `P.aim(player [, range=4096])` → what the player looks at (raycast from the eyes)
- `P.overlap(center, radius)` → list of Bodies · `P.overlap_box(center, half [, angles])`
- `P.in_water(pos)` · `P.world()` → `{loaded, triangles, brush_entities, map}` · `P.stats([reset])` → `{bodies, awake, joints, props, vehicles, holds, fields, step_ms, step_ms_max, steps, world_triangles}`

## 6. Effects
- `P.explode(origin, radius=256, impulse=20000 [, {up=0.3, falloff=true, los=true, ignore=body}])` → count. Walls block it (los).
- `P.field{type=, origin=, radius=0 (everywhere), strength=400, dir=, falloff=true, players=false}` → id. Types: `wind` (dir·strength),
  `attract` (toward origin), `repel`, `vortex` (around z), `gravity` (cancels gravity, then dir·strength: zero-g / anti-gravity).
  Strength is an acceleration in units/s². `P.field_move(id, origin [, strength])` · `P.field_remove(id)`.
- `P.gravity([value])` → sv_gravity.
- `P.draw(body [, {r,g,b} [, seconds]])` — draws the body's bounds with beams (debug / invisible bodies).
- `P.chain{from=body|pos, to=body|pos|nil, segments=10, length=160, radius=2, mass=2, color={200,200,200}, width=8, break_force=}` → `{links, remove()}`; drawn with beams.

## 7. Gameplay helpers
- `P.gravgun{range=220, max_mass=250, distance=90, throw=1400, admin_flag=nil}` — knife: right click grab/drop, left click throw.
- `P.breakable(body, {health=100, material="wood"|"metal"|"glass"|"concrete"|"computer", pieces=6, impact=true, impact_speed=500, explosions=true, gib_life=6, on_break=fn(body, attacker)})`
  — bullets (damage per weapon), explosions and hard impacts break it into gibs. Call `P.use_gibs("wood", ...)` at the top level.
  `P.damage(body, amount [, attacker])` · `P.health(body)` · `P.shatter(body)`.
- `P.impact_damage{min_speed=450, scale=0.08, max=100}` — fast heavy objects hurt players.

## 8. Events — `P.on(name, fn)` / `P.off(name, fn)` (or raw `xmod.on("physics:<name>", ...)` with handles)
| name | args |
|---|---|
| `ready` | triangles, brush_entities — the map was loaded into the physics world (every map) |
| `contact` | a, b (Body or handle; 0 = world), speed, pos, normal, began — only bodies with `contact` set |
| `player_hit` | player, body, speed, pos — an object hit a player (≥ `phys_impact_speed`) |
| `trigger` | sensor, other, entity (player id for players), entered |
| `shot` | player, body, weapon ("ak47"…), pos, dir — a bullet/knife hit an object (it was already pushed) |
| `explosion` | pos, count — a game explosion (HE, C4) threw `count` objects |
| `joint_break` | joint, a, b |
| `water` | body, inside |
| `vehicle` | car, player, entered |
| `removed` | body, entity — its entity was removed by someone else (the body is gone) |
| `hold_lost` | body, player |

## 9. Raw native API (`xmod.physics.*`, handles are integers, vectors are 3 numbers in / arrays out)
`create(opts)` `from_entity(ent, opts)` `remove(h, keep_ent)` `valid(h)` `list(all)` `entity(h)` `body(ent|player)` `pos(h)` `angles(h)` `velocity(h)`
`avelocity(h)` `com(h)` `teleport(h, x,y,z, p,y,r, stop)` `set_velocity(h,x,y,z)` `set_avelocity(h,x,y,z)` `move(h, x,y,z [,p,y,r])`
`impulse(h, x,y,z [,px,py,pz])` `push(h,x,y,z)` `angular_impulse(h,x,y,z)` `force(h, x,y,z [,px,py,pz])` `torque(h,x,y,z)` `wake(h)` `sleep(h)` `enable(h, on, hide)`
`set(h, key, value)` `shape(h, opts)` `info(h)` `no_collide(a, b, on)` · `joint(opts)` `joint_remove(j)` `joint_valid(j)` `joint_motor(j, mode, target, max)`
`joint_limits(j, min, max)` `joint_info(j)` `joints()` · `vehicle(opts)` `vehicle_input(v, f, r, b, hb)` `vehicle_info(v)` `vehicle_driver(v [, player])` `vehicle_of(player|body)` ·
`raycast(x1,y1,z1, x2,y2,z2 [, opts])` `sweep(x1,y1,z1, x2,y2,z2, r [, opts])` `overlap_sphere(x,y,z, r [, sensors, players])` `overlap_box(x,y,z, hx,hy,hz [, p,y,r])`
`explode(x,y,z, radius, impulse [, opts])` · `hold(h, player, dist, strength, max_speed, drop_dist)` `release(h, speed)` `holder(h)` `held_by(player)` ·
`field(opts)` `field_remove(id)` `field_move(id, x,y,z [, strength])` · `note_precache(model)` `precached(model)` `gravity([g])` `world()` `in_water(x,y,z)`
`stats([reset])` `clear()` `version()` `player_body(player)` `alpha()`.

## 10. Recipes
```lua
-- a swinging lamp: a ball joint to the ceiling
local lamp = P.prop("models/x/lamp.mdl", {x, y, z - 60}, { mass = 4 }); P.ball(lamp, nil, {x, y, z})

-- a map door (func_wall) on a hinge that swings open when shot (the hinge point is in world coordinates)
local door = P.from_entity(door_ent, { mass = 40 })
local hinge = P.hinge(door, nil, hinge_point, {0, 0, 1}, { min = 0, max = 100 })
door:on_shot(function() hinge:motor("velocity", 120, 3000) end)

-- a moving platform for OBJECTS: a brush entity driven as a kinematic body (players are not carried: for player
-- lifts keep using the map's func_door / func_plat / func_train - physics objects ride those automatically)
local lift = P.from_entity(lift_ent, { motion = "kinematic" })
local bx, by, bz = lift:pos(); local t0 = xmod.gametime()
xmod.on("frame", function() local t = xmod.gametime() - t0; lift:move({ bx, by, bz + 150 + 150 * math.sin(t) }) end)

-- a zero-g room
P.field{ type = "gravity", origin = center, radius = 400, strength = 0, falloff = false, players = true }

-- a magnet that lifts a car
P.field{ type = "attract", origin = crane_pos, radius = 300, strength = 1200 }

-- a trigger volume that sees players and objects
local zone = P.create{ shape = "box", size = {256, 64, 128}, origin = pos, angles = {0, 30, 0}, motion = "static", sensor = true }
P.on("trigger", function(s, other, ent, entered) if s == zone and entered then xmod.log("entered: " .. ent) end end)

-- bowling: pins (capsules) + a heavy ball
for i = 1, 10 do P.capsule{ radius = 4, height = 24, origin = pin_pos(i), mass = 1.5 } end
P.sphere{ radius = 10, origin = start, mass = 7, velocity = {900, 0, 0} }
```

## 11. Limits
- The engine still moves players with its own hull (axis-aligned box); players are not ragdolls and can't be pushed by
  objects (they are hit, not shoved). Ragdolls of player models are not possible server-side (bones are client-side).
- An object's engine box is axis aligned; brush objects (`"*n"`) keep exact rotated collision for players (SOLID_BSP).
- World collision comes from the map's visible faces: invisible `CLIP` brushes are not solid for objects.
- Vehicles are wheeled cars (2–8 wheels). Players inside are moved by the server (expect some prediction jitter).
