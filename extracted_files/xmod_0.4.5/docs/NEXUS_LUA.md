# NexusScript — Lua that runs on the player's PC (Nexus 3.0, xmod 0.4.5)

The server sends Lua scripts to players who have the Nexus client. The scripts run **on the player's PC**, every frame,
in a strict sandbox. They draw HUDs and windows, read the view and the entities the client already knows, play sounds,
spawn particles and lights, and talk to the server with small messages. The server keeps every decision.

```
server plugin (xmod)                     player's PC (client.dll, Nexus 3)
  N.lua.file("hud", "my/hud.lua")  ───►   downloaded once (compressed, hash-checked, cached), runs in its own sandbox
  N.lua.send(id, "stats", {...})   ───►   nx.receive("stats", fn)
  N.lua.on("buy", fn(id, v))       ◄───   nx.send("buy", "ak47")
```

Players without Nexus, or with `nexus_lua 0`, simply do not get scripts. Nothing breaks on the server.

## 1. Server side (`local N = require("nexus")`)

| Function | What it does |
|---|---|
| `N.lua.available()` | true when this xmod build has client Lua (Nexus 3) |
| `N.lua.add(name, source)` → slot | register a script; sent to every Lua client now and to everyone who joins later. Same source again = no download. Changed source = the old one is unloaded, the new one sent. Text only (bytecode refused), syntax-checked on the server. |
| `N.lua.file(name, path)` → slot | the same, from `addons/xmod/client/<path>` (no `..`, no absolute paths) |
| `N.lua.lib(name)` → slot | a library shipped with xmod: `addons/xmod/client/lib/<name>.lua` (currently `ui`) |
| `N.lua.remove(name)` | unload it on every client |
| `N.lua.list()` | `{ {name, slot, hash, size, packed}, ... }` |
| `N.lua.send(id or 0, name, value)` → count | value (nil/bool/number/string/table, nested ≤16 deep, ≤16 KB encoded) → the client's `nx.receive(name, fn)`. `0` = every Lua client. |
| `N.lua.on(name, fn(id, value))` | the client's `nx.send(name, value)` |
| `N.lua.on_status(fn(id, script, ok, err))` | a script started (`ok`) or failed on a client (`err` = the Lua error text) |
| `N.lua.has(id)` | this player runs client Lua |
| `N.lua.status(id)` | `{ enabled, scripts = { name = "ok" | "loading" | "error: ..." } }` |

Events (usable with `xmod.on`): `nexus_lua_msg(id, name, value)`, `nexus_lua_status(id, script, ok, err)`.
Console: `nexus` lists the registered scripts. `xmod reload` re-sends changed scripts and unloads the ones no plugin adds any more.

Order matters: scripts start on the client **in the order the server added them**, so add a library (`N.lua.lib("ui")`)
before the scripts that `nx.require` it. Messages that arrive while scripts are still downloading are held until all have run.

**Never trust the client.** A client message is a request. Check money, team, alive state, cooldowns on the server.

## 2. Client side

Each script has its own globals (they can still read the shared ones) and may `return` a value for `nx.require`.
Lua 5.4 standard library: `string` (no `dump`), `table`, `math`, `utf8`, `coroutine`, `os.time/clock/date/difftime`,
`load` (text only, the script's own environment), `pcall`, `error`, `select`, `pairs`, `setmetatable` (no `__gc`), ...
**Not available:** `io`, `os.execute/remove/getenv/...`, `debug`, `package`, `require`, `dofile`, `loadfile`, `string.dump`.

### nx
| | |
|---|---|
| `nx.on(event, fn)` / `nx.off(event, fn)` | events below |
| `nx.receive(name, fn(value))` | a server message (`N.lua.send`) |
| `nx.send(name, value)` → bool | to the server (`N.lua.on`). ≤2 KB encoded, 20 messages and 4 KB per second; returns false when refused |
| `nx.timer(sec, fn)` / `nx.every(sec, fn)` → id, `nx.cancel(id)` | timers (max 512) |
| `nx.require(name)` | the return value of another script from this server |
| `nx.print(...)` | to the player's console, prefixed with the script name (rate limited) |
| `nx.time()`, `nx.frametime()` | seconds |
| `nx.screen()` → w, h, unit | screen size in pixels; `unit` = the player's `nexus_scale` |
| `nx.gl()` | OpenGL available (false = software mode: rects and text only) |
| `nx.mem()` → used KB, limit KB | |
| `nx.script()`, `nx.version` | |

**Events:** `frame(dt)`, `draw(w, h)` (2D, every frame), `draw3d()` (in the world), `resize(w, h)`,
`key(key, down, binding)` — return `true` to swallow it (ESC and the console key can never be swallowed),
`char(ch)` (while `input.text(true)`), `mouse(button, down, x, y)` (while the cursor is shown), `unload()`.

### draw (only inside `nx.on("draw")`)
Colours: `{r, g, b[, a]}` (0–255), `0xRRGGBBAA`, `"#rrggbb[aa]"` or a name (`white black red green blue yellow orange cyan magenta gray gold ct t spec`).
```
draw.rect(x, y, w, h, colour)                draw.outline(x, y, w, h, colour [, thickness])
draw.gradient(x, y, w, h, c1, c2 [, horizontal])
draw.rounded(x, y, w, h, radius, colour)     draw.circle(x, y, r, colour [, {fill, width, segments, from, to}])
draw.line(x1, y1, x2, y2, colour [, width])  draw.poly({x1,y1, x2,y2, ...}, colour)      (convex)
draw.triangles({x,y, ...}, colour | {colour per vertex})
draw.text(x, y, text [, {size, color, align, valign, shadow, outline, markup, wrap}]) -> w, h     (markup: ^1..^9 colours)
draw.text_size(text [, size [, markup]]) -> w, h      (works everywhere)
draw.image(path, x, y [, w, h [, {color, angle, u0, v0, u1, v1, additive}]])   draw.image_size(path) -> w, h
draw.clip(x, y, w, h) / draw.unclip()
```
Images: `.png`/`.tga` from the game folder (`gfx/...`), downloaded by the server's normal precache / resource list.

### draw3d (only inside `nx.on("draw3d")`)
```
draw3d.line(a, b, colour [, width])          draw3d.box(mins, maxs, colour [, {fill, xray, width}])
draw3d.circle(center, radius, colour [, {fill, xray, width, segments}])
draw3d.poly({{x,y,z}, ...}, colour [, {xray, additive}])
```
Points are `{x, y, z}`. `xray = true` draws through walls (use it only for things the player is allowed to see).

### view
`view.origin()` → x, y, z · `view.angles()` → pitch, yaw, roll · `view.fov()` · `view.forward()` → x, y, z ·
`view.w2s(x, y, z)` → screen x, y (nil when behind the camera) · `view.zoom(fov [, time])` (`0` = normal) ·
`view.shake(amp, freq, dur)` · `view.punch(pitch [, yaw])` · `view.sway(amp [, speed])` ·
`view.camera({mode = "third" | "fixed", dist, height, side, pos, angles, time, collide})`, `view.camera()` = normal.

### ent (only what this client already received from the server)
`ent.local_index()` · `ent.origin(i)` → x, y, z | nil · `ent.get(i)` → `{index, origin, angles, model, player, sequence, frame, solid, effects}` ·
`ent.players()` → `{ {index, name, me, spectator, ping, origin|nil}, ... }` ·
`ent.render(i, {hide, rendermode, renderamt, color, renderfx, scale})` / `ent.render(i)` — changes how *this player* sees an entity.

### input
`input.keynum("F7")` · `input.down(key)` · `input.cursor(on)` (mouse cursor; the view is locked while it is on) ·
`input.mouse()` → x, y, shown · `input.text(on)` (receive `char` events, game keys are held back) ·
`input.block({"attack", "jump", ...} [, force])` — block (or force: duck walk jump attack attack2 use) movement/buttons; `input.block()` = release.

### sound, fx, storage
`sound.play(path [, volume])` · `sound.play3d(path, {x,y,z} | ent [, volume, attn, pitch])` · `sound.music(file.mp3 [, loop])`, `sound.music()` stops.
`fx.particles(kind, {x,y,z} [, {to, color, size, count, life}])` — `explosion sparks teleport lava blob burst implosion beam`.
`fx.light(id, {pos | ent, offset, radius, color, life})`, `fx.light(id)` removes (ids 1..1000).
`storage.get(key [, default])`, `storage.set(key, value)` (nil deletes), `storage.keys()`, `storage.size()` — kept on the player's PC,
**per server** (`<game>/nexus/data/<hash of ip:port>.nxs`), max 64 KB. Good for settings, best scores, window positions.

## 3. The `ui` library (`N.lua.lib("ui")`, then `local ui = nx.require("ui")`)
```lua
local win = ui.window { title = "Shop", w = 360, h = 260 }          -- centred, draggable, X button
local lbl = win:add(ui.label { x = 0, y = 0, text = "Money: ^3$800", markup = true, font = 18 })
win:add(ui.button { x = 0, y = 40, w = 150, text = "Buy AK-47", tooltip = "$2700", on_click = function() nx.send("buy", "ak47") end })
win:add(ui.checkbox { x = 0, y = 80, text = "Night mode", on_change = function(v) end })
win:add(ui.slider { x = 0, y = 110, w = 200, min = 0, max = 100, step = 1, format = "%d%%", on_change = function(v) end })
win:add(ui.textbox { x = 0, y = 140, w = 220, placeholder = "clan tag", on_submit = function(t) end })
win:add(ui.list { x = 0, y = 176, w = 320, h = 70, items = { "de_dust2", "de_nuke" }, on_select = function(i, item) end })
-- also: ui.panel, ui.image, ui.progress { value = 0..1, text }, ui.tabs { tabs = { {title, ...} } }
ui.open(win)   ui.close(win)   ui.toggle(win)   ui.is_open(win)   ui.focus(textbox)   ui.front(win)
ui.toast("Saved!", { color = "green", time = 2 })   ui.tween(obj, "alpha", 255, 0.3, "out", done)   ui.theme.* (colours, font, click_sound)
```
Every widget: `x y w h visible tooltip disabled`, `:add(child)`, `:remove()`. Sizes follow the player's `nexus_scale`.

## 4. Safety — what a server can and cannot do
* **Cannot:** read or write files (except its own 64 KB storage), run commands, change cvars, open links, load native code,
  load bytecode, reach the network, see other servers' scripts or storage, take ESC or the console key.
* **Memory:** all scripts of a server share `nexus_lua_mem` MB (default 48). A script that hits the cap is switched off at once.
* **Time:** each call into a script may run `nexus_lua_ms` ms (default 10; 300 ms when a script starts). The check runs on
  real time and also inside string patterns and coroutines; `pcall` cannot catch it. A script with 25 errors is switched off.
* **Network:** downloads ≤512 KB per script, 2 MB total, 64 scripts; checked against the hash; messages are size and rate limited both ways.
* **Players decide:** `nexus_lua 0` refuses every server script (and the client stops announcing Lua to servers).
  `nexus_lua_list` shows what runs and why something failed, `nexus_lua_stop` unloads everything for this session.
* The sandbox is tested with hostile scripts (pattern bombs, endless loops in coroutines, recursion, memory bombs, damaged
  downloads, 20 000 random protocol messages). It is still new code: report anything strange.

## 5. Player cvars / commands
`nexus_lua 1` (0 = refuse scripts) · `nexus_lua_mem 48` (8–256 MB) · `nexus_lua_ms 10` · `nexus_lua_storage 1` (0 = scripts cannot save) ·
`nexus_lua_list` · `nexus_lua_stop`.

## 6. Example
Server `addons/xmod/plugins/nexus/nexus_lua_demo.lua` (enable it in `configs/plugins.ini`) sends
`client/examples/hud.lua` (animated HP/armor/money HUD, floating damage numbers, best score kept in storage — F6),
`client/examples/radar.lua` (team mates only; the server sends the list) and `client/examples/shop.lua`
(a ui window — F7; the server checks the money and gives the weapon).

Minimal pair:
```lua
-- server
local N = require("nexus")
N.lua.add("hello", [[
  local msg = "..."
  nx.receive("motd", function(v) msg = v end)
  nx.on("draw", function(w, h) draw.text(w / 2, 40, msg, { size = 24, align = "center", shadow = true, color = "gold" }) end)
]])
N.lua.on_status(function(id, script, ok) if ok and script == "hello" then N.lua.send(id, "motd", "Welcome, " .. xmod.player.name(id)) end end)
```
