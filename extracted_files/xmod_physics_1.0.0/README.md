# xmod_physics 1.0.0 — real physics for Counter-Strike 1.6

xmod_physics puts a modern physics engine ([Jolt Physics](https://github.com/jrouwe/JoltPhysics), the engine used by
Horizon Forbidden West) **inside the CS 1.6 server**, and lets Lua scripts control it. Players need nothing: they just see
entities that move, roll, fall, float, swing and break.

- **The map is solid for physics** — the BSP is loaded on every map change: the world becomes a triangle mesh, every
  brush entity (doors, platforms, trains, func_wall, func_breakable…) becomes an exact convex body that follows its entity,
  so a crate rides an elevator, a door pushes a barrel, a train shoves boxes.
- **Objects** — boxes, spheres, capsules, cylinders, convex hulls, compounds, a box fitted to any `.mdl`, or *any brush
  entity of the map* (turn a map's `func_breakable` crate into a real object with one line). Mass, friction, bounce,
  damping, gravity per object, continuous collision (no tunnelling through thin walls), sleeping.
- **Players** — walk into objects and push them (heavy ones don't move), stand on them (seesaws tilt), kick small debris,
  get hit by fast objects (optional damage). A player can never get stuck in an object.
- **Weapons** — every bullet of every gun pushes what it hits (AWP more than a Glock), knives too; HE grenades and the
  C4 throw everything around. Nothing to configure: the extension reads the game's own fire events and explosions.
- **Joints** — fixed (weld), ball, hinge (with motor and limits: doors, wheels, fans), slider (lifts, pistons),
  rope, spring, cone (ragdoll-style); breakable joints with a force limit.
- **Vehicles** — real wheeled vehicles (engine, gears, suspension, differential, handbrake). Players get in with **+use**
  and drive with W/A/S/D; a speedometer is shown.
- **Gravity gun**, **force fields** (wind, magnets, vortex, zero-g zones), **water** (things float or sink by density, with drag),
  **breakables** (health, gibs, sounds, impact damage), **chains**, **sensors** (rotated trigger volumes that see players
  and objects), **ray casts / sweeps / overlaps** against the real geometry.
- **Fast** — 60 Hz fixed step with interpolation; 300 bodies ≈ 0.15 ms per step, a 600-body pile ≈ 1 ms (one worker thread).

Requirements: **xmod 0.4.0+** (tested on 0.4.5), CS 1.6 (ReHLDS + ReGameDLL recommended, the original game works too),
Windows or Linux. Clients: nothing.

## Install
1. Copy `addons/` over `cstrike/addons/` (only new files are added).
2. `addons/metamod/plugins.ini` — the line for your OS **after** the xmod line:
   ```
   win32 addons/xmod/dlls/xmod_physics_mm.dll
   linux addons/xmod/dlls/xmod_physics_mm_i386.so
   ```
3. Keep `addons/xmod/configs/extensions-physics.ini` (it contains `physics`).
4. Restart the server. The log shows `[physics] xmod_physics 1.0.0 ready: Jolt Physics, …` and on every map
   `[physics] map de_dust2: 23180 world triangles, 41 brush entities`.
5. Try the playground: in `configs/plugins-physics.ini` remove the `;` before `physics/physics_demo.lua`, change the map,
   say **/phys**.

## A first script
```lua
local P = require("physics")
P.want("models/w_backpack.mdl")          -- models you spawn must be precached (top level)

xmod.cmd.say("/bag", "", function(id)
  local r = P.aim(id, 300)                -- what the player looks at
  if not r then return end
  local bag = P.prop("models/w_backpack.mdl", { r.pos[1], r.pos[2], r.pos[3] + 30 }, { mass = 15 })
  bag:push(0, 0, 300)                     -- throw it up
  bag:on_contact(function(self, other, speed) if speed > 300 then xmod.log("bonk " .. speed) end end, 200)
end)

P.gravgun()                               -- knife: right click grab, left click throw
P.on("ready", function()                  -- every map: the map's small crates become physics objects
  local e = xmod.ent.find(0, "func_breakable")
  while e > 0 do pcall(P.from_entity, e, { mass = 25 }); e = xmod.ent.find(e, "func_breakable") end
end)
```
More: `plugins/physics/physics_demo.lua` and `plugins/physics/examples/` (gravity gun, seesaw/sign/spring, trigger zone, cannon).
Complete reference: [physics_skills.md](physics_skills.md).

## Cvars
| cvar | default | |
|---|---|---|
| `phys_enabled` | 1 | 0 pauses the simulation |
| `phys_hz` | 60 | simulation rate (20–240) |
| `phys_substeps` | 4 | max steps per server frame (a slow frame drops time instead of spiralling) |
| `phys_timescale` | 1 | slow motion / fast forward (0–4) |
| `phys_threads` | 1 | worker threads (read at server start) |
| `phys_max_props` | 1024 | objects scripts may create (64 entity slots are always kept free) |
| `phys_world` | 1 | build world collision from the map |
| `phys_brush_entities` | 1 | brush entities become bodies that follow them |
| `phys_players` | 1 | players are bodies (kick debris, get hit) |
| `phys_player_push` | 1 | players push solid objects they walk into |
| `phys_push_force` | 1500 | push force of a player, newtons |
| `phys_player_mass` | 80 | kg, presses on objects players stand on |
| `phys_impact_speed` | 400 | units/s: slower hits on players are not reported |
| `phys_bullets` / `phys_bullet_force` | 1 / 1 | bullets push objects / multiplier |
| `phys_explosions` | 1 | game explosions (HE, C4) throw objects |
| `phys_explosion_radius` / `phys_explosion_force` | 350 / 40000 | |
| `phys_water` | 1 | buoyancy and drag in water |
| `phys_sleep_empty` | 1 | do not simulate when no human is on and nothing moves |
| `phys_bbox_shrink` | 1 | engine box of solid objects (x/y) |
| `phys_debug` | 0 | log brush entities that could not be converted |

Server command: `phys` (status) · `phys clear` (remove every object scripts made).

## Good to know
- Objects are entities: each costs one edict and network traffic while it moves. A few hundred moving at once is fine
  for the CPU; for the network keep it to ~100–200 moving at the same time.
- An object's engine box (what blocks players and bullets) is the axis-aligned box around it. Long thin objects that are
  rotated block a bit more than they look. Players are never trapped: an object overlapping a player is not solid for him
  until he steps out.
- Map props that the game removes (a broken `func_breakable`) disappear from the physics world by themselves.
- Studio models are drawn with the GoldSrc pitch convention handled for you; if a custom model is drawn tilted the wrong
  way when it rolls, `body:set("studio_angles", false)`.
- `xmod reload` removes the objects the old scripts made (they would be orphans otherwise).
- Vehicles: there is no car model in CS 1.6 — use any GoldSrc car model (x forward, z up, origin in the middle); without
  one the demo draws the car as a box.

## What was tested
A mock engine that runs the **real ReGameDLL `cs.so`**, xmod 0.4.5 and xmod_physics on a generated BSP map (floor, walls,
ramp, water pool, a `func_wall` and a `func_breakable`) — **63 checks**, all passing: world/brush loading, resting and
stacking, ray/sweep/overlap queries, buoyancy, all joint types + motors + breaking, kinematic brush carrying objects,
brush entity → dynamic object, vehicle driving, +use enter/exit, holding/throwing, force fields, AK-47 shots (through
the game's fire event), explosions (through the game's TE_EXPLOSION), breakables, player push and kick, chains,
never-stuck protection, entity removal, a 200-body stress test. The demo plugin and every example run without a script
error. Windows DLL: cross-compiled, not yet run on a Windows server. **Not yet run on a live server with real players.**

## Building from source
Copy `source/extensions/xmod_physics` into the xmod source tree as `extensions/xmod_physics`, put Jolt Physics v5.3.0
in `deps/jolt` (`source/fetch_deps.sh` does it), then build xmod as usual (`build_linux.sh` / `build_windows.sh`).
Tests: `extensions/xmod_physics/tests/run.sh` (Linux, needs the ReGameDLL `cs.so`); `DEMO=1 ./run.sh` runs the demo.

## Credits
Jolt Physics © Jorrit Rouwe, MIT license (see `THIRD_PARTY.txt`). xmod_physics by Andrew & Claude.

## Changelog
- 1.0.0 — first release.
