# xmod_ai_doc.md — everything an AI needs to know about xmod

> **What this file is.** A single, self-contained knowledge file about **xmod**, the Lua 5.4 scripting platform for
> Counter-Strike 1.6 / GoldSrc servers, and its whole ecosystem: the core, **xmod_query** (SQL / HTTP / sockets),
> **Nexus 3.0 + NexusScript** (the client side), **ModCreator** (whole mods), **xmod_physics** (Jolt physics), **Codex**,
> **xbots**, writing C++ extensions, and the tools **xcmd** and **xmod Generator**.
> Give the whole file to an AI (Claude, ChatGPT, Gemini…) together with a request such as *"write me an xmod plugin that…"*.
> Everything here was taken from the real source code, the shipped documentation and the GitHub Wiki.

**Links**
- Source code and downloads (all packages are `.zip` files in the repository root): https://github.com/ghibolariuandrei97-del/xmod
- GitHub Wiki (the full documentation, ~50 pages): https://github.com/ghibolariuandrei97-del/xmod/wiki
- Official website (features, docs portal, Pawn → Lua converter, forum, downloads): https://ghibolariuandrei97-del.github.io/xmod-website/
- Forum (GitHub Discussions, also inside the website): https://ghibolariuandrei97-del.github.io/xmod-website/community/
- Pawn → Lua converter (online): https://ghibolariuandrei97-del.github.io/xmod-website/converter/
- xmod Generator (models, maps, sprites from scripts): https://github.com/ghibolariuandrei97-del/xmod-generator

**Versions covered**

| package | version | what | Lua side |
|---|---|---|---|
| xmod core | 0.4.5 | Metamod plugin with Lua 5.4, events, Ham + ReAPI hooks, messages, storage, admin system, libraries | `xmod.*` (alias `x`) |
| Nexus | 3.0 (built into the core) | client side: HUDs, menus, camera, input, 3D, effects; NexusScript = Lua on the player's PC | `require("nexus")`, client scripts in `addons/xmod/client/` |
| xmod_query | built-in extension | SQLite / MySQL, HTTP(S), TCP / UDP, async | `xmod.query.*`, `require("query")` |
| Codex | 1.2.1 | call, hook and patch any native function; named pdata fields; vtables with class names (Windows RTTI); codex_research catalog | `xmod.codex.*`, `require("codex")` |
| ModCreator | 1.0.0 | whole mods: entity classes, NPCs, rounds, teams, objectives, weapons | `xmod.mc.*`, `require("modcreator")` |
| xmod_physics | 1.0.0 | Jolt rigid-body physics: map collision, objects, joints, cars, water, gravity gun | `xmod.physics.*`, `require("physics")` |
| xbots | 1.0.3 | human-like bots, navigation graph | `xmod.bot.*` |
| xcmd | 1.1 | stand-alone tool: build install folders, package manager, live monitor, server browser | — |
| xmod Generator | 2.0 | stand-alone tool: `.mdl` / `.bsp` / `.spr` / skies from XGS scripts | — |

**How this file is organised**
- **Part 0** — orientation, the rules an AI must follow, and a step-by-step course on writing xmod plugins (read first).
- **Part 1** — the xmod core Lua API (complete), with the `metalog` and `translator` libraries.
- **Part 2** — Nexus 3.0: classic client features and NexusScript (Lua on the player's PC).
- **Part 3** — xmod_query: databases, HTTP and sockets.
- **Part 4** — ModCreator.
- **Part 5** — xmod_physics.
- **Part 6** — Codex (native functions).
- **Part 7** — xbots.
- **Part 8** — writing C++ extensions.
- **Part 9** — tools: xcmd and xmod Generator.
- **Part 10** — learning material: your first plugin, cookbook, porting from AMX Mod X, troubleshooting.
- **Appendices** — every ReAPI hook, every Ham function, an index of every Lua function and constant, the default config files.

---

## 0.1 xmod in one minute

xmod is a **Metamod plugin** (`addons/xmod/dlls/xmod_mm_i386.so` on Linux, `xmod_mm.dll` on Windows) that embeds **Lua 5.4** and
replaces what AMX Mod X does with Pawn. Plugins are plain `.lua` text files in `addons/xmod/plugins/`: no compiler, `xmod reload`
reloads them live. Each plugin runs in its own sandbox; a plugin that errors or loops is stopped without taking the server down.

```
            your Lua plugins + libraries  (addons/xmod/plugins/*.lua, lib/*.lua)
                              │ xmod.* API, events, hooks
            ┌─────────────────┴──────────────────┐        C++ extensions (separate Metamod plugins):
            │ xmod core: Lua VM, sandbox,        │◄────── xmod_query · Codex · ModCreator · xmod_physics · xbots
            │ watchdog, events, Ham, ReAPI,      │        each adds a namespace xmod.<name>.*
            │ messages, storage, Nexus server    │
            └─────────────────┬──────────────────┘ ─────► Nexus client (client.dll on the players' PCs, optional)
                         Metamod (or Metamod-R)
                    HLDS / ReHLDS  +  CS 1.6 / ReGameDLL
```

- **Server side**: everything in Parts 1, 3–8 runs on the game server.
- **Client side**: only Nexus (Part 2). Players who install the Nexus `client.dll` get the extras (custom HUDs, mouse menus,
  NexusScript); players without it play normally. Nothing else needs anything on the client.
- **Extensions** are separate Metamod plugins listed after xmod in `addons/metamod/plugins.ini`; each ships a
  `configs/extensions-<name>.ini` that declares its Lua namespace.

## 0.2 Rules an AI must follow when it writes for xmod

1. **Deliver one complete `.lua` file** per plugin (more only if asked), plus the exact install lines:
   the file goes to `cstrike/addons/xmod/plugins/<name>.lua` and the line `<name>.lua` goes into `addons/xmod/configs/plugins.ini`
   (or a `configs/plugins-<package>.ini`), then `xmod reload` or a map change.
2. **Use only functions that exist in this file.** Appendix C lists every core name; Parts 2–7 list the extensions. xmod checks
   every `xmod.*` name when a plugin loads and reports unknown ones — never invent functions from AMX Mod X, SourceMod or Garry's Mod.
   If something is impossible, say so and propose the closest alternative (another hook, a Codex call, a small extension).
3. **Lifecycle**: top-level code runs once when the plugin loads (before the map, before `xmod.cfg`). Register events, commands,
   cvars and libraries there. Precache only inside `xmod.on("precache", …)`. Read cvar *values* inside handlers or the `config`
   event, never at load time. Extension functions (`xmod.mc.*`, `xmod.physics.*`, …) may not be ready at load time: use them in
   events/commands (or the library's `ready`/`when_ready` helpers).
4. **Never block**: no busy loops, no waiting, no `os.execute`/`io`. Delays = `xmod.timer.after/every/times`. Slow work (SQL, HTTP)
   = the async `xmod.query` API with callbacks.
5. **Validate ids in every callback**: a player may have left. In timers and async callbacks check `xmod.player.connected(id)`
   (and `alive` when it matters) before using the id.
6. **Hot events** (`frame`, `prethink`, `postthink`, `cmd_start`, `think`, `touch`, `add_to_full_pack`) run thousands of times per
   second: keep them tiny, cache values, prefer the specific form (`think:<classname>`, `touch:<classname>`).
7. **Return values mean something**: in most events `true` blocks the default action; in Ham/ReAPI pre-hooks return
   `xmod.HC_SUPERCEDE, value` to skip the original. Returning nothing lets everything continue.
8. **Per-player state** belongs in `xmod.player.data(id)` (private to your plugin, cleared on connect/disconnect) or a local table
   cleared on `client_disconnect`.
9. **Names**: prefix cvars and commands with the plugin name (`myplug_enabled`), use `xmod.register(name, version, author)`.
10. **Player-visible text**: colours in chat with `{g}` green, `{t}` team colour, `{y}` default; keep chat under ~188 characters; use
    the `translator` library for multi-language plugins and `metalog` for logs/debugging.
11. **Prefer the shipped libraries** (`util`, `menu`, `vote`, `json`, `query`, `nexus`, `metalog`, `translator`, `modcreator`,
    `physics`) over re-implementing helpers.
12. **Security**: never trust a client (chat text, Nexus messages, menu choices): check access flags (`xmod.player.has_access`),
    team, alive state, money and cooldowns on the server. Never write secrets into files that clients can download.
13. **Be honest** about what is tested: Nexus 3, ModCreator and xmod_physics are new; say when a feature has not been tried on
    a live server.
14. Reply in the user's language.

## 0.3 Writing plugins — a short course

### Step 1: the skeleton
```lua
-- plugins/welcome.lua — greets players and gives them armour on spawn
xmod.register("Welcome", "1.0", "Your name")

xmod.cvar.create("welcome_armor", "100")             -- cvars are created at load ...

xmod.on("client_putinserver", function(id)           -- ... events are registered at load
  xmod.msg.chat(id, "{g}[Welcome]{y} Hi {t}" .. xmod.player.name(id) .. "{y}!")
end)

xmod.on("ham:spawn:player:post", function(id)        -- a Ham hook: after a player spawned
  if not xmod.player.alive(id) then return end
  xmod.player.set_armor(id, xmod.cvar.int("welcome_armor"))   -- cvar values are read inside handlers
end)
```
Install: save as `addons/xmod/plugins/welcome.lua`, add `welcome.lua` to `addons/xmod/configs/plugins.ini`, type `xmod reload`
in the server console. Check with `xmod plugins` (shows loaded / DISABLED and why).

### Step 2: commands
```lua
xmod.cmd.say("/hp", "", function(id, args)           -- chat command; "" = everybody, "d" = needs access flag d
  xmod.msg.chat(id, "{g}[hp]{y} You have {t}" .. xmod.player.health(id) .. "{y} HP")
end, "shows your health")

xmod.cmd.client("myplug_menu", "", function(id, args) -- console command typed by a player (bind-able)
  -- open a menu, see require("menu") in Part 1 §8
end)

xmod.cmd.server("myplug_reset", function(args)       -- server console / rcon command
  xmod.log("reset by the server console")
end)

local U = require("util")
U.cmd("slayall", "e", function(id, args)              -- admin command: client console AND server console (id == 0)
  for _, p in ipairs(xmod.player.all()) do if xmod.player.alive(p) then xmod.player.kill(p) end end
  U.reply(id, "done")
end, "slay everybody (access flag e)")
```

### Step 3: timers, per-player data, cleanup
```lua
xmod.on("client_putinserver", function(id)
  local d = xmod.player.data(id)                      -- private per-player table, cleared on (dis)connect
  d.joined = xmod.time()
  xmod.timer.after(10, function()
    if not xmod.player.connected(id) then return end  -- ALWAYS re-check in timers
    xmod.msg.chat(id, "{g}[info]{y} Type {t}/help{y} for commands.")
  end)
end)

xmod.timer.every(60, function()                       -- repeating; return false from the callback to stop it
  xmod.msg.chat(0, "{g}[ad]{y} Visit our forum!")     -- 0 = everybody
end)
```

### Step 4: hooks that change the game
```lua
-- block a message: hide the "Fire in the hole!" radio text
xmod.on("message:TextMsg", function(name, dest, ent, args)
  for _, v in ipairs(args) do if v == "#Fire_in_the_hole" then return true end end   -- true = the message is dropped
end)

-- change damage with ReAPI (ReGameDLL)
xmod.on("reapi:CBasePlayer_TakeDamage", function(victim, inflictor, attacker, damage, bits)
  if attacker == victim then return xmod.HC_SUPERCEDE, 0 end  -- no self damage: skip the original, return 0
end)

-- a Ham hook on one class (stock CS works too)
xmod.on("ham:weapon_primaryattack:weapon_awp", function(weapon)
  local owner = xmod.ent.get(weapon, "owner")
  if owner > 0 and not xmod.player.has_access(owner, "t") then return xmod.HC_SUPERCEDE end   -- AWP for VIP only
end)
```
Event arguments for every ReAPI hook and Ham function are in Appendices A and B. If a hook is unavailable on a server
(no ReGameDLL), registering it raises an error: wrap optional hooks in `pcall` or check `xmod.reapi.available()`.

### Step 5: saving data
```lua
local V = xmod.vault.open("kills")                    -- typed vault with backups (see Part 1 §6 Storage)
xmod.on("message:DeathMsg", function(name, dest, ent, args)
  local killer = args[1]
  if killer > 0 and killer <= xmod.maxplayers() and xmod.player.connected(killer) then
    V:incr(xmod.player.steamid(killer))               -- counters: v:incr(key [, by])
  end
end)
```
For SQL databases, HTTP requests and sockets use `xmod.query` (Part 3); for simple key-value data `xmod.kv`; for files `xmod.fs`
(only inside `data/` and `configs/`). Check exact signatures in Part 1 §6 before writing storage code.

### Step 6: the client side (optional)
Players with Nexus can see custom HUDs, menus with the mouse and NexusScript windows. Always design so that players without Nexus can
still play (check `N.has(id)` or `N.info(id)`), and validate every message a client sends. See Part 2.

### Step 7: bigger projects
- A whole game mode (zombies, races, custom NPCs, new weapons, rounds and teams) → **ModCreator** (Part 4).
- Physical objects, joints, cars, gravity gun → **xmod_physics** (Part 5).
- Calling or hooking a native game function that has no event → **Codex** (Part 6).
- Native speed or an external library → write a **C++ extension** (Part 8).

### Checklist before handing over a plugin
- [ ] `xmod.register(...)` at the top; every `xmod.*` name exists (Appendix C / the extension parts).
- [ ] Precache only in the `precache` event; cvar values read inside handlers.
- [ ] Every timer / async callback re-checks `connected` / `alive`.
- [ ] No loops that wait; hot events are tiny.
- [ ] Return values: `true` only where you mean to block; `HC_SUPERCEDE` only with the value the original should return.
- [ ] Access flags on admin commands; client input validated.
- [ ] The install lines (file path + `plugins.ini` line, extension lines if needed) are given.

### The most common mistakes (and the fix)
| mistake | fix |
|---|---|
| reading a cvar at load time and getting the default | read it in the `config` event or in the handler |
| `xmod.precache.model` outside `precache` | call it inside `xmod.on("precache", …)` (returns the index) |
| using AMXX names (`client_print`, `register_clcmd`, `cs_set_user_money`) | use the xmod equivalents (Part 1 §9 cheat sheet, Part 10 porting guide) |
| a timer that uses a player who left | `if not xmod.player.connected(id) then return end` |
| ham hook on a function that passes a `Vector` (TraceAttack…) | use the matching `reapi:` hook |
| sending a user message inside another message handler | allowed in xmod (messages are buffered), see Part 1 §3 |
| using `xmod.mc.*` / `xmod.physics.*` at top level | use them in events/commands; extensions attach after scripts load |
| one huge `frame` handler | use timers or the specific per-class events |


---

# Part 1 — xmod core: the Lua API

> Source: `xmod_skills.md` (generated from the running build). Wiki: https://github.com/ghibolariuandrei97-del/xmod/wiki/Core-Overview

## 1. What xmod is
- Metamod plugin (`xmod_mm_i386.so` on Linux, `xmod_mm.dll` on Windows), C++17 + embedded Lua 5.4. CS 1.6 / GoldSrc, 32-bit.
- Scripts are plain `.lua` text files: **no compiling**, `xmod reload` hot-reloads them.
- Each plugin runs in its **own sandbox environment** (globals you assign are private; reads fall back to the shared globals).
  No `io`, `os.execute`, `debug`, `package`, `dofile`, `loadfile`. Available: `base`, `table`, `string`, `math`, `utf8`, and `os.time/clock/date`.
  `print(...)` writes to the server log.
- Safety limits: a watchdog thread aborts any **single script call** that runs longer than `xmod_script_timeout` ms (default **100**, `0` = off; plugin loading gets 10x, min 1 s). Time spent inside an extension's synchronous function (native code) does not count (0.4.2).
  It costs nothing on the normal path (no per-instruction hook; the abort hook is installed only after an overrun). It cannot interrupt time spent inside one C function (e.g. a huge `string.rep`).
  Lua memory cap **96 MB**; a plugin that raises **25 errors** is disabled automatically (others keep running). Errors are logged with a traceback: server console (also on a listen server), Metamod log, and `addons/xmod/data/xmod_errors.log`; `xmod plugins` shows why a plugin is DISABLED (0.3.1+).
  Ownership follows the code (0.3.1+): a function of your plugin that a library calls back (e.g. a Nexus `on_click`) still counts as your plugin for `xmod.player.data`, timers, `xmod.on`, commands and logs.
- Hooks: engine/DLL events, user-message interception, **Ham** (virtual function hooks, stock CS and ReGameDLL) and
  **ReAPI hookchains** (ReGameDLL required). All are just events on the same event bus (`xmod.on`).
- `x` is an alias for `xmod`. Player ids are `1..xmod.maxplayers()` and are also their entity indices. Entities are plain integers (edict index), never pointers.

## 2. Files and layout (`cstrike/addons/xmod/`)
```
dlls/xmod_mm_i386.so | xmod_mm.dll      the Metamod module
configs/plugins.ini     list of plugin files (one per line, ';' comments, subfolders allowed e.g. examples/foo.lua)
configs/plugins-*.ini   more plugin lists, read after plugins.ini (alphabetical; like AMXX) - add-on packages ship their own
configs/users.ini       admins (AMXX format)        configs/xmod.cfg   cvars, exec'd every map start
configs/maps.ini        maps for votes/menus         configs/ads.ini    server ad lines
configs/extensions.ini  Lua namespaces of extensions configs/query.ini  xmod_query: DB profiles, allow-lists, limits
configs/extensions-*.ini more namespaces (an extension package ships configs/extensions-<name>.ini)
plugins/*.lua           plugins        lib/*.lua  shared libraries (require("name"))
data/                   writable: *.kv stores, vaults/, logs/ (metalog .md files) (xmod.fs.write only allows data/ and configs/)
lang/*.txt              dictionaries of lib/translator.lua (AMXX format)
```
Install: add `linux addons/xmod/dlls/xmod_mm_i386.so` (Linux) or `win32 addons/xmod/dlls/xmod_mm.dll` (Windows) to `addons/metamod/plugins.ini`.
To add a plugin: put `myplugin.lua` in `plugins/`, add the line `myplugin.lua` to `configs/plugins.ini`, then `xmod reload` (or restart).
Server console: `xmod version | plugins | cmds | ext | reload`.

## 3. Lifecycle (order of events)
1. Metamod loads xmod → **scripts execute top-to-bottom once** (register commands/events/cvars here; this is the "plugin_init" for most things).
2. Per map: world spawn → `precache` → ServerActivate → `init(maxplayers)` → (2 frames later, after `xmod.cfg` was exec'd) `config`
   → gameplay events → `map_end` (ServerDeactivate). Timers survive map changes. `shutdown` fires when xmod unloads.
3. `xmod reload` re-creates the Lua state and re-runs all scripts, then fires `init` and `config` (not `precache`; precache calls fail after the map started).
- Top-level code runs *before* cvars from `xmod.cfg` are applied: read cvar values inside handlers / the `config` event, not at load time.
- Per-player state: `xmod.player.data(id)` returns a Lua table private to your plugin; it is cleared when the player connects/disconnects.

### Bots, message safety (important)
- **Bots are real players for xmod** (`xmod.player.is_bot(id)` is true). ReGameDLL/CS bots bypass Metamod's ClientConnect, so xmod registers them from the engine's `CreateFakeClient`: `client_connect` fires with ip `127.0.0.1`, `client_putinserver` fires at the bot's first think, and any client edict xmod missed (e.g. xmod loaded mid-game) is registered lazily. `xmod.player.all()` includes bots; `xmod.msg.chat/hud(0, ...)` skips them.
- **Ham on bots:** bots use their own class vtable, so a hook on `player` is also installed into the bot vtable at the bot's first think (the bot's very first spawn can be missed).
- **GoldSrc allows only ONE open message.** xmod makes this safe: a game message that has `message:<Name>` listeners is captured, your handlers run while the engine has *no* message open, then it is replayed (or dropped if a handler returns `true`). So inside any `message:*` handler you may freely call `xmod.msg.*`, `xmod.player.kill`, `give_item`, `set_team`, … `xmod.msg.begin()…finish()` is buffered and sent atomically at `finish()`; if the script errors in between, the half-built message is discarded. If Lua ever runs while a pass-through message is open, sending natives are queued and flushed right after that message ends (their return values are then assumed successful).

## 4. Writing a plugin — template
```lua
xmod.register("My Plugin", "1.0", "Andrew")          -- name, version, author (optional but recommended)
local U = require("util")                            -- optional libs: util, menu, vote, json

xmod.cvar.create("myp_enabled", "1")                 -- cvars: create at load, read with xmod.cvar.int/num/get inside handlers

xmod.on("client_putinserver", function(id)           -- events
  xmod.msg.chat(id, "{g}[myp] {y}Welcome {t}" .. xmod.player.name(id))
end)

U.cmd("hello", "", function(id, args)                -- registers xmod_hello + amx_hello, client AND server console (id==0 for server)
  U.reply(id, "hi " .. (args[1] or "world"))
end, "hello [name]")

xmod.cmd.say("/hi", "", function(id, args) xmod.msg.chat(id, "hi!") end)   -- chat command, flags "" = everyone
```
Conventions: prefix cvars with the plugin name; always re-check `xmod.player.connected(id)` inside timers/callbacks;
never loop/wait (use timers); keep `frame`, `prethink`, `postthink`, `cmd_start`, `touch`, `think` handlers tiny (they are hot);
chat text is cut at ~188 chars; use different HUD `channel` (1–4) for messages that must not overwrite each other.

## 5. Event bus
`xmod.on(event, fn [, priority=0])` (higher priority runs first) · `xmod.off(event, fn)` · `xmod.emit(event, ...)` → `nil|true|false`.
Handler return values: **`true` = consume/block** (stops other handlers and the default action where applicable),
**`false, "reason"` = reject** (client_connect), nothing = pass. Custom events: any other name works (`xmod.emit("my_event", a, b)`).

| Event | Args | Notes |
|---|---|---|
| `precache` | – | once per map, the only place `xmod.precache.*` works |
| `init` | maxplayers | map loaded |
| `config` | – | after xmod.cfg; read cvars here |
| `map_end` | – | |
| `shutdown` | – | |
| `frame` | – | every server frame (hot) |
| `client_connect` | id, name, ip | return `false, "reason"` to reject |
| `client_putinserver` | id | player fully in game |
| `client_disconnect` | id | |
| `client_infochanged` | id, oldname, newname | name/setinfo change |
| `client_command` | id, cmd, args | every client console command (say/menuselect/…); `true` blocks |
| `chat` | id, text, team_only | before say/say_team is processed; `true` blocks the message |
| `prethink` / `postthink` | id | per player per frame (hot) |
| `cmd_start` | id, buttons, impulse, forwardmove, sidemove, upmove | use `xmod.IN_*` masks |
| `touch` / `touch:<classname>` | ent, other | `true` blocks the touch |
| `think` / `think:<classname>` | ent | hot |
| `spawn` | ent, classname | entity spawned (post) |
| `emit_sound` | ent, channel, sample, volume, attn, flags, pitch | `true` blocks the sound |
| `add_to_full_pack` | ent, host, is_player (0/1) | **hottest hook** (every entity x every client x every frame). Return `true` = hide `ent` from client `host`. Must be registered at plugin top level while the server starts (restart after adding it) |
| `add_to_full_pack:post` | ent, host, is_player, ret | fires only for entities that were sent to the client; `xmod.fullpack.set_render/set_effects/set_origin` modify what that client sees; return `true` hides it |
| `message:<Name>` | name, dest, ent, args | user message observer; `args` = table of written values in order (numbers/strings); `true` blocks. e.g. `message:DeathMsg` args `{killer, victim, headshot, weapon}`; svc messages are `message:svc:<n>` (e.g. `message:svc:30` = intermission) |
| `reapi:<Hook>[:post]` | see appendix A | ReGameDLL hookchains |
| `ham:<func>:<classname>[:post]` | see appendix B | virtual hooks |

Native hooks (reapi/ham): pre-hook args = `(this_ent, args…)`; post-hook args = `(this_ent, args…, return_value)`.
Pre-hook may return `xmod.HC_SUPERCEDE, value` (skip the original and return `value`), `xmod.HC_BREAK` (stop other plugins, still run original),
or nothing (`xmod.HC_CONTINUE`). `xmod.hook.set_arg(n, value)` changes numeric arg `n` (1-based, **not counting `this`**) before the original runs.
`xmod.reapi.available()` → bool; `xmod.reapi.list()` / `xmod.ham.list()` → names. Registering an unknown/unavailable hook raises an error at `xmod.on` time
(wrap in `pcall` or check `xmod.reapi.available()` first). Ham needs a classname: `player`, `weapon_ak47`, `func_door`, `info_target`, …
Not supported in Ham: functions that pass/return `Vector` by value (traceattack, eyeposition, …) — use the matching ReAPI hook instead.

## 6. API reference
### Core
`xmod.register(name, version, author)` · `xmod.on/off/emit` · `xmod.export(name, fn)` · `xmod.call(name, ...)` (call another plugin's exported function; returns its results)
· `xmod.has_export(name)` · `xmod.plugins()` (list of `{name,version,author,file,enabled}`) · `xmod.time()`/`xmod.gametime()` (seconds since map start)
· `xmod.exec(cmd)` (server command) · `xmod.flags("abc")` → bitmask · `xmod.log(text)` · `xmod.error(text)` · `xmod.server_print(text)` · `xmod.map()` · `xmod.map_valid(name)`
· `xmod.maxplayers()` · `xmod.is_dedicated()` · `xmod.version` · `xmod.gamedir` · `require("lib")`.

### Players — `xmod.player.*` (id = 1..maxplayers; most functions raise an error for invalid/disconnected ids)
`connected(id)` (any connection state, safe for any int) · `ingame(id)` (fully joined) · `all()` → list of in-game ids · `name` · `ip` (`"a.b.c.d:port"`) · `steamid` · `userid` · `is_bot` · `alive`
· `team(id)` 0 unassigned, 1 T, 2 CT, 3 spectator · `set_team(id, 1|2|3)` · `team_name(n)`
· `health/set_health` · `armor/set_armor` · `frags/set_frags` · `money/set_money(id, v[, update_hud=1])` (0–16000)
· `origin(id)`→x,y,z · `set_origin(id,x,y,z)` · `velocity/set_velocity` · `view_angles(id)`→pitch,yaw,roll · `ping(id)`→ping,loss
· `kill(id)` · `kick(id[, reason])` · `give_item(id, "weapon_ak47"|"item_*"|"ammo_*")` (true/false) · `strip_weapons(id)` (removes every weapon/item incl. C4 and shield, like `fm_strip_user_weapons`; give `weapon_knife` back yourself)
· `access(id)` bitmask · `set_access(id, mask)` · `has_access(id, "abc"|mask)` (all flags required) · `infokey(id, key)` · `set_infokey(id, key, value)`
· `find(key)` → `id, hits` (`hits==1` means unique; key = partial name, `#userid`, or `STEAM_…`) · `data(id)` → per-plugin per-player table.

### Entities — `xmod.ent.*` (ent = edict index; players are ents too)
`valid(e)` · `create(classname)` → ent|0 · `spawn(e)` · `remove(e)` (not players) · `classname(e)` · `find(start_ent, value[, field="classname"])` → next ent|0 (iterate with start=0)
· `find_sphere(x,y,z,radius)` → list · `set_origin(e,x,y,z)` · `set_model(e, path)` · `set_size(e, minx,miny,minz, maxx,maxy,maxz)`
· `get(e, field)` / `set(e, field, value[, y, z])` — vectors take/return 3 numbers.
Fields — float: health max_health armorvalue takedamage dmg dmgtime speed maxspeed gravity friction frags fov nextthink ltime animtime framerate frame scale renderamt fuser1-4;
int: flags movetype solid effects deadflag sequence gaitsequence skin body rendermode renderfx button impulse weapons team playerclass spawnflags waterlevel watertype modelindex colormap iuser1-4 oldbuttons groupinfo;
vector: origin oldorigin velocity basevelocity angles avelocity v_angle punchangle mins maxs absmin absmax size view_ofs rendercolor movedir vuser1-4;
string: classname targetname target model globalname netname message noise noise1-3 viewmodel weaponmodel (0.4.3: first/third person weapon model, e.g. zombie claws: `xmod.ent.set(id, "viewmodel", "models/x/v_claws.mdl")` after the model was precached; set it again on `ham:item_deploy:weapon_knife:post`); entity (index, 0 = none): owner enemy aiment groundentity chain dmg_inflictor euser1-4.
Raw private data: `xmod.mem.get_int/set_int/get_float/set_float(ent, offset[, linux_diff])` — offset in **4-byte units** as in AMXX `get_pdata_int`; on Linux `linux_diff` is added (players: `xmod.mem.LINUX_PLAYER` = 5). Unsafe: wrong offsets crash the server.
Traces: `xmod.trace.line(x1,y1,z1, x2,y2,z2 [, flags=0 [, ignore_ent=0]])` → `{fraction, ent, x,y,z, nx,ny,nz, startsolid, allsolid}`;
`xmod.trace.hull(x1,y1,z1,x2,y2,z2, hull [, flags [, ignore]])`; `xmod.trace.contents(x,y,z)`.
Constants: `FL_ONGROUND FL_DUCKING FL_FROZEN FL_GODMODE FL_NOTARGET FL_FAKECLIENT FL_SPECTATOR FL_CLIENT MOVETYPE_NONE/WALK/NOCLIP/FLY/TOSS SOLID_NOT/BBOX/TRIGGER IN_ATTACK IN_ATTACK2 IN_JUMP IN_DUCK IN_FORWARD IN_BACK IN_MOVELEFT IN_MOVERIGHT IN_USE IN_RELOAD TRACE_NORMAL TRACE_IGNORE_MONSTERS TRACE_IGNORE_GLASS TEAM_UNASSIGNED TEAM_T TEAM_CT TEAM_SPEC RENDER_NORMAL RENDER_TRANSCOLOR RENDER_TRANSTEXTURE RENDER_GLOW RENDER_TRANSALPHA RENDER_TRANSADD FX_NONE FX_PULSE_SLOW FX_PULSE_FAST FX_DISTORT FX_GLOWSHELL EF_NODRAW EF_BRIGHTLIGHT EF_DIMLIGHT` (all directly on `xmod`; values in Appendix C).

### Messages — `xmod.msg.*`
High level (`id` 0 = all in-game human players):
- `chat(id|0, text [, sender_id])` coloured chat, max ~186 bytes. Colour codes (any style, mix freely):
  default `{y}` `{n}` `{default}` `^1` `!y` · team colour `{t}` `{team}` `^3` `!t` · green `{g}` `{green}` `^4` `!g` ·
  `{red}` `{blue}` `{grey}` = this message's team colour is red / blue / grey (one per message). `sender_id`: whose team colour `{t}` uses (default: the receiver's).
- `print(id|0, "console"|"center"|"chat", text)`
- `hud(id|0, text, {r=0,g=255,b=0, x=-1,y=0.35, hold=4, fadein=0.2, fadeout=0.5, channel=1, effect=0})` (x/y −1 = centred)
- `fade(id|0, seconds, hold, flags, r,g,b,a)` · `shake(id|0, amplitude, seconds, frequency)`
- `show_menu(id, keys_bitmask, seconds(-1 = until closed), text)` — raw VGUI-style menu text (`\y \r \w \d` colour codes), auto-chunked; selections arrive as client command `menuselect N` (use `require("menu")` instead).
- `block(name, true|false)` — drop a user message completely (e.g. `xmod.msg.block("HostagePos", true)`).
Low level: `xmod.msg.begin(dest, name_or_id [, x,y,z [, ent]])`, `byte char short long angle coord string entity`, `finish()`. Dest constants `xmod.msg.BROADCAST ONE ALL INIT PVS PAS ONE_UNRELIABLE TEMPENTITY`.

### Commands
- `xmod.cmd.client(name, flags, fn(id, args) [, desc])` — console command; `flags` = access letters required ("" = all).
- `xmod.cmd.say(trigger, flags, fn(id, args) [, desc])` — chat command; matches the first word of the chat line case-insensitively ("/menu", "nextmap"); `args` = words after the trigger.
- `xmod.cmd.server(name, fn(args) [, desc])` — server console command.
- `args` table: `args[1..n]`, `args.n`, `args.text` (raw rest of line). A command handler **consumes** the command unless it returns `false` (so `return false` in a say command lets the text appear as normal chat).
- Library shortcut: `U.cmd(name, flags, fn(id, args), desc)` registers `xmod_<name>` and `amx_<name>` for client + server console; `id == 0` for the server console.

### Cvars — `xmod.cvar.*`
`create(name, default [, flags])` (no-op if it exists; flags `xmod.cvar.SERVER|ARCHIVE|PROTECTED|SPONLY`) · `get(name)`→string · `num(name)`→float · `int(name)` · `set(name, value)` (no `"`, `;`, newline)
· `exists(name)` · `watch(name, fn(name, old, new))` (polled 2×/s) · `query_client(id, cvarname, fn(id, cvar, value))` (needs engine support).

### Timers — `xmod.timer.*` (return an id; callbacks receive the extra args; **return `false` to cancel**; survive map changes)
`after(seconds, fn, ...)` · `every(seconds, fn, ...)` · `times(count, seconds, fn, ...)` · `cancel(id)`.

### Storage and files
`xmod.kv.get(store, key [, default])` · `set(store, key, value)` (values are strings) · `del` · `save(store)` · `keys(store [, prefix])` — persisted in `data/<store>.kv` (flushed on map end/shutdown/save).
`xmod.fs.read(rel)` (relative to `addons/xmod/`) · `read_game(rel)` (relative to the mod dir, e.g. `mapcycle.txt`) · `write(rel, text [, append])` (only `data/…` and `configs/…`) · `exists(rel)` · `exists_game(rel)`. Paths with `..`, absolute paths and `:` are rejected. For tables use `xmod.vault`.

**`xmod.vault` — nVault + nVault-array replacement (use this for player data).** Values keep their type: numbers (integer / float),
strings, booleans and **tables** (arrays, nested). Every entry has a timestamp (unix seconds) for pruning. Files: `data/vaults/<name>.vault`,
written atomically with a `.bak` backup and a checksum (a damaged file is restored from the backup automatically). Saved on map end,
shutdown, `v:save()` and every 2 minutes when changed.
```lua
local v = xmod.vault.open("ranks")             -- name: 1..48 of [A-Za-z0-9_-]
v:set(key, value [, timestamp])                -- key: string/number (1..255 bytes); value nil = remove; functions cannot be stored
local value, ts = v:get(key [, default])
v:has(key) · v:remove(key) · v:touch(key [, ts]) · v:timestamp(key) · v:count() · v:clear() · v:save()
v:incr(key [, by=1]) -> new value             -- counters
v:keys([prefix]) -> {keys}                    -- sorted
v:each(function(key, value, ts) [return false to stop] end [, prefix])
v:prune(older_than_seconds) / v:prune(start_ts, end_ts) -> removed   -- entries with timestamp 0 are never pruned
xmod.vault.list() -> {names}
-- e.g.  v:set(xmod.player.steamid(id), { level = 7, xp = 1234, items = { "sword", "shield" } })
```

### AddToFullPack, performance and diagnostics
- `xmod.fullpack.set_render(mode, amount, fx, r, g, b)` (nil keeps a value) · `get_render()` · `set_effects(mask)` · `set_origin(x,y,z)` — only inside `add_to_full_pack:post` handlers. Constants: `RENDER_NORMAL/TRANSCOLOR/TRANSTEXTURE/GLOW/TRANSALPHA/TRANSADD`, `FX_NONE/GLOWSHELL/PULSE_SLOW/PULSE_FAST/DISTORT`, `EF_NODRAW/BRIGHTLIGHT/DIMLIGHT`.
- **Native hide table (fast path, no Lua per entity):** call `xmod.fullpack.native()` once at plugin load (installs the hook), then at a low rate (e.g. 1 Hz timer) call `xmod.fullpack.hide(host, ent, true|false)`, `xmod.fullpack.hide_all(ent, true|false)`, `xmod.fullpack.clear()`. C++ applies the table every frame (~14 ns per check). The table is cleared on map change. `xmod.maxentities()` gives the edict count.
- `xmod.stats.enable(bool)` · `reset()` · `get()` → list `{name, calls, total_us, avg_us, max_us, handlers}` sorted by CPU time (names: event names, `<timers>`, `<commands>`) · `info()` → `{frames, wall_s, fps, lua_kb, on, frame_ms_avg, frame_ms_max}`. Call counts are exact; timing is sampled (every call for the first 256, then 1 in 16), so it costs ~10 ns per event and `max_us` is the slowest *sampled* call (use `frame_ms_max` to spot hitches).
- `xmod.trace.line_n(...)` = `trace.line` without the result table (8 return values: fraction, ent, x, y, z, nx, ny, nz) — ~10x cheaper.
- **Real listen-server measurement (Windows build, 1 human + bots, 20 000 add_to_full_pack calls/s):** a counter-only Lua handler costs ~0.63 µs per call (about 1.3 % of a core at that rate); once-per-frame events (prethink, cmd_start, frame) show 3–30 µs per call because their code/data is cold in cache by the time the next frame comes. Mock-engine numbers below are 5–7x lower because they run in a tight loop with warm caches.
- Measured on a 3 GHz-class x86 core with the mock engine (not a live server!): empty Lua function call ~13 ns; `xmod.player.health(id)` ~18 ns; `xmod.ent.get(e,"health")` ~27 ns (`"origin"` ~50 ns); `xmod.cvar.int` ~200 ns; `string.format` ~450 ns; table creation ~105 ns; one hooked Lua call from the engine (dispatch + handler) ~85–90 ns idle, ~180 ns with two native calls and math. A full 20-player server can see ~1–3 million `add_to_full_pack` calls/s: Lua handlers there cost 10–50 % of a core, the native hide table ~2 %. **Rule: per-entity/per-frame hooks should do almost nothing in Lua; decide in Lua at low frequency, apply natively.**
- `plugins/xmod_debug.lua` (+ `configs/xmod_debug.cfg`) is the diagnostics plugin: logs everything to `data/xmod_debug.log`, writes PERFORMANCE REPORTS from `xmod.stats`, `xmod_dbg test` (API self-test, PASS/FAIL), `xmod_dbg bench` (micro-benchmarks), AddToFullPack stress modes (`xmod_dbg mode 0-4`).

### Extensions, async calls and `xmod.query` (SQL / HTTP / sockets)
- **Extensions** are separate Metamod plugins (C++) that add functions as `xmod.<namespace>.<fn>`. They are listed after xmod in metamod's `plugins.ini` and attach **after** the Lua scripts were loaded: use their functions from `config`/`init`/gameplay events and commands, **never at the top level of a script**. Namespaces listed in `configs/extensions.ini` (`query` is) exist as tables at load time, so `local q = xmod.query` at the top is fine. `xmod.ext.available("query" [, "http_get"])` → bool · `xmod.ext.list()` → `{name, version, functions, loaded}` · console `xmod ext`. Calling a function whose extension is not loaded raises a Lua error. To write a new extension, see Part III.
- **Async convention:** the **last argument is a callback `function(err, result)`**; `err` is `nil` on success, otherwise a string and `result` is `nil`. The call returns a job id at once; the callback runs later on the game thread (never while your current function is still running). `xmod.async.cancel(id)` drops the callback · `xmod.async.stats()`. Always re-check `xmod.player.connected(id)` inside callbacks. Callbacks are dropped after `xmod reload`.
- **`xmod.query`** (extension `xmod_query`; settings, credentials and allow-lists in `configs/query.ini` — scripts never see passwords):
  - Sync: `status()` → `{version, sqlite, mysql (bool), mysql_note, http, profiles, open_databases, open_sockets}` · `profiles()` → `{{name, driver}}` · `reload_config()`.
  - SQL: `open(profile, cb)` → `db` handle (integer; profile = `[db:NAME]` in query.ini, driver `sqlite` or `mysql`) · `exec(db, sql [, params], cb)` → `{rows = {{col = value, ...}, ...}, columns = {...}, affected, insert_id, truncated}` · `close(db, cb)`. `params` is an array for `?` placeholders (numbers, strings, booleans; SQL NULL = `require("query").NULL`) — **always use placeholders for player-supplied text**. NULL columns are absent from a row (`row.col == nil`). All `exec` calls on one handle run **in the order you call them**, one at a time, so you may fire several without nesting callbacks (`BEGIN`, statements, `COMMIT`). Results are capped at `max_rows` (then `truncated = true`). Open one handle in `config` and keep it; do not open per query. SQLite files live in `addons/xmod/data/`. SQLite accepts several `;`-separated statements when there are no params; MySQL takes one statement per `exec`.
  - HTTP: `http_get(url [, opts], cb)` · `http_post(url, body [, opts], cb)` · `http(method, url [, opts], cb)` → `{status, body, headers (lower-case keys), truncated, backend}`. `opts`: `headers = {["Content-Type"] = "application/json"}`, `body`, `timeout` (seconds), `max_bytes`, `follow` (default true). A 404/500 is a normal result (check `status`); `err` is only for network/TLS/timeout/not-allowed. HTTPS: built in on Windows; on Linux it needs the 32-bit libcurl installed (plain http works without). Use `require("json")` for JSON bodies.
  - Sockets: `tcp_request(host, port, data [, opts], cb)` (connect, send, read, close) → `{data, bytes, timed_out, closed}`; opts `timeout`, `max_bytes`, `read_until = "\n"` (stop when this text was received), `read = false` (send only) · `udp_request(host, port, data [, opts], cb)` → `{data, from}` · `resolve(host, cb)` → list of IPs · persistent: `tcp_open(host, port [, opts], cb)` → handle, `tcp_send(h, data [, opts], cb)` → bytes, `tcp_recv(h [, opts], cb)` → `{data, bytes, timed_out, closed}`, `tcp_close(h, cb)` (calls on one handle run in order). Hosts must be allowed by `http_allow` / `socket_allow` in query.ini.
  - Helper lib: `local Q = require("query")` → `Q.NULL`, `Q.with(profile, function(db, done) ... done() end [, on_error])`. Example plugin: `plugins/examples/query_demo.lua`.
```lua
local db
xmod.on("config", function()
  if db or not xmod.ext.available("query") then return end
  xmod.query.open("main", function(err, h) if err then return xmod.error(err) end
    db = h; xmod.query.exec(db, "CREATE TABLE IF NOT EXISTS pts(steamid TEXT PRIMARY KEY, points INTEGER NOT NULL DEFAULT 0)", function(e) if e then xmod.error(e) end end)
  end)
end)
xmod.cmd.say("/points", "", function(id)
  if not db then return end
  xmod.query.exec(db, "SELECT points FROM pts WHERE steamid = ?", { xmod.player.steamid(id) }, function(err, res)
    if err or not xmod.player.connected(id) then return end
    xmod.msg.chat(id, "{g}[pts] {y}You have {t}" .. (res.rows[1] and res.rows[1].points or 0) .. "{y} points")
  end)
end)
```
- `xmod.cvar.get/num/int` return an empty value for `rcon_password` and cvars flagged protected (`sv_password`).

### Sound and precache
`xmod.sound.emit(ent, channel, "sample.wav" [, volume=1, attn=0.8, flags=0, pitch=100])` (channels `xmod.sound.CHAN_AUTO/WEAPON/VOICE/ITEM`)
· `xmod.precache.sound/model/generic(path)` — **only inside the `precache` event**. Return the engine index, or **0** when the precache was
refused (the server never crashes): outside the precache event, file missing on the server, a non-model passed to `model()` (only .mdl/.spr/.bsp),
a `sound/` prefix given to `sound()` (sound paths are relative to `sound/`), bad path, or the engine list nearly full (512). Every refusal is
logged with the plugin's file and line.

## 7. Admin system (plugins/admin.lua + admin_cmds.lua)
- `configs/users.ini` lines: `"auth" "password" "access" "account flags"`. Account flags: `a` kick on bad password, `b` auth is clan tag (name prefix), `c` auth is SteamID, `d` auth is IP, `e` skip password check; none = exact name. Password: player runs `setinfo _pw "pass"`.
- Access letters: `a` immunity · `b` reserved slot · `c` kick · `d` ban/unban · `e` slay/slap/team/gag · `f` map/restart · `g` cvars · `h` configs/admin management · `i` admin chat/say · `j` votes · `k` sv_password · `l` rcon · `m` fun (hp, god, noclip, teleport, give…) · `n`–`t` free for custom plugins · `u` admin menu · `z` normal user (everybody has `z` via `xmod_default_access`).
- Console: `xmod_who`, `xmod_admins`, `xmod_reloadadmins`, `xmod_addadmin <auth> <access> [pass] [flags]`, `xmod_removeadmin <auth>`; moderation: `xmod_kick/ban/addban/unban/slay/slap/team/swap/nick/map/restart/cvar/cfg/rcon/votemap/votekick/vote/cancelvote/say/csay/hsay/psay/chat/gag/ungag`; fun: `xmod_hp/armor/money/god/noclip/freeze/blind/give/teleport/bring/goto`. Every command also exists as `amx_<name>`. Targets: name part, `#userid`, `STEAM_…`, `@all @t @ct @spec @alive @dead @bots @me`. Say: `/admin` menu, `@text` talks to admins.
- Exports usable by other plugins: `xmod.call("admin.kick", admin_id, target_id, reason)`, `"admin.ban"(admin, target, minutes, reason)`, `"admin.slay"(admin, target)`, `"admin.slap"(admin, target, damage)`, `"admin.team"(admin, target, 1|2|3)`, `"admin.map"(admin, mapname)`, `"maps.list"()`, `"admin.reload"()`.
- Cvars: `xmod_show_activity` (0/1/2), `xmod_default_access`, `xmod_admin_join_msg`, `xmod_flood_time`, `xmod_gag_default`, `xmod_vote_*`, `xmod_extend_*`, `xmod_ads_*`, `xmod_reserved_slots`, `xmod_killstreaks`.

## 8. Libraries (`require("name")`; each returns a table)
**util**: `flag(letter)` · `flags_to_string(mask)` · `split(s, sep)` · `trim(s)` · `startswith(s, p)` · `clamp(v, lo, hi)` · `fmt_time(sec)` ("m:ss") · `shuffle(t)` ·
`name(id)` (0 → "SERVER") · `reply(id, text)` (console or server) · `say(text)` (chat to all) · `activity(admin, text)` (respects xmod_show_activity) · `log(file, text)` (→ data/file) ·
`cmd(name, flags, fn, desc)` · `target(caller, arg, {multi, alive, dead, nobots, self})` → `list | nil, err` · `target1(caller, arg, opts)` → `id | nil, err` (respects immunity) ·
`each_player(fn)` · `count_humans()` · `is_admin(id)` · `admins()` · `timeleft()` (seconds or nil if no limit) · `IMMUNITY`.
**menu**: `menu.show(id, {title="…", items={{"Label", value}, …}, on_select=function(id, label, value) end, timeout=-1})` (auto-paged: 7 items/page, 8 next, 9 back, 0 exit) · `menu.close(id)` · `menu.is_open(id)`.
**vote**: `vote.start{title, options={…}, time=15, voters=function(id) return true end, on_done=function(winner_index|nil, counts, total) end}` → `true | false, reason` · `vote.running()` · `vote.finish()`.
**json**: `json.encode(value [, pretty])` · `json.decode(str)` → value | nil, err.
**query**: `Q.NULL` (SQL NULL in parameter lists) · `Q.with(profile, function(db, done) ... done() end [, on_error])` (open, use, close) — see "xmod.query" above.
**nexus**: the client-side library — Part II.
**metalog**: debug + logging system (levels, Markdown log files in `data/logs/`, master switch that turns debug functions into empty functions) — Part I-b.
**translator**: multi-language texts (AMXX-format `lang/*.txt`, per-player language, `/lang` menu) — Part I-b.
Writing a library: put `lib/<name>.lua`, end with `return M`. Libraries are loaded once, run as their own pseudo-plugin (handlers they register belong to the library).

## 9. AMX Mod X → xmod cheat sheet
| AMXX (Pawn) | xmod (Lua) |
|---|---|
| `register_plugin(n,v,a)` | `xmod.register(n,v,a)` |
| `plugin_init / plugin_precache / plugin_cfg / plugin_end` | top-level code / `precache` / `config` / `shutdown` |
| `register_clcmd("x", "fn", ADMIN_KICK)` | `xmod.cmd.client("x", "c", fn)` (say: `xmod.cmd.say`) |
| `register_concmd` (both consoles) | `U.cmd("x", "c", fn)` |
| `register_srvcmd` | `xmod.cmd.server` |
| `read_argv(1, buf)` / `read_args` | `args[1]` / `args.text` |
| `register_event("DeathMsg","fn","a")` | `xmod.on("message:DeathMsg", fn)` |
| `register_logevent` | use `xmod.on("message:…")`, reapi `CSGameRules_*` hooks, or chat/`client_command` |
| `client_connect/putinserver/disconnect/infochanged` | same event names |
| `client_PreThink / client_PostThink` | `prethink` / `postthink` |
| `RegisterHam(Ham_TakeDamage,"player","fn")` | `xmod.on("ham:takedamage:player", fn)` (`:post` = Post) |
| `SetHamParamFloat(4, v)` | `xmod.hook.set_arg(3, v)` (n excludes `this`) |
| `return HAM_SUPERCEDE` / `SetHamReturnInteger` | `return xmod.HC_SUPERCEDE, value` |
| `RegisterHookChain(RG_CBasePlayer_TakeDamage, "fn")` | `xmod.on("reapi:CBasePlayer_TakeDamage", fn)` |
| `set_task(2.0,"fn",id)` / `remove_task` | `xmod.timer.after(2.0, fn, id)` / `xmod.timer.cancel(tid)` (repeat: `every`, `times`) |
| `get_user_name/authid/ip/userid` | `xmod.player.name/steamid/ip/userid` |
| `is_user_connected/alive/bot` | `xmod.player.connected/alive/is_bot` |
| `get_user_health / set_user_health` (also armor, frags) | `xmod.player.health/set_health` … |
| `get_user_origin / entity_get_vector(id, EV_VEC_origin)` | `xmod.player.origin(id)` / `xmod.ent.get(e, "origin")` |
| `pev(id, pev_health)` / `set_pev` | `xmod.ent.get(id, "health")` / `xmod.ent.set(id, "health", v)` |
| `get_pdata_int(id, ofs, linux)` | `xmod.mem.get_int(id, ofs, linux)` |
| `cs_get_user_team / cs_set_user_team` | `xmod.player.team / set_team` |
| `cs_get_user_money / cs_set_user_money` | `xmod.player.money / set_money` |
| `give_item / fm_give_item` | `xmod.player.give_item` |
| `client_print(id, print_chat, …)` / `client_print_color` | `xmod.msg.chat(id, "{g}…")` / `xmod.msg.print(id,"chat"|"console"|"center", …)` |
| `set_hudmessage + show_hudmessage` | `xmod.msg.hud(id, text, {…})` |
| `message_begin/write_byte/message_end` | `xmod.msg.begin/byte/finish` |
| `menu_create / menu_additem / menu_display` | `require("menu").show(id, {…})` |
| `get_cvar_string / get_pcvar_num / register_cvar` | `xmod.cvar.get / int / create` |
| `nvault_open / nvault_get / nvault_set / nvault_prune / nvault_touch` | `xmod.vault.open(name)` → `v:get / v:set / v:prune / v:touch` |
| `nvault_array` / nvault + strings packed with `^n` | `v:set(key, {tables, arrays})` — stored as real tables |
| `client_print_color(id, sender, "^4…")` | `xmod.msg.chat(id, "^4…" [, sender])` (AMXX codes work as-is) |
| `get_players(...)` | `xmod.player.all()` |
| `cmd_target(...)` | `U.target / U.target1` |
| `server_cmd("…")` | `xmod.exec("…")` |
| `get_mapname` / `get_timeleft` | `xmod.map()` / `U.timeleft()` |
| `emit_sound` | `xmod.sound.emit` |
| `engfunc(EngFunc_TraceLine…)` | `xmod.trace.line` |
| `create_entity / remove_entity / find_ent_by_class` | `xmod.ent.create / remove / find` |
| `fm_set_user_...` / fakemeta forwards (`FM_Touch`, `FM_Think`, `FM_EmitSound`, `FM_CmdStart`) | events `touch`, `think`, `emit_sound`, `cmd_start` |

## 10. Recipes
```lua
-- 1) Damage multiplier (works on stock CS via Ham)
xmod.on("ham:takedamage:player", function(victim, inflictor, attacker, dmg, bits)
  if attacker >= 1 and attacker <= xmod.maxplayers() then xmod.hook.set_arg(3, dmg * 1.5) end
end)

-- 2) Spawn protection (3 s godmode) + per-player data
xmod.on("ham:spawn:player:post", function(id)
  if not xmod.player.alive(id) then return end
  xmod.ent.set(id, "takedamage", 0)
  xmod.timer.after(3.0, function(pid)
    if xmod.player.connected(pid) and xmod.player.alive(pid) then xmod.ent.set(pid, "takedamage", 2) end
  end, id)
end)

-- 3) Persistent player rank with kv (+ chat command)
xmod.on("message:DeathMsg", function(_, _, _, a)
  local k = a[1]; if k < 1 or k == a[2] or not xmod.player.connected(k) then return end
  local key = xmod.player.steamid(k)
  xmod.kv.set("ranks", key, (tonumber(xmod.kv.get("ranks", key, "0")) or 0) + 1)
end)
xmod.cmd.say("/kills", "", function(id)
  xmod.msg.chat(id, "{g}[rank] {y}Lifetime kills: {t}" .. xmod.kv.get("ranks", xmod.player.steamid(id), "0"))
end)

-- 4) Admin-only command with target selection and logging
local U = require("util")
U.cmd("heal", "m", function(id, args)
  local list, err = U.target(id, args[1], { multi = true, alive = true })
  if not list then return U.reply(id, err) end
  for _, t in ipairs(list) do xmod.player.set_health(t, 100) end
  U.activity(id, "heal " .. #list .. " player(s)")
  U.log("admin.log", U.name(id) .. " healed " .. #list)
end, "heal <target|@group>")

-- 5) Block a say command + custom event between plugins
xmod.on("chat", function(id, text) if text:lower():find("badword") then xmod.msg.chat(id, "{g}No swearing!"); return true end end)
xmod.export("myplugin.double", function(n) return n * 2 end)      -- other plugin: xmod.call("myplugin.double", 21)
```

## 10b. When a plugin breaks
- Errors are printed to the server console (also on listen servers), the Metamod log and `addons/xmod/data/xmod_errors.log`, as:
  plugin + file, the message, **the source line with its neighbours**, a plain-language **hint** and the call chain. Misspelled xmod functions get
  **"did you mean xmod.msg.chat?"**.
- At load time every plugin's `xmod.*` names are checked: `plugins/x.lua:12: 'xmod.msg.chatt' does not exist - did you mean xmod.msg.chat ?`
- `xmod plugins` shows the reason next to a DISABLED plugin (25 errors disable a plugin). `xmod check` re-checks every file (syntax + names) without running it.
- Ownership follows the code: a plugin function called back by a library (Nexus `on_click`, menus) counts as that plugin (`xmod.player.data`, timers, `xmod.on`).

## 11. Limits, gotchas, not (yet) available
- Lua itself has no sockets/SQL/threads: use the `xmod.query` extension (async) for SQL, HTTP and sockets, `xmod.vault` for local data. Anything else that must block needs a C++ extension (Part III). No listening (server) sockets.
- `team/money` use CS private-data offsets (team 114, money 115 ints, +5 on Linux) — correct for CS 1.6 / ReGameDLL; other mods differ.
- `reapi:*` only with ReGameDLL; `xmod.reapi.available()` tells. No reapi "rg_*" helper functions yet (round end/restart: `xmod.exec("sv_restartround 1")`).
- Ham: Linux/Windows virtual indices come from AMXX's CS gamedata; functions with `Vector` by value are not hookable. Windows uses thiscall hooks (tested on Linux only).
- Messages: `message:*` hooks observe/block but cannot modify values. `xmod.msg.*` writers bypass other Metamod plugins' hooks.
- A timer/event callback must finish within `xmod_script_timeout` ms (default 100); heavy work must be split across timers.
- `add_to_full_pack` is the only hook that is installed lazily: it exists only if a plugin registered it (or called `xmod.fullpack.native()`) at server start, so servers that don't use it pay nothing.
- Plugins cannot define new entity classes. `xmod.ent.create` only creates existing engine/game classes.
- Everything is in this file; `docs/REAPI_HOOKS.md` and `docs/HAM_FUNCTIONS.md` hold the same tables as Appendices A and B.


## The `metalog` and `translator` libraries


Both ship with xmod (since 0.4.1) in `addons/xmod/lib/` and are plain Lua (read them when in doubt). Like every library they are loaded
on the first `require` and are shared by all plugins. Their console commands (`metalog`, `xmod_lang*`) exist only after some
plugin required them. **Use them in every plugin you write:** `metalog` instead of ad-hoc `print`/`xmod.log`
debugging, `translator` for every player-visible text when the plugin may be used on a multi-language server.

### M1. metalog — debug + logging system

#### What it does
- Five levels `trace < debug < info < warn < error`, written to the **server console** and to **Markdown files**:
  `addons/xmod/data/logs/<logger>_<YYYY-MM-DD>.md` (one per logger per day) and `data/logs/errors_<date>.md`
  (warnings + errors of **all** loggers in one file). Error lines also go to `xmod.error` → `data/xmod_errors.log`.
- **Master switch** in the file itself: `M.CONFIG.enabled = false` (then `xmod reload`) turns every metalog method into an
  **empty function** (`metalog.NOOP`): no output, no files, and functions wrapped with `log:fn()` / `metalog.debug_only()`
  are replaced by an empty function, so **their code never runs**. Raising `CONFIG.level` does the same per level
  (e.g. `level = "warn"` → `log:debug`, `log:dump`, `log:fn(f)` become empty).
- Every line carries the caller's `file.lua:line` (taken from `error(…, level)`; the `debug` library is not available).
- File writes are buffered (`flush_every`, default 0.5 s); `warn`/`error` are written immediately, and everything is flushed
  on `map_end` / `shutdown`. (`xmod reload` does not fire `shutdown`: at most the last 0.5 s of info/debug lines can be lost.)
- xmod cannot create folders: `data/logs/` ships with xmod (with a README.md). If it is missing, files go to `data/logs_<name>_<date>.md`.

#### `CONFIG` (top of `lib/metalog.lua`, edit + `xmod reload`)
| key | default | meaning |
|---|---|---|
| `enabled` | `true` | master switch (false = all methods are empty functions) |
| `level` | `"debug"` | global minimum level: `trace` `debug` `info` `warn` `error` `off` (a logger's own `level` overrides it) |
| `console` | `true` | print to the server console |
| `file` | `true` | write the .md files |
| `dir` | `"data/logs/"` | folder (must be below `data/`) |
| `rotate` | `"day"` | `"day"` = `<name>_<date>.md`, `"none"` = `<name>.md` |
| `max_file_kb` | `2048` | a file stops growing at this size (a note is written; next day = new file); `0` = no limit |
| `flush_every` | `0.5` | seconds between buffered writes |
| `combined` | `true` | copy warn/error lines into `errors_<date>.md` |
| `to_xmod` | `true` | error lines also go to `xmod.error` |
| `location` | `true` | add `file.lua:line` |
| `admins` / `admin_flag` | `false` / `"l"` | also print warn/error in the console of online admins with that flag |
| `console_min` | `"trace"` | lowest level printed in the console |

#### Creating a logger
```lua
local ML  = require("metalog")
local log = ML.new("myplugin")                    -- name = console prefix + file name (default: the caller's file name)
local log2 = ML.new("myplugin_sql", { level = "info", console = false, file = true, location = false })
```
`ML.new(name, opts)` with an existing name returns the same logger (opts applied again). Use **colon syntax** for every method.

#### Logger methods
| method | level | behaviour |
|---|---|---|
| `log:trace(fmt, ...)` / `debug` / `info` / `warn` / `error` | own | `fmt` like `string.format`; a bad format never raises (values are appended); tables are dumped; non-string `fmt` is dumped |
| `log:dump(label, value [, depth=4])` | debug | pretty printed value in a code block (cycles marked `<cycle>`, depth limit `{...}`) |
| `log:table(title, headers, rows)` | info | real Markdown table in the file (`rows` = lists, or maps keyed by header); `|` is escaped |
| `log:section(title)` | info | `### title` heading in the file |
| `log:once(level, fmt, ...)` | given | only the first time this exact text appears (reset every map) |
| `log:every(seconds, level, fmt, ...)` | given | rate limit per format string; the next line says how many were suppressed |
| `log:time(label)` / `log:time_end(label)` → ms | debug | CPU time (`os.clock`) between the two calls |
| `log:count(label [, by])` → value · `log:counts([reset])` | debug | counters (count always counts), `counts` writes them as a table |
| `log:bench(label, n, fn, ...)` → ms | debug | runs `fn` n times (mind `xmod_script_timeout`, 100 ms) |
| `log:player(id [, text])` | debug | `Name <#userid> <STEAM_…> <T/CT/SPEC/-> hp=N` |
| `log:assert(cond, fmt, ...)` → cond | error | logs "assertion failed: …" when cond is false/nil; **never raises** |
| `log:try(fn, ...)` → `ok, results…` | error | `pcall` that logs the error **with the arguments**; still runs when logging is off |
| `log:wrap(fn [, label])` → function | error | protected version of fn: on error logs label + error + arguments and returns nil. When the logger is off it **returns fn itself** |
| `log:fn(fn [, level="debug"])` → function | given | fn if that level is on, else **an empty function** (debug-only helpers). Decided when called — normally at load |
| `log:strip(tbl [, level="debug"])` → tbl | given | replaces every function in tbl by an empty function when the level is off |
| `log:trace_calls(tbl [, prefix])` → tbl | trace | wraps every function of tbl: logs `prefix.name(args) -> results (ms)`; unchanged when trace is off |
| `log:is(level)` → bool | – | true if that level is kept: `if log:is("debug") then <expensive> end` |
| `log:set_level(l)` · `log:get_level()` · `log:path()` · `log:flush()` | – | runtime level, current file path, write now |

Methods that become **empty** when their level is off: the five level methods, `dump`, `table`, `section`, `time`,
`time_end`, `counts`, `bench`, `player` (and `once`/`every` do nothing). Methods that **keep
working** (they only stop logging): `assert`, `try`, `wrap`, `fn`, `strip`, `trace_calls`, `count`, `is`, `set_level`, `path`, `flush`.

**Cost note:** an empty method still evaluates its arguments. Write `log:debug("x=%d hp=%d", x, hp)` (formatting happens
only when kept), not `log:debug("x=" .. x)`; guard expensive argument building with `if log:is("debug") then … end`.

#### Module functions
`ML.new(name, opts)` · `ML.get(name)` · `ML.list()` · `ML.flush_all()` · `ML.set_level(name | "*", level)` ("*" = global, clears per-logger levels)
· `ML.enabled()` · `ML.set_enabled(bool)` (runtime switch; functions already returned by `fn`/`debug_only` keep their load-time state)
· `ML.debug_only(fn)` (fn or empty function from the global switch/level) · `ML.NOOP` · `ML.dump(v [, depth])` → string
· `ML.format(fmt, ...)` (safe format) · `ML.md_table(headers, rows)` → Markdown text · `ML.who(id)` → player description
· `ML.where(depth)` → `"plugins/x.lua:12"` (1 = the function that calls where) · `ML.CONFIG` · `ML.LEVELS` · `ML.log` (the library's own logger).

#### Server console `metalog`
`metalog status` (switch, level and file of every logger) · `metalog level <logger|*> <level>` · `metalog on|off`
· `metalog flush` · `metalog tail <logger|errors> [lines]` · `metalog errors [lines]` (tail of `data/xmod_errors.log`)
· `metalog test` (writes a sample to `data/logs/metalog_test_<date>.md`).

#### File format (what the server owner sees)
```markdown
# metalog - myplugin - 2026-11-21

Server: My Server | xmod 0.4.2 | started 11:18:09

## 11:18:09 - map de_dust2

- `11:18:09` **INFO** `plugins/myplugin.lua:44` Tester joined
- `11:18:10` **ERROR** `plugins/myplugin.lua:55` attempt to index a nil value
  ```
  arguments: 3, "ak47"
  ```

**scoreboard** (11:20:00)

| id | name | frags |
|---|---|---|
| 1 | Tester | 5 |
```

#### Template
```lua
xmod.register("My Plugin", "1.0", "Andrew")
local log = require("metalog").new("myplugin")

local debug_beam = log:fn(function(id) --[[ draw debug things ]] end)   -- empty function when debug is off

xmod.on("ham:takedamage:player", log:wrap(function(victim, inflictor, attacker, dmg, bits)
  log:debug("dmg %.1f %d -> %d bits %d", dmg, attacker, victim, bits)
  debug_beam(attacker)
end, "takedamage"))

xmod.on("config", function()
  local ok, db = log:try(open_database)          -- logged with arguments if it fails, plugin keeps running
  if not log:assert(ok, "database not available") then return end
end)
```
Notes: `log:wrap` swallows the error (after logging it) — the handler returns nil, so do not wrap handlers whose return
value matters (`HC_SUPERCEDE`, `true` to block) unless returning nil on error is acceptable. Errors swallowed by
`wrap`/`try` do **not** count towards the 25-errors auto-disable.

### M2. translator — multi-language texts

#### Model
- **Dictionaries** are files `addons/xmod/lang/<name>.txt` in the **AMX Mod X dictionary format** (AMXX `data/lang/*.txt`
  files work unchanged):
  ```
  ; comment (also // and #)
  [en]
  WELCOME = {g}Welcome {t}%s{y}!
  KILLS_ONE = %d kill
  KILLS = %d kills
  [ro]
  WELCOME = {g}Bine ai venit {t}%s{y}!
  ```
  `[code]` sections (`en`, `ro`, `pt_br`/`pt-BR`, case-insensitive), `KEY = text` (one space after `=` is eaten; key chars
  `[A-Za-z0-9_.-]`), `^n` = newline, `^t` = tab; colour codes stay (`{g} {y} {t} {red}` or `^1 ^3 ^4`). Multi-line text
  (xmod extension): a line `KEY:` then the lines, ended by a line containing only `:`. UTF-8 BOM is ignored.
- **Arguments:** `%s %d %i %f %x %c` (string.format), or **one table argument** for named placeholders `{name}`
  (`tr(id, "MSG", {name = "Bob", n = 3})` with `MSG = {g}{name} has {n}` — colour codes not in the table are left alone).
  AMXX `%L` is not supported. A wrong format never raises (the template + arguments are returned).
- **Player language** = his choice (`say /lang` menu, `xmod_lang <code>`, `T.set_lang`; saved by SteamID in vault
  `translator`) > his `setinfo lang xx` (cvar `xmod_lang_setinfo 1`) > server language cvar `xmod_language` (default `en`).
  Id 0 / invalid id = server language.
- **Fallback for a key:** player language → its base (`pt_br` → `pt`) → server language → `en` → any language of that
  dictionary that has it → the key itself. Missing texts are logged once (to the `translator` metalog logger: console +
  `data/logs/translator_<date>.md`).
- The built-in dictionary `lang/common.txt` (`T.common`) has en, ro, es, de, fr, pt, ru, pl, tr for: `YES NO ON OFF ENABLED
  DISABLED BACK NEXT EXIT CLOSE SECONDS MINUTES PLAYER ADMIN NO_ACCESS NOT_FOUND` and the library's own `TR_*` texts.
  Its languages are the ones offered in the `/lang` menu (plus every language of any loaded dictionary).

#### API
```lua
local T  = require("translator")
local tr = T.load("myplugin")                -- lang/myplugin.txt (missing file = empty dictionary, add texts with tr:add)
tr:add("de", { WELCOME = "Willkommen %s" })   -- add/replace texts from Lua (chainable)

tr(id, "WELCOME", name)                       -- text in the player's language (also tr:get(id, key, ...))
tr:in_lang("ro", "WELCOME", name)             -- explicit language
tr:chat(id | 0, "WELCOME", name)              -- xmod.msg.chat; 0 = every human player, each in HIS language
tr:print(id | 0, "center" | "console" | "chat", key, ...)
tr:hud(id | 0, { y = 0.3, hold = 3 }, key, ...)   -- opts = xmod.msg.hud options
tr:console(id, key, ...)                      -- player console, or server console for id 0
tr:plural(id, "KILLS", n, ...)                -- KILLS_ONE / KILLS_FEW / KILLS_MANY by the language rule, fallback KILLS; n = first argument
```
Dictionary methods: `tr:add(code, tbl)` · `tr:set(code, key, text)` · `tr:has(key [, code])` · `tr:keys([code])` ·
`tr:langs_list()` · `tr:missing()` → `{ [code] = {keys missing compared with the other languages} }` · `tr:reload()` ·
`tr:raw(code, key)` → `template, code_used` (no formatting, nil if missing everywhere) · fields `tr.name`, `tr.file`, `tr.langs[code][key]`.

Module: `T.load(name [, file])` (same name again = re-read) · `T.new(name)` (empty dictionary) · `T.dict(name)` · `T.dicts()` ·
`T.lang(id)` → code · `T.set_lang(id, code [, save=true])` → bool (fires event **`lang_changed`(id, old, new)**) ·
`T.reset_lang(id)` · `T.server_lang()` · `T.languages()` → `{ {code, name, keys}, … }` · `T.lang_name(code)` (native name, `T.NAMES`)
· `T.menu(id)` (open the language menu) · `T.t(id, key, ...)` (search every dictionary, common first) · `T.format(tpl, ...)` ·
`T.parse(text)` → `langs, count, problems` · `T.code("pt-BR")` → `"pt_br"` · `T.plural_form(code, n)` → `"ONE"|"FEW"|"MANY"` ·
`T.reload()` · `T.common` · `T.CONFIG` (`dir`, `say_commands`, `save`, `warn_missing`).

Plural rules: ro (1 = ONE, 0 and 2–19 (mod 100) = FEW, else MANY → "20 **de** kill-uri"), ru/uk/sr/hr (ONE 1, 21, 31…;
FEW 2–4, 22–24…; MANY), pl (ONE 1; FEW 2–4, 22–24…; MANY), cs/sk (ONE 1; FEW 2–4; MANY), fr/pt (0 and 1 = ONE), others 1 = ONE.
FEW falls back to MANY, then to the plain key.

Cvars: `xmod_language` (server language, AMXX `amx_language`) · `xmod_lang_players 1` (players may choose; AMXX
`amx_client_languages`) · `xmod_lang_setinfo 1`. Commands: say `/lang` `/language` `/limba` (menu) · client console
`xmod_lang [code|reset]` · server `xmod_lang_list` (languages, dictionaries, each player's language) · `xmod_lang_check
[dictionary]` (missing keys per language) · `xmod_lang_reload`.

#### Template
```lua
xmod.register("Shop", "1.0", "Andrew")
local tr = require("translator").load("shop")         -- addons/xmod/lang/shop.txt
xmod.cmd.say("/shop", "", function(id)
  if xmod.player.money(id) < 1000 then return tr:chat(id, "SHOP_NO_MONEY", 1000) end
  require("menu").show(id, { title = tr(id, "SHOP_TITLE"), items = { { tr(id, "SHOP_HP"), "hp" } },
    on_select = function(pid, _, v) tr:chat(pid, "SHOP_BOUGHT", tr(pid, "SHOP_HP")) end })
end)
xmod.on("lang_changed", function(id) --[[ redraw HUDs of id in the new language ]] end)
```
Rules: never build player-visible text by concatenating translated fragments in a fixed order (word order differs) — use
one key with arguments. Translate per player at send time (`tr:chat(0, …)`), never once for everybody. Keys UPPER_CASE with a
plugin prefix (`SHOP_`) so `T.t` and AMXX files do not collide. Write Romanian without diacritics unless the user asks for them.

#### Porting from AMXX
| AMXX | xmod |
|---|---|
| `register_dictionary("shop.txt")` | `local tr = require("translator").load("shop")` |
| `client_print(id, print_chat, "%L", id, "KEY", a)` | `tr:print(id, "chat", "KEY", a)` / colour chat `tr:chat(id, "KEY", a)` |
| `client_print(0, …, "%L", LANG_PLAYER, "KEY")` | `tr:chat(0, "KEY")` |
| `formatex(buf, …, "%L", id, "KEY")` | `local s = tr(id, "KEY")` |
| `LANG_SERVER` | `tr(0, "KEY")` / `tr:in_lang(T.server_lang(), "KEY")` |
| `get_user_info(id, "lang", …)` | `T.lang(id)` |
| `amx_language` / `amx_client_languages` | cvars `xmod_language` / `xmod_lang_players` |


---

# Part 2 — Nexus 3.0: the client side

> Nexus is built into the xmod core (server side) + a replacement `client.dll`/`client.so` for players. Wiki: https://github.com/ghibolariuandrei97-del/xmod/wiki/Nexus · https://github.com/ghibolariuandrei97-del/xmod/wiki/NexusScript · https://github.com/ghibolariuandrei97-del/xmod/wiki/Nexus-API


Nexus = a module **built into xmod** + a client library players install (`client/` in the xmod package). Lua plugins use it through
`local N = require("nexus")`: they draw HUD elements, world labels, menus, read keys and mouse clicks, move the camera, play music,
open links (player-confirmed), change the player's view (FOV, shake, sway, punch) and input (block / force / sensitivity), change how
entities look **for that player only**, draw 3D shapes in the world, add dynamic lights, particle effects and positional sounds, and
talk to native client plugins. Players without the client simply do not see these things.

---------------------------------------------------------------------------------------------------------------------------
## N1. Rules an AI must follow

1. Use the library: `local N = require("nexus")`. Raw `xmod.nexus.*` exists (section N6) but the library adds names, colours,
   style memory, callbacks and fallbacks.
2. **Build the HUD in `N.on_ready(function(id, info) ... end)`**. It fires when the player's client finished the handshake
   (≈2 s after joining) and **again after every map change** (the client drops all elements on map change). Never build HUDs in
   `client_putinserver` — the client is not ready yet and the calls just address 0 players.
3. Every function takes a player id; **0 = every player that has Nexus**. Players without the client are skipped silently
   (calls return the number of players addressed). Always keep a non-Nexus path for anything important (chat, classic menu).
   `N.has(id)` tells you whether a player has it.
4. Elements are **persistent**: create once, then update only what changed (`N.set(id, "hp", {value = 0.4})`). Do **not**
   re-send everything every frame. Prefer `N.anim` (runs on the client) over timers that move things.
   Update at most a few times per second per element; the server paces traffic (`nexus_rate`, default 5000 B/s per player).
5. Positions: `x, y` are fractions of the screen (0..1), `px, py` are virtual pixels (the screen is 768 virtual pixels high,
   × the player's `nexus_scale`). Use `anchor` to stick things to corners/edges so they work on every resolution.
6. Element names are global across all plugins (one library instance). Prefix them with your plugin name: `"shop.bg"`.
7. Paths (images, sounds, music) are relative, `[A-Za-z0-9_./-]`, no `..`, max 63 chars. Files must exist on the client:
   precache/download them (`xmod.precache.generic("gfx/myplugin/icon.png")` in the `precache` event; sounds with
   `xmod.precache.sound`). Music: `.mp3` relative to the game dir (e.g. `sound/myplugin/theme.mp3`, precache_generic it).
8. Text is UTF-8, max 1024 bytes per element, max 64 lines. Escape player-provided text with `N.escape()` when `markup = true`.
9. Keys/cursor change how the game feels: only capture keys while a feature needs them, release them after (`N.unbind`,
   `N.cursor(id, false)`). ESC and the console key can never be captured; players can turn key reporting off (`nexus_keys 0`).
10. Keep a plugin's UI state in **local tables of the plugin** (`local open = {}`), not `xmod.player.data`: with xmod 0.3.0,
   code called back by the library (`on_click`, binds, `on_ready`) runs as `lib:nexus`, so `xmod.player.data` there returns the
   library's table. xmod 0.3.1 fixes that (ownership follows the code), local tables work with both.
11. `N.unbind(id)` without a key removes **every** bind of that player, also other plugins' binds: unbind your own keys by name.
12. Errors in your callbacks are caught by the library and logged as `[lib:nexus] error in on_click callback: plugins/x.lua:LINE: ...`.
13. Nexus 2 effects are **client-side**: perfect for feel and visuals, but a modified client can ignore them. Anything that must be
   enforced (a freeze, a speed limit, who can shoot) must ALSO be enforced on the server (e.g. `xmod.ent.set(id, "maxspeed", 1)`).
   Check `N.info(id).fx` before relying on them (older clients ignore them; the calls just address 0 players).
14. Never trust client data: `nexus_data` / click / key events come from the player's PC. Validate everything.

---------------------------------------------------------------------------------------------------------------------------
## N2. Install (summary)
Server: nothing to do — Nexus is part of xmod 0.4+ (`nexus.lua` ships in `addons/xmod/lib/`). If an older standalone
`nexus_mm` line is still in `addons/metamod/plugins.ini`, remove it. Console: `nexus` shows every player's state.
Player: rename `cstrike/cl_dlls/client.dll` → `client_orig.dll` (Linux `client.so` → `client_orig.so`), copy Nexus
`client.dll`/`client.so` there. Console: `nexus_info`. Load problems: read `cl_dlls/nexus_load.log` (rewritten every start).

---------------------------------------------------------------------------------------------------------------------------
## N3. Lua library — `local N = require("nexus")`

### Players
| function | returns |
|---|---|
| `N.available()` | the server extension is loaded |
| `N.has(id)` | player has a ready Nexus client |
| `N.info(id)` | `{version, proto, w, h, gl, cursor, world, images, urls, caps}` or nil. `urls=false` → the player switched links off (or client < 1.1). `gl=false` → software renderer: **images are not drawn**, text uses the engine font |
| `N.players()` | list of ids with Nexus |
| `N.on_ready(fn(id, info))` | register; also called at once for players already ready |
| `N.on_lost(fn(id))` | disconnect / map change / client gone |

### Elements
`N.set(id, name, props)` creates or updates; only given props change. `name` = string (→ id 20001..60000) or a number
(raw id 1..20000 is yours; ids never collide with names). Shortcuts set the type: `N.text`, `N.rect`, `N.image`, `N.bar`
(`(id, name, props)`). `N.remove(id, name)`, `N.clear(id [, group])`, `N.hide(id, name)`, `N.show(id, name)`.
Limit: 512 elements per player on the client.

| prop | meaning |
|---|---|
| `type` | `"text"` `"rect"` `"image"` `"bar"` (needed the first time; shortcuts set it) |
| `x, y` | position, fraction of screen width/height, measured from the anchor point |
| `px, py` | extra offset in virtual pixels (768 = screen height) |
| `anchor` | `"topleft"` (default) `"top"` `"topright"` `"left"` `"center"` `"right"` `"bottomleft"` `"bottom"` `"bottomright"` — the screen point **and** the point of the element placed there. `anchor="bottomright", px=-10, py=-10` → 10 px from that corner |
| `w, h` / `pw, ph` | size (fraction / virtual px). rect & bar need a size. **text:** width = wrap width (word wrap). **image:** omitted → natural size; only one given → keeps aspect |
| `color` | `"#RRGGBB"`, `"#RRGGBBAA"`, name (`white black red green blue yellow orange cyan magenta gray gold ct t spec`), `{r,g,b[,a]}` |
| `color2` | text: background box (padded) · bar: track · rect with `outline=true`: border colour |
| `scale` | text/image size factor; text is 16 virtual px high at 1 |
| `text` | UTF-8, `\n` = new line |
| `markup` | `true`: `^1` red `^2` green `^3` yellow `^4` blue `^5` cyan `^6` magenta `^7` white `^8` gray `^9` orange `^0` element colour, `^^` = `^` |
| `shadow`, `outline` | text drop shadow / 8-way outline (rect: border, uses color2) |
| `image` | `.png .tga .bmp .jpg` path below the game dir (≤2048×2048; 256 different images per client) |
| `value` | bar fill 0..1 (horizontal if w ≥ h, else vertical, filling upwards) |
| `layer` | -127..127, higher draws on top (default 0; menus use 90+) |
| `group` | 0..254, for `N.clear(id, group)`. **250 is used by N.menu** |
| `additive` | additive blending (images) |
| `hidden` | keep but don't draw |
| `on_click` | `function(id, name, button)` (button 1 left, 2 right, 3 middle). Needs the cursor on (`N.cursor`). Hover is highlighted. `false` removes it |
| `ent` + `offset={x,y,z}` | glue to an entity (players: their id). Hidden when the entity is not sent to that client (out of PVS / dead / gone) |
| `pos3={x,y,z}` | glue to a fixed world point |
| `maxdist` | world elements: hidden beyond this distance (fades the last 15 %) |
| `occlude` | world elements: hidden behind world geometry (trace from the eye) |
| `distscale` | world elements: smaller when far (×0.35..1.6) |
| `life` | seconds, then the element deletes itself on the client |
| `fadein`, `fadeout` | seconds (fadeout = last part of `life`) |

World elements still use `anchor` for alignment around the projected point (`"bottom"` = centred above it).

### Animation (runs on the client)
`N.anim(id, name, {target..., time = 0.5, ease = "out"|"linear"|"inout", remove = false})`
targets: `x`+`y` (both), `px`+`py` (both), `alpha` 0..255, `scale`, `value`, `color`. Several targets in one call run together.
A new animation of the same property replaces the old one; setting `x/y/px/py` with `N.set` cancels position animations.
`remove = true` deletes the element when done. Max 8 running animations per element.

### Ready-made
| function | |
|---|---|
| `N.toast(id, text [, {time=3, color, y=0.22, scale=1.3, markup, box=true}])` | centred message, slides in, fades out |
| `N.label3d(id, name, ent, text [, {offset={0,0,40}, color, maxdist=1500, occlude=true, distscale=true, scale, markup, layer, group}])` | name tag above an entity |
| `N.float_text(id, {x,y,z}, text [, {color="yellow", time=1, rise=40, scale=1.2, maxdist=2500}])` | damage-number style text that rises and fades |
| `N.menu(id, menu)` | see below; returns `"nexus"`, `"classic"` (fallback) or `false` |
| `N.menu_close(id)`, `N.menu_open(id)` | |

Examples: `nexus_motd.lua` (paged window with buttons), `nexus_wheel.lua` (radial menu, cooldown bars, world markers), `nexus_song.lua` (YouTube links). A complete windowed UI (pages, buttons, keyboard, fallback) is in `lua/plugins/nexus_motd.lua` — copy its `put()` / `button()` helpers for your own windows.

`menu = { title, items = { {label, value [, disabled=true]}, ... }, on_select = fn(id, label, value) (return true to keep it open),
on_close = fn(id, reason) ("exit" | "replaced" | "lost" | "timeout"), cursor = false (true = mouse + clickable rows),
timeout, anchor = "left", x, y, px = 16, width = 300, bg, border, color, title_color }`.
7 items per page, keys 1-7 pick, 8/9 page, 0 exit. While open, digit keys are captured (weapon slots don't switch).
Players without Nexus get xmod's classic menu (`require("menu")`) with the same `on_select`.

### Input, camera, sound
| function | |
|---|---|
| `N.bind(id, key, fn(id, keynum, down) [, block])` | key: `"f"`, `"F3"`, `"TAB"`, `"MOUSE4"`, `"MWHEELUP"`… or a number. `block=true`: the game doesn't see it. Max 48 keys per player. Keys typed in chat/console are not seen |
| `N.unbind(id [, key])` | one key or all |
| `N.keynum(key)`, `N.KEY` | key numbers (letters = lower-case ASCII; `F1`=135…`F12`=146, `MOUSE1`=241) |
| `N.cursor(id, on)` | mouse cursor; while on, the view is frozen, attack is blocked, clicks go to `on_click` |
| `N.camera(id, {mode="third", dist=120, height=0, side=0, collide=true, time=0.4})` | third person (experimental) |
| `N.camera(id, {mode="fixed", pos={x,y,z}, angles={pitch,yaw,roll}, time})` | fixed camera; `N.camera(id)` = back to normal |
| `N.sound(id, "path.wav" [, vol 0..1])` | local sound, path below `sound/` |
| `N.music(id, "sound/x/theme.mp3" [, loop])` / `N.music(id)` stop | per-player MP3 |
| `N.send(id, channel, data)` | to native client plugins; channel ≤31 chars, data ≤96 bytes (binary ok) |
| `N.open_url(id, url, label [, cb(id, result)])` | ask to open an **https** link in the player's browser. The CLIENT shows its own prompt (host name big, Y = open, N/ESC = no, 20 s timeout); the server can't answer it. `result`: `opened` `declined` `disabled` `busy` `bad_url` `no_nexus`. Max 200 chars, one prompt at a time, 5 s apart. Fullscreen players must Alt+Tab to the browser |
| `N.youtube(id, words [, cb])` | `open_url` of a YouTube search for `words` |
| `N.urlencode(text)` | for query strings (`%20` etc.) |
| `N.on_data(channel, fn(id, data))` | from client plugins |

### Nexus 2 — view, input, entities, world (client-side; need `N.info(id).fx`)
| function | |
|---|---|
| `N.fov(id, fov [, seconds=0.25])` / `N.fov(id, 0 [, s])` | smooth zoom / widen; 0 = back to the game's fov (the game's own zoom still works underneath) |
| `N.shake(id [, degrees=2, frequency=12, seconds=0.8])` | camera shake that fades out |
| `N.sway(id, degrees [, speed=1])` / `N.sway(id, 0)` | slow drunk / underwater sway |
| `N.punch(id, pitch, yaw)` | view kick that settles by itself (recoil / hit feedback) |
| `N.input(id, {block = {...}, force = {...}, sens = 1, invert_x, invert_y})` / `N.input(id)` | `block`: `attack attack2 jump duck move strafe use reload look`; `force`: `duck walk jump attack attack2 use`; `sens` mouse multiplier (0..10); `look` freezes the view |
| `N.freeze(id, on)` · `N.drunk(id, strength)` | presets of the above (`N.drunk(id, 0)` = sober) |
| `N.entity(viewer, ent, {hide = true} / {rendermode=, renderamt=, color=, renderfx=, scale=})` | how one entity looks **for this viewer only**. `rendermode`: `normal color texture glow alpha add`; `renderfx`: `glowshell hologram pulse_fast distort ...`; `N.entity(viewer, ent)` removes; `N.clear_entities(viewer)` |
| `N.glow(viewer, ent, color [, thickness=20])` / `N.glow(viewer, ent)` | glowing outline (team highlights, objectives) |
| `N.shape(id, name, {type="line", from=, to=} / {type="box"|"quad", mins=, maxs=} / {type="circle"|"cylinder", center=, radius=, height=, segments=}, color=, width=2, fill, xray (through walls), additive, pulse, ent=e (coords become offsets, follows it), life=s)` | 3D lines / boxes / zones in the world (OpenGL only), max 256 |
| `N.remove_shape(id, name)` | |
| `N.light(id, name, {pos= | ent=, offset=, radius=200, color=, life=s})` / `N.remove_light(id, name)` | coloured dynamic light, can follow an entity, max 32 |
| `N.effect(id, kind, {pos=, to=, color=, size=, count=, life=})` | particles: `explosion sparks teleport lava blob burst implosion beam` (beam needs `to`; burst `color` = palette index in r) |
| `N.sound3d(id, "path.wav", {pos= | ent=, volume=1, attn=0.8, pitch=100})` | sound heard from a place, only by this player |
| `N.tint(id, color [, fade=0.3, hold])` / `N.tint(id)` | full-screen colour (night vision, damage, underwater) |

Example: `nexus_fx.lua` (say /fx) uses every one of these.

### Helpers
`N.color(c [, alpha])` → `{r,g,b,a}` · `N.escape(text)` (for markup) · `N.id(name)` · `N.temp_id()` (60001..65535, for elements
with `life`).

---------------------------------------------------------------------------------------------------------------------------
## N4. Examples

```lua
xmod.register("myhud", "1.0", "me")
local N = require("nexus")

N.on_ready(function(id)
  N.rect(id, "myhud.bg",  { anchor = "bottomleft", px = 16, py = -16, pw = 220, ph = 40, color = {0, 0, 0, 160}, color2 = "gold", outline = true })
  N.text(id, "myhud.lvl", { anchor = "bottomleft", px = 28, py = -44, text = "Level 1", color = "gold", shadow = true, layer = 1 })
  N.bar(id,  "myhud.xp",  { anchor = "bottomleft", px = 28, py = -24, pw = 196, ph = 6, value = 0, color = "#4CE06A", color2 = {255,255,255,40}, layer = 1 })
end)

local function set_xp(id, level, frac)                     -- call when it changes, not every frame
  N.set(id, "myhud.lvl", { text = "Level " .. level })
  N.anim(id, "myhud.xp", { value = frac, time = 0.4 })
end

-- label over every player's head for every Nexus player
N.on_ready(function(viewer)
  for _, p in ipairs(xmod.player.all()) do
    if p ~= viewer then N.label3d(viewer, "myhud.tag." .. p, p, N.escape(xmod.player.name(p))) end
  end
end)
xmod.on("client_disconnect", function(p) N.remove(0, "myhud.tag." .. p) end)

-- a clickable menu with the mouse
xmod.cmd.say("/shop", "", function(id)
  N.menu(id, { title = "Shop", cursor = true, items = { {"AK-47", "ak"}, {"Armor", "armor"} },
    on_select = function(p, label, value) if value == "ak" then xmod.player.give_item(p, "weapon_ak47") end end })
end)

-- key without a bind
N.on_ready(function(id) N.bind(id, "F3", function(p, _, down) if down then N.toast(p, "F3 pressed") end end, true) end)
```

---------------------------------------------------------------------------------------------------------------------------
## N5. Events (also usable directly with `xmod.on`)
| event | args |
|---|---|
| `nexus_ready` | id, info |
| `nexus_lost` | id |
| `nexus_key` | id, keynum, down (bool) — only keys you subscribed |
| `nexus_click` | id, elem_id (0 = clicked on nothing), button 1..3 |
| `nexus_data` | id, channel, data (string, may contain zero bytes) |
| `nexus_url` | id, request, result (1 opened, 0 declined/timeout, 2 disabled, 3 busy, 4 bad url) — the library turns this into the `open_url` callback |

---------------------------------------------------------------------------------------------------------------------------
## N6. Raw extension API `xmod.nexus.*` (all synchronous; they only queue bytes)
`has(id)` · `info(id)` · `players()` · `set(id|0, elem 1..65535, props)` (props as the library, but `type` always required,
colours only as `{r,g,b,a}` tables, `click=true` instead of `on_click`; **the style fields `anchor layer group` + flags are one
block: if you send any of them, send all** — the library does that for you) · `del(id|0, elem)` · `clear(id|0 [, group])` ·
`anim(id|0, elem, {...})` · `keys(id|0, { keynum | {key=, block=} ... })` (replaces the list) · `cursor(id|0, bool)` ·
`sound(id|0, path [, vol])` · `music(id|0 [, path, loop])` · `camera(id|0, {...})` · `send(id|0, channel, data)` · `reset(id|0)` ·
`open_url(id, url, label)` → request id (0 = no Nexus, -1 = links not available) · `stats()` → `{ready, without_nexus, sent_bytes, sent_messages, queued_ops, dropped_ops, version, proto}`.
Errors (bad type, bad path, too long) raise Lua errors. Returns = number of players addressed.

---------------------------------------------------------------------------------------------------------------------------
## N7. Cvars and commands
Server: `nexus_rate` (bytes/s per player, default 5000, min 500) · `nexus_debug 1` (log handshakes) · console `nexus`.
Client: `nexus_enable 0/1` · `nexus_scale` (0.5..3, UI size) · `nexus_keys 0` (never report keys) · `nexus_cursor_speed` ·
`nexus_cl_debug` · `nexus_urls 0` (never show link prompts) · `nexus_version` (read by the server to detect Nexus) · command `nexus_info`.

---------------------------------------------------------------------------------------------------------------------------
## N8. Native client plugins (C/C++)
`include/nexus_plugin.h`. A plugin exports `int NexusPlugin_Init(const NexusApi *api, NexusPlugin *out)` and returns
`NEXUS_PLUGIN_ABI`. It is loaded only if the **player** lists it in `cstrike/nexus/plugins.ini`; the file is
`cstrike/nexus/plugins/<name>.dll` (`.so`). Servers can never install or enable plugins.
Callbacks: `on_frame`, `on_draw` (after Nexus elements; use `api->rect/text/text_width/image/image_draw/world_to_screen`,
real pixels, colours `0xRRGGBBAA`), `on_key` (return 1 = swallow), `on_data(channel, data, len)`, `on_session(ready)`,
`on_shutdown`. `api->send(channel, data, len)` → Lua `N.on_data`. `api->engine` = the SDK `cl_enginefunc_t`.
Example: `examples/client_plugin/fps_plugin.cpp` (FPS counter; answers channel `fps.query` with `fps.value`).

---------------------------------------------------------------------------------------------------------------------------
## N9. How it works / limits
* Detection: ~1.5 s after a player takes a slot the server queries the client cvar `nexus_version`; if present it sends HELLO with
  a random token, the client answers `nexus_hello <proto> <version> <w> <h> <caps> <token>`. Then `nexus_ready` fires.
  Old protocol → ignored (logged). Engines without client cvar queries → Nexus stays off.
* Server → client: user message `Nexus` (≤190 bytes, several ops each), per-player queue (max 4096 ops, updates of the same
  element are merged), token-bucket pacing so the reliable channel never overflows. Client → server: `nexus_*` console
  commands, limited to 80/s per player on the server and 60/s on the client.
* The client only does what `shared/nexus_proto.h` lists. Sound/music names are validated on both sides (no `;`, quotes,
  spaces, `..`, absolute paths); there is no op that executes commands or changes cvars.
* Drawing: after the game's HUD, OpenGL 1.1 on the engine's context with all state saved/restored; fallback to the engine's
  2D functions (software mode: rects + console font, no images).
* Client library: proxy `client.dll` that loads `client_orig.dll` from the same folder and forwards everything (all 43 SDK
  functions, `F`, `CreateInterface`); it hooks Initialize, HUD_Init, HUD_VidInit, HUD_Redraw, HUD_Frame, HUD_Key_Event,
  CL_CreateMove, CL_IsThirdPerson, V_CalcRefdef, HUD_Shutdown. No memory patching or signature scanning.
* Map change: server and client both drop the session; HELLO again → `nexus_ready` again.

## N10. Test status (be honest with users)
Tested in this repo: the server module inside xmod in a fake HLDS (72 checks incl. every Nexus 2 function and its error cases), the client core + renderer
on Mesa off-screen OpenGL and the engine fallback (~230 checks incl. 30 000 random messages, FOV / shake / input / entity overrides /
lights / particles / 3D sound, and a 3D render of shapes with an x-ray shape behind a wall), the shipped 32-bit `client.so` loaded like the engine,
and the shipped Windows `client.dll` the same way under Wine. **Not tested on a real game client or a real HLDS.** Nexus 1 features were
confirmed working by the user in game; Nexus 2 features (FOV, input control, entity overrides, shapes, lights, effects) are new and
need an in-game check. VAC behaviour of a replaced client.dll is unknown.

## N11. NexusScript — server-sent Lua that runs on the player's PC (Nexus 3.0, xmod 0.4.5)
Full reference: `docs/NEXUS_LUA.md`. Use it for anything that must be smooth or interactive every frame (HUDs, windows,
radars, animations); keep the classic `N.*` elements for simple things — they also work for players with `nexus_lua 0`.
* Server: `N.lua.add(name, src)` / `N.lua.file(name, "path under addons/xmod/client")` / `N.lua.lib("ui")` → slot;
  `N.lua.send(id|0, name, value)`; `N.lua.on(name, fn(id, value))`; `N.lua.on_status(fn(id, script, ok, err))`;
  `N.lua.has(id)`, `N.lua.status(id)`, `N.lua.remove(name)`, `N.lua.list()`, `N.lua.available()`. Events `nexus_lua_msg`, `nexus_lua_status`.
  Add libraries before scripts that `nx.require` them (start order = add order). Same source = no re-download; `xmod reload` syncs.
* Client globals: `nx` (on off receive send timer every cancel require print time frametime screen gl mem script version),
  `draw` (only in `draw`: rect outline gradient rounded circle line poly triangles text text_size image image_size clip unclip),
  `draw3d` (only in `draw3d`: line box circle poly), `view` (origin angles fov forward w2s zoom shake punch sway camera),
  `ent` (local_index origin get players render), `input` (keynum down cursor mouse text block), `sound` (play play3d music),
  `fx` (particles light), `storage` (get set keys size — 64 KB per server on the player's PC).
  Events: `frame(dt) draw(w,h) draw3d() resize key(k,down,binding)→true swallows char mouse(btn,down,x,y) unload`.
* `ui` library: `ui.window/panel/label/image/button/checkbox/slider/textbox/progress/list/tabs`, `win:add(w)`, `ui.open/close/toggle/focus/toast/tween`;
  text size option is `font` (not `size`).
* Rules an AI must follow: client messages are **requests** — validate everything on the server (money, team, alive, cooldown).
  Never send secrets or other players' hidden positions to the client (a radar gets only team mates from the server).
  No `io/os/debug/package/require/load of bytecode`; `nx.send` returns false when rate limited (20/s, 4 KB/s, ≤2 KB per message);
  server messages ≤16 KB. Each call has a ~10 ms budget: do heavy work once, cache, draw cheaply. Colours `{r,g,b,a}` 0–255.
* Safety: memory cap `nexus_lua_mem` (a script that hits it is switched off), time limit on real time (also in patterns/coroutines,
  `pcall` cannot catch it), 25 errors = switched off, ESC/console key never swallowed, players can refuse with `nexus_lua 0`.
* Demo: `plugins/nexus/nexus_lua_demo.lua` + `client/examples/{hud,radar,shop}.lua`.
* Tests: server 94 checks; client ~130 checks (OSMesa GL + fallback) incl. hostile scripts, 20 000 random Lua protocol messages,
  the shipped examples. The Windows `client.dll` is compile-checked only (not run). **Not yet tried in a real game.**


## NexusScript — the complete guide (wiki page)


**NexusScript** is the big new feature of **Nexus 3.0** (xmod **0.4.5**). Your server plugin can send **Lua scripts that run on the
player's own PC**, every frame, in a strict sandbox. They draw HUDs and real windows, draw in the 3D world, move the camera, read keys
and the mouse, play sounds, spawn particles and lights, and save small amounts of data on the player's PC. They talk to your server
plugin with small messages.

Think of it like Garry's Mod: the client draws and reacts instantly, the server decides. Unlike Garry's Mod, the sandbox is strict by
design, and every player can switch it off.

```
 server plugin (xmod, Lua)                          player's PC (Nexus 3 client.dll, Lua sandbox)
 ───────────────────────────                        ─────────────────────────────────────────────
 N.lua.lib("ui")                           ──────►   downloaded once (compressed, hash-checked, cached)
 N.lua.file("hud", "myplugin/hud.lua")     ──────►   runs: nx.on("draw", ...) every frame
 N.lua.send(id, "stats", { hp = 87 })      ──────►   nx.receive("stats", function(v) ... end)
 N.lua.on("buy", function(id, v) ... end)  ◄──────   nx.send("buy", "ak47")
```

Pages: [Nexus](https://github.com/ghibolariuandrei97-del/xmod/wiki/Nexus) (concepts, install) · [Nexus API Reference](https://github.com/ghibolariuandrei97-del/xmod/wiki/Nexus-API) (the classic `N.*` elements) · **this page** (NexusScript) · [Nexus Examples](https://github.com/ghibolariuandrei97-del/xmod/wiki/Nexus-Examples)

---

#### Contents
1. [Classic Nexus or NexusScript?](#classic-nexus-or-nexusscript)
2. [Install and requirements](#install-and-requirements)
3. [Quick start: your first client script](#quick-start-your-first-client-script)
4. [How it works](#how-it-works)
5. [Server API (`N.lua.*`)](#server-api-nlua)
6. [Client API](#client-api)
7. [The `ui` library](#the-ui-library)
8. [Tutorial: a shop window](#tutorial-a-shop-window)
9. [Patterns and best practices](#patterns-and-best-practices)
10. [Safety, sandbox and limits](#safety-sandbox-and-limits)
11. [Player controls](#player-controls)
12. [Debugging](#debugging)
13. [The demo plugin](#the-demo-plugin)
14. [FAQ](#faq)
15. [Test status (honest)](#test-status-honest)

---

#### Classic Nexus or NexusScript?

Both are in Nexus 3 and you can mix them in one plugin.

| | Classic Nexus (`N.text`, `N.rect`, `N.menu`, …) | NexusScript (`N.lua.*`) |
|---|---|---|
| Where the logic runs | server; the client keeps the elements you created | client: your Lua runs every frame on the player's PC |
| Network | one message per change | the script once, then only your own messages |
| Good for | simple HUD lines, toasts, menus, labels, effects | anything animated or interactive: windows, inventories, radars, minimaps, custom scoreboards, damage numbers, cooldown rings |
| Works with `nexus_lua 0` | yes | no (the player refused scripts) |
| Learning curve | very low | you write two small programs (server + client) |

**Rule of thumb:** if it changes every frame or reacts to the mouse/keys instantly, use NexusScript. If it changes now and then, the
classic elements are simpler. For anything **important** (round info, errors, admin messages), keep a fallback that works without
Nexus (chat, HUD message, classic menu).

---

#### Install and requirements

**Server:** xmod **0.4.5** or newer. Nexus is built in; nothing else to install. Copy the whole `addons/xmod/` folder, **including the
new `addons/xmod/client/` folder** (client scripts and the `ui` library live there).

```
addons/xmod/
├── client/                 ← NEW: files under here can be sent to players
│   ├── lib/ui.lua          ← the window/widget library   (N.lua.lib("ui"))
│   └── examples/           ← hud.lua, radar.lua, shop.lua (used by the demo)
├── lib/nexus.lua           ← require("nexus"), now with N.lua.*
└── plugins/nexus/nexus_lua_demo.lua   ← the demo (commented out in plugins.ini)
```

**Players:** the **Nexus 3** `client.dll` (Windows) / `client.so` (Linux) from the xmod 0.4.5 package, `client/cstrike/cl_dlls/`.
Installation is the same as before (see [Nexus](https://github.com/ghibolariuandrei97-del/xmod/wiki/Nexus) → *Install*): rename the game's `client.dll` to `client_orig.dll` and put the Nexus
one next to it. **Players with the Nexus 2 client must replace it.** Old clients still get the classic features; they just do not
receive scripts.

Check in the player's console:
```
nexus_info        → Nexus 3.0.0 ...
nexus_lua_list    → "Nexus client Lua: on, running, memory ... KB" + every script of this server and its state
```

---

#### Quick start: your first client script

Two files. The server plugin:

```lua
-- addons/xmod/plugins/hello_lua.lua   (add "hello_lua.lua" to configs/plugins.ini)
xmod.register("Hello NexusScript", "1.0", "me")
local N = require("nexus")

N.lua.file("hello", "hello/hello.lua")          -- sends addons/xmod/client/hello/hello.lua to every Lua client

-- when the script has started on a player's PC, send it a value
N.lua.on_status(function(id, script, ok, err)
  if script ~= "hello" then return end
  if ok then N.lua.send(id, "welcome", { name = xmod.player.name(id), players = #xmod.player.all() })
  else xmod.log("hello.lua failed for " .. xmod.player.name(id) .. ": " .. tostring(err)) end
end)

-- the client can talk back
N.lua.on("clicked", function(id, times)
  xmod.msg.chat(id, "{g}[hello] {y}you clicked " .. tostring(times) .. " times")
end)
```

The client script:

```lua
-- addons/xmod/client/hello/hello.lua   (runs on the player's PC)
local text, clicks = "Connecting...", 0

nx.receive("welcome", function(v)
  text = "Welcome, " .. v.name .. "! (" .. v.players .. " players online)"
end)

nx.on("key", function(key, down)
  if down and key == input.keynum("F5") then
    clicks = clicks + 1
    nx.send("clicked", clicks)
    return true                                  -- swallow F5: the game does not see it
  end
end)

nx.on("draw", function(w, h)
  local pulse = 0.5 + 0.5 * math.sin(nx.time() * 3)
  draw.rounded(w / 2 - 220, 30, 440, 50, 12, { 10, 14, 24, 190 })
  draw.text(w / 2, 55, text, { size = 22, align = "center", valign = "middle", shadow = true,
    color = { 255, 200 + 55 * pulse, 60, 255 } })
  draw.text(w / 2, 90, "press F5", { size = 14, align = "center", color = { 255, 255, 255, 140 } })
end)
```

Restart the map (or `xmod reload`). Every player with the Nexus 3 client sees a pulsing banner; F5 sends a message to the server.

---

#### How it works

1. **Detection.** When a player joins, Nexus does its normal handshake. The client reports its capabilities; Nexus 3 clients with
   `nexus_lua 1` report "Lua".
2. **Offer.** The server offers every registered script: name, size and a hash. The client answers `have` (it still has that exact
   script from an earlier connection: no download) or `need`.
3. **Download.** Scripts are compressed (LZSS), sent in small pieces paced so the reliable channel never overflows, and checked
   against the hash. Limits: 512 KB per script, 2 MB in total, 64 scripts per server.
4. **Start.** Scripts start **in the order the server added them**, each in its own environment. A script may `return` a value;
   other scripts get it with `nx.require("name")`. Every start reports back: `N.lua.on_status(id, script, ok, err)`.
5. **Running.** Your handlers run on events: `frame`, `draw`, `draw3d`, `key`, `mouse`, `char`, `resize`, and messages from the server.
6. **Messages.** `N.lua.send` → `nx.receive` and `nx.send` → `N.lua.on`. Values are typed (nil, booleans, integers, floats,
   strings, nested tables) and arrive exactly as sent.
7. **Map change / disconnect.** The client throws away the Lua state. On the next map the scripts are offered again; unchanged
   ones are answered with `have` from the client's cache, so nothing is downloaded again.
8. **`xmod reload`.** Changed scripts are sent again; scripts no plugin adds any more are unloaded on every client.

Each server gets its **own** Lua state, its own storage file, and nothing from other servers.

---

#### Server API (`N.lua.*`)

`local N = require("nexus")`

| Function | Returns | What it does |
|---|---|---|
| `N.lua.available()` | bool | this xmod build supports client Lua (Nexus 3) |
| `N.lua.add(name, source)` | slot | registers a script from a string. Sent to every Lua client now and to everyone who joins later. |
| `N.lua.file(name, path)` | slot | the same, from `addons/xmod/client/<path>`. Paths cannot contain `..` or start with `/`. |
| `N.lua.lib(name)` | slot | a library shipped with xmod: `addons/xmod/client/lib/<name>.lua`. Currently: `ui`. Adding it twice is harmless. |
| `N.lua.remove(name)` | bool | unloads the script on every client |
| `N.lua.list()` | table | `{ {name=, slot=, hash=, size=, packed=}, ... }` |
| `N.lua.send(id, name, value)` | count | sends `value` to one player (`id`) or to every Lua client (`0`). Returns how many players it reached. |
| `N.lua.on(name, fn)` | — | `fn(id, value)` runs when a client calls `nx.send(name, value)` |
| `N.lua.on_status(fn)` | — | `fn(id, script, ok, err)` when a script started (`ok = true`) or failed (`err` = the Lua error text) on a client |
| `N.lua.has(id)` | bool | this player runs client Lua right now |
| `N.lua.status(id)` | table | `{ enabled = bool, scripts = { name = "ok" \| "loading" \| "error: ..." } }` |

**Names:** `[a-zA-Z0-9_./-]`, max 31 characters (scripts and messages).

**`add` rules:**
- **Text only.** Precompiled bytecode is refused. The server checks the syntax before accepting the script: a syntax error is an
  error in *your plugin*, with the line number, before any player gets it.
- Adding the **same source again** keeps the slot and causes no download.
- Adding **different source under the same name** unloads the old version on every client and sends the new one.
- **Order matters.** Add libraries first: `N.lua.lib("ui")` before `N.lua.file("shop", ...)` if the shop calls `nx.require("ui")`.

**Message values:** nil, booleans, numbers (integers stay integers), strings (binary-safe), tables (nested up to 16 levels, up to
20 000 items). Functions, userdata and cycles are refused. Size: max **16 KB** per message from the server, **2 KB** from the client.

**Events** (if you prefer `xmod.on` over the `N.lua.on*` helpers):
```lua
xmod.on("nexus_lua_msg", function(id, name, value) end)
xmod.on("nexus_lua_status", function(id, script, ok, err) end)
```

**Raw API** (what `N.lua.*` uses): `xmod.nexus.lua_add`, `lua_remove`, `lua_list`, `lua_send`, `lua_status`.

**Server console:** `nexus` lists every player's Nexus state, how many client scripts run / load / failed for each player, and the
registered scripts.

---

#### Client API

Inside a client script these globals exist: `nx`, `draw`, `draw3d`, `view`, `ent`, `input`, `sound`, `fx`, `storage`, plus the safe
part of the Lua 5.4 standard library.

##### Standard library

| Available | Not available |
|---|---|
| `string` (no `string.dump`), `table`, `math`, `utf8`, `coroutine` | `io`, `debug`, `package`, `require`, `dofile`, `loadfile`, `warn` |
| `os.time`, `os.clock`, `os.date`, `os.difftime` | the rest of `os` (`execute`, `remove`, `getenv`, `exit`, …) |
| `load` (text only, runs in your script's environment) | loading bytecode |
| `pcall`, `error`, `select`, `pairs`, `ipairs`, `type`, `tostring`, `tonumber`, `setmetatable` (no `__gc`), `rawget`, … | changing the string metatable |

Each script has **its own global variables** (writing `x = 1` in one script does not change another script's `x`). Use
`return` + `nx.require` to share code.

##### `nx` — core

| | |
|---|---|
| `nx.on(event, fn)` / `nx.off(event, fn)` | subscribe / unsubscribe (events below) |
| `nx.receive(name, fn)` | `fn(value)` for messages from `N.lua.send` |
| `nx.send(name, value)` → bool | to the server (`N.lua.on`). Max 2 KB encoded; **20 messages and 4 KB per second**. Returns `false` when the rate limit refused it (nothing was sent). |
| `nx.timer(seconds, fn)` → id | run once later |
| `nx.every(seconds, fn)` → id | run repeatedly (min 0.01 s) |
| `nx.cancel(id)` | stop a timer (max 512 timers) |
| `nx.require(name)` | the value another script of this server returned (it must have been added earlier) |
| `nx.print(...)` | prints to the player's console, prefixed with the script name (rate-limited) |
| `nx.time()` | seconds, high resolution |
| `nx.frametime()` | duration of the last frame |
| `nx.screen()` → w, h, unit | screen size in pixels and the player's `nexus_scale` |
| `nx.gl()` | `true` with OpenGL; `false` in software mode (only rectangles and text are drawn) |
| `nx.mem()` → used KB, limit KB | Lua memory of this server's scripts |
| `nx.script()` | name of the running script |
| `nx.version` | client version string, e.g. `"3.0.0"` |

##### Events

| Event | Arguments | Notes |
|---|---|---|
| `frame` | `dt` | every frame, before drawing: update state, animations |
| `draw` | `w, h` | every frame: the only place where `draw.*` works |
| `draw3d` | — | while the world is rendered: the only place where `draw3d.*` works |
| `resize` | `w, h` | the resolution changed |
| `key` | `key, down, binding` | every key press/release. **Return `true` to swallow it** (the game does not see it). ESC and the console key can never be swallowed. |
| `char` | `ch` | typed characters, only while `input.text(true)` |
| `mouse` | `button, down, x, y` | only while the cursor is shown |
| `unload` | — | the server removed or replaced this script (`N.lua.remove`, new source, `xmod reload`). On map change / disconnect the whole Lua state is simply dropped. |
| `net:<name>` | `value` | what `nx.receive(name, fn)` subscribes to |

##### `draw` — 2D (only inside `nx.on("draw")`)

**Colours** can be `{r, g, b}` or `{r, g, b, a}` (0–255), `0xRRGGBBAA`, `"#rrggbb"`, `"#rrggbbaa"`, or a name:
`white black red green blue yellow orange cyan magenta gray grey gold ct t spec`.

```lua
draw.rect(x, y, w, h, colour)
draw.outline(x, y, w, h, colour [, thickness])
draw.gradient(x, y, w, h, colour1, colour2 [, horizontal])      -- vertical by default
draw.rounded(x, y, w, h, radius, colour)
draw.circle(x, y, r, colour [, { fill = true, width = 1, segments = 32, from = 0, to = 360 }])   -- arcs with from/to
draw.line(x1, y1, x2, y2, colour [, width])
draw.poly({ x1, y1, x2, y2, x3, y3, ... }, colour)               -- convex polygon
draw.triangles({ x, y, x, y, x, y, ... }, colour | { colour_per_vertex, ... })
draw.text(x, y, text [, { size, color, align = "left"|"center"|"right", valign = "top"|"middle"|"bottom",
                          shadow, outline, markup, wrap = width }])  → w, h
draw.text_size(text [, size [, markup]])  → w, h                  -- usable anywhere
draw.image(path, x, y [, w, h [, { color, angle, u0, v0, u1, v1, additive }]])
draw.image_size(path)  → w, h
draw.clip(x, y, w, h)   ...   draw.unclip()                       -- scissor
```

- Text supports UTF-8 (ă î ș ț, Cyrillic, …). With `markup = true`, `^1`…`^9` switch colours like in classic Nexus.
- Images are `.png` / `.tga` paths in the game folder (for example `gfx/myplugin/icon.png`). Make players download them with
  your normal precache / resource list.
- Coordinates are screen pixels. Multiply by `unit` from `nx.screen()` if you want to honour the player's `nexus_scale`
  (the `ui` library does this for you).

##### `draw3d` — in the world (only inside `nx.on("draw3d")`)

Points are `{x, y, z}` in world units.
```lua
draw3d.line(a, b, colour [, width])
draw3d.box(mins, maxs, colour [, { fill, xray, width }])
draw3d.circle(center, radius, colour [, { fill, xray, width, segments }])
draw3d.poly({ {x,y,z}, {x,y,z}, ... }, colour [, { xray, additive }])          -- convex, filled
```
`xray = true` draws through walls. Use it only for things the player is allowed to know (an objective, a team mate the server listed).

##### `view` — camera

| | |
|---|---|
| `view.origin()` → x, y, z | eye position |
| `view.angles()` → pitch, yaw, roll | |
| `view.forward()` → x, y, z | unit vector |
| `view.fov()` | current field of view |
| `view.w2s(x, y, z)` → sx, sy | world → screen; `nil` when the point is behind the camera |
| `view.zoom(fov [, time])` | smooth zoom; `view.zoom(0)` = back to normal |
| `view.shake(amplitude, frequency, duration)` | |
| `view.punch(pitch [, yaw])` | a quick kick that decays |
| `view.sway(amplitude [, speed])` | "drunk" camera; `view.sway(0)` stops |
| `view.camera({ mode = "third"\|"fixed", dist, height, side, pos, angles, time, collide })` | third-person or fixed camera; `view.camera()` = first person |

##### `ent` — entities (only what this client already has)

The client only knows entities the server already sends it (visible / nearby ones). NexusScript **cannot** see anything more.

| | |
|---|---|
| `ent.local_index()` | the player's own entity index |
| `ent.origin(i)` → x, y, z | `nil` if the entity was not in the last update |
| `ent.get(i)` | `{ index, origin, angles, model, player, sequence, frame, solid, effects }` or `nil` |
| `ent.players()` | `{ { index, name, me, spectator, ping, origin }, ... }` (`origin` only when known) |
| `ent.render(i, { hide, rendermode, renderamt, color, renderfx, scale })` | change how **this player** sees an entity; `ent.render(i)` restores |

##### `input`

| | |
|---|---|
| `input.keynum("F7")` | key name → number, any case: one character (`"k"`, `"5"`), `f1`…`f12`, `space enter tab escape backspace up down left right alt ctrl shift ins del pgup pgdn home end mouse1`…`mouse5 mwheelup mwheeldown` |
| `input.down(key)` | is the key held now |
| `input.cursor(on)` | show the mouse cursor (the view stays locked while it is shown) |
| `input.mouse()` → x, y, shown | |
| `input.text(on)` | receive `char` events (for text boxes); game keys are held back meanwhile |
| `input.block({ "attack", "jump", ... } [, { "duck", ... }])` | block buttons (first list) and force some (second list: `duck walk jump attack attack2 use`). `input.block()` releases. Names: `attack attack2 jump duck move strafe use reload walk` |

##### `sound`

```lua
sound.play("buttons/blip1.wav" [, volume])
sound.play3d("ambience/alien_hollow.wav", { x, y, z } | entity_index [, volume, attenuation, pitch])
sound.music("media/round_start.mp3" [, loop])     sound.music()   -- stop
```
Paths: `[a-zA-Z0-9_./-]` only, `.wav` below `sound/`, `.mp3` for music.

##### `fx`

```lua
fx.particles(kind, { x, y, z } [, { to = {x,y,z}, color, size, count, life }])
--   kind: "explosion" "sparks" "teleport" "lava" "blob" "burst" "implosion" "beam" (beam needs `to`)
fx.light(id, { pos = {x,y,z} | ent = index, offset = {x,y,z}, radius, color, life })   -- dynamic light, id 1..1000
fx.light(id)                                                                         -- remove it
```

##### `storage` — data on the player's PC

```lua
storage.set("best_score", 1234)
storage.set("settings", { volume = 0.6, hud = "compact" })
local best = storage.get("best_score", 0)        -- second argument = default
storage.set("settings", nil)                     -- delete
for _, k in ipairs(storage.keys()) do ... end
storage.size()                                   -- bytes used
```
- **Per server** (the file is named after a hash of the server's ip:port: `<game>/nexus/data/<hash>.nxs`). Servers cannot read each other's data.
- **64 KB per server.** `storage.set` raises an error when it would go over.
- Keys: 1–64 characters. Values: the same types as messages.
- Good for settings, window positions, best scores, "don't show again". **Not** for anything a cheater must not change (money, XP,
  items, unlocks): those live on the server.
- The player can forbid it with `nexus_lua_storage 0`.

---

#### The `ui` library

A small widget toolkit written in NexusScript itself (`addons/xmod/client/lib/ui.lua`). Windows can be dragged, closed with the X button,
and brought to the front; widgets have hover effects, tooltips and a click sound; sizes follow the player's `nexus_scale`.

Server: `N.lua.lib("ui")` **before** your own scripts. Client: `local ui = nx.require("ui")`.

```lua
local ui = nx.require("ui")

local win = ui.window { title = "Settings", w = 360, h = 300 }           -- centred unless you give x, y
local hello = win:add(ui.label { x = 0, y = 0, text = "^3Hello^7 there", markup = true, font = 18 })
win:add(ui.button   { x = 0, y = 36, w = 160, text = "Save", tooltip = "saves on your PC",
                      on_click = function() storage.set("cfg", cfg); ui.toast("Saved!", { color = "green" }) end })
win:add(ui.checkbox { x = 0, y = 80, text = "Compact HUD", value = true, on_change = function(v) cfg.compact = v end })
win:add(ui.slider   { x = 0, y = 110, w = 220, min = 0, max = 100, step = 5, value = 60, format = "volume %d%%",
                      on_change = function(v) cfg.volume = v end })
win:add(ui.textbox  { x = 0, y = 145, w = 220, placeholder = "clan tag", max = 16, on_submit = function(t) nx.send("tag", t) end })
win:add(ui.list     { x = 0, y = 182, w = 320, h = 80, items = { "de_dust2", "de_inferno", "^1de_nuke" },
                      on_select = function(i, item) nx.send("vote", i) end })

nx.on("key", function(k, down) if down and k == input.keynum("F8") then ui.toggle(win); return true end end)
```

**Widgets:** `ui.window`, `ui.panel`, `ui.label`, `ui.image`, `ui.button`, `ui.checkbox`, `ui.slider`, `ui.textbox`, `ui.progress`,
`ui.list`, `ui.tabs`.

| Widget | Options (besides `x y w h visible tooltip disabled`) | Callbacks |
|---|---|---|
| `window` | `title` | `on_close(win)` |
| `panel` | `color` | — |
| `label` | `text`, `font`, `color`, `markup`, `shadow`, `align` (with `w`: wraps) | — |
| `image` | `path`, `color` | — |
| `button` | `text`, `font`, `color`, `markup` | `on_click(btn)` |
| `checkbox` | `text`, `value` | `on_change(value, cb)` |
| `slider` | `min`, `max`, `step`, `value`, `format` | `on_change(value, s)` |
| `textbox` | `value`, `placeholder`, `max` | `on_change(text)`, `on_submit(text)` (Enter) |
| `progress` | `value` (0–1), `text` | — |
| `list` | `items` (strings, markup allowed), `selected`, `row` | `on_select(index, item, list)` |
| `tabs` | `tabs = { { title = "General", panel = ui.panel { ... } }, ... }`, `current` | `on_change(index)` |

> The text-size option is **`font`**, not `size` (`size` is a method of every widget).

Change a widget by setting its field: `hello.text = "new text"`, `bar.value = 0.4`, `list.items = { ... }`, `btn.disabled = true`.

**Functions:**

| | |
|---|---|
| `ui.open(win)` / `ui.close(win)` / `ui.toggle(win)` / `ui.is_open(win)` | opening shows the cursor; closing the last window hides it |
| `ui.focus(textbox)` / `ui.focus(nil)` | keyboard focus |
| `ui.front(win)` | bring to front |
| `ui.toast(text, { color, time })` | small notification (top right, slides in, max 6) |
| `ui.tween(obj, field, to, time [, ease [, done]])` | animate any number field. Eases: `linear` `out` `inout` `back` |
| `ui.scale()` | the current scale factor |
| `ui.theme` | colours, `font`, `radius`, `pad`, `title_h`, `click_sound`, `click_volume` — change them to restyle everything |

---

#### Tutorial: a shop window

The goal: F7 opens a window with a weapon list; the player picks one and clicks **Buy**; the server checks the money and gives the
weapon. This is a shortened version of the shipped demo.

**1. Server: register the scripts and send the item list.**
```lua
local N = require("nexus")
local ITEMS = { { "ak47", "AK-47", 2700, "weapon_ak47" }, { "awp", "AWP", 4750, "weapon_awp" } }
local BY_ID = {}; for _, it in ipairs(ITEMS) do BY_ID[it[1]] = it end

N.lua.lib("ui")                              -- first the library
N.lua.file("shop", "myshop/shop.lua")        -- then the script that requires it

local function list_for_client() local t = {}; for i, it in ipairs(ITEMS) do t[i] = { it[1], it[2], it[3] } end; return t end

N.lua.on_status(function(id, script, ok)
  if ok and script == "shop" then N.lua.send(id, "shop", { items = list_for_client(), money = xmod.player.money(id) }) end
end)
```

**2. Server: handle the request — and check everything.**
```lua
N.lua.on("buy", function(id, what)
  local it = type(what) == "string" and BY_ID[what]          -- never trust the type or the value
  if not it then return end
  if not xmod.player.alive(id) then return N.lua.send(id, "denied", "You must be alive") end
  local money = xmod.player.money(id)
  if money < it[3] then return N.lua.send(id, "denied", "Not enough money") end
  if not xmod.player.give_item(id, it[4]) then return N.lua.send(id, "denied", "Cannot buy that now") end
  xmod.player.set_money(id, money - it[3])
  N.lua.send(id, "bought", it[2]); N.lua.send(id, "money", money - it[3])
end)
```

**3. Client: the window.**
```lua
-- addons/xmod/client/myshop/shop.lua
local ui = nx.require("ui")
local items, money = {}, 0

local win  = ui.window { title = "Shop", w = 340, h = 260 }
local cash = win:add(ui.label { x = 0, y = 0, text = "", font = 18, markup = true })
local list = win:add(ui.list  { x = 0, y = 30, w = 308, h = 140 })
win:add(ui.button { x = 0, y = 182, w = 150, text = "Buy", on_click = function()
  local it = items[list.selected or 0]
  if it then nx.send("buy", it[1]) else ui.toast("Pick something first", { color = "orange" }) end
end })
win:add(ui.button { x = 158, y = 182, w = 150, text = "Close", on_click = function() ui.close(win) end })

local function refresh()
  cash.text = "Money: ^3$" .. money
  local rows = {}
  for i, it in ipairs(items) do rows[i] = (money >= it[3] and "^7" or "^1") .. it[2] .. "  $" .. it[3] end
  list.items = rows
end

nx.receive("shop",   function(v) items, money = v.items, v.money; refresh() end)
nx.receive("money",  function(v) money = v; refresh() end)
nx.receive("bought", function(name) ui.toast("^2Bought ^7" .. name); sound.play("items/gunpickup2.wav") end)
nx.receive("denied", function(why) ui.toast("^1" .. why) end)

nx.on("key", function(k, down)
  if down and k == input.keynum("F7") then ui.toggle(win); return true end
end)
```

Things to notice:
- The client only **asks** (`nx.send("buy", id)`). The price check, the money and the weapon are all on the server.
- Red rows are just a hint for the player; the server decides anyway.
- Nothing is sent while the window is open, except the button click.

---

#### Patterns and best practices

**Send state, animate on the client.** Send numbers a few times per second (or only when they change); let the client
interpolate. The demo HUD gets `stats` twice a second and still moves smoothly at any FPS:
```lua
nx.on("frame", function(dt) shown_hp = shown_hp + (hp - shown_hp) * math.min(1, dt * 8) end)
```

**Only send changes.** Keep the last value per player on the server and skip identical sends.

**Never trust the client.** Every `N.lua.on` handler must check the type and range of the value and every game condition (alive,
team, money, cooldown, distance). A modified client can send anything a normal one can.

**Do not send secrets.** Whatever you send, a cheater can read. Do not send enemy positions, hidden items or other players' private data.
The demo radar gets **only the team mates** from the server.

**Stay inside the time budget.** Each call into your script may run about **10 ms** (300 ms at startup). Do heavy work once (build
tables at startup, cache text sizes) and keep `draw` cheap. A 30-widget window plus a HUD costs about 2–3 ms in *software* OpenGL;
on a real GPU it is much less.

**Load order.** Libraries first. A script that `nx.require`s something not yet loaded gets a clear error saying so.

**Keep a fallback.** `N.lua.has(id)` tells you whether the player runs scripts. Important information should also go through chat,
a HUD message or a classic Nexus element.

**Reacting to errors.** `N.lua.on_status` gives you the real Lua error from the player's PC. Log it; it is usually a bug in your script.

**Unload cleanly.** `N.lua.remove(name)` when a feature is switched off. The client calls your `unload` handler, then drops the
script's event handlers and timers. Undo your own view changes there (`view.camera()`, `view.zoom(0)`, `fx.light(id)`, `input.block()`).

**Use `storage` for comfort, not for progress.** Window positions, HUD style, volume — yes. XP, money, unlocks — on the server
(`xmod.vault`).

---

#### Safety, sandbox and limits

NexusScript runs code a server sent on a player's PC, so it is built to be **safe by default**.

**A script cannot:**
- read or write files (except its own 64 KB storage), list folders, or load DLLs;
- run console commands, change cvars, bind keys, open links or programs;
- load bytecode or use `debug`, `io`, `package`, `os.execute`, …;
- reach the network (it can only `nx.send` to *this* server, rate-limited);
- see other servers' scripts or storage;
- take ESC or the console key, or keep the cursor after its windows close.

**Resource limits:**

| Limit | Default | Notes |
|---|---|---|
| Memory for all scripts of a server | **48 MB** (`nexus_lua_mem`, 8–256) | a script that hits it is **switched off at once**, so it cannot starve the others |
| Time per call | **10 ms** (`nexus_lua_ms`); 300 ms when a script starts | measured on real time; also enforced inside string patterns and coroutines; `pcall` cannot catch it |
| Errors | 25 per script | then the script is switched off and the server is told |
| Script size | 512 KB each, 2 MB total, 64 scripts | |
| Server → client message | 16 KB | |
| Client → server message | 2 KB; 20 messages and 4 KB per second | `nx.send` returns `false` when refused |
| Timers / event handlers | 512 / 4000 | |
| Storage | 64 KB per server | |

**Integrity:** downloads are hash-checked; a damaged or incomplete download never runs. The client was tested with
20 000 random protocol messages without a crash.

**What is NOT promised:** NexusScript is not an anti-cheat and not hidden from the player. Anyone can read the scripts a server
sends. And as with every replaced `client.dll`, VAC behaviour is unknown — tell your players.

---

#### Player controls

| Console | Default | |
|---|---|---|
| `nexus_lua 0/1` | 1 | **0 = refuse every server script.** The client then does not even announce Lua to servers. |
| `nexus_lua_mem <MB>` | 48 | memory cap per server (8–256) |
| `nexus_lua_ms <ms>` | 10 | time budget per call |
| `nexus_lua_storage 0/1` | 1 | 0 = scripts cannot save anything on this PC |
| `nexus_lua_list` | | which scripts this server sent, their state, size, CPU time, memory use, last error |
| `nexus_lua_stop` | | unload all scripts until the next map / reconnect |

All other Nexus switches still work (`nexus_enable 0` turns off Nexus completely).

---

#### Debugging

- **Server console:** `nexus` → per player `client lua: X running, Y loading, Z failed`.
- **`N.lua.on_status`** → the exact Lua error (with the script name and line) from the player's PC. Log it.
- **`N.lua.status(id)`** in a debug command → per-script state for one player.
- **Player console:** `nexus_lua_list`; every script error is printed as `[nexus lua] <script>: <where>: <error>`.
- **`nx.print(...)`** inside a script prints to the player's console with the script's name.
- **Syntax errors** are caught on the server by `N.lua.add` / `N.lua.file`, with the line number, before anything is sent.
- **"not loaded yet"** from `nx.require` → add the library before the script that uses it.
- **Nothing happens at all** → `N.lua.has(id)` is false: old client (Nexus 2), `nexus_lua 0`, or no Nexus client.
- **Edit and reload:** change the file under `addons/xmod/client/`, run `xmod reload`; changed scripts are sent again.

---

#### The demo plugin

`plugins/nexus/nexus_lua_demo.lua` — uncomment it in `configs/plugins.ini`:
```
nexus/nexus_lua_demo.lua  ; NexusScript: Lua that runs on the player PC - HUD (F6), radar, shop window (F7)
```

| Client script | What it shows |
|---|---|
| `client/examples/hud.lua` | animated HP / armor bars, money and kills, floating 3D damage numbers with a small view punch, best kill count kept in `storage` (**F6** toggles) |
| `client/examples/radar.lua` | rotating mini radar; it shows **only team mates the server listed** (fair by design) |
| `client/examples/shop.lua` | a `ui` window with a coloured list, Buy / Close buttons, a volume slider saved in `storage` (**F7**); the server checks the money and gives the weapon |

Chat: `/lshop` explains the shop, or tells players without NexusScript what they need.

---

#### FAQ

**Do players have to download something extra?**
Only the Nexus 3 `client.dll` once. The scripts themselves come from the server automatically, and are cached for reconnects.

**What happens to players without Nexus, or with `nexus_lua 0`?**
They play normally. `N.lua.send` skips them, `N.lua.has(id)` is false. Give them a fallback for anything important.

**Can a server harm a player's PC with a script?**
It cannot touch files, run commands or reach the network, and memory/time are capped. The worst a bad script can do is draw
something ugly or lag the player's frame by up to its time budget — and the player can turn it off with `nexus_lua 0` / `nexus_lua_stop`.

**Can players see my client code?**
Yes. Whatever runs on a PC can be read. Keep secrets and game logic on the server.

**Can a cheater fake `nx.send` messages?**
Yes, assume so. That is why every server handler must validate everything. Treat client messages like chat commands.

**Can I use LuaJIT / C modules / `require` on the client?**
No. The client is plain Lua 5.4 in a sandbox, by design.

**Does it work in software rendering mode?**
Partly: `nx.gl()` is false and only rectangles and text are drawn (no images, circles, 3D).

**How big can my HUD be before it costs FPS?**
Keep `draw` under a millisecond or two. The `ui` library with a full window plus a HUD measures around 2–3 ms in software OpenGL;
real GPUs are much faster.

---

#### Test status (honest)

Tested automatically in this repository:
- **Server:** 94 checks in a fake HLDS: registration, syntax check, bytecode refusal, compression, offers, uploads, messages both
  ways, rate limits, status events, reload.
- **Client:** ~130 checks on off-screen OpenGL (Mesa) and ~110 without OpenGL:
  - every API family;
  - the `ui` library;
  - the shipped examples, fed like the demo feeds them;
  - 3D drawing;
  - hostile scripts: pattern bombs, endless loops inside coroutines, deep recursion, memory bombs, a damaged download, a download
    with a gap, storage over quota, API misuse;
  - 20 000 random protocol messages.

**Not yet tested:**
- In a real game client or on a real HLDS.
- The Windows `client.dll` was compile-checked but not run (the test machine's Wine was broken); the Linux client and the test
  harness ran everything.

Please report anything that behaves differently in the real game.

---

Next: [Nexus Examples](https://github.com/ghibolariuandrei97-del/xmod/wiki/Nexus-Examples) · [Nexus API Reference](https://github.com/ghibolariuandrei97-del/xmod/wiki/Nexus-API) · [Cookbook](https://github.com/ghibolariuandrei97-del/xmod/wiki/Cookbook)


## Nexus API reference (wiki page)


Read [Nexus](https://github.com/ghibolariuandrei97-del/xmod/wiki/Nexus) first (rules). `id = 0` = every player with Nexus. Functions return the number of players addressed.

#### Players

| function | returns |
|---|---|
| `N.available()` | the server side is loaded |
| `N.has(id)` | the player has a ready Nexus client |
| `N.info(id)` | `{version, proto, w, h, gl, cursor, world, images, urls, caps, fx}` or nil. `urls = false` → links switched off; `gl = false` → software renderer (**images are not drawn**, text uses the engine font); `fx` → Nexus 2 effects supported |
| `N.players()` | ids with Nexus |
| `N.on_ready(fn(id, info))` | register; also called at once for players already ready; again after every map change |
| `N.on_lost(fn(id))` | disconnect / map change / client gone |

#### Elements

`N.set(id, name, props)` creates or updates; only the given props change. `name` = a string (→ ids 20001..60000) or a number (raw ids
1..20000 are yours; they never collide with names). Shortcuts that set `type`: `N.text`, `N.rect`, `N.image`, `N.bar` (same arguments).

| function | |
|---|---|
| `N.set(id, name, props)` | create / update |
| `N.text / N.rect / N.image / N.bar(id, name, props)` | create with that type |
| `N.remove(id, name)` | delete |
| `N.clear(id [, group])` | delete all (of a group) |
| `N.hide(id, name)` / `N.show(id, name)` | |

Limit: 512 elements per player.

##### Properties

| prop | meaning |
|---|---|
| `type` | `"text"` `"rect"` `"image"` `"bar"` (needed the first time) |
| `x, y` | position as a fraction of screen width / height, measured from the anchor point |
| `px, py` | extra offset in virtual pixels (768 = screen height) |
| `anchor` | `topleft` (default) `top` `topright` `left` `center` `right` `bottomleft` `bottom` `bottomright` — the screen point **and** the point of the element placed there. `anchor = "bottomright", px = -10, py = -10` = 10 px from that corner |
| `w, h` / `pw, ph` | size (fraction / virtual px). rect & bar need a size. text: width = wrap width. image: omitted → natural size; one given → keeps aspect |
| `color` | `"#RRGGBB"`, `"#RRGGBBAA"`, a name (`white black red green blue yellow orange cyan magenta gray gold ct t spec`), or `{r, g, b [, a]}` |
| `color2` | text: background box · bar: track · rect with `outline = true`: border colour |
| `scale` | text/image size factor (text is 16 virtual px high at 1) |
| `text` | UTF-8, `\n` = new line |
| `markup` | `true`: `^1` red `^2` green `^3` yellow `^4` blue `^5` cyan `^6` magenta `^7` white `^8` gray `^9` orange `^0` element colour, `^^` = `^` |
| `shadow`, `outline` | text drop shadow / 8-way outline (rect: border using color2) |
| `image` | `.png .tga .bmp .jpg` below the game dir (≤ 2048×2048; 256 different images per client) |
| `value` | bar fill 0..1 (horizontal if w ≥ h, else vertical filling upwards) |
| `layer` | -127..127, higher draws on top (default 0; menus use 90+) |
| `group` | 0..254 for `N.clear(id, group)` (**250 is used by N.menu**) |
| `additive` | additive blending (images) |
| `hidden` | keep but don't draw |
| `on_click` | `function(id, name, button)` (1 left, 2 right, 3 middle). Needs the cursor on. Hover is highlighted. `false` removes it |
| `ent` + `offset = {x, y, z}` | glue to an entity (players: their id). Hidden when the entity is not sent to that client |
| `pos3 = {x, y, z}` | glue to a fixed world point |
| `maxdist` | world elements: hidden beyond this distance (fades the last 15 %) |
| `occlude` | world elements: hidden behind world geometry |
| `distscale` | world elements: smaller when far (×0.35..1.6) |
| `life` | seconds, then the element deletes itself on the client |
| `fadein`, `fadeout` | seconds (fadeout = last part of `life`) |

#### Animation (runs on the client)

`N.anim(id, name, {targets…, time = 0.5, ease = "out" | "linear" | "inout", remove = false})`
Targets: `x`+`y`, `px`+`py`, `alpha` (0..255), `scale`, `value`, `color`. Several in one call run together. A new animation of the same property
replaces the old one; setting `x/y/px/py` with `N.set` cancels position animations. `remove = true` deletes the element when done. Max 8 per element.

```lua
N.anim(id, "shop.panel", { px = 16, alpha = 255, time = 0.3, ease = "out" })      -- slide in
N.anim(id, "shop.panel", { alpha = 0, time = 0.3, remove = true })                -- fade out and delete
```

#### Ready-made widgets

| function | |
|---|---|
| `N.toast(id, text [, {time = 3, color, y = 0.22, scale = 1.3, markup, box = true}])` | centred message that slides in and fades out |
| `N.label3d(id, name, ent, text [, {offset = {0,0,40}, color, maxdist = 1500, occlude = true, distscale = true, scale, markup, layer, group}])` | name tag above an entity |
| `N.float_text(id, {x, y, z}, text [, {color = "yellow", time = 1, rise = 40, scale = 1.2, maxdist = 2500}])` | damage-number text that rises and fades |
| `N.menu(id, menu)` → `"nexus"` \| `"classic"` \| `false` | HUD menu, falls back to the classic menu |
| `N.menu_close(id)`, `N.menu_open(id)` | |

`menu = { title, items = { {label, value [, disabled = true]}, … }, on_select = fn(id, label, value)` (return `true` to keep it open)`,
on_close = fn(id, reason)` (`"exit" | "replaced" | "lost" | "timeout"`)`, cursor = false` (true = mouse + clickable rows)`, timeout, anchor = "left",
x, y, px = 16, width = 300, bg, border, color, title_color }`. 7 items per page, keys 1–7 pick, 8/9 page, 0 exit. While open, digit keys are captured.

#### Input, camera, sound, links

| function | |
|---|---|
| `N.bind(id, key, fn(id, keynum, down) [, block])` | key: `"f"`, `"F3"`, `"TAB"`, `"MOUSE4"`, `"MWHEELUP"`… or a number. `block = true`: the game doesn't see it. Max 48 keys per player. Keys typed in chat/console are not seen |
| `N.unbind(id [, key])` | one key, or **all** |
| `N.keynum(key)`, `N.KEY` | key numbers (letters = lower-case ASCII; `F1` = 135…`F12` = 146, `MOUSE1` = 241) |
| `N.cursor(id, on)` | mouse cursor; while on, the view is frozen, attack is blocked, clicks go to `on_click` |
| `N.camera(id, {mode = "third", dist = 120, height = 0, side = 0, collide = true, time = 0.4})` | third person (experimental) |
| `N.camera(id, {mode = "fixed", pos = {x,y,z}, angles = {pitch,yaw,roll}, time})` · `N.camera(id)` | fixed camera / back to normal |
| `N.sound(id, "path.wav" [, vol 0..1])` | local sound below `sound/` |
| `N.music(id, "sound/x/theme.mp3" [, loop])` / `N.music(id)` | per-player MP3 / stop |
| `N.send(id, channel, data)` | to native client plugins (channel ≤ 31 chars, data ≤ 96 bytes, binary ok) |
| `N.on_data(channel, fn(id, data))` | from client plugins |
| `N.open_url(id, url, label [, cb(id, result)])` | ask the player to open an **https** link. The client shows its own prompt (host name big, Y = open, N/ESC = no, 20 s). `result`: `opened declined disabled busy bad_url no_nexus`. Max 200 chars, one prompt at a time, 5 s apart |
| `N.youtube(id, words [, cb])` | `open_url` of a YouTube search |
| `N.urlencode(text)` | |

#### Nexus 2 — view, input, entities, world (need `N.info(id).fx`)

| function | |
|---|---|
| `N.fov(id, fov [, seconds = 0.25])` / `N.fov(id, 0)` | smooth zoom / widen; 0 = back to the game's fov |
| `N.shake(id [, degrees = 2, frequency = 12, seconds = 0.8])` | camera shake that fades out |
| `N.sway(id, degrees [, speed = 1])` / `N.sway(id, 0)` | slow drunk / underwater sway |
| `N.punch(id, pitch, yaw)` | view kick that settles by itself |
| `N.input(id, {block = {…}, force = {…}, sens = 1, invert_x, invert_y})` / `N.input(id)` | `block`: `attack attack2 jump duck move strafe use reload look`; `force`: `duck walk jump attack attack2 use`; `sens` 0..10; `look` freezes the view |
| `N.freeze(id, on)` · `N.drunk(id, strength)` | presets (`N.drunk(id, 0)` = sober) |
| `N.entity(viewer, ent, {hide = true} \| {rendermode, renderamt, color, renderfx, scale})` / `N.entity(viewer, ent)` | how one entity looks **for this viewer only**. rendermode `normal color texture glow alpha add`; renderfx `glowshell hologram pulse_fast distort …` |
| `N.clear_entities(viewer)` | |
| `N.glow(viewer, ent, color [, thickness = 20])` / `N.glow(viewer, ent)` | glowing outline |
| `N.shape(id, name, def)` | 3D shapes (OpenGL only, max 256): `{type = "line", from, to}`, `{type = "box" \| "quad", mins, maxs}`, `{type = "circle" \| "cylinder", center, radius, height, segments}` + `color, width = 2, fill, xray` (through walls)`, additive, pulse, ent` (coords become offsets, follows it)`, life` |
| `N.remove_shape(id, name)` | |
| `N.light(id, name, {pos \| ent, offset, radius = 200, color, life})` / `N.remove_light(id, name)` | dynamic light, max 32 |
| `N.effect(id, kind, {pos, to, color, size, count, life})` | particles: `explosion sparks teleport lava blob burst implosion beam` (beam needs `to`) |
| `N.sound3d(id, "path.wav", {pos \| ent, volume = 1, attn = 0.8, pitch = 100})` | positional sound only this player hears |
| `N.tint(id, color [, fade = 0.3, hold])` / `N.tint(id)` | full-screen colour |

#### Helpers

`N.color(c [, alpha])` → `{r,g,b,a}` · `N.escape(text)` · `N.id(name)` · `N.temp_id()` (60001..65535, for elements with `life`).

#### Events

| event | args |
|---|---|
| `nexus_ready` | id, info |
| `nexus_lost` | id |
| `nexus_key` | id, keynum, down (only subscribed keys) |
| `nexus_click` | id, elem_id (0 = nothing), button |
| `nexus_data` | id, channel, data |
| `nexus_url` | id, request, result (1 opened, 0 declined/timeout, 2 disabled, 3 busy, 4 bad url) |

#### Raw API `xmod.nexus.*`

All synchronous (they only queue bytes): `has(id)` · `info(id)` · `players()` · `set(id|0, elem 1..65535, props)` (`type` always required, colours
only as `{r,g,b,a}`, `click = true` instead of `on_click`; the style fields `anchor layer group` + flags form one block: send all if you send any) ·
`del` · `clear` · `anim` · `keys(id|0, { keynum | {key=, block=} … })` (replaces the list) · `cursor` · `sound` · `music` · `camera` · `send` · `reset` ·
`open_url` → request id (0 = no Nexus, -1 = links not available) · `stats()` → `{ready, without_nexus, sent_bytes, sent_messages, queued_ops,
dropped_ops, version, proto}` · plus `fov shake sway punch input entity shape light effect sound3d`. Errors (bad type, path, too long) raise Lua errors.
Use the library unless you have a reason not to.

#### Native client plugins (C/C++)

`include/nexus_plugin.h`. A plugin exports `int NexusPlugin_Init(const NexusApi *api, NexusPlugin *out)` returning `NEXUS_PLUGIN_ABI`. It is loaded
only if the **player** lists it in `cstrike/nexus/plugins.ini` (file `cstrike/nexus/plugins/<name>.dll`/`.so`). **Servers can never install or enable
client plugins.** Callbacks: `on_frame`, `on_draw` (use `api->rect/text/text_width/image/image_draw/world_to_screen`, real pixels, colours
`0xRRGGBBAA`), `on_key` (return 1 = swallow), `on_data(channel, data, len)`, `on_session(ready)`, `on_shutdown`. `api->send(channel, data, len)`
→ Lua `N.on_data`. `api->engine` = the SDK `cl_enginefunc_t`. Example: `examples/client_plugin/fps_plugin.cpp` (answers `fps.query` with `fps.value`).


---

# Part 3 — xmod_query: SQL, HTTP and sockets

> The core part (`xmod.query`, `require("query")`, `configs/query.ini`) is also in Part 1 §6 "Extensions, async calls and xmod.query". Wiki: https://github.com/ghibolariuandrei97-del/xmod/wiki/xmod-Query


`xmod_query` is an extension (ships with xmod) that gives Lua **asynchronous** database, HTTP(S) and socket access. Nothing blocks the
server: the work runs on worker threads and your callback runs later on the game thread.

### Install

1. `addons/metamod/plugins.ini`, **after** the xmod line:
   ```
   linux addons/xmod/dlls/xmod_query_mm_i386.so
   win32 addons/xmod/dlls/xmod_query_mm.dll
   ```
2. `configs/extensions.ini` contains `query` (default).
3. Settings, credentials and allow-lists: `configs/query.ini`. **Scripts never see passwords** — they only ask for a profile by name.

Check: `xmod ext`, or in Lua `xmod.ext.available("query")`, `xmod.query.status()`.

### The async convention

**The last argument is a callback `function(err, result)`.** `err` is `nil` on success, otherwise a string (and `result` is nil). The call returns a
job id at once; the callback runs later on the game thread (never while your current function is still running).

- `xmod.async.cancel(job_id)` drops the callback (the work is not interrupted).
- Callbacks are dropped after `xmod reload` or when your plugin was disabled.
- **Always re-check `xmod.player.connected(id)` inside callbacks** — the player may have left.
- Do not call `xmod.query.*` at the top level of a file (extensions attach after scripts load) — use `config`, `init`, events, commands.

### Status

| function | |
|---|---|
| `status()` | `{version, sqlite, mysql (bool), mysql_note, http, profiles, open_databases, open_sockets}` |
| `profiles()` | `{ {name, driver}, … }` |
| `reload_config()` | re-read `query.ini` (open connections keep working) |

### SQL (SQLite and MySQL / MariaDB)

| function | result |
|---|---|
| `open(profile, cb)` | `db` handle (an integer). `profile` = `[db:NAME]` in query.ini |
| `exec(db, sql [, params], cb)` | `{rows = { {col = value, …}, … }, columns = {…}, affected, insert_id, truncated}` |
| `close(db, cb)` | |

- `params` is an array for `?` placeholders (numbers, strings, booleans; SQL NULL = `require("query").NULL`). **Always use placeholders for text a
  player typed.**
- NULL columns are absent from a row (`row.col == nil`).
- All `exec` calls on one handle run **in the order you call them, one at a time** — fire `BEGIN`, statements, `COMMIT` without nesting callbacks.
- Results are capped at `max_rows` (then `truncated = true`).
- Open one handle in `config` and keep it; do not open one per query.
- SQLite files live in `addons/xmod/data/`. SQLite accepts several `;`-separated statements when there are no params; MySQL takes one statement per `exec`.

```lua
local db

xmod.on("config", function()
  if db or not xmod.ext.available("query") then return end
  xmod.query.open("main", function(err, h)
    if err then return xmod.error(err) end
    db = h
    xmod.query.exec(db, "CREATE TABLE IF NOT EXISTS pts ("
        .. "steamid TEXT PRIMARY KEY, name TEXT, points INTEGER NOT NULL DEFAULT 0)",
      function(e) if e then xmod.error(e) end end)
  end)
end)

local function add_points(id, n)
  if not db or xmod.player.is_bot(id) then return end
  xmod.query.exec(db, "INSERT INTO pts(steamid, name, points) VALUES(?, ?, ?) "
    .. "ON CONFLICT(steamid) DO UPDATE SET points = points + excluded.points, name = excluded.name",
    { xmod.player.steamid(id), xmod.player.name(id), n }, function(err) if err then xmod.error(err) end end)
end

xmod.cmd.say("/points", "", function(id)
  if not db then return end
  xmod.query.exec(db, "SELECT points FROM pts WHERE steamid = ?", { xmod.player.steamid(id) }, function(err, res)
    if err or not xmod.player.connected(id) then return end
    local p = res.rows[1] and res.rows[1].points or 0
    xmod.msg.chat(id, "{g}[pts] {y}You have {t}" .. p .. "{y} points")
  end)
end)

xmod.cmd.say("/top", "", function(id)
  if not db then return end
  xmod.query.exec(db, "SELECT name, points FROM pts ORDER BY points DESC LIMIT 5", function(err, res)
    if err or not xmod.player.connected(id) then return end
    for i, r in ipairs(res.rows) do xmod.msg.chat(id, ("{g}%d. {t}%s {y}%d"):format(i, r.name or "?", r.points)) end
  end)
end)
```

#### Transactions
```lua
xmod.query.exec(db, "BEGIN", function() end)
for _, row in ipairs(batch) do xmod.query.exec(db, "INSERT INTO log(t, msg) VALUES(?, ?)", { row.t, row.msg }, function() end) end
xmod.query.exec(db, "COMMIT", function(err) if err then xmod.error(err) end end)
```

#### Helper library `require("query")`
```lua
local Q = require("query")
Q.NULL                                              -- SQL NULL in parameter lists
Q.with("main", function(db, done)                   -- open, use, close
  xmod.query.exec(db, "DELETE FROM pts WHERE points = 0", function() done() end)
end, function(err) xmod.error(err) end)
```

### HTTP(S)

| function | result |
|---|---|
| `http_get(url [, opts], cb)` | `{status, body, headers (lower-case keys), truncated, backend}` |
| `http_post(url, body [, opts], cb)` | same |
| `http(method, url [, opts], cb)` | any method (`"PUT"`, `"DELETE"` …) |

`opts`: `headers = {["Content-Type"] = "application/json"}`, `body`, `timeout` (seconds), `max_bytes`, `follow` (redirects, default true).
A 404 / 500 is a **normal result** (check `status`); `err` is only for network / TLS / timeout / not-allowed.
HTTPS is built in on Windows; on Linux it needs the 32-bit libcurl installed (plain http works without).

```lua
local json = require("json")

-- Discord webhook
local function discord(text)
  xmod.query.http_post("https://discord.com/api/webhooks/XXX/YYY", json.encode({ content = text }),
    { headers = { ["Content-Type"] = "application/json" }, timeout = 5 },
    function(err, res) if err then xmod.error("discord: " .. err) end end)
end

-- read a JSON API
xmod.query.http_get("https://api.example.com/motd", { timeout = 5 }, function(err, res)
  if err or res.status ~= 200 then return end
  local data = json.decode(res.body)
  if data then xmod.msg.chat(0, "{g}[MOTD] {y}" .. tostring(data.text)) end
end)
```

### Sockets

| function | result |
|---|---|
| `tcp_request(host, port, data [, opts], cb)` | connect, send, read, close → `{data, bytes, timed_out, closed}`. opts: `timeout`, `max_bytes`, `read_until = "\n"`, `read = false` (send only) |
| `udp_request(host, port, data [, opts], cb)` | `{data, from}` |
| `resolve(host, cb)` | list of IPs |
| `tcp_open(host, port [, opts], cb)` | persistent handle |
| `tcp_send(h, data [, opts], cb)` | bytes |
| `tcp_recv(h [, opts], cb)` | `{data, bytes, timed_out, closed}` |
| `tcp_close(h, cb)` | calls on one handle run in order |

Hosts must be allowed by `http_allow` / `socket_allow` in query.ini. No listening (server) sockets.

```lua
-- query another GoldSrc server (A2S_INFO)
xmod.query.udp_request("1.2.3.4", 27015, "\255\255\255\255TSource Engine Query\0", { timeout = 2 }, function(err, res)
  if not err then print(#res.data .. " bytes from " .. res.from) end
end)
```

### `configs/query.ini`

```ini
[settings]
max_rows            = 10000      ; rows per SQL result
max_response_bytes  = 1048576    ; HTTP body / socket read limit
default_timeout     = 10
max_timeout         = 60
max_connections     = 8          ; open DB connections per profile
max_sockets         = 16
http_allow          = *          ; e.g. api.example.com, *.mycompany.net, 127.0.0.1   (restrict it if you run scripts you did not write!)
socket_allow        = *          ; e.g. 127.0.0.1:27015, game.example.com:*
; log_requests  = 1
; ca_file       = /path/to/cacert.pem
; curl_library  = /usr/lib32/libcurl.so.4
; mysql_library = /usr/lib32/libmariadb.so.3

[db:main]
driver = sqlite
file   = xmod.db                 ; in addons/xmod/data/  (":memory:" = throw-away)

; [db:stats]
; driver   = mysql
; host     = 127.0.0.1
; port     = 3306
; user     = xmod
; pass     = change-me
; database = xmod
; charset  = utf8mb4
; timeout  = 5
; read_timeout = 30
```
A value may contain `;` or `#` when it is glued to other characters (`pass = p@ss;word#1` works); ` ; comment` needs spaces around the `;`.

### Async tuning (xmod.cfg)

`xmod_async_threads 4` (max 16) · `xmod_async_budget_ms 2` (ms per frame spent delivering results) · `xmod_async_queue_max 4096`.
`xmod.async.stats()` shows threads, running, queued and pending jobs.

Example plugin: `plugins/examples/query_demo.lua`.


---

# Part 4 — ModCreator 1.0: whole mods in Lua

> Source: `modcreator_skills.md`. Wiki: https://github.com/ghibolariuandrei97-del/xmod/wiki/ModCreator


Give this file to an AI together with `xmod_skills.md`. It describes **everything** ModCreator offers, the rules that keep a
server alive, and ready-made recipes. ModCreator = an xmod extension (C++, namespace `xmod.mc`) + a Lua framework
(`lib/modcreator.lua`, loaded with `local MC = require("modcreator")`). Works with **xmod 0.4.0 – 0.4.4+ without any core
update**, on **Windows and Linux**, with **ReGameDLL** (recommended) and the original game DLL.

---------------------------------------------------------------------------------------------------------------------------
## 0. The 12 rules (read first)

1. Install = `modcreator_mm_i386.so` / `modcreator_mm.dll` listed in `addons/metamod/plugins.ini` **after** xmod, plus
   `configs/extensions-modcreator.ini` (one line: `mc`). Check the server log for `[modcreator] ModCreator 1.0.0 ready`.
2. **Never call `xmod.mc.*` at the top level of a script** (xmod loads scripts before Metamod attaches the extension).
   The Lua library already respects this: `MC.npc.register`, `MC.weapons.register`, `MC.ent.class`, `MC.teams.define`,
   `MC.round.on`, `MC.objectives.add` are safe at load time. Everything that touches the game (spawn, give, damage,
   round.finish …) goes into events, commands, timers. `MC.ready()` tells whether the extension is up.
3. **Models/sounds must be precached.** Register NPCs/weapons/objectives at plugin load (they precache their files every
   map), or call `MC.precache.model/sound(path)` at load. `MC.ent.create` refuses a model ModCreator did not precache
   (that would be a Host_Error crash); use `MC.precache.mark(path)` for files the game precaches itself, or `unsafe_model=true`.
4. CS team numbers: **1 = T, 2 = CT, 3 = SPEC**. Win status numbers: **1 = CT won, 2 = T won, 3 = draw**. ModCreator APIs take
   team **keys** (`"t"`, `"ct"`, `"draw"`, or your own keys from `MC.teams.define`) so you rarely need the numbers.
5. Custom entities: create them on `info_target` (default base). Their `think`/`touch` come per classname, their
   `use`/`damage`/`killed` through Ham hooks on the base class, dispatched by classname.
6. An entity only thinks when `nextthink` is set; `MC.ent.class{think_interval=…}` keeps it going for you.
7. Every user callback runs protected (`MC.safe`): an error is logged, the framework keeps going.
8. Handlers of one hook all see the **original** arguments. Returning a number from `on_damage` changes the damage.
9. `xmod.mc.ham(...)` = AMXX `ExecuteHamB` (hooks fire). There is no "skip hooks" variant.
10. Keep per-frame work low: NPC AI runs at 10 Hz (`think=0.1`); 20–40 NPCs are fine, hundreds are not (edict limit too).
11. `MC.round.block_end(true)` (stop the GAME from ending rounds) needs ReGameDLL (`mp_round_infinite`); `MC.round.finish`
    works everywhere game rules were found (`MC.round.rules_ok()`).
12. Private data names (`m_iClip`, `m_pActiveItem` …) replace raw offsets: `xmod.mc.pdata_get(ent, "m_iClip")` is right on
    Windows/Linux, vanilla/ReGameDLL.

---------------------------------------------------------------------------------------------------------------------------
## 1. Skeleton of a complete mod

```lua
-- plugins/mymod/mymod.lua   (list "mymod/mymod.lua" in configs/plugins.ini or configs/plugins-mymod.ini)
plugin = { name = "mymod", version = "1.0", author = "me" }
local MC = require("modcreator")
local P, E = xmod.player, xmod.ent

MC.teams.define {                                   -- custom teams (map onto CS teams)
  { key = "humans", name = "Humans", cs = 2, color = { 60, 160, 255 } },
  { key = "aliens", name = "Aliens", cs = 1, color = { 120, 255, 60 } },
}
MC.teams.friendly_fire(false)

MC.npc.register("drone", { model = "models/mymod/drone.mdl", team = "aliens", health = 80, speed = 260,
  attack = { damage = 10, range = 60, rate = 1.0 }, reward = { frags = 1, money = 200 } })

MC.weapons.register("blaster", { base = "weapon_famas", name = "Blaster", v_model = "models/mymod/v_blaster.mdl",
  p_model = "models/mymod/p_blaster.mdl", w_model = "models/mymod/w_blaster.mdl", damage = 1.4, clip = 40, ammo = 160,
  rate = 0.09, sound = "weapons/mymod/blaster.wav", anims = { shoot = { 3, 4 } }, cost = 3000 })

MC.round.block_end(true)
MC.round.on("new", function(n)
  MC.npc.remove_all()
  MC.objectives.remove("core")
  MC.objectives.add { id = "core", name = "Alien Core", type = "destroy", model = "models/mymod/core.mdl",
    origin = { 0, 0, 0 }, health = 2000, team = "humans", round_win = true }
end)
MC.round.on("start", function()
  for i = 1, 6 do local x, y, z, yaw = MC.spawns.random("t"); if x then MC.npc.spawn("drone", x, y, z, yaw) end end
end)
MC.round.win_check(function() if MC.teams.alive("humans") == 0 then return "aliens" end end)
xmod.cmd.say("/guns", "", function(id) MC.weapons.menu(id) end)
```

---------------------------------------------------------------------------------------------------------------------------
## 2. `MC.ent` — entities

| function | what it does |
|---|---|
| `MC.ent.create(def)` → ent | creates (CREATE_NAMED_ENTITY on `def.base`, default `info_target`), keyvalues, spawns, then applies fields. def: `classname, base, model, origin={x,y,z}, angles, mins, maxs, solid, movetype, health, max_health, takedamage (true/false/0/1/2), gravity, friction, scale, skin, body, sequence, framerate, effects, flags, spawnflags, team, impulse, render={mode,amt,fx,r,g,b}, owner, velocity, kv={key=value}, nextthink, spawn=true, drop=false, unsafe_model=false` |
| `MC.ent.class(name, def)` | behaviour for a classname: `base="info_target", think_interval, on_spawn(e,def), on_think(e)` (return seconds = next think, `false` = stop), `on_touch(e, other)` (true blocks), `on_use(e, activator, caller, type, value)` (true blocks), `on_damage(e, inflictor, attacker, dmg, bits)` (number = new dmg, false = no damage), `on_killed(e, attacker, gib)` (true = keep it, the game does not remove it) |
| `MC.ent.class_of(e)` | its class def or nil |
| `MC.ent.data(e)` | per-entity Lua table (cleared by `MC.ent.remove`, when the class is killed, and on map change) |
| `MC.ent.remove(e)` | removes (not players) + clears data |
| `MC.ent.keyvalue(e, k, v)` | game DispatchKeyValue (map keys: `targetname`, `target`, `wait`, `speed`, `rendermode`, `spawnflags` …). Do it **before** spawn for keys read in Spawn (use `def.kv`) |
| `MC.ent.use(e, activator, caller, type, value)` | calls Use (buttons, doors, triggers, `multi_manager` …) |
| `MC.ent.touch(e, other)` / `MC.ent.think(e)` | call Touch / Think |
| `MC.ent.damage(victim, inflictor, attacker, dmg, bits, hitgroup)` | TakeDamage (players get m_LastHitGroup for headshot/armor) |
| `MC.ent.kill(e, attacker, gib)` / `MC.ent.heal(e, amount)` | Killed / TakeHealth |
| `MC.ent.find_all(classname)` / `MC.ent.in_sphere(x,y,z,r[,classname])` | lists |
| `MC.ent.set_think(e, delay)` | next think in `delay` s |
| `MC.ent.glow(e, r,g,b[,amount])` / `MC.ent.unglow(e)` | glow shell |
| `MC.ent.visible(e, target)` / `MC.ent.face(e, x,y,z[,instant])` | line of sight / turn |

Examples:
```lua
MC.ent.class("mymod_mine", { think_interval = 0.2,
  on_think = function(e) for _, id in ipairs(MC.util.alive_players()) do
      if MC.util.dist(e, id) < 90 then local x, y, z = E.get(e, "origin"); MC.fx.explosion(x, y, z)
        xmod.mc.radius_damage(x, y, z, 250, 120, e, E.get(e, "owner")); MC.ent.remove(e); return false end end end })
local mine = MC.ent.create { classname = "mymod_mine", model = "models/mymod/mine.mdl", origin = { x, y, z },
  mins = { -6, -6, 0 }, maxs = { 6, 6, 6 }, solid = MC.SOLID.BBOX, movetype = MC.MOVETYPE.TOSS, owner = id }
-- a breakable crate that drops money
MC.ent.class("crate", { on_killed = function(e, att) if MC.util.is_player(att) then xmod.player.set_money(att, xmod.player.money(att) + 500) end end })
MC.ent.create { classname = "crate", model = "models/mymod/crate.mdl", origin = { x, y, z }, mins = { -16, -16, 0 }, maxs = { 16, 16, 32 },
  solid = MC.SOLID.BBOX, health = 100, takedamage = true }
```
Constants: `MC.SOLID.NOT/TRIGGER/BBOX/SLIDEBOX/BSP`, `MC.MOVETYPE.NONE/WALK/STEP/FLY/TOSS/PUSH/NOCLIP/FLYMISSILE/BOUNCE/BOUNCEMISSILE/FOLLOW/PUSHSTEP`,
`MC.FL.*` (CLIENT MONSTER GODMODE NOTARGET ONGROUND FAKECLIENT FROZEN …), `MC.DMG.*` (BULLET SLASH BURN BLAST FALL SHOCK NERVEGAS …),
`MC.HIT.HEAD/CHEST/STOMACH/LEFTARM/RIGHTARM/LEFTLEG/RIGHTLEG`, `MC.USE.OFF/ON/SET/TOGGLE`, `MC.WIN.CT/T/DRAW`.

---------------------------------------------------------------------------------------------------------------------------
## 3. `MC.anim` — studio models

`play(e, seq_or_name[, rate=1[, restart=true]])` → duration (s) · `advance(e[, interval])` → finished (HLSDK StudioFrameAdvance, call
in think) · `lookup(e, name)` → index/-1 (case-insensitive) · `list(e)` → names · `info(e, seq)` → `{index,name,fps,frames,duration,loop,activity,actweight,motion,events}`
· `duration(e, seq)` · `by_activity(e, act)` (weighted random like LookupActivity) · `first(e, {names})` / `pick(e, {names})` → first / random existing
· `controller(e, 0..3, degrees)` (head turning, turrets) · `blending(e, 0..1, value)` (aim up/down) · `body(e, group[, value])` (sub-models)
· `attachment(e, n)` → x,y,z (muzzle) · `bone(e, index_or_name)` → x,y,z · `bones(e)` · `model(e)` → `{name, sequences, bones, attachments, bodyparts, controllers, eye}`.
The entity needs its model set (`modelindex`), else these return nil/-1.

---------------------------------------------------------------------------------------------------------------------------
## 4. `MC.npc` — NPCs and AI

`MC.npc.register(name, def)` (at load) · `MC.npc.spawn(name, x, y, z[, yaw[, overrides]])` → **npc object** · `MC.npc.get(ent)` → npc or nil
· `MC.npc.def(name)` · `MC.npc.all([name])` · `MC.npc.count([name])` · `MC.npc.remove_all([name])` · `MC.npc.relation(npc, other)`.

def fields (defaults): `model` (required) · `health=100` · `speed=200` u/s (walking = half) · `mins={-16,-16,0} maxs={16,16,72}` · `eye=64`
· `turn=25` deg/think · `think=0.1` · `gravity=1` · `scale, skin, body, render` · `team="monsters"` · `ai="hunter"` (`"hunter"` search & chase,
`"guard"` stay home within `leash`, `"wander"` random walk around home, `"follow"` follow `npc:follow(ent)`, `"idle"`, or `function(npc, dt)`)
· `sight=1500` · `fov=140` (≤220 units it notices you from any side) · `memory=6` s · `leash=400` · `aggressive=true` (false = only fights back)
· `movement="step"` (HL monster walking: stairs, slopes, MOVETYPE_STEP) or `"fly"` · `jump=260` (unstick jump) · `blood=247` · `corpse=5` s (`-1` keep, `0` remove now)
· `pain_chance=0.35` · `follow_dist=110` · `path_run`, `goal_run` (run instead of walk) · `reward={frags=1, money=300}` · `classname="npc_<name>"`
· `attack={damage=10, range=60, rate=1.2, delay=0.35 (hit moment), bits=DMG_SLASH, knockback=0, sound=…|{…}, ranged=false, spread=0.05, shots=1, attachment=nil}`
  (ranged: `range` default 800, shoots real bullets with `xmod.mc.fire_bullets` from the attachment or the eyes)
· `anims={idle, walk, run, attack, rattack, pain, death}` each a name, an index or a list (lists = random); missing ones fall back to common
  names (`idle`, `idle1`, `walk`, `run`, `attack1`, `flinch`, `die` …) and then to HL activities.
· `sounds={idle, alert, attack, pain, death}` (paths or lists, precached automatically)
· callbacks: `on_spawn(npc)` · `on_think(npc)` (true = skip built-in AI this tick) · `on_damage(npc, attacker, dmg, bits, inflictor)` (number/false)
  · `on_death(npc, attacker)` · `on_attack(npc, target)` (false cancels) · `on_enemy(npc, enemy)` · `relation(npc, other)` → `"enemy"|"ally"|"neutral"`.

npc object: fields `ent name def team ai state enemy home data dead`; methods `npc:origin()` `npc:alive()` `npc:health()` `npc:anim(kind_or_names[, rate[, restart]])`
`npc:move_to(x,y,z)` `npc:path({{x,y,z},…}[, loop])` `npc:follow(ent)` `npc:stop()` `npc:set_enemy(e)` `npc:sound(kind)` `npc:hurt(dmg, attacker)` `npc:kill(attacker)` `npc:remove()`.
Change behaviour at runtime: `npc.ai = "guard"`, `npc.team = "humans"`, `npc.def` is shared — use spawn overrides for per-NPC values.
Events: `mc:npc_spawned(ent, name)`, `mc:npc_killed(ent, name, attacker)`, `mc:npc_path_done(ent, name)`, `mc:npc_goal_reached(ent, name)`.
NPCs are FL_MONSTER + SOLID_SLIDEBOX → bullets use hitboxes (headshots), knockback works, CS bots ignore them.

```lua
MC.npc.register("boss", { model = "models/mymod/boss.mdl", health = 3000, speed = 160, scale = 1.4,
  attack = { damage = 40, range = 90, rate = 1.6, delay = 0.5, knockback = 400 },
  on_damage = function(npc, att, dmg) if npc:health() < 1000 and not npc.data.rage then npc.data.rage = true
      npc.def.speed = 260; MC.ent.glow(npc.ent, 255, 0, 0, 20) end return dmg end,
  on_death = function(npc, killer) MC.round.finish("humans", { message = "The boss is dead!" }) end })
-- escort: a friendly NPC walks a path, the round is won when it arrives
local vip = MC.npc.spawn("vip", x, y, z, 0, { team = "humans", ai = "idle", aggressive = false })
vip:path({ { 100, 200, 0 }, { 800, 200, 0 }, { 800, 900, 0 } })
xmod.on("mc:npc_path_done", function(e) if e == vip.ent then MC.round.finish("humans") end end)
```

---------------------------------------------------------------------------------------------------------------------------
## 5. `MC.round` — rounds

Events `MC.round.on(kind, fn)`: `"new"(n)` new round (players respawned, freeze begins; the first round of a map counts too) ·
`"start"(n)` freeze over · `"end"(winner_key, win_status, reason)` reason `"game"` (the game ended it) / `"mod"` / `"objective:<id>"` / `"win_check"` ·
`"second"(time_left)` each second while live. Same as xmod events `mc:round_new`, `mc:round_start`, `mc:round_end`.

| function | |
|---|---|
| `finish(winner[, opts])` → bool | ends the round NOW (TerminateRound). winner: `"ct"`, `"t"`, `"draw"`, 1/2/3 (win status) or a team key. opts: `delay=5, message=nil` (default "#CTs_Win"… or "<Team> win!"; a `#Key` is a CS localized TextMsg, anything else a HUD text; `false` = none), `sound` (default the radio win sound; path or `false`), `score=true`, `reason="mod"` |
| `draw(opts)` | finish("draw") |
| `block_end(true/false)` → method | the game stops ending rounds by itself (eliminations, time, bomb, hostages) — ReGameDLL `mp_round_infinite`, else the `reapi:RoundEnd` hook; returns nil if impossible |
| `win_check(fn[, interval=0.5])` | fn() → `winner[, opts]` or nil, checked while live |
| `time_left()` / `set_time(s)` / `add_time(s)` | round timer (HUD updated) |
| `scores()` → ct, t · `set_scores(ct, t)` | team round wins (TeamScore sent) |
| `number()` · `state()` (`warmup/freeze/live/ended`) · `is_live()` · `info()` (raw `xmod.mc.round_state()`) · `rules_ok()` | |
| `restart_game(delay)` | sv_restart |

---------------------------------------------------------------------------------------------------------------------------
## 6. `MC.teams` — teams

`define({ {key, name, cs=1|2|nil, color={r,g,b}}, … })` · `list()` · `get(key)` · `name(key)` · `color(key)` → r,g,b · `of(id_or_ent)` → key (explicit assignment, else by CS team: the first defined team
with that `cs`, else `"t"`/`"ct"`/`"spec"`; NPCs → their team) · `cs(key)` · `assign(id, key[, {respawn=true, silent=true}])` (moves the CS team when `cs` is set)
· `on_change(fn(id, old, new))` (+ event `mc:team_change`) · `players(key[, alive_only])` · `count(key[, alive])` · `alive(key)`
· `relation(a, b)` → `"ally"` (same) / `"enemy"` / `"neutral"` (spec) · `set_relation(a, b, rel[, one_way])` · `friendly_fire(false|true|nil)` (false: allies cannot hurt each other, NPCs included; nil: mp_friendlyfire)
· `score(key)` / `add_score(key, n)` (+ `mc:team_score`) / `set_score` / `reset_scores` · `balance([keys])` · `swap()`.
More than two teams: several keys can share a CS team (`cs=2` for "red" and "blue" squads); damage/relations follow the keys.

---------------------------------------------------------------------------------------------------------------------------
## 7. `MC.objectives`

`add(def)` · `get(id)` · `list()` · `remove(id)` · `reset([id])` · `complete(id[, team])` · `progress(id[, team])` · `status_text()` · `hud_style={r,g,b,x,y,channel}`.
Common fields: `id`, `name`, `type`, `team` (who completes it; nil = any), `round_win` (default true when `team` is set), `reset_each_round=true`, `hud=true`
(1 Hz HUD list on channel 4), `always=false` (also tick outside live rounds), `active=true`, `on_progress(obj, team, p)`, `on_complete(obj, team)`.
Types:
- `capture` — `origin, radius=128, time=10, contested=true, decay=0.5, recapture=true, initial_owner, hold_points` (team score/s while owned), `beacon=true`
  (ring effect in team colour), `single` (complete on first capture even without team). Several capturers = faster (up to x4).
- `destroy` — `ent` (existing, e.g. a func_breakable) or `model, origin, health=500, mins, maxs` (created as `mc_objective`).
- `reach` — `origin+radius` or `mins/maxs`; `count=1|"all"` players of the team inside.
- `collect` — `items={{x,y,z},…}, model, glow={r,g,b}, count=#items`.
- `kills` — `count`, `npc="<name>"` (only that NPC), `count_npcs=true` (NPC kills count too when no `npc`).
- `survive` — `time` (the team must keep living players).
- `custom` — `check(obj)` → progress 0..1 or true (+ optional team).
Events: `mc:objective_progress(id, team, p)`, `mc:objective_complete(id, team)`, `mc:objective_captured(id, team)`, `mc:objective_collect(id, player)`.

---------------------------------------------------------------------------------------------------------------------------
## 8. `MC.weapons` — custom weapons (WeaponMod style)

`register(key, def)` (at load) · `give(id, key[, switch])` → wpn (replaces a weapon of the same base) · `switch(id, wpn)` · `strip(id, wpn_or_classname)`
· `get(wpn)` → def · `of(id)` → def, wpn (in hands) · `is(wpn, key)` · `list()` · `def(key)` · `shoot(id, {damage, spread, shots, distance, bits, tracer})` → rows
· `menu(id[, filter])` (buy menu, `cost`, `team`) · `zoom(id, fov)`.
def: `base` (required, a CS weapon) · `name` · `v_model p_model w_model` · `damage` (multiplier) or `damage_fixed` · `clip` (magazine weapons, not m3/xm1014)
· `ammo` (backpack given) · `rate` (s between shots) · `recoil` (punch multiplier) · `speed` (max speed held) · `knockback` · `anim_ext` · `sound` (fire sound, path/list)
· `anims={shoot={…}, reload=n, draw=n}` · `reload_time` · `cost` · `team` · `block_events` (auto when `sound`, `anims.shoot` or `fire`: hides the base weapon's own client
shot sound/animation and turns off client weapon prediction for the holder) · `fire` (function(id, wpn, def) or a `shoot` table: replaces the shot — clip, rate,
recoil, muzzle flash, sound, anim are handled for you) · `on_attack(id, wpn)` (true blocks) · `on_secondary(id, wpn)` (true blocks the base secondary)
· `on_deploy(id, wpn)` · `on_reload(id, wpn)` (false blocks) · `on_hit(attacker, victim, dmg, wpn)` (number/false; works on players and NPCs).
How it works: the weapon entity's `pev->impulse` holds the weapon's key number (it survives drop/pickup), Ham hooks on the base class do the rest,
the dropped weaponbox gets `w_model` (engine SetModel hook). Damage multipliers apply to bullets of the holder (inflictor == attacker, DMG_BULLET).
Event: `mc:weapon_given(id, key, wpn)`.

```lua
MC.weapons.register("freeze_gun", { base = "weapon_ump45", name = "Freeze Gun", damage = 0.5, cost = 4000,
  on_hit = function(att, victim, dmg) if MC.util.is_player(victim) then MC.player.freeze(victim, true); MC.ent.glow(victim, 0, 128, 255)
      xmod.timer.after(1.5, function() if xmod.player.ingame(victim) then MC.player.freeze(victim, false); MC.ent.unglow(victim) end end) end
    return dmg end })
MC.weapons.register("railgun", { base = "weapon_scout", name = "Railgun", clip = 4, ammo = 20, rate = 1.2, sound = "weapons/mymod/rail.wav",
  fire = function(id, wpn, def) local sx, sy, sz, ex, ey, ez, dx, dy, dz = MC.util.aim(id, 8192)
    local rows = xmod.mc.fire_bullets(id, id, sx, sy, sz, dx, dy, dz, 0, 8192, 120, 1)
    MC.fx.beam(sx, sy, sz - 4, rows[1][2], rows[1][3], rows[1][4], 0, 200, 255, { width = 20, life = 0.4 }) end })
```

---------------------------------------------------------------------------------------------------------------------------
## 9. `MC.fx`, `MC.hud`, `MC.spawns`, `MC.player`, `MC.util`, `MC.precache`

- `MC.fx`: `beam(x1,y1,z1, x2,y2,z2, r,g,b[, {sprite,width,life,noise,alpha,speed}])` · `beam_ents(e1,e2, r,g,b[,opts])` · `trail(e, r,g,b[,opts])` ·
  `ring(x,y,z, radius, r,g,b[, life10])` · `explosion(x,y,z[, {sprite,scale,framerate,silent}])` · `sprite(x,y,z, sprite[, scale, alpha])` · `smoke` · `sparks`
  · `tracer(x1,y1,z1,x2,y2,z2)` · `light(x,y,z[, radius, r,g,b, life, decay])` · `implosion` · `lava_splash` · `teleport` · `blood(x,y,z[, dx,dy,dz, color, amount])`
  · `decal(x,y,z[, name, ent])` · `shake(id|0, amp, secs, freq)` · `fade(id|0, secs, hold, r,g,b,a)`. Sprites: path (precached via MC.precache) or index.
  Built in: `sprites/laserbeam.spr`, `sprites/shockwave.spr`, `sprites/zerogxplode.spr`, `sprites/steam1.spr`.
- `MC.hud`: `text(id|0, text, opts)` · `center(id|0, text)` · `line(id, text[, opts])` (status line, channel 2, refresh each second) · `bar(id|0, seconds)` (CS progress bar)
  · `status_icon(id|0, name, on|2=flash, r,g,b)` · `timer(seconds)` · `hide(id, flags)`.
- `MC.spawns`: `get(kind)` (`"t"`, `"ct"`, `"any"`, your kinds) → `{{x,y,z,yaw},…}` · `random(kind[, free_radius=48])` → x,y,z,yaw (a free one when possible)
  · `teleport(id, kind)` · `add(kind, x,y,z,yaw)` · `save()` (→ `data/mc_spawns_<map>.txt`, loaded automatically) · `clear(kind)`.
- `MC.player`: `respawn(id)` (RoundRespawn) · `freeze(id, on)` · `god(id, on)` · `glow/unglow` · `speed(id, v|nil)` · `next_attack(id[, s])` · `give(id, item)`
  · `strip(id[, keep_knife=true])` · `aim(id[, dist])` → sx,sy,sz, ex,ey,ez, dx,dy,dz · `aim_ent(id[, dist])` → ent, trace · `team_key(id)` · `alive_list()`.
- `MC.util`: `dist3 dist2 dist(a,b) origin(e) center(e) aim(id) is_player(e) valid(e) alive_players() shuffle(t) safe(where, fn, ...)`.
- `MC.precache`: `model/sound/generic(path)` → index (at load: registered for every map; in `precache`: now) · `index(path)` · `ok(path)` · `mark(path[, index])`.
- `MC.info()` → `{version, rules, rules_source, regamedll, npcs, weapons}` · `MC.ready()` · `MC.version` · `MC.native` (= xmod.mc).

---------------------------------------------------------------------------------------------------------------------------
## 10. Native layer `xmod.mc.*` (C++)

Vectors come back as arrays `{x,y,z}`; rows as arrays. Entity arguments are indexes (0 = world). Errors are Lua errors with a clear message.

**Virtual calls (ExecuteHamB):** `ham(name, ent, ...)` — any function of `ham_list()` (same names as xmod's `ham:*` events: `takedamage`
`(inflictor, attacker, dmg, bits)`, `killed(attacker, gib)`, `takehealth(amount, bits)`, `use(activator, caller, type, value)`, `touch(other)`, `think`,
`blocked(other)`, `classify`, `bloodcolor`, `isalive`, `isplayer`, `objectcaps`, `respawn`, `addplayeritem(item)`, `removeplayeritem(item)`,
`giveammo(amount, name, max)`, `item_deploy`, `item_holster(skiplocal)`, `item_kill`, `weapon_primaryattack`, `weapon_secondaryattack`,
`weapon_reload`, `weapon_retireweapon`, `cstrike_roundrespawn`, `cstrike_player_resetmaxspeed`, `cstrike_item_getmaxspeed` …). Returns int/float/string/ent or nil.
**Entities:** `create(classname)` (not spawned) · `keyvalue(ent, key, value[, classname])` → handled · `ev(ent, field[, value])` extra entvars:
`ideal_yaw yaw_speed pitch_speed idealpitch weaponanim dmg_take dmg_save light_level air_finished pain_finished radsuit_finished teleport_time gamestate
impacttime starttime flFallVelocity bInDuck flTimeStepSound flSwimTime flDuckTime iStepLeft pushmsec armortype fixangle maxspeed deadflag controller0..3 blending0..1`
· `alloc_string(s)` / `string(i)` · `entity_count()` → `{used, max}`.
**Movement / sight:** `walk_move(ent, yaw, dist[, mode])` → moved · `move_to_origin(ent, x,y,z, dist[, type])` · `drop_to_floor(ent)` → 1/0/-1 · `on_floor(ent)`
· `change_yaw(ent)` · `face(ent, x,y,z[, instant])` · `vec_to_yaw(x,y,z)` · `vec_to_angles(x,y,z)` · `angle_vectors(p,y,r)` → 9 numbers (forward,right,up)
· `visible(ent, target)` · `visible_point(ent, x,y,z)` · `in_view_cone(ent, x,y,z[, fov=90])` · `illum(ent)`.
**Studio:** `model_info seq_lookup seq_list seq_info seq_by_activity anim frame_advance seq_duration seq_fps set_controller set_blending set_body get_body attachment bone bone_list` (see §3).
**Combat:** `fire_bullets(attacker, inflictor, sx,sy,sz, dx,dy,dz, spread, distance, damage[, shots=1[, bits=BULLET|NEVERGIB[, fx=true]]])` →
`{{ent,x,y,z,hitgroup,damage},…}` (CS hit group multipliers head x4 / stomach x1.25 / legs x0.75, blood, wall decals) ·
`radius_damage(x,y,z, radius, damage, inflictor, attacker[, bits=BLAST[, falloff=true[, ignore_ent[, los=true]]]])` → `{{ent, damage},…}` ·
`damage(victim, inflictor, attacker, dmg[, bits[, hitgroup]])` · `blood(x,y,z, dx,dy,dz[, color, amount])` · `decal(x,y,z[, name[, ent]])` · `blood_color(ent)`.
**Private data by name:** `pdata_get(ent, member[, index])` · `pdata_set(ent, member, value[, index])` (vectors: `pdata_set(e, m, x, y, z)`) ·
`pdata_info(member[, rules])` → `{class, member, type, count, offset, windows, linux, offset4, linux_diff4}` · `pdata_list([class_or_prefix[, rules]])` ·
`raw_get(ent, byte_offset, type)` / `raw_set(ent, byte_offset, type, value)` (types `int float bool short char entity ehandle vector string_t`).
Member names = AMX Mod X gamedata (`m_iClip`, `m_pActiveItem`, `m_rgAmmo`, `m_iTeam`, `m_iAccount`, `m_flNextAttack`, `m_iFOV`, `m_bHasDefuser`,
`m_iKevlar`, `m_LastHitGroup`, `m_szAnimExtention`, `m_pPlayer`, `m_iId`, `m_flNextPrimaryAttack`, `m_fInReload`, `m_iShotsFired`, …). Ambiguous
names: `"Class.member"` (e.g. `"CWeaponBox.m_rgpPlayerItems"`); bare names prefer CBasePlayer, CBasePlayerWeapon, CBasePlayerItem, CBaseMonster … .
Entity pointers/EHANDLEs read/write as entity indexes.
**Game rules:** `rules_available()` → `{ok, source, regamedll}` · `rules_get(member[, index])` / `rules_set(member, value[, index])` (76 CHalfLifeMultiplay /
CGameRules members: `m_iRoundTime m_iRoundTimeSecs m_iIntroRoundTime m_fRoundCount m_bFreezePeriod m_iNumCTWins m_iNumTerroristWins m_iRoundWinStatus
m_bRoundTerminating m_fTeamCount (restart time) m_bCompleteReset m_iAccountCT m_iAccountTerrorist m_bCTCantBuy m_bTCantBuy m_iMaxRounds
m_iTotalRoundsPlayed m_bMapHasBuyZone m_bMapHasBombTarget m_iC4Timer m_iLimitTeams m_bFirstConnected …`; ReGameDLL's extra 8 bytes are handled)
· `round_terminate(delay, win_status)` · `round_state()` → `{terminating, freeze, win_status, restart_at, round_start, round_time, time_left, ct_wins, t_wins, rounds_played, game_started}`.
**Weapons:** `weapon_active(id)` · `weapon_owner(wpn)` · `weapon_list(id)` · `weapon_find(id, classname_or_impulse)` · `weapon_info(wpn)` →
`{id, classname, owner, clip, ammo_type, bpammo, in_reload, next_primary, next_secondary, idle, impulse}` · `weapon_clip(wpn[, n])` · `bpammo(id, ammo_type_or_wpn[, n])`
· `weapon_times(wpn[, primary, secondary, idle])` (relative seconds) · `next_attack(id[, s])` · `weapon_anim(id, anim[, body])` · `anim_ext(id[, ext])`
· `custom_weapon(impulse, {wmodel=, block_events=} | nil)`.

---------------------------------------------------------------------------------------------------------------------------
## 11. AMXX → ModCreator

| AMXX | ModCreator |
|---|---|
| `create_entity("info_target")` + `entity_set_*` | `MC.ent.create{…}` |
| `register_think("cls", "fn")` / `register_touch` | `MC.ent.class("cls", {on_think=, on_touch=})` |
| `RegisterHam(Ham_TakeDamage, "info_target", …)` filtered by classname | `MC.ent.class("cls", {on_damage=})` |
| `ExecuteHamB(Ham_Use, ent, id, id, 1, 1.0)` | `MC.ent.use(ent, id)` / `xmod.mc.ham("use", ent, id, id, 1, 1)` |
| `ExecuteHamB(Ham_TakeDamage, …)` / `ExecuteHamB(Ham_CS_RoundRespawn, id)` | `MC.ent.damage(…)` / `MC.player.respawn(id)` |
| `DispatchKeyValue(ent, "k", "v")` | `MC.ent.keyvalue(ent, "k", "v")` / `def.kv` |
| `engfunc(EngFunc_WalkMove / MoveToOrigin / DropToFloor)` | `xmod.mc.walk_move / move_to_origin / drop_to_floor` |
| `lookup_sequence` / `set_controller` / `engfunc(EngFunc_GetAttachment / GetBonePosition)` | `MC.anim.lookup / controller / attachment / bone` |
| `get_pdata_int(wpn, 51, 4)` / `set_pdata_float(id, 83, t, 5)` | `xmod.mc.pdata_get(wpn, "m_iClip")` / `xmod.mc.pdata_set(id, "m_flNextAttack", t)` |
| `cs_get_weapon_ammo` / `cs_set_user_bpammo` | `xmod.mc.weapon_clip(wpn[, n])` / `xmod.mc.bpammo(id, wpn, n)` |
| `ham_strip_weapon` / `fm_give_item` + clip | `MC.weapons.strip(id, "weapon_x")` / `MC.weapons.give(id, key)` |
| `rg_round_end(5.0, WINSTATUS_CTS, ROUND_CTS_WIN)` | `MC.round.finish("ct", {delay = 5})` |
| `rg_update_teamscores(1, 0)` | `MC.round.set_scores(ct + 1, t)` |
| `get_member_game(m_bFreezePeriod)` / `set_member_game(m_iRoundTimeSecs, 300)` | `xmod.mc.rules_get("m_bFreezePeriod")` / `MC.round.set_time(300)` |
| `register_logevent("Round_Start", 2, …)` / `register_event("HLTV", …, "a", "1=0", "2=0")` | `MC.round.on("start" / "new", fn)` |
| WeaponMod `wpn_register_weapon` | `MC.weapons.register(key, def)` |
| `fakemeta_util fm_radius_damage` | `xmod.mc.radius_damage(...)` |

---------------------------------------------------------------------------------------------------------------------------
## 12. Pitfalls and answers

- "attempt to call … not available: the extension providing 'mc' is not loaded" at load → you called a native at the top level (rule 2), or the
  extension line is missing / before xmod in plugins.ini.
- NPC does not move: it needs ground (`drop_to_floor` is done at spawn; spawning inside a wall/solid fails), `movement="step"` only climbs 18-unit steps;
  use `movement="fly"` for flyers. Check `npc.state`/`npc.enemy`.
- NPC animations wrong: check names with `MC.anim.list(npc.ent)`; give `anims={…}` explicitly. Player models (`models/player/x/x.mdl`) have
  `idle1 walk run ref_shoot_knife ref_shoot_ak47 gut_flinch head_flinch death1 death2 death3 head gutshot back`.
- Custom weapon shows the base weapon's fire sound for the shooter: give it a `sound` (or `block_events=true`).
- `MC.round.finish` returns false: the round already ended (`MC.round.state() == "ended"`).
- Several plugins changing the same damage: each handler sees the original damage; coordinate in one place (an `on_damage` / `on_hit`).
- Entity limit: `xmod.mc.entity_count()`; NPC corpses are removed after `corpse` seconds.
- Windows vs Linux: nothing to do — offsets, calling conventions and vtables are handled natively.


---

# Part 5 — xmod_physics 1.0: real physics (Jolt)

> Website: https://ghibolariuandrei97-del.github.io/xmod-website/physics/ · Wiki: https://github.com/ghibolariuandrei97-del/xmod/wiki/Physics · https://github.com/ghibolariuandrei97-del/xmod/wiki/Physics-API

## Overview, install, cvars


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

### Install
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

### A first script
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
Complete reference: the next section.

### Cvars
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

### Good to know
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

### What was tested
A mock engine that runs the **real ReGameDLL `cs.so`**, xmod 0.4.5 and xmod_physics on a generated BSP map (floor, walls,
ramp, water pool, a `func_wall` and a `func_breakable`) — **63 checks**, all passing: world/brush loading, resting and
stacking, ray/sweep/overlap queries, buoyancy, all joint types + motors + breaking, kinematic brush carrying objects,
brush entity → dynamic object, vehicle driving, +use enter/exit, holding/throwing, force fields, AK-47 shots (through
the game's fire event), explosions (through the game's TE_EXPLOSION), breakables, player push and kick, chains,
never-stuck protection, entity removal, a 200-body stress test. The demo plugin and every example run without a script
error. Windows DLL: cross-compiled, not yet run on a Windows server. **Not yet run on a live server with real players.**

### Building from source
Copy `source/extensions/xmod_physics` into the xmod source tree as `extensions/xmod_physics`, put Jolt Physics v5.3.0
in `deps/jolt` (`source/fetch_deps.sh` does it), then build xmod as usual (`build_linux.sh` / `build_windows.sh`).
Tests: `extensions/xmod_physics/tests/run.sh` (Linux, needs the ReGameDLL `cs.so`); `DEMO=1 ./run.sh` runs the demo.

### Credits
Jolt Physics © Jorrit Rouwe, MIT license (see `THIRD_PARTY.txt`). xmod_physics by Andrew & Claude.

### Changelog
- 1.0.0 — first release.


## Complete reference


`local P = require("physics")` — the Lua library (`addons/xmod/lib/physics.lua`).
`xmod.physics.*` — the raw native functions (handles are integers). Use the library unless you need speed.

### 1. Rules (read first)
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

### 2. Creating objects → `Body`
`P.create(opts)` → `Body` (raises an error with a clear message on bad options). Shortcuts:
`P.box(opts)` · `P.sphere(opts)` · `P.capsule(opts)` · `P.cylinder(opts)` · `P.hull(opts)` ·
`P.prop(model, origin, opts)` (a model with a box fitted to it) · `P.from_entity(ent, opts)` (an existing entity becomes physical).

#### Options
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

#### Body methods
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

### 3. Joints → `Joint`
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

### 4. Vehicles → `Car`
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

### 5. Queries
- `P.raycast(from, to [, {ignore=body, world=true, bodies=true, sensors=false}])` → `{body, object, entity, world, pos, normal, fraction}` or nil
- `P.sweep(from, to, radius [, {ignore=, world=}])` → same (a moving sphere)
- `P.aim(player [, range=4096])` → what the player looks at (raycast from the eyes)
- `P.overlap(center, radius)` → list of Bodies · `P.overlap_box(center, half [, angles])`
- `P.in_water(pos)` · `P.world()` → `{loaded, triangles, brush_entities, map}` · `P.stats([reset])` → `{bodies, awake, joints, props, vehicles, holds, fields, step_ms, step_ms_max, steps, world_triangles}`

### 6. Effects
- `P.explode(origin, radius=256, impulse=20000 [, {up=0.3, falloff=true, los=true, ignore=body}])` → count. Walls block it (los).
- `P.field{type=, origin=, radius=0 (everywhere), strength=400, dir=, falloff=true, players=false}` → id. Types: `wind` (dir·strength),
  `attract` (toward origin), `repel`, `vortex` (around z), `gravity` (cancels gravity, then dir·strength: zero-g / anti-gravity).
  Strength is an acceleration in units/s². `P.field_move(id, origin [, strength])` · `P.field_remove(id)`.
- `P.gravity([value])` → sv_gravity.
- `P.draw(body [, {r,g,b} [, seconds]])` — draws the body's bounds with beams (debug / invisible bodies).
- `P.chain{from=body|pos, to=body|pos|nil, segments=10, length=160, radius=2, mass=2, color={200,200,200}, width=8, break_force=}` → `{links, remove()}`; drawn with beams.

### 7. Gameplay helpers
- `P.gravgun{range=220, max_mass=250, distance=90, throw=1400, admin_flag=nil}` — knife: right click grab/drop, left click throw.
- `P.breakable(body, {health=100, material="wood"|"metal"|"glass"|"concrete"|"computer", pieces=6, impact=true, impact_speed=500, explosions=true, gib_life=6, on_break=fn(body, attacker)})`
  — bullets (damage per weapon), explosions and hard impacts break it into gibs. Call `P.use_gibs("wood", ...)` at the top level.
  `P.damage(body, amount [, attacker])` · `P.health(body)` · `P.shatter(body)`.
- `P.impact_damage{min_speed=450, scale=0.08, max=100}` — fast heavy objects hurt players.

### 8. Events — `P.on(name, fn)` / `P.off(name, fn)` (or raw `xmod.on("physics:<name>", ...)` with handles)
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

### 9. Raw native API (`xmod.physics.*`, handles are integers, vectors are 3 numbers in / arrays out)
`create(opts)` `from_entity(ent, opts)` `remove(h, keep_ent)` `valid(h)` `list(all)` `entity(h)` `body(ent|player)` `pos(h)` `angles(h)` `velocity(h)`
`avelocity(h)` `com(h)` `teleport(h, x,y,z, p,y,r, stop)` `set_velocity(h,x,y,z)` `set_avelocity(h,x,y,z)` `move(h, x,y,z [,p,y,r])`
`impulse(h, x,y,z [,px,py,pz])` `push(h,x,y,z)` `angular_impulse(h,x,y,z)` `force(h, x,y,z [,px,py,pz])` `torque(h,x,y,z)` `wake(h)` `sleep(h)` `enable(h, on, hide)`
`set(h, key, value)` `shape(h, opts)` `info(h)` `no_collide(a, b, on)` · `joint(opts)` `joint_remove(j)` `joint_valid(j)` `joint_motor(j, mode, target, max)`
`joint_limits(j, min, max)` `joint_info(j)` `joints()` · `vehicle(opts)` `vehicle_input(v, f, r, b, hb)` `vehicle_info(v)` `vehicle_driver(v [, player])` `vehicle_of(player|body)` ·
`raycast(x1,y1,z1, x2,y2,z2 [, opts])` `sweep(x1,y1,z1, x2,y2,z2, r [, opts])` `overlap_sphere(x,y,z, r [, sensors, players])` `overlap_box(x,y,z, hx,hy,hz [, p,y,r])`
`explode(x,y,z, radius, impulse [, opts])` · `hold(h, player, dist, strength, max_speed, drop_dist)` `release(h, speed)` `holder(h)` `held_by(player)` ·
`field(opts)` `field_remove(id)` `field_move(id, x,y,z [, strength])` · `note_precache(model)` `precached(model)` `gravity([g])` `world()` `in_water(x,y,z)`
`stats([reset])` `clear()` `version()` `player_body(player)` `alpha()`.

### 10. Recipes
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

### 11. Limits
- The engine still moves players with its own hull (axis-aligned box); players are not ragdolls and can't be pushed by
  objects (they are hit, not shoved). Ragdolls of player models are not possible server-side (bones are client-side).
- An object's engine box is axis aligned; brush objects (`"*n"`) keep exact rotated collision for players (SOLID_BSP).
- World collision comes from the map's visible faces: invisible `CLIP` brushes are not solid for objects.
- Vehicles are wheeled cars (2–8 wheels). Players inside are moved by the server (expect some prediction jitter).


---

# Part 6 — Codex 1.2.1: call, hook and patch native functions

> Overview from the wiki. The full Codex reference for an AI is `codex_skills.md` in the Codex package (`xmod_codex_1.2.1.zip`). Wiki: https://github.com/ghibolariuandrei97-del/xmod/wiki/Codex · Codex-Functions-Types · Codex-Hooks · Codex-Finding-Code · Codex-Memory-Patches · Codex-Library-Console · Codex-Recipes


**Codex** is an xmod extension (C++ Metamod plugin) that lets Lua **call, hook and patch any native function** of the game DLL, the engine or any
loaded module — non-virtual functions, engine internals, functions without hookchains, hard-coded limits, raw memory. It is the successor of
Orpheu and Okapi, with automatic signatures, a resolution cache, a fault guard (a wrong definition does not crash the server), call graphs and
treemaps.

> **Use xmod's own events first** (`reapi:*`, `ham:*`, engine events): they are maintained by the game DLL and need no gamedata. Use Codex for
> everything they don't cover.

Pages: **Codex** (this) · [Functions & Types](https://github.com/ghibolariuandrei97-del/xmod/wiki/Codex-Functions-Types) · [Hooks](https://github.com/ghibolariuandrei97-del/xmod/wiki/Codex-Hooks) · [Finding Code](https://github.com/ghibolariuandrei97-del/xmod/wiki/Codex-Finding-Code) ·
[Memory & Patches](https://github.com/ghibolariuandrei97-del/xmod/wiki/Codex-Memory-Patches) · [Library & Console](https://github.com/ghibolariuandrei97-del/xmod/wiki/Codex-Library-Console) · [Recipes & Porting](https://github.com/ghibolariuandrei97-del/xmod/wiki/Codex-Recipes)

### New in Codex 1.2 (named fields, vtables with class names, the catalog)

- **Member variables by name, both platforms** (`lib/codex_pdata.lua`: every field of the ReGameDLL 5.30 classes — 322 classes,
  1,805 fields — with its Linux and Windows byte offset, generated from the exact ReGameDLL source of build 5.30.0.814):
  ```lua
  local cx = require("codex")
  cx.field(id, "m_iTeam")                       -- read (the entity's C++ class is found automatically, base classes included)
  cx.set_field(id, "m_iAccount", 16000)         -- write
  cx.field(id, "m_rgAmmo", 2)                   -- arrays: 0-based index, bounds checked
  cx.field(id, "m_pActiveItem")                 -- CBaseEntity-derived pointer -> entity index (-1 = none)
  cx.field(id, "m_hObserverTarget")             -- EHANDLE -> entity index (-1 = none / stale)
  cx.field(id, "CBaseMonster.m_flNextAttack")   -- "Class.field" names the class
  cx.field_info(id, "m_iTeam")                  -- {class, name, type, offset, linux, windows, count, ctype}
  cx.field_list("CBasePlayer")                  -- every field incl. inherited ones
  cx.class_of(id)                               -- "CBasePlayer", "CWeaponBox", "CCSBot" ...
  ```
  Field names are the ReGameDLL source names (`m_iTeam`, `m_iAccount`, `m_flNextAttack`, `m_rgAmmo`, `m_pActiveItem`, ...). Prefer
  xmod's player API when it already has the value. Errors (unknown field, index out of range) raise a Lua error.
- **Discovery natives:** `codex.vtables(module [, filter])` → `{class, addr, offset, count, slots}` for every vtable (Linux symbols,
  **Windows RTTI** — mp.dll vtables have class names too); `codex.symbols(module, {filter, funcs, objects})` → every symbol, demangled
  (Windows: exports); `codex.class_of(ent|ptr)` → C++ class name. New memory types for `read/write/get/set`: `string_t`, `entity`,
  `edict`, `ehandle`.
- **`codex_research`** (server console, plugin `codex_research.lua`): writes the whole catalog of the game DLL —
  `data/codex_gamedata.txt` on Linux (every vtable with the vindex of every virtual function, every function with an `xref` string
  that finds it on Windows too, entity classnames, member variables with both offsets, engine table, game DLL API) or
  `data/codex_gamedata_windows.txt` on Windows (RTTI vtables named from the Linux file, xref functions found in mp.dll).
  Both files for ReGameDLL 5.30.0.814 ship in the package (`data/`); the Windows one has a signature for every slot.
  `codex_research +sigs <filter>` adds signatures. Console: `codex class <id>`, `codex field <id|class> [filter]`, `codex vtables`,
  `codex vtable <class|id>`.
- **Writing a definition from the catalog:** a line `[N] Class::Method(args)` → `{ conv = "thiscall", this = "entity", vindex = N,
  args = {...} }`; a line `+off Class::Method(args)  xref "text"` → `{ conv = "thiscall", symbol = "Class::Method", xref = "text",
  args = {...} }`; a Windows `sig "..."` → `sig = { windows = "..." }`. Windows classes with a virtual destructor have one vtable
  slot less than on Linux (GCC emits two destructor entries): use the Windows file's index on Windows.
- Fixed: `codex.engfunc("PrecacheModel")` / `codex.dllfunc("Spawn")` work without the `pfn` prefix.

### Mental model

- Codex registers Lua functions in **`xmod.codex`**. All are **synchronous**, used from the game thread (where every xmod callback runs).
- You **define** a native function once by name: *where* it is (symbol, signature, string reference, offset, vtable index, call graph…) and
  *what it looks like* (calling convention, `this`, argument types, return type). Codex resolves it to an address and remembers it.
- Then you **call** it (`codex.call("X", …)`), **hook** it (`codex.hook("X")` + `xmod.on("codex:X", fn)`), or use its address
  (`codex.addr("X")`, `codex.consts("X", 16000)`).
- Everything is keyed by **name**, global across plugins: two plugins that define the same name share it (the first resolved definition wins).
- 32-bit x86 only (GoldSrc servers are 32-bit).

```lua
local C  = xmod.codex             -- raw API (this wiki writes codex.* / C.*)
local cx = require("codex")       -- helper library — recommended
```

### Installation

| file | |
|---|---|
| `addons/xmod/dlls/xmod_codex_mm.dll` / `xmod_codex_mm_i386.so` | the extension |
| `addons/xmod/lib/codex.lua` | helper library |
| `addons/xmod/plugins/codex_tools.lua` | server console command `codex …` |
| `addons/xmod/plugins/examples/codex_demo.lua` | demo (GiveNamedItem call + hook, money limit) |
| `addons/xmod/data/codex/cache.ini` | resolution cache (generated, safe to delete) |
| `addons/xmod/configs/extensions-codex.ini` | one line `codex` (declares the namespace) |
| `addons/xmod/configs/plugins-codex.ini` | loads `codex_tools.lua` (demo commented) |

The only manual step — the Metamod line **after** xmod:
```
linux addons/xmod/dlls/xmod_mm_i386.so
linux addons/xmod/dlls/xmod_codex_mm_i386.so
```
Windows: `win32 addons/xmod/dlls/xmod_mm.dll` then `win32 addons/xmod/dlls/xmod_codex_mm.dll`. Or simply `xcmd install codex` ([xcmd](https://github.com/ghibolariuandrei97-del/xmod/wiki/xcmd)).

#### Version requirements
- **xmod 0.4.2+** (recommended): reads `*-codex.ini`; time inside Codex calls doesn't count towards `xmod_script_timeout`.
- xmod 0.4.1: full hooks; a slow first `treemap_find` can trip the 100 ms timeout — run it at map start in its own timer.
- xmod 0.4.0: loads, calls/memory/signatures work, but hooks are **observe-only** (only `:post`, next frame, nothing can be changed).

### The most important rule: load order

**xmod loads Lua plugins before extensions attach.** At the top level of a plugin `xmod.codex` exists (a stable table) but its functions don't yet:
calling `xmod.codex.func(…)` there raises `xmod.codex.func is not available`. Even reading `C.status` raises, so use
`pcall(function() return C.status() end)`.

```lua
local cx = require("codex")
cx.ready(function(C)                 -- now if Codex is attached (e.g. after xmod reload), else at the next "init"
  cx.define(GAMEDATA)
  cx.hook("SomeFunction")
end)
xmod.on("codex:SomeFunction", handler)   -- handlers CAN (and should) be registered at load time, in YOUR plugin
```
Without the library:
```lua
local function setup() ... end
if pcall(function() return xmod.codex.status() end) then setup() else xmod.on("init", setup) end
```
Defining an existing name again and hooking an already hooked function are harmless no-ops, so running setup on every map is fine.

### A complete first example

```lua
xmod.register("Codex demo", "1.0", "Andrew")
local cx = require("codex")

cx.ready(function()
  cx.define({ GiveNamedItem = {
    module = "game", conv = "thiscall", this = "entity", args = { "astring" }, ret = "void",
    symbol = "CBasePlayer::GiveNamedItem",          -- Linux: symbol tables
    xref   = "NULL Ent in GiveNamedItem!",          -- Windows: a string the function uses
  } })
  cx.hook("GiveNamedItem")
end)

-- block AWPs for Terrorists, log every item
xmod.on("codex:GiveNamedItem", function(id, item)
  if item == "weapon_awp" and xmod.player.team(id) == 1 then return xmod.HC_SUPERCEDE end
end)
xmod.on("codex:GiveNamedItem:post", function(id, item)
  xmod.log(("%s got %s"):format(xmod.player.name(id), item))
end)

-- call it ourselves
xmod.cmd.say("/scout", "", function(id)
  local ok, err = cx.try("GiveNamedItem", id, "weapon_scout")
  if not ok then xmod.log("give failed: " .. err) end
end)
```

### API conventions

- **Lookups** (`find`, `symbol`, `module`, `addr`, `info`, `read`, `patch`, `consts`, `set_const`, `func`, `hook`…) return **`nil`** (or `false`) on
  failure; **`codex.last_error()`** gives the reason. `func` and `hook` also log it.
- **Misuse** (wrong types, missing args, undefined names, handler-only functions outside a handler) raises a Lua error starting with `codex…`.
- **`codex.call` / `codex.callh` raise on every failure** (unresolved, wrong args, invalid entity, crash inside the call) — wrap in `pcall` or use `cx.try`.
- Addresses are Lua integers (`0xF7A12340`). Entities are indices. Integer args may be numeric strings (`"0x1234"`).
- Hex byte strings: `"55 8B EC"`, case-insensitive, separated by spaces/commas/tabs.

### Modules

| name | module |
|---|---|
| `"game"` (default), `"mod"`, `"gamedll"` | the game DLL whatever its name (`cs.so` / `mp.dll`, ReGameDLL too) |
| `"engine"` | `engine_i486.so` / `engine_i686.so` / `engine_amd.so`, `swds.dll` (dedicated), `hw.dll` / `sw.dll` (listen) |
| `"metamod"` · `"xmod"` · `"codex"` / `"self"` | |
| anything else | exact file name (`"libc.so.6"`, `"filesystem_stdio.dll"`), else the first module whose name contains it |

`codex.module(name)` → `{name, path, base, size, build}` (`build` = fingerprint of the exact build) · `codex.modules()` → all · `codex.module_of(addr)` →
module + `offset`.

### Lifecycle

- **Map change:** definitions, hooks and patches persist. Never cache entity pointers. `astring` / `string_t` strings are freed by the engine at map change.
- **`xmod reload`:** Lua is rebuilt; Codex keeps definitions, hooks and patches (they live in C++). Your handlers are registered again by your code.
  Patch ids you stored are lost — re-applying the same `set_const` then fails with `patch: overlaps patch #n`: tolerate it, or find it with
  `codex.patches()` (field `owner`).
- **Unload / shutdown:** every hook and patch is removed in reverse order and the cache is saved. A patch whose bytes were changed by someone else
  meanwhile is left alone.

### Function index

`xmod.codex`: `module modules module_of` · `find find_all symbol xref func_start sig_make insn` · `consts set_const` · `callees callers calltree analyze
treemap treemap_find symbol_at` · `find_value replace_value` · `read write readable writable` · `patch unpatch patches` · `alloc free` · `pdata ent get set` ·
`vtable vfunc vindex` · `engfunc dllfunc` · `func call callh addr info list reset` · `hook unhook` · `arg this set_arg ret set_ret` · `last_error safe
cache_clear status`

`require("codex")`: `C available platform ready define has need describe try call callh hook limit patch pdata set_pdata fields dump where hex vec find_func
tree wl report check VERSION`

Events: `codex:<name>` (pre: this?, args…) · `codex:<name>:post` (this?, args…, ret?)


---

# Part 7 — xbots: human-like bots

> Wiki: https://github.com/ghibolariuandrei97-del/xmod/wiki/xbots


xbots has two parts, like a body and a brain:

| part | file | does |
|---|---|---|
| **body** (C++ extension) | `xmod_bots_mm_i386.so` / `xmod_bots_mm.dll` | creates fake clients; **every server frame**: human-like aim, walking the navigation graph (jump / crouch / ladder), strafing, stuck recovery, the fire controller; vision traces (FOV, smoke, walls); the navigation graph (A*, automatic map analyzer, learning from players, `.nav` files); fake client commands |
| **brain** (Lua) | `plugins/xbots/xbots.lua` | ~10 decisions per second per bot: team plans, objectives (plant / defuse / hostages), combat tactics, buying and economy, hearing, obeying human orders, long-term memory, chat (templates or an LLM), cvars, admin commands, API for other plugins |
| editor (Lua) | `plugins/xbots/xbots_editor.lua` | draws and edits the navigation graph in game (`say /botnav`) |

Nothing per frame runs in Lua ("decide in Lua at low frequency, apply natively").

### Install

1. Copy `addons/xmod/dlls/xmod_bots_mm_i386.so` (Linux, 32-bit, glibc 2.17+) or `xmod_bots_mm.dll` (Windows) next to `xmod_mm`.
2. `addons/metamod/plugins.ini` — **after** xmod:
   ```
   linux addons/xmod/dlls/xmod_mm_i386.so
   linux addons/xmod/dlls/xmod_bots_mm_i386.so
   ```
   Windows: `win32 addons/xmod/dlls/xmod_bots_mm.dll` after `xmod_mm.dll`.
3. `addons/xmod/configs/extensions.ini` — add a line `bot` (or an `extensions-xbots.ini` with `bot`).
4. Copy `addons/xmod/plugins/xbots/` and `configs/xbots.cfg`, `xbots.ini`, `xbots_chat.ini`.
5. `addons/xmod/configs/plugins.ini`:
   ```
   xbots/xbots.lua          ; the brain
   xbots/xbots_editor.lua   ; say /botnav - navigation editor
   ```
6. Restart. Set `xbots_quota` in `xbots.cfg` (default 10, mode `fill`).

Or: `xcmd install xbot` ([xcmd](https://github.com/ghibolariuandrei97-del/xmod/wiki/xcmd)).

### Cvars (`configs/xbots.cfg`)

| cvar | default | |
|---|---|---|
| `xbots_quota` | 10 | number of bots |
| `xbots_quota_mode` | fill | `fill` (bots + humans = quota) · `fixed` · `match` (quota bots per human) |
| `xbots_keep_slot` | 1 | slots always left free for humans |
| `xbots_join_team` | any | `any` / `t` / `ct` |
| `xbots_difficulty` | 2 | 0 newbie · 1 easy · 2 normal · 3 hard · 4 expert |
| `xbots_skill_min/max` | -1 | exact skill range 0..100 (overrides difficulty) |
| `xbots_reaction` | 1.0 | reaction time multiplier |
| `xbots_aim_head` | 1.0 | headshot preference multiplier |
| `xbots_fov` / `xbots_vision` | 100 / 4000 | field of view, sight distance |
| `xbots_think` | 0.1 | seconds between decisions |
| `xbots_buy` / `xbots_eco` / `xbots_grenades` | 1 | buying, team economy, HE grenades |
| `xbots_restrict` | "" | weapons never bought, e.g. `awp,g3sg1,sg550` |
| `xbots_knife_only` / `xbots_peaceful` / `xbots_frozen` / `xbots_ffa` | 0 | knife only · never attack · don't move · attack everybody |
| `xbots_radio` / `xbots_obey` | 1 | radio · obey human radio/chat orders |
| `xbots_chat` / `xbots_chat_rate` / `xbots_chat_lang` | 1 / 1.0 / ro | chat, frequency, language section in `xbots_chat.ini` |
| `xbots_ai` | 0 | 1 = replies through an LLM (`configs/xbots.ini [ai]`, needs [xmod_query](https://github.com/ghibolariuandrei97-del/xmod/wiki/xmod-Query)) |
| `xbots_memory` | 1 | long-term memory (`data/vaults/xbots_memory.vault`) |
| `xbots_tag` | "" | name prefix, e.g. `[BOT] ` |
| `xbots_learn` / `xbots_auto_nav` / `xbots_nav_max` | 1 / 1 / 6000 | navigation learning · auto analyze · node limit |
| `xbots_admin_flag` | h | access letter for commands and menus |
| `xbots_debug` | 0 | decisions in the log |

### Commands

- `xbots add [t|ct|any] [skill] [name]` · `kick <name|all|t|ct>` · `quota <n> [mode]` · `difficulty <0-4>` · `skill <0-100> [name|all]`
- `xbots list` · `info <name>` (stats, nemesis, favourite victim, best weapon) · `forget <name|all>`
- `xbots say <name> <text>` · `order <name|all> <follow [player]|hold|rush|free>`
- `xbots nav <info|analyze [clear]|save|load|clear|learn 0/1>` · `xbots reload`
- `say /bots` — admin menu · `say /botnav` — navigation editor
- Editor console: `xbots_nav show | add [flags] | del | from | to [jump|crouch|ladder] [both] | unlink | flag <name> | radius <r> | info | path | go | bots_here`

### What the bots do

- **Aim like a person:** the view is a critically damped spring with a skill-based max turn speed, a reaction time on first sight, an aim error that is
  bigger on moving targets and settles while tracking, slight lag behind fast targets, skill-based recoil control; head or body per engagement, only
  visible parts are aimed at.
- **Shoot like a player:** pistols tap, rifles spray close / burst mid / tap far, SMGs spray, shotguns close only, AWP/Scout zoom and wait for the bolt.
  Fire only when the crosshair is on target, **never through a teammate**. Pistol switch or reload when empty; blinded → stop aiming.
- **See and hear fairly:** FOV cone + 3 traces (head, body, feet), smoke blocks vision, invisible players ignored. Hearing: footsteps (~900 units), gunshots
  (~2200), teammates' deaths; turn towards unseen attackers, watch where an enemy disappeared, pre-aim.
- **Move like a player:** A* with learned danger and some randomness; jump, crouch, ladder links; corner cutting; stuck recovery; strafing while shooting;
  pushing or holding; retreat at low HP; knife out on long runs.
- **Play as a team:** Ts pick a site and go together (with a lurker), escort the C4 carrier, pick up a dropped bomb, plant, guard the bomb; CTs split over
  sites, hold spots, defuse. cs_ maps: CTs lead hostages, Ts guard them. Radio messages.
- **Obey humans:** radio `followme / coverme / holdpos / regroup / stormfront / go / fallback / needbackup`; chat orders too (*"boti dupa mine"*, *"bots hold"*,
  *"Vulpea follow me"*, *"boti liberi"*).
- **Memory:** per bot name: kills, deaths, headshots, rounds, wins, kills per weapon (it buys what it does best with) and a relation with every player by
  SteamID. The player who killed it most becomes its **nemesis** (higher priority, special chat). Mood: tilts after deaths, happy after kills. Navigation
  remembers dangerous corridors per map.
- **Talk:** event chat in RO/EN (kills, headshots, revenge, ace, deaths, nemesis, round won/lost, bomb planted, greetings, banter) with typing delay and
  cooldowns, dead-chat rules respected. Replies when a player mentions a bot. With `xbots_ai 1`, replies come from an LLM (OpenAI-compatible endpoints incl. a
  local Ollama, or Anthropic) with the bot's personality and memory.

### Extension API — `xmod.bot.*` (synchronous)

Node indices are 1-based (0 = none). Teams: 1 T, 2 CT. Raises an error if `id` is not a bot of this extension.

| function | |
|---|---|
| `add(name)` → id or error text | create a bot (then send `jointeam`/`joinclass` with `cmd`) |
| `remove(id)` · `is_bot(id)` · `list()` · `count()` | |
| `cmd(id, "cmd args; cmd2 ...")` | fake client commands: `jointeam 2`, `ak47;vesthelm`, `weapon_knife`, `roger`, `drop` |
| `say(id, text [, team])` | real `say` / `say_team` |
| `set(id, {aim_speed, max_turn, aim_error, recoil, lag, fov, vision, frozen, speed})` | aim / sense profile |
| `go(id, x, y, z [, {speed = 1, walk = false, direct = false, fallback = true}])` → nodes \| -1 (direct) \| false | walk there |
| `stop(id)` · `strafe(id, -1\|0\|1, seconds)` | |
| `look(id, x, y, z)` · `look_ent(id, ent, "head"\|"body"\|"feet")` · `look_path(id)` · `look_none(id)` | where to aim |
| `press(id, mask)` · `hold(id, mask [, seconds])` · `release(id [, mask])` | buttons (`IN_*`) |
| `fire(id, mode [, hold, pause, max_angle])` | 0 off · 1 tap · 2 burst · 3 spray — only when aimed within `max_angle` |
| `state(id)` | `{move, moving, path_left, gx, gy, gz, aim_error, look, look_ent, fire, stuck, pitch, yaw, frozen}` |
| `scan(id [, all_teams])` → `{{id, dist, part}, …}` | visible enemies, closest first |
| `visible(viewer, ent [, ignore_fov])` → `"head"/"body"/"feet"` or false · `see_point(viewer, x, y, z)` | any player as viewer |
| `weapon(player)` → `{name, clip, wid, ent}` | active weapon of any player |
| `config({autolearn, max_nodes, danger_weight, path_random})` | navigation settings |
| `nav_info()` | `{nodes, links, analyzing, progress, dirty, autolearn, max_nodes}` |
| `nav_load()` · `nav_save()` · `nav_clear()` · `nav_analyze([clear, max_nodes])` | event `bot_nav_done(nodes, links)` |
| `nav_add(x, y, z [, flags])` → i · `nav_remove(i)` · `nav_link(a, b [, flags, both])` · `nav_unlink(a, b [, both = true])` | |
| `nav_flags(i [, flags])` · `nav_radius(i [, r])` · `nav_node(i)` | node `{x,y,z,flags,radius,danger_t,danger_ct,value_t,value_ct,links}` |
| `nav_nearest(x, y, z [, maxdist = 400, visible])` · `nav_near(x, y, z, r)` · `nav_find(flags)` · `nav_random([flags])` | |
| `nav_path(a, b [, team])` → list \| nil · `nav_best(x, y, z, r, team, "kill"\|"safe" [, need_flags])` | best camp / safest node |
| `nav_learn(x, y, z, team, "death"\|"kill" [, amount])` | experience |

Node flags: `CROUCH 1, LADDER 2, CAMP 4, GOAL 8, RESCUE 16, TSPAWN 32, CTSPAWN 64, SNIPER 128, HOSTAGE 256, AVOID 512, DOOR 1024, LEARNED 2048, JUMP 4096,
USER1..4 = 65536..524288`. Link flags: `JUMP 1, CROUCH 2, LADDER 4, DROP 8`.
Extension events: `bot_arrived(id)` · `bot_stuck(id)` · `bot_nav_done(nodes, links)`.

### Brain API (for other plugins)

```lua
local id = xmod.call("xbots.add", "Name"|nil, "t"|"ct"|nil, skill|nil, "aggressive"|"normal"|"careful"|"sniper"|"joker"|nil)
xmod.call("xbots.kick", id | "all")      xmod.call("xbots.list")      xmod.call("xbots.is_bot", id)
xmod.call("xbots.skill", id, 0..100)
xmod.call("xbots.order", id | 0, "follow", leader_id, nil, nil, seconds)   -- also "hold"/"goto" with x, y, z; "rush"; "free"
xmod.call("xbots.task", id, { kind = "go"|"camp"|"seek"|"wait", x = , y = , z = , time = 30 })
xmod.call("xbots.say", id, "text", team_only)     xmod.call("xbots.chat_event", id, "kill", { name = "Andrew" })
xmod.call("xbots.brain", id)    -- the live brain table (skill, pers, mood, task, order, enemy, last_enemy, heard, mem ...)
xmod.call("xbots.memory", id)   -- a copy of the long-term memory
```
Events: `xbots_added(id)` · `xbots_removed(id)` · `xbots_spawn(id)` · `xbots_kill(bot, victim)` · `xbots_death(bot, killer)` · `xbots_order(bot, kind, leader)`.
Hooks you can answer: `xbots_think(id, brain)` → `true` = your plugin drives this bot this tick (use `xmod.bot.*`) · `xbots_target(id, enemy)` → `true` = ignore
that enemy · `xbots_chat(id, text)` → `true` = block the message.

```lua
-- bodyguard bots for VIP players (flag t)
xmod.on("xbots_target", function(bot, enemy) if xmod.player.has_access(enemy, "t") then return true end end)
xmod.cmd.say("/guard", "t", function(id)
  local b = xmod.call("xbots.add", "Bodyguard", xmod.player.team(id) == 1 and "t" or "ct", 90, "careful")
  if b then xmod.timer.after(3, function() xmod.call("xbots.order", b, "follow", id, nil, nil, 600) end) end
end)

-- a "tame" mode: bots ignore players with less than 5 kills this map
xmod.on("xbots_target", function(bot, enemy) if xmod.player.frags(enemy) < 5 then return true end end)
```

### Limits

- The analyzer doesn't create ladder links by itself — they are learned when a human climbs, or placed with the editor.
- Doors / breakables: handled by stuck recovery and re-planning; mark problem spots `avoid` in the editor.
- as_ (VIP) maps have no special logic. Footsteps are estimated from speed. Smoke detection is a heuristic.
- Tested in a mock engine and against xmod's mock; watch team joining, buy aliases, ladders and CPU with 20+ bots on the first real test.


---

# Part 8 — Writing a C++ extension

> Wiki: https://github.com/ghibolariuandrei97-del/xmod/wiki/Writing-Extensions


> **When the user wants a new native module**: a separate Metamod plugin in C++ that adds functions to Lua as
> `xmod.<namespace>.<function>(...)`. Follow this part exactly. Use only the API below (`include/xmod_ext.h`); do not edit
> xmod's core. Deliver: one directory `extensions/xmod_<name>/` with the `.cpp` and a `CMakeLists.txt`, the two install
> lines, and a short Lua usage example (Lua side: Part I). The template is `extensions/xmod_hello/`; a complete real
> example is `extensions/xmod_query/` (SQLite / MySQL / HTTP / TCP / UDP). Nexus is NOT an extension any more (it is built in).

## E1. The model in 6 rules
1. An extension is an ordinary Metamod plugin (`xmod_<name>_mm_i386.so` / `xmod_<name>_mm.dll`), loaded **after** xmod.
   It connects with `xmod_ext_connect()` and registers functions. `include/xmod_ext_glue.h` does all of that for you.
2. **Sync function** (`register_func`): runs on the game thread when Lua calls it. Must return fast. Never block there
   (no sockets, no SQL, no big files, no sleeping).
3. **Async function** (`register_async`): runs on a **worker thread** of xmod's pool and may block as long as it needs.
   Lua passes a callback as the **last** argument; xmod calls `callback(err, result)` later **on the game thread**.
4. Inside a worker you may call **only**: `job_*`, `val_*`, `post_main`, `emit_event`, `log`, `log_error`, `color_chat`,
   `client_print`, `is_main_thread`. **Never** touch the engine (`g_engfuncs`, `MESSAGE_BEGIN`, entities, cvars) or Lua from a worker.
   Need the engine after blocking work? `post_main(fn, user)` runs `fn` on the game thread at the next frame.
5. Data crosses the boundary as **value trees** (`XmodValue`): nil, bool, int (64-bit), number, string (binary-safe),
   array, map. A Lua array table becomes an array; any other table becomes a map with string keys. No functions/userdata.
6. Handles (database, socket, file…) are **integers** you hand to Lua. Register the functions that use a handle with
   `strand_arg = <1-based position of the handle argument>`: xmod then runs all jobs with the same handle value
   **one at a time, in call order** (so `BEGIN; INSERT; COMMIT` on one connection can never interleave).

## E2. Minimal extension (complete file)
`extensions/xmod_demo/demo.cpp`
```cpp
#define XMOD_EXT_NAME    "xmod_demo"      // must be unique
#define XMOD_EXT_VERSION "1.0"
#include "xmod_ext_glue.h"                // Metamod entry points + g_xmod (the API) + g_xext (your handle)
#include <string>

// sync:  xmod.demo.add(a, b) -> number            (game thread, must be fast)
static void f_add(XmodCall *c, void *) {
    if (g_xmod->call_argc(c) < 2) { g_xmod->call_error(c, "usage: xmod.demo.add(a, b)"); return; }   // raises a Lua error
    double a = g_xmod->val_get_num(g_xmod->call_arg(c, 0), 0), b = g_xmod->val_get_num(g_xmod->call_arg(c, 1), 0);
    g_xmod->call_return(c, g_xmod->val_num(a + b));
}

// async: xmod.demo.slow_upper(text, function(err, res) end)   (worker thread, may block)
static void j_slow_upper(XmodJob *j, void *) {
    size_t n = 0; const char *s = g_xmod->val_get_str(g_xmod->job_arg(j, 0), &n);    // args are 0-based, the callback is not included
    if (!s) { g_xmod->job_fail(j, "text must be a string"); return; }                 // -> callback("text must be a string", nil)
    std::string out(s, n); for (auto &ch : out) ch = (char)toupper((unsigned char)ch);
    /* ... blocking work is fine here ... */
    XmodValue *res = g_xmod->val_map();                                               // -> callback(nil, { text = "...", length = n })
    g_xmod->val_set(res, "text", g_xmod->val_str(out.data(), out.size()));
    g_xmod->val_set(res, "length", g_xmod->val_int((int64_t)n));
    g_xmod->job_done(j, res);                                                         // xmod owns `res` now
}

static bool xext_init(const XmodApi *api, XmodExt *ext) {                             // called in Meta_Attach, game thread
    return api->register_func(ext, "demo", "add", f_add, nullptr)
        && api->register_async(ext, "demo", "slow_upper", j_slow_upper, nullptr, 0);  // last arg: strand_arg (0 = none)
}
static void xext_shutdown(void) { /* close your sockets/handles so blocked workers return; free resources */ }
```
`extensions/xmod_demo/CMakeLists.txt`
```cmake
xmod_extension(xmod_demo demo.cpp)                 # more .cpp/.c files can follow; link extra libs with target_link_libraries(xmod_demo ...)
```
Build with the normal scripts (`./build_linux.sh`, `./build_windows.sh`): every directory under `extensions/` that has a
`CMakeLists.txt` is built and copied to `addons/xmod/dlls/`. Install:
```
addons/metamod/plugins.ini      linux addons/xmod/dlls/xmod_mm_i386.so          <- xmod FIRST
                                linux addons/xmod/dlls/xmod_demo_mm_i386.so     <- then extensions   (Windows: win32 ...\xmod_demo_mm.dll)
addons/xmod/configs/extensions-demo.ini   one line:  demo                     <- the Lua namespace (see section E5)
                                (xmod 0.4.2+ reads every configs/extensions-*.ini, so your package never edits the user's
                                 extensions.ini; the same works for scripts: ship configs/plugins-demo.ini)
```
Lua:
```lua
print(xmod.demo.add(2, 3))                                               -- 5.0
xmod.demo.slow_upper("hello", function(err, res)
  if err then xmod.error(err) return end
  xmod.log(res.text .. " (" .. res.length .. ")")                        -- runs on the game thread, a few frames later
end)
```
A complete, tested example of every feature is `extensions/xmod_hello/hello.cpp` (copy it). A large real one is
`extensions/xmod_query/` (SQL, HTTP, sockets).

## E3. API reference (`const XmodApi *g_xmod`)
| Group | Functions |
|---|---|
| Register (game thread, in `xext_init`) | `register_func(ext, ns, name, fn, user)` · `register_async(ext, ns, name, fn, user, strand_arg)` → 1 ok / 0 failed (reserved namespace, duplicate name, bad characters: only `[A-Za-z0-9_]`) |
| Sync call | `call_argc(c)` · `call_arg(c, i)` · `call_return(c, value)` · `call_error(c, "msg")` |
| Async job | `job_argc(j)` · `job_arg(j, i)` · `job_done(j, value)` · `job_fail(j, "msg")` — call exactly one of done/fail; returning without either gives the callback an error |
| Build values | `val_nil()` `val_bool(b)` `val_int(i64)` `val_num(d)` `val_str(ptr, len)` `val_cstr(z)` `val_array()` `val_map()` · `val_push(array, v)` · `val_set(map, "key", v)` (both take ownership of `v`) · `val_free(v)` only for values you never handed over |
| Read values | `val_type(v)` → `XV_NIL/BOOL/INT/NUM/STR/ARRAY/MAP` · `val_get_int(v, default)` · `val_get_num(v, default)` · `val_get_bool(v, default)` · `val_get_str(v, &len)` (NULL if not a string) · `val_len(v)` · `val_at(array, i)` · `val_get(map, "key")` · `val_key(map, i)` / `val_val(map, i)` to iterate. All accept NULL and return the default. |
| From any thread | `post_main(fn, user)` · `emit_event("event_name", args_array)` (fires `xmod.on("event_name", function(a, b, ...) end)`; takes ownership) · `log(msg)` · `log_error(msg)` · `is_main_thread()` |
| Hooks from C (0.4.1, game thread) | `has_handlers("event")` → 1 if any Lua handler is registered · `fire_hook_sync("event", args_array, &out)` runs the handlers **now**, like Ham/ReAPI hooks: `out.code` = HC_* returned, `out.has_num/num`, `out.has_str/str` = the value returned with it, `out.set_mask/set_val[]` = numeric `xmod.hook.set_arg(n, v)` calls (bit n-1). Check with `XMOD_EXT_HAS(g_xmod, fire_hook_sync)` — xmod 0.4.0 does not have it (`emit_event` is asynchronous and cannot change a call) |
| Game helpers, any thread | `color_chat(player_id, text)` — coloured chat, `0` = all human players, tags `{y}` default, `{t}` team colour, `{g}` green, max ~188 chars · `client_print(player_id, "console"\|"center"\|"chat", text)` |

Argument values (`call_arg` / `job_arg`) belong to xmod: read them, never free or keep them after the function returns
(copy strings you need later). `user` is the pointer you passed at registration.
Reserved namespaces (cannot be used): `core player ent mem trace msg cmd cvar timer kv fs sound precache fullpack hook reapi ham stats ext async`.

## E4. Patterns
```cpp
// (a) options table:  xmod.demo.fetch(url, { timeout = 3, headers = { ["X-A"] = "1" } }, cb)
const XmodValue *o = g_xmod->job_arg(j, 1);
double timeout = (g_xmod->val_type(o) == XV_MAP) ? g_xmod->val_get_num(g_xmod->val_get(o, "timeout"), 10.0) : 10.0;

// (b) handles + strand:  open -> handle;  use(handle, ...);  close(handle)
static std::mutex g_mu; static std::map<int64_t, std::shared_ptr<Thing>> g_things; static std::atomic<int64_t> g_next{1};
static void j_open(XmodJob *j, void *) { auto t = std::make_shared<Thing>(/* blocking connect */); int64_t h = g_next++;
    { std::lock_guard<std::mutex> l(g_mu); g_things[h] = t; } g_xmod->job_done(j, g_xmod->val_int(h)); }
static void j_use(XmodJob *j, void *)  { std::shared_ptr<Thing> t; { std::lock_guard<std::mutex> l(g_mu); auto it = g_things.find(g_xmod->val_get_int(g_xmod->job_arg(j, 0), 0)); if (it != g_things.end()) t = it->second; }
    if (!t) { g_xmod->job_fail(j, "invalid or closed handle"); return; } /* work with t */ }
api->register_async(ext, "demo", "open", j_open, nullptr, 0);
api->register_async(ext, "demo", "use",  j_use,  nullptr, 1);     // strand on argument #1 = the handle: ordered, never concurrent per handle
api->register_async(ext, "demo", "close", j_close, nullptr, 1);

// (c) push events to Lua from a long-running worker (progress, incoming data):
XmodValue *a = g_xmod->val_array(); g_xmod->val_push(a, g_xmod->val_int(percent)); g_xmod->emit_event("demo_progress", a);

// (d) engine work after blocking work: collect data in the worker, then
struct Ctx { int id; std::string text; };
static void on_main(void *u) { Ctx *c = (Ctx *)u; /* game thread: engine calls are allowed here */ delete c; }
g_xmod->post_main(on_main, new Ctx{id, text});
```

## E5. What the Lua side sees (tell the user)
- Lua scripts are loaded **before** extensions attach. So extension functions exist from the `config` / `init` /
  gameplay events on, **not** at the top level of a script. List your namespace in `configs/extensions.ini` or ship `configs/extensions-<name>.ini` (0.4.2+): then
  `local d = xmod.demo` is valid at load time (a stable table) and fills in when the extension attaches.
- Calling a function of a missing/unloaded extension raises a clear Lua error. Check with `xmod.ext.available("demo")`
  or `xmod.ext.available("demo", "add")`. `xmod.ext.list()` and console `xmod ext` list loaded extensions.
- An async call returns a job id; `xmod.async.cancel(id)` drops the callback (the work itself is not interrupted).
  `xmod.async.stats()` → `{threads, max_threads, idle, running, queued, pending, ...}`.
- Callbacks are never called after `xmod reload` or after the calling plugin was disabled; the player a job was about
  may have left — callbacks must re-check `xmod.player.connected(id)`.
- Server cvars: `xmod_async_threads` (4, max 16), `xmod_async_budget_ms` (2: ms per frame spent delivering results),
  `xmod_async_queue_max` (4096 pending jobs).

- Since 0.4.2 the time spent inside your synchronous function does not count towards the caller's `xmod_script_timeout`
  (native code cannot be interrupted anyway). It still blocks the server frame: keep synchronous work short, use async
  functions for anything slow.

## E6. Checklist before you hand the code over
- [ ] Every sync function is non-blocking; everything that can wait is async.
- [ ] No engine / Lua / game-state access in worker code; shared C++ state is protected by a mutex.
- [ ] Every code path of an async function ends in exactly one `job_done` or `job_fail`.
- [ ] Arguments are validated (`val_get_*` return your default on a wrong type; send a useful `job_fail`/`call_error` text).
- [ ] Functions taking a handle use `strand_arg`; handle tables use `shared_ptr` so closing while a job runs is safe.
- [ ] Limits: cap sizes, timeouts and counts that scripts control. Secrets (passwords, tokens, hosts) come from a config
      file read by the extension, not from Lua.
- [ ] `xext_shutdown` unblocks workers (close sockets/handles). xmod then waits up to 5 s for your running jobs.
- [ ] Third-party libraries: link statically, or load at run time (`dlopen` / `LoadLibrary`) and fail with a clear message.
      GoldSrc servers are **32-bit**: a 64-bit `.so`/`.dll` cannot be loaded.
- [ ] Portable: Linux (gcc, `-m32`) and Windows (MinGW, as used by `build_windows.sh`; `std::mutex`/`std::atomic` compile there).
- [ ] Tested: add checks to `test/` like `test/hello_test.lua` and run `test/run_ext.sh` (mock engine).

## E7. Limits you should know
- A value passed from Lua may nest at most 8 levels and hold ~200 000 items; functions, userdata and coroutines cannot be passed.
- Lua integers are 64-bit and survive unchanged; floats are doubles. `val_get_int` also accepts floats with an integral value.
- xmod delivers results within a per-frame time budget, so thousands of results arriving at once spread over a few frames.
- If you also need engine or game hooks in the same plugin, don't include `xmod_ext_glue.h`; write the Metamod entry
  points yourself (see xmod's `src/main.cpp`) and call `xmod_ext_connect()` / `ext_register()` / `ext_unregister()` yourself.
- The API struct only grows at the end. `g_xmod->abi_version` is 1; check `g_xmod->size` before using a field added later.


---

# Part 9 — Tools: xcmd and xmod Generator

## xcmd 1.1 — build, install, manage and monitor xmod servers

> Wiki: https://github.com/ghibolariuandrei97-del/xmod/wiki/xcmd · Download: `xcmd.zip` in the repository root. Packages are listed in `xcmd.json` (repository root).


**xcmd** is one stand-alone program for everything around an xmod server: build install / update packages ready for FTP, manage mods like npm, a
live monitor (players, money, HP, weapons, CPU, RAM, graphs), a live top-down **tactical map**, and a **world server browser** of xmod servers.

Single file, no runtime: `xcmd.exe` (Windows 10/11, 32 and 64 bit) · `xcmd` (Linux 64-bit) · `xcmd-i386` (Linux 32-bit).

```
xcmd                         full-screen app: Home · Monitor · Map · Mods · Browser   (tab / 1-5 / F1-F5 switch, q quits)
```

#### Quick start (FTP servers — nothing from Steam)

Most people rent a server and upload files by FTP. xcmd downloads everything from GitHub into a folder on **your PC** and makes a zip:

```
xcmd setup regamedll --dir D:\upload --zip
```
→ `D:\upload\` (a `cstrike/` tree), `D:\upload_upload.zip`, and `D:\upload\XCMD_UPLOAD.txt` telling you exactly what to upload and which lines the server
needs. Upload the contents into your server's game folder. Done.

##### Profiles

| profile | contents | for |
|---|---|---|
| `xmod` | xmod alone | the server already has Metamod |
| `metamod` | xmod + Metamod-R | a server without Metamod |
| `regamedll` | xmod + Metamod-R + ReGameDLL | + the ReGameDLL hooks (`xmod.reapi`) |
| `rehlds` | xmod + Metamod-R + ReGameDLL + ReHLDS | the whole Re stack |
| `all` | everything: Re stack + xmod + query + Codex + ModCreator + xbots | |

Every profile also installs the **xcmd agent** (live data for the monitor/map; `--no-agent` skips it) and writes a standard `liblist.gam` that loads Metamod if
the folder has none.

##### Updating by FTP
```
xcmd update --dir D:\upload --zip
```
The zip contains **only the files that changed** ("nothing changed" if none). Your edited configs are never overwritten.

##### Windows or Linux binaries
By default xcmd puts the server binaries for **both** OSes (or what the folder already has). `--os linux` or `--os windows` keeps only one.

#### All commands

| command | |
|---|---|
| `xcmd` | the full-screen app |
| `xcmd setup <profile> --dir D [--zip]` | `xmod \| metamod \| regamedll \| rehlds \| all` from GitHub, ready for FTP |
| `xcmd install hlds --dir D` | optional: a complete HLDS through Valve's SteamCMD |
| `xcmd install <pkg...>` | `hlds rehlds regamedll metamod xmod codex modcreator xbot query agent <mod> all` — dependencies come automatically |
| `xcmd update [pkg...] [--zip]` | newest releases (`--zip`: only the changed files) |
| `xcmd start [--map M --port P --maxplayers N --rcon PW]` | run the local server (and save it for the monitor) |
| `xcmd search [text]` | the library (your GitHub repo + upstream releases) |
| `xcmd info <pkg>` | details |
| `xcmd list` | installed packages |
| `xcmd enable \| disable \| remove <pkg>` | manage |
| `xcmd mods` | library UI |
| `xcmd monitor [ip:port] [--rcon PW]` | "htop" for your servers |
| `xcmd map [ip:port] [--rcon PW] [--maps DIR] [--bsp FILE]` | live tactical map (`DIR` = your CS 1.6 `cstrike/maps`) |
| `xcmd browser` | every xmod server in the world |
| `xcmd servers [ls \| add <ip:port> [--name N] [--rcon PW] [--dir D] \| rm <ip:port\|name>]` | saved servers |
| `xcmd doctor` | checks this machine and the server |
| `xcmd dir [path]` | show / set the default server folder |

Flags for every command: `--dir D` (default `C:\hlds` on Windows, `~/hlds` on Linux; changed by `xcmd dir`) · `--os linux|windows|both` · `--zip` · `--no-agent` ·
`--plain` (no full-screen UI) · `--force` · `--repo owner/name`.

#### The app

| tab | keys |
|---|---|
| **Home** | `↑↓` select, `enter` run, `a`–`e` build a profile (xmod / metamod / regamedll / rehlds / all, with zip), `u` update with zip, `f` change folder, `d` doctor, `m` `t` `l` `w` jump to tabs |
| **Monitor** | `↑↓` select a server, `enter` tactical map, `a` add server, `p` rcon password, `d` delete |
| **Map** | `n` names, `c` view cones, `←→` other server, `esc` back to the monitor |
| **Mods** | `i` install, `u` update, `e` enable/disable, `x` remove, `/` search |
| **Browser** | `s` scan the world, `a` xmod only / all, `/` filter, `enter` add to the monitor |

Switch tabs with `tab`, `shift+tab`, `1`–`5` or `F1`–`F5`; `q` quits.

#### Package library (mods like npm)

Packages come from:
- **ReHLDS, ReGameDLL_CS, Metamod-R:** the latest GitHub release of github.com/rehlds.
- **xmod and its packages:** the repository `ghibolariuandrei97-del/xmod`. xcmd recognises the files in its root (`xmod_0.4.4.zip`, `xmod_codex_1.2.1.zip`,
  `xmod_bots_1.0.3.zip`, `modCreator.zip`, `war3.lua`, any `name_1.2.zip` mod).
- **HLDS:** only when you ask (`xcmd install hlds`), through SteamCMD.

```
xcmd search zombie
xcmd info xzombie
xcmd install xzombie            # + ModCreator / Codex / xbots / query when the mod needs them
xcmd disable xzombie            # renames its plugins-*.ini to .disabled (and its metamod lines)
xcmd enable xzombie
xcmd remove xzombie             # removes its files, keeps configs you edited
xcmd list
```
Automatic dependencies: a mod whose Lua uses `require("modcreator")` / `xmod.mc.`, `xmod.codex.`, `xmod.bot.`, `xmod.query.` gets that package installed.
A single `.lua` package is placed in `plugins/` with its own `configs/plugins-<name>.ini`.

##### The registry `xcmd.json` (repository root)

Optional. Gives names, descriptions, versions and dependencies; every entry overrides what xcmd detects from file names. A mod listed there appears in the
library only once its file is in the repository.

```json
{
  "packages": [
    { "name": "xmod", "title": "xmod core", "version": "0.4.4", "file": "xmod_0.4.4.zip" },
    { "name": "codex", "version": "1.2.1", "file": "xmod_codex_1.2.1.zip" },
    { "name": "xbot", "title": "xbots", "version": "1.0.3", "file": "xmod_bots_1.0.3.zip", "namespace": "bot" },
    { "name": "modcreator", "title": "ModCreator", "version": "1.0.0", "file": "modCreator.zip" },
    { "name": "war3", "title": "Warcraft 3 FT", "kind": "plugin", "version": "1.0", "file": "war3.lua",
      "description": "Warcraft 3 races, skills and levels for CS 1.6.", "tags": ["rpg", "war3"], "requires": ["xmod"] },
    { "name": "xzombie", "title": "XZombie", "kind": "mod", "version": "1.0.1", "file": "xzombie_1.0.1.zip",
      "description": "Zombie mod with Nexus HUD, Nemesis mode and effects.", "tags": ["zombie"], "requires": ["xmod"] }
  ]
}
```
Fields: `name, title, version, kind (core|extension|mod|plugin), description, tags, file` (path in the repo) or `url, requires, metamod` (dll base names),
`namespace` (extension namespace), `plugins` (lines for `configs/plugins-<name>.ini` when the zip has none), `order`.

**Publishing a mod:** put `mymod_1.0.zip` (with an `addons/xmod/…` tree, ideally its own `configs/plugins-mymod.ini`) in the repository root, add an entry to
`xcmd.json`. Everyone can then `xcmd install mymod`.

#### Live monitor and tactical map

The monitor shows, per server: name, map, players, ping; with the agent: per player money, HP, armor, weapon, K/D, ping; server fps and frame time; CPU and
RAM (for a server on the same machine); graphs. The map draws the BSP as a coloured height map seen from above and the players on it — **T and CT positions,
view cones, names, a team panel, a kill feed**.

##### The xcmd agent (`addons/xmod/plugins/xcmd_agent.lua`)

Installed by `xcmd setup` / `xcmd install agent` together with `configs/plugins-xcmd.ini` (turn it off with `xcmd disable agent`). It:
- writes `addons/xmod/data/xcmd_live.json` 4× per second (read directly when xcmd runs on the server machine);
- answers the server command **`xcmd_dump`** (JSON in chunks) — this is how a remote xcmd reads it over **rcon**;
- publishes the `FCVAR_SERVER` cvar `xmod_version`, so the browser can see a server runs xmod.

Cvars: `xcmd_live_rate 4` (writes per second, 0 = off) · `xcmd_live_stats 1` (uses `xmod.stats` for fps / frame time).

##### Remote servers (rcon)
1. Set `rcon_password` in the server's `server.cfg`.
2. `xcmd monitor 1.2.3.4:27015 --rcon PASSWORD` (or in the Monitor tab: `a` add server, `p` rcon password).
3. Every rcon poll prints a line in the server console. With ReHLDS: `sv_rcon_condebug 0` hides them.
Without the agent / rcon you still get name, map, players and ping (A2S queries).

##### Map images
The map needs the map's `.bsp`. xcmd looks in the server folder, `~/.xcmd/maps/`, the folder from `--maps`, the default folder and the usual Steam CS 1.6
folders. For a server on another PC point it once at your game:
```
xcmd map --maps "C:\Program Files (x86)\Steam\steamapps\common\Half-Life\cstrike\maps"
xcmd map --bsp de_custom.bsp           # copy one file into ~/.xcmd/maps
```
Without the `.bsp` the players are drawn on an empty grid.

#### Server browser
`xcmd browser` (or the Browser tab, `s`) asks the Steam master servers for every CS 1.6 server, queries them, and shows the ones running xmod (the
`xmod_version` rule) — `a` toggles all servers. `enter` adds one to your monitor.

#### Safety
- Edited configs are never overwritten: the new default is saved next to it as `*.xcmd-new`.
- `addons/metamod/plugins.ini` gets **one managed block** (`; ---- xcmd managed ... ----`); `metamod/config.ini` is never touched.
- `liblist.gam` is backed up once (`liblist.gam.xcmd-bak`).
- On Windows, DLLs locked by a running server are saved as `*.xcmd-pending`.
- Unchanged files are skipped.
- State per server: `<server>/.xcmd/state.json`; settings: `~/.xcmd/config.json`; log of the last run: `~/.xcmd/last.log`.

#### Environment variables

| variable | |
|---|---|
| `XCMD_GITHUB_TOKEN` / `GITHUB_TOKEN` | GitHub token (the API allows 60 requests/hour without one) |
| `XCMD_REPO` | another repository (`owner/name`), same as `--repo` |
| `XCMD_HOME` | instead of `~/.xcmd` |
| `XCMD_PLAIN=1` | plain output, no full-screen UI |
| `XCMD_FORCE=1` | reinstall even when the version is unchanged (same as `--force`) |
| `XCMD_GLYPHS=unicode\|safe` | force fancy / safe glyphs (safe glyphs are used automatically in the old Windows console) |
| `XCMD_STEAMCMD`, `XCMD_STEAMCMD_URL` | use your own SteamCMD |
| `XCMD_GITHUB_API`, `XCMD_GITHUB_RAW` | other API / raw endpoints (mirrors, testing) |

#### Troubleshooting

| problem | |
|---|---|
| Monitor shows players but the **Map** shows nothing / "no live data" | the agent is missing or old (copy the new `xcmd_agent.lua`), or the rcon password is not set in xcmd (`p`) |
| The map has no picture | xcmd can't find `maps/<map>.bsp` — use `--maps` |
| `rate limit` from GitHub | set `XCMD_GITHUB_TOKEN` |
| Strange characters in the Windows console | use Windows Terminal, or `set XCMD_GLYPHS=safe` |
| What did it do? | `~/.xcmd/last.log`, `xcmd doctor` |

#### Build from source
`source/` in the zip: Go 1.22+ → `go mod tidy && go build -trimpath -ldflags "-s -w" -o xcmd .` (`GOOS=windows GOARCH=386` for `xcmd.exe`). Libraries: Bubble
Tea, Lip Gloss, Bubbles.


## xmod Generator 2.0 — models, maps, sprites and skies from scripts

**Repository:** https://github.com/ghibolariuandrei97-del/xmod-generator · **Download:** https://github.com/ghibolariuandrei97-del/xmod-generator/raw/main/download/xmod-generator.zip ·
**Website page:** https://ghibolariuandrei97-del.github.io/xmod-website/generator/

xmod Generator is a stand-alone compiler with its own small scripting language, **XGS**. You describe a weapon, a prop, an NPC or a
whole map in code (shapes, meshes, bones, animations, materials, brushes, entities) and it writes real GoldSrc files:
**`.mdl` models** (its own studio v10 writer — no studiomdl), **`.bsp` maps** (its own compiler *xbsp* — no Hammer, no VHLT),
**`.spr` sprites** and **6-sided skyboxes**. Every file is read back and validated the way the engine loads it, and PNG previews are
rendered (including the in-game view of `v_` models). Only **Python 3.8+** is needed; nothing to install. Windows: double-click
`START.bat` (menu: new map, new model, build); Linux/macOS: `./xmodgen.sh`.

```js
model("w_xcrate") {
    texture("wood", 64, 64) { planks(16, color: "wood"); border(4, "darkwood") }
    box([-16, -16, 0], [16, 16, 32])
    bone("lid", pos: [-16, 0, 32]) { box([0, -16, 0], [32, 16, 4]) }
    sequence("open", fps: 20) {
        key(0, "lid", rot: [0, 0, 0])
        key(12, "lid", rot: [0, -100, 0], ease: "out")
    }
}

map("de_tiny") {
    .sky = "desert"
    texture("XG_FLOOR", 64, 64) { tiles(32, 2) }
    hollow([-512, -512, 0], [512, 512, 256], floor: "XG_FLOOR", ceiling: "SKY")
    for i in range(4) { cylinder([-300 + i * 200, 0, 16], 24, 200, sides: 12) }
    spawn_grid("t",  [-400, 0, 53], count: 10)
    spawn_grid("ct", [ 400, 0, 53], count: 10, angle: 180)
    bombsite([-64, 200, 16], [64, 400, 128])
    sun()
}
```

**What it can do**
- *Language (XGS)*: variables, functions, closures, loops, lists, dicts, vector math, string interpolation, modules, `{ block }` arguments,
  errors with file:line:column and hints.
- *Models*: 15 classic shapes + the 2.0 mesh engine `geo.*` (rounded boxes, bevels, sweeps along splines, lathe, loft, subdivision,
  booleans `-` `*` `|`, bend/twist/taper, noise); 24 procedural materials (metal, damascus, wood, leather, painted, camo, glow…) baked
  into the 8-bit texture with AO, edge wear and cavity dirt; bones, keyframe animation with easing/splines, events, body groups, skins,
  attachments, automatic hitboxes with CS hit groups; jointed hands (`hand("right")`, `hand_pose(frame, "right", "grip")`); automatic
  splitting past 2048 vertices; SMD/OBJ import, SMD/QC export.
- *Maps*: brushes (box, room `hollow`, cylinder, cone, ramp, stairs, arch, terrain with cliff texturing, rocks, bevels), 25–30+ entity
  helpers (spawns, buy zones, bomb sites, hostages, lights, ladders, water, triggers, teleports), procedural textures embedded in the
  BSP, a checker (limits, missing textures, stuck spawns, **leak detection** with the hole's position), the built-in compiler with
  lightmaps and ray-traced shadows (or VHLT if you prefer), `.map` → script conversion.
- *Sprites & skies*: glow, flare, muzzle flash, smoke, sparks, rings or painted/imported frames; skies generated from a description
  (sun, moon, clouds, stars, mountains) or a panorama.
- *xmod integration*: a model with `fx()` / `game_weapon()` also gets `<model>_xmod.lua`, an **xmod plugin** that swaps the weapon's view
  model and plays its sprites; `--install` copies it into `addons/xmod/plugins` and `plugins.ini`.

**Commands**

| command | what it does |
|---|---|
| `xmodgen build file.xgs` | run the script, compile every model/map, check, write to `build/` (`--preview` PNGs, `-p fast/normal/final/nolight` map quality, `--install` into your cstrike folder, `--only name`, `--smd`, `--force`) |
| `xmodgen check file.xgs` / `run file.xgs` | validate without writing / only run the script |
| `xmodgen inspect file.mdl/.bsp/.wad/.spr [--extract dir]` | describe and validate a file |
| `xmodgen preview file [--seq name --frame n --skin n --body n]` | render a PNG |
| `xmodgen pack build_folder [-o file.zip]` | zip models/maps/sprites/skies for a server, with `maps/<name>.res` |
| `xmodgen new map/model/weapon name` · `map2xgs file.map` · `doctor` · `init` · `docs` · `repl` | starters, conversion, config, reference, interactive prompt |

**For an AI**: the generator has its own complete skill file, **`skills.md`** in its repository
(https://github.com/ghibolariuandrei97-del/xmod-generator/blob/main/skills.md). When a user asks for a model, a map, a sprite or a sky,
use that file: output one complete `.xgs` script, use only its functions, keep the triangle budgets (view models 2500–9000 triangles,
props 200–3000), keep the CS sequence order for `v_` models and keep maps sealed and under the engine limits. Docs in the repo:
`docs/LANGUAGE.md`, `docs/MODELS.md`, `docs/MAPS.md`, `docs/TEXTURES.md`, `docs/MODERN.md`, `docs/REFERENCE.md`.


---

# Part 10 — Learning material


## Your first plugin

> Wiki: https://github.com/ghibolariuandrei97-del/xmod/wiki/Your-First-Plugin


This tutorial builds a small but complete plugin step by step: a **kill reward** plugin with a cvar, a chat command, a HUD
message, a timer, saved player data and an admin command. Every step can be tested on its own with `xmod reload`.

You need: a server with xmod installed ([Installation](https://github.com/ghibolariuandrei97-del/xmod/wiki/Installation)) and a text editor. No compiler.

---

#### Step 1 — The file

Create `cstrike/addons/xmod/plugins/rewards.lua`:

```lua
xmod.register("Kill Rewards", "1.0", "YourName")
print("Kill Rewards loaded")
```

Add one line to `addons/xmod/configs/plugins.ini`:
```
rewards.lua
```

Server console:
```
xmod reload
xmod plugins
```
You see `Kill Rewards 1.0 YourName … running` and `Kill Rewards loaded` in the log. `print` writes to the server log.

> The whole file runs **once, top to bottom**, when xmod loads it. This is where you register everything (events, commands,
> cvars). Think of the top level as AMXX `plugin_init`.

---

#### Step 2 — React to an event

Every kill sends the `DeathMsg` user message. xmod lets you observe any user message with `message:<Name>`:

```lua
xmod.on("message:DeathMsg", function(name, dest, ent, args)
  local killer, victim, headshot, weapon = args[1], args[2], args[3], args[4]
  if killer < 1 or killer == victim then return end              -- world / suicide
  if not xmod.player.connected(killer) then return end
  xmod.msg.chat(killer, "{g}[Rewards] {y}You killed {t}" .. xmod.player.name(victim))
end)
```

- `args` is a table of the values the game wrote into the message, in order.
- `{g}` green, `{y}` default yellow, `{t}` team colour — see [Messages](https://github.com/ghibolariuandrei97-del/xmod/wiki/API-Messages).
- Inside `message:*` handlers you may freely send other messages; xmod replays the original message after your handler
  ([User message hooks](https://github.com/ghibolariuandrei97-del/xmod/wiki/Hooks-Messages)).

---

#### Step 3 — A cvar

```lua
xmod.cvar.create("rewards_money", "300")        -- create at load time
xmod.cvar.create("rewards_hs_bonus", "200")
```
Read values **inside handlers**, not at the top of the file (the top level runs before `xmod.cfg` is executed):

```lua
local money = xmod.cvar.int("rewards_money")
if headshot == 1 then money = money + xmod.cvar.int("rewards_hs_bonus") end
xmod.player.set_money(killer, math.min(16000, xmod.player.money(killer) + money))
```

Put `rewards_money 500` into `addons/xmod/configs/xmod.cfg` to change it permanently.

---

#### Step 4 — A HUD message

```lua
xmod.msg.hud(killer, "+$" .. money, { r = 0, g = 255, b = 0, x = -1, y = 0.30, hold = 1.5, channel = 3 })
```
`x = -1` centres the text. Use different `channel` numbers (1–4) for messages that must not overwrite each other.

---

#### Step 5 — Per-player data and a timer

Count a killing spree; reset it when the player dies. `xmod.player.data(id)` gives a table private to your plugin that is
cleared when the player connects/disconnects:

```lua
local d = xmod.player.data(killer)
d.spree = (d.spree or 0) + 1
if d.spree == 3 then
  xmod.msg.chat(0, "{g}[Rewards] {t}" .. xmod.player.name(killer) .. "{y} is on a killing spree!")
end
if xmod.player.connected(victim) then xmod.player.data(victim).spree = 0 end
```

Timers: show a tip 5 seconds after a player joins.

```lua
xmod.on("client_putinserver", function(id)
  xmod.timer.after(5.0, function(pid)
    if not xmod.player.connected(pid) then return end            -- he may have left meanwhile
    xmod.msg.chat(pid, "{g}[Rewards] {y}Type {g}/reward{y} to see your stats")
  end, id)                                                       -- extra args are passed to the callback
end)
```
> **Always re-check `xmod.player.connected(id)` inside timers and async callbacks.** Never loop or wait — use timers.

---

#### Step 6 — Save data between maps and restarts

`xmod.vault` stores real Lua values (numbers, strings, tables) per key, with backups:

```lua
local vault = xmod.vault.open("rewards")

-- in the DeathMsg handler:
local key = xmod.player.steamid(killer)
local stats = vault:get(key, { kills = 0, hs = 0 })
stats.kills = stats.kills + 1
if headshot == 1 then stats.hs = stats.hs + 1 end
vault:set(key, stats)
```
The vault is saved on map end, shutdown, every 2 minutes when changed, or with `vault:save()`. See [Storage](https://github.com/ghibolariuandrei97-del/xmod/wiki/API-Storage).

---

#### Step 7 — A chat command

```lua
xmod.cmd.say("/reward", "", function(id, args)
  local s = vault:get(xmod.player.steamid(id), { kills = 0, hs = 0 })
  xmod.msg.chat(id, ("{g}[Rewards] {y}Kills: {t}%d{y}  Headshots: {t}%d"):format(s.kills, s.hs))
end, "show your reward stats")
```
`""` = no access flag needed. Returning nothing consumes the chat line; `return false` lets it appear in chat too.

---

#### Step 8 — An admin command (console + server)

`require("util")` gives helpers. `U.cmd` registers `xmod_<name>` and `amx_<name>` for the client **and** server console
(`id == 0` = server console):

```lua
local U = require("util")

U.cmd("resetrewards", "h", function(id, args)
  local t, err = U.target1(id, args[1])                -- one target: name part, #userid or STEAM_…
  if not t then return U.reply(id, err) end
  vault:remove(xmod.player.steamid(t))
  U.activity(id, "reset the rewards of " .. xmod.player.name(t))
end, "<player> - reset a player's reward stats")
```
`"h"` = only admins with access flag `h` ([Admin System](https://github.com/ghibolariuandrei97-del/xmod/wiki/Admin-System)).

---

#### The complete plugin

```lua
xmod.register("Kill Rewards", "1.0", "YourName")
local U = require("util")
local vault = xmod.vault.open("rewards")

xmod.cvar.create("rewards_money", "300")
xmod.cvar.create("rewards_hs_bonus", "200")

xmod.on("message:DeathMsg", function(_, _, _, a)
  local killer, victim, headshot = a[1], a[2], a[3]
  if xmod.player.connected(victim) then xmod.player.data(victim).spree = 0 end
  if killer < 1 or killer == victim or not xmod.player.connected(killer) then return end

  local money = xmod.cvar.int("rewards_money")
  if headshot == 1 then money = money + xmod.cvar.int("rewards_hs_bonus") end
  xmod.player.set_money(killer, math.min(16000, xmod.player.money(killer) + money))
  xmod.msg.hud(killer, "+$" .. money, { r = 0, g = 255, b = 0, x = -1, y = 0.30, hold = 1.5, channel = 3 })

  local d = xmod.player.data(killer)
  d.spree = (d.spree or 0) + 1
  if d.spree == 3 then xmod.msg.chat(0, "{g}[Rewards] {t}" .. xmod.player.name(killer) .. "{y} is on a killing spree!") end

  if not xmod.player.is_bot(killer) then
    local key = xmod.player.steamid(killer)
    local s = vault:get(key, { kills = 0, hs = 0 })
    s.kills = s.kills + 1
    if headshot == 1 then s.hs = s.hs + 1 end
    vault:set(key, s)
  end
end)

xmod.on("client_putinserver", function(id)
  xmod.timer.after(5.0, function(pid)
    if xmod.player.connected(pid) then xmod.msg.chat(pid, "{g}[Rewards] {y}Type {g}/reward{y} to see your stats") end
  end, id)
end)

xmod.cmd.say("/reward", "", function(id)
  local s = vault:get(xmod.player.steamid(id), { kills = 0, hs = 0 })
  xmod.msg.chat(id, ("{g}[Rewards] {y}Kills: {t}%d{y}  Headshots: {t}%d"):format(s.kills, s.hs))
end, "show your reward stats")

U.cmd("resetrewards", "h", function(id, args)
  local t, err = U.target1(id, args[1])
  if not t then return U.reply(id, err) end
  vault:remove(xmod.player.steamid(t))
  U.activity(id, "reset the rewards of " .. xmod.player.name(t))
end, "<player> - reset a player's reward stats")
```

#### Rules worth remembering

1. Register things at the top level; read cvars inside handlers or the `config` event.
2. Re-check `xmod.player.connected(id)` in every delayed callback.
3. Never loop/wait; use [timers](https://github.com/ghibolariuandrei97-del/xmod/wiki/API-Timers). A single call must finish within `xmod_script_timeout` (100 ms).
4. Keep hot handlers (`frame`, `prethink`, `postthink`, `cmd_start`, `touch`, `think`, `add_to_full_pack`) tiny.
5. Prefix cvars, vault names and exported functions with your plugin name.
6. Use [metalog](https://github.com/ghibolariuandrei97-del/xmod/wiki/Library-metalog) for logging and [translator](https://github.com/ghibolariuandrei97-del/xmod/wiki/Library-translator) for texts players see.
7. If a plugin breaks, read the error: it shows the line, a hint and the call chain ([Troubleshooting](https://github.com/ghibolariuandrei97-del/xmod/wiki/Troubleshooting)).

Next: [Plugin Lifecycle and Sandbox](https://github.com/ghibolariuandrei97-del/xmod/wiki/Plugin-Lifecycle) · [Events](https://github.com/ghibolariuandrei97-del/xmod/wiki/Events) · [Cookbook](https://github.com/ghibolariuandrei97-del/xmod/wiki/Cookbook).


## Cookbook

> Wiki: https://github.com/ghibolariuandrei97-del/xmod/wiki/Cookbook


Copy-paste recipes. Each is a complete plugin or a block you can drop into one. Add the file to `configs/plugins.ini` and `xmod reload`.

#### Players

##### Welcome message + spawn protection
```lua
xmod.register("Welcome", "1.0", "me")
xmod.on("client_putinserver", function(id)
  xmod.timer.after(3, function(p)
    if xmod.player.connected(p) then xmod.msg.chat(p, "{g}Welcome {t}" .. xmod.player.name(p) .. "{y}! Type {g}/help") end
  end, id)
end)
xmod.on("ham:spawn:player:post", function(id)
  if not xmod.player.alive(id) then return end
  xmod.ent.set(id, "takedamage", 0)
  xmod.ent.set(id, "renderfx", xmod.FX_GLOWSHELL); xmod.ent.set(id, "rendercolor", 0, 255, 0); xmod.ent.set(id, "renderamt", 10)
  xmod.timer.after(3, function(p)
    if xmod.player.connected(p) and xmod.player.alive(p) then
      xmod.ent.set(p, "takedamage", 2); xmod.ent.set(p, "renderfx", xmod.FX_NONE)
    end
  end, id)
end)
```

##### Reset score `/rs`
```lua
xmod.cmd.say("/rs", "", function(id)
  xmod.player.set_frags(id, 0)
  xmod.mem.set_int(id, 444, xmod.mem.LINUX_PLAYER, 0)                   -- m_iDeaths
  xmod.msg.chat(id, "{g}[RS] {y}Your score was reset")
end)
```
(The scoreboard updates on the next ScoreInfo; [ModCreator](https://github.com/ghibolariuandrei97-del/xmod/wiki/ModCreator): `xmod.mc.pdata_set(id, "m_iDeaths", 0)` is the safe named version.)

##### VIP: extra HP, armor and money every round (flag `t`)
```lua
xmod.on("ham:spawn:player:post", function(id)
  if not xmod.player.alive(id) or not xmod.player.has_access(id, "t") then return end
  xmod.player.set_health(id, 120)
  xmod.player.give_item(id, "item_assaultsuit")
  xmod.player.set_money(id, math.min(16000, xmod.player.money(id) + 500))
end)
```

##### Double jump
```lua
local jumps, was_down = {}, {}
xmod.on("cmd_start", function(id, buttons)
  local down = buttons & xmod.IN_JUMP ~= 0
  local flags = xmod.ent.get(id, "flags")
  if flags & xmod.FL_ONGROUND ~= 0 then jumps[id] = 0
  elseif down and not was_down[id] and (jumps[id] or 0) < 1 and xmod.player.alive(id) then
    jumps[id] = (jumps[id] or 0) + 1
    local vx, vy = xmod.player.velocity(id)
    xmod.player.set_velocity(id, vx, vy, 300)
  end
  was_down[id] = down
end)
xmod.on("client_disconnect", function(id) jumps[id], was_down[id] = nil, nil end)
```

##### Headshot-only mode (cvar)
```lua
-- needs ModCreator for the hit group (m_LastHitGroup is set by TraceAttack just before TakeDamage; 1 = head)
xmod.cvar.create("hs_only", "0")
xmod.on("ham:takedamage:player", function(victim, inflictor, attacker, damage, bits)
  if xmod.cvar.int("hs_only") == 1 and attacker >= 1 and attacker <= xmod.maxplayers() and attacker == inflictor then
    if xmod.ext.available("mc") and xmod.mc.pdata_get(victim, "m_LastHitGroup") ~= 1 then
      return xmod.HC_SUPERCEDE, 0
    end
  end
end)
```

#### Chat and HUD

##### Chat tags for admins
```lua
xmod.on("chat", function(id, text, team_only)
  if not xmod.player.has_access(id, "c") or text:sub(1, 1) == "/" or text:sub(1, 1) == "@" then return end
  local alive = xmod.player.alive(id) and "" or "*DEAD* "
  for _, p in ipairs(xmod.player.all()) do
    if not team_only or xmod.player.team(p) == xmod.player.team(id) then
      xmod.msg.chat(p, alive .. "{g}[ADMIN] {t}" .. xmod.player.name(id) .. "{y}: " .. text, id)
    end
  end
  return true                                     -- block the original line
end)
```

##### Timeleft / next map on the HUD every 30 s
```lua
local U = require("util")
xmod.timer.every(30, function()
  local left = U.timeleft()
  if left then xmod.msg.hud(0, "Time left: " .. U.fmt_time(left), { x = 0.01, y = 0.18, hold = 5, channel = 4, r = 255, g = 200, b = 0 }) end
end)
```

##### Kill streak announcer
```lua
local streak = {}
xmod.on("message:DeathMsg", function(_, _, _, a)
  local k, v = a[1], a[2]
  streak[v] = 0
  if k < 1 or k == v or not xmod.player.connected(k) then return end
  streak[k] = (streak[k] or 0) + 1
  local names = { [3] = "TRIPLE KILL", [5] = "RAMPAGE", [7] = "UNSTOPPABLE", [10] = "GODLIKE" }
  if names[streak[k]] then
    xmod.msg.hud(0, xmod.player.name(k) .. ": " .. names[streak[k]], { r = 255, g = 60, b = 60, y = 0.2, hold = 3, channel = 2 })
  end
end)
xmod.on("client_disconnect", function(id) streak[id] = nil end)
```

#### Rounds and maps

##### Knife round on the first round of the map
```lua
local knife_round = false
xmod.on("init", function() knife_round = true end)
xmod.on("ham:spawn:player:post", function(id)
  if knife_round and xmod.player.alive(id) then
    xmod.player.strip_weapons(id); xmod.player.give_item(id, "weapon_knife")
  end
end)
xmod.on("message:TextMsg", function(_, _, _, a)
  if knife_round and (a[2] == "#Terrorists_Win" or a[2] == "#CTs_Win") then
    knife_round = false
    xmod.msg.chat(0, "{g}Knife round over, " .. (a[2] == "#CTs_Win" and "CT" or "T") .. " won!")
  end
end)
```

##### Block buying certain weapons (ReGameDLL)
```lua
local blocked = { [18] = true, [24] = true }      -- CSW_AWP, CSW_G3SG1
xmod.on("reapi:BuyWeaponByWeaponID", function(id, wid)
  if blocked[wid] then xmod.msg.print(id, "center", "This weapon is restricted"); return xmod.HC_SUPERCEDE, 0 end
end)
```

##### Change map when the server is empty for 10 minutes
```lua
local U = require("util")
local empty_since
xmod.timer.every(30, function()
  if U.count_humans() > 0 then empty_since = nil return end
  empty_since = empty_since or os.time()
  if os.time() - empty_since > 600 and xmod.map() ~= "de_dust2" then xmod.exec("changelevel de_dust2") end
end)
```

#### Entities

##### Remove all buyzones / hostages / bomb targets
```lua
xmod.on("init", function()
  for _, cls in ipairs({ "func_buyzone", "hostage_entity", "func_bomb_target", "info_bomb_target" }) do
    local e = 0
    repeat e = xmod.ent.find(e, cls); if e ~= 0 then xmod.ent.remove(e) end until e == 0
  end
end)
```

##### A health kit that respawns
```lua
xmod.on("precache", function() xmod.precache.model("models/w_medkit.mdl"); xmod.precache.sound("items/smallmedkit1.wav") end)
local function make_kit(x, y, z)
  local e = xmod.ent.create("info_target")
  xmod.ent.set(e, "classname", "my_medkit")
  xmod.ent.set_model(e, "models/w_medkit.mdl")
  xmod.ent.set_size(e, -8, -8, 0, 8, 8, 8)
  xmod.ent.set_origin(e, x, y, z)
  xmod.ent.set(e, "solid", xmod.SOLID_TRIGGER)
  xmod.ent.set(e, "movetype", xmod.MOVETYPE_TOSS)
end
xmod.on("touch:my_medkit", function(e, p)
  if p < 1 or p > xmod.maxplayers() or not xmod.player.alive(p) or xmod.player.health(p) >= 100 then return end
  xmod.player.set_health(p, 100)
  xmod.sound.emit(p, xmod.sound.CHAN_ITEM, "items/smallmedkit1.wav")
  local x, y, z = xmod.ent.get(e, "origin")
  xmod.ent.remove(e)
  xmod.timer.after(20, function() make_kit(x, y, z) end)
end)
xmod.cmd.say("/medkit", "h", function(id) local x, y, z = xmod.player.origin(id); make_kit(x, y, z) end)
```

#### Data

##### Top 10 with a vault
```lua
local v = xmod.vault.open("kills")
xmod.on("message:DeathMsg", function(_, _, _, a)
  local k = a[1]
  if k >= 1 and k ~= a[2] and xmod.player.connected(k) and not xmod.player.is_bot(k) then
    local key = xmod.player.steamid(k)
    local rec = v:get(key, { name = "", kills = 0 })
    rec.name, rec.kills = xmod.player.name(k), rec.kills + 1
    v:set(key, rec)
  end
end)
xmod.cmd.say("/top10", "", function(id)
  local list = {}
  v:each(function(_, rec) list[#list + 1] = rec end)
  table.sort(list, function(a, b) return a.kills > b.kills end)
  for i = 1, math.min(10, #list) do xmod.msg.print(id, "console", ("%2d. %-32s %d"):format(i, list[i].name, list[i].kills)) end
  xmod.msg.chat(id, "{g}[Top] {y}See your console")
end)
```

##### Ban list in SQLite — see [xmod-Query](https://github.com/ghibolariuandrei97-del/xmod/wiki/xmod-Query). Discord webhook — see [xmod-Query](https://github.com/ghibolariuandrei97-del/xmod/wiki/xmod-Query) → HTTP.

#### Mods

Complete mods (zombie, NPC waves, King of the Hill, custom weapons): [ModCreator](https://github.com/ghibolariuandrei97-del/xmod/wiki/ModCreator) and its pages.
Native hooks / limits (max money, hard-coded constants): [Codex Recipes](https://github.com/ghibolariuandrei97-del/xmod/wiki/Codex-Recipes).
Client HUDs and effects: [Nexus Examples](https://github.com/ghibolariuandrei97-del/xmod/wiki/Nexus-Examples).


## Porting from AMX Mod X

> Wiki: https://github.com/ghibolariuandrei97-del/xmod/wiki/Porting-from-AMXX


xmod replaces Pawn with Lua 5.4. Most AMXX concepts map one to one. This page is the cheat sheet; ModCreator, Codex and translator have their own porting
tables ([ModCreator](https://github.com/ghibolariuandrei97-del/xmod/wiki/ModCreator), [Codex Recipes](https://github.com/ghibolariuandrei97-del/xmod/wiki/Codex-Recipes), [translator](https://github.com/ghibolariuandrei97-del/xmod/wiki/Library-translator)).

#### Language in 2 minutes (Pawn → Lua)

| Pawn | Lua |
|---|---|
| `new x = 5` / `new Float:f = 1.0` | `local x = 5` / `local f = 1.0` (numbers are numbers) |
| `new name[32]; get_user_name(id, name, 31)` | `local name = xmod.player.name(id)` (strings are values, no buffers) |
| `formatex(buf, 63, "%s has %d", a, b)` | `local s = ("%s has %d"):format(a, b)` |
| `equal(a, b)` / `containi(a, b) != -1` | `a == b` / `a:lower():find(b:lower(), 1, true)` |
| `new arr[33]` | `local arr = {}` (tables grow) |
| `enum _:Data { ... }` + arrays | tables: `data[id] = { level = 1, xp = 0 }` |
| `if (x == 1 && y != 2)` | `if x == 1 and y ~= 2 then … end` |
| `for (new i = 1; i <= 32; i++)` | `for i = 1, 32 do … end` |
| `for each player` | `for _, id in ipairs(xmod.player.all()) do … end` |
| `public fn(id)` callbacks by name | pass functions: `xmod.on("x", function(id) … end)` |
| `return PLUGIN_HANDLED` | `return true` (events) / nothing (commands consume by default) |
| `return PLUGIN_CONTINUE` | return nothing / `return false` in a say command |
| `#define MAX 10` / `const MAX = 10` | `local MAX = 10` |
| `#include <x>` | `local x = require("x")` |
| `^n` `^"` in strings | `\n` `\"` |
| arrays start at 0 | tables start at 1 |
| `a & b`, `a | b`, `~a` | the same (`&`, `|`, `~`), `~=` is "not equal" |

#### API mapping

| AMXX (Pawn) | xmod (Lua) |
|---|---|
| `register_plugin(n, v, a)` | `xmod.register(n, v, a)` |
| `plugin_init` / `plugin_precache` / `plugin_cfg` / `plugin_end` | top-level code / `precache` / `config` / `map_end`, `shutdown` |
| `register_clcmd("x", "fn", ADMIN_KICK)` | `xmod.cmd.client("x", "c", fn)` |
| `register_clcmd("say /x", "fn")` | `xmod.cmd.say("/x", "", fn)` |
| `register_concmd` | `U.cmd("x", "c", fn)` (`require("util")`) |
| `register_srvcmd` | `xmod.cmd.server` |
| `read_argv(1, buf)` / `read_args` / `read_argc` | `args[1]` / `args.text` / `args.n` |
| `register_event("DeathMsg", "fn", "a")` | `xmod.on("message:DeathMsg", fn)` |
| `register_event("HLTV", "new_round", "a", "1=0", "2=0")` | `xmod.on("message:HLTV", …)` or `reapi:CSGameRules_RestartRound` or `MC.round.on("new")` |
| `register_logevent("Round_Start", 2, …)` | `reapi:CSGameRules_OnRoundFreezeEnd` / `MC.round.on("start")` |
| `register_message` / `set_msg_arg_*` | `xmod.on("message:X", fn)` (observe/block) + send your own with `xmod.msg.begin` |
| `client_connect / putinserver / disconnect / infochanged` | same event names |
| `client_PreThink / client_PostThink` | `prethink` / `postthink` |
| `client_command(id)` | `xmod.on("client_command", fn)` |
| `RegisterHam(Ham_TakeDamage, "player", "fn")` | `xmod.on("ham:takedamage:player", fn)` (`:post` = Post) |
| `SetHamParamFloat(4, v)` | `xmod.hook.set_arg(3, v)` (n excludes `this`) |
| `return HAM_SUPERCEDE` / `SetHamReturnInteger` | `return xmod.HC_SUPERCEDE, value` |
| `ExecuteHamB(Ham_X, …)` | `xmod.mc.ham("x", …)` (ModCreator) |
| `RegisterHookChain(RG_CBasePlayer_TakeDamage, "fn")` | `xmod.on("reapi:CBasePlayer_TakeDamage", fn)` |
| `SetHookChainArg` / `SetHookChainReturn` | `xmod.hook.set_arg` / `return xmod.HC_SUPERCEDE, v` |
| `rg_round_end` / `rg_update_teamscores` / `get_member_game` | `MC.round.finish` / `MC.round.set_scores` / `xmod.mc.rules_get` |
| `set_task(2.0, "fn", id)` / `remove_task` | `xmod.timer.after(2.0, fn, id)` / `xmod.timer.cancel(tid)` |
| `set_task(1.0, "fn", id, _, _, "b")` | `xmod.timer.every(1.0, fn, id)` |
| `get_user_name / authid / ip / userid` | `xmod.player.name / steamid / ip / userid` |
| `is_user_connected / alive / bot` | `xmod.player.connected / alive / is_bot` |
| `get_user_health / set_user_health` (armor, frags) | `xmod.player.health / set_health` … |
| `get_user_origin` / `entity_get_vector(id, EV_VEC_origin)` | `xmod.player.origin(id)` / `xmod.ent.get(e, "origin")` |
| `pev(id, pev_health)` / `set_pev` | `xmod.ent.get(id, "health")` / `xmod.ent.set(id, "health", v)` |
| `get_pdata_int(id, ofs, linux)` | `xmod.mem.get_int(id, ofs, linux)` or `xmod.mc.pdata_get(id, "m_name")` |
| `cs_get_user_team / cs_set_user_team` | `xmod.player.team / set_team` |
| `cs_get_user_money / cs_set_user_money` | `xmod.player.money / set_money` |
| `give_item / fm_give_item` | `xmod.player.give_item` |
| `fm_strip_user_weapons` | `xmod.player.strip_weapons` |
| `user_kill` / `server_cmd("kick #%d", …)` | `xmod.player.kill` / `xmod.player.kick(id, reason)` |
| `get_user_flags` / `access(id, ADMIN_BAN)` | `xmod.player.access(id)` / `xmod.player.has_access(id, "d")` |
| `client_print(id, print_chat, …)` / `client_print_color` | `xmod.msg.chat(id, "{g}…")` / `xmod.msg.print(id, "chat"\|"console"\|"center", …)` |
| `client_print_color(id, sender, "^4…")` | `xmod.msg.chat(id, "^4…" [, sender])` (AMXX codes work as-is) |
| `set_hudmessage + show_hudmessage` | `xmod.msg.hud(id, text, {…})` |
| `set_dhudmessage + show_dhudmessage` | `xmod.msg.hud` or a [Nexus](https://github.com/ghibolariuandrei97-del/xmod/wiki/Nexus) text element |
| `message_begin / write_byte / message_end` | `xmod.msg.begin / byte / finish` |
| `menu_create / menu_additem / menu_display` | `require("menu").show(id, {…})` (or `N.menu`) |
| `show_menu` + `register_menucmd` | `xmod.msg.show_menu` + `client_command` "menuselect" — use the menu library |
| `get_cvar_string / get_pcvar_num / register_cvar / create_cvar` | `xmod.cvar.get / int / create` |
| `hook_cvar_change` | `xmod.cvar.watch` |
| `query_client_cvar` | `xmod.cvar.query_client` |
| `nvault_open / get / set / prune / touch` | `xmod.vault.open(name)` → `v:get / set / prune / touch` |
| `nvault_array` | `v:set(key, {tables})` |
| `sqlx_*` (SQL_ThreadQuery) | `xmod.query.open / exec` ([xmod-Query](https://github.com/ghibolariuandrei97-del/xmod/wiki/xmod-Query)) |
| `get_players(...)` | `xmod.player.all()` |
| `cmd_target(...)` | `U.target / U.target1` |
| `server_cmd("…")` | `xmod.exec("…")` |
| `get_mapname` / `get_timeleft` | `xmod.map()` / `U.timeleft()` |
| `emit_sound` | `xmod.sound.emit` |
| `precache_model / sound / generic` | `xmod.precache.*` inside `precache` |
| `engfunc(EngFunc_TraceLine…)` | `xmod.trace.line` |
| `create_entity / remove_entity / find_ent_by_class` | `xmod.ent.create / remove / find` |
| `register_think / register_touch` | `xmod.on("think:<class>")` / `xmod.on("touch:<class>")` (or `MC.ent.class`) |
| fakemeta `FM_Touch`, `FM_Think`, `FM_EmitSound`, `FM_CmdStart`, `FM_AddToFullPack` | events `touch`, `think`, `emit_sound`, `cmd_start`, `add_to_full_pack` |
| `register_dictionary` / `%L` | `require("translator").load(name)` / `tr(id, "KEY")` |
| `log_amx` / `log_to_file` | `xmod.log` / `require("metalog")` / `U.log(file, text)` |
| `callfunc_begin` / natives between plugins | `xmod.export` / `xmod.call` |
| `CreateMultiForward` / `ExecuteForward` | `xmod.emit("my_event", …)` / `xmod.on("my_event", fn)` |
| Orpheu / Okapi | [Codex](https://github.com/ghibolariuandrei97-del/xmod/wiki/Codex) |

#### A full port: "HP for kills"

**Pawn**
```pawn
#include <amxmodx>
#include <fun>
new g_hp
public plugin_init() {
    register_plugin("HP for kills", "1.0", "me")
    g_hp = register_cvar("hpk_amount", "15")
    register_event("DeathMsg", "on_death", "a")
}
public on_death() {
    new killer = read_data(1), victim = read_data(2)
    if (killer == victim || !is_user_alive(killer)) return
    new hp = min(get_user_health(killer) + get_pcvar_num(g_hp), 100)
    set_user_health(killer, hp)
    client_print(killer, print_chat, "+%d HP", get_pcvar_num(g_hp))
}
```

**Lua (xmod)**
```lua
xmod.register("HP for kills", "1.0", "me")
xmod.cvar.create("hpk_amount", "15")

xmod.on("message:DeathMsg", function(_, _, _, a)
  local killer, victim = a[1], a[2]
  if killer == victim or killer < 1 or not xmod.player.connected(killer) or not xmod.player.alive(killer) then return end
  local add = xmod.cvar.int("hpk_amount")
  xmod.player.set_health(killer, math.min(xmod.player.health(killer) + add, 100))
  xmod.msg.chat(killer, "{g}+" .. add .. " HP")
end)
```

#### Things that work differently

- **No compile step**; `xmod reload` reloads everything.
- **Errors don't stop the server**: a broken handler is logged with its source line; after 25 errors the plugin is disabled.
- **Each plugin is sandboxed**; to share data use `xmod.export`/`xmod.call`, custom events or a library.
- **Timers survive map changes** (AMXX tasks are removed on map change unless flagged).
- **Message hooks can't edit values** — block and resend.
- **`message:*` handlers may send messages** (xmod replays the original afterwards) — no "message in progress" crashes.
- **Bots count as players** for every API.
- **`add_to_full_pack`** must be registered at the plugin's top level while the server starts.


## Plugin lifecycle

> Wiki: https://github.com/ghibolariuandrei97-del/xmod/wiki/Plugin-Lifecycle


#### What a plugin is

- A plugin is one `.lua` file in `addons/xmod/plugins/` (subfolders allowed) listed in `configs/plugins.ini` or a `configs/plugins-*.ini`.
- A library is a `.lua` file in `addons/xmod/lib/` loaded with `require("name")` (it must `return` a table).
- `xmod` has the short alias `x`. Player ids are `1..xmod.maxplayers()` and are also their entity indices. Entities are plain
  integers (edict index), never pointers.

#### Order of events

```
Metamod loads xmod
  └─ every plugin file runs top-to-bottom ONCE        (register events, commands, cvars — like AMXX plugin_init)
Per map:
  world spawn
  └─ precache                       (the ONLY place xmod.precache.* works)
  └─ ServerActivate → init(maxplayers)
  └─ 2 frames later, after xmod.cfg was executed → config   (read cvars here — like AMXX plugin_cfg)
  └─ gameplay events …
  └─ map_end                        (ServerDeactivate)
xmod unloads → shutdown
```

- **Timers survive map changes.**
- **`xmod reload`** re-creates the Lua state, re-runs every plugin file, then fires `init` and `config` (**not** `precache`:
  precache calls fail once the map has started). Async callbacks pending from before the reload are dropped.
- Top-level code runs **before** cvars from `xmod.cfg` are applied → read cvar values inside handlers or in `config`.
- **Extensions attach after the scripts were loaded.** Calling `xmod.query.*`, `xmod.codex.*`, `xmod.mc.*`, `xmod.bot.*`
  at the top level of a file fails. Use them from `init` / `config` / gameplay events / commands. Namespaces listed in
  `extensions*.ini` exist as stable tables at load time, so `local q = xmod.query` at the top is fine (functions fill in later).

| AMXX | xmod |
|---|---|
| `plugin_init` | top-level code |
| `plugin_precache` | `xmod.on("precache", fn)` |
| `plugin_cfg` | `xmod.on("config", fn)` |
| `plugin_end` | `xmod.on("map_end", fn)` / `xmod.on("shutdown", fn)` |

#### The sandbox

Each plugin runs in **its own environment**: globals you assign are private to your plugin; reads fall back to the shared globals.

Available Lua: `base`, `table`, `string`, `math`, `utf8`, and `os.time`, `os.clock`, `os.date`. `print(...)` writes to the server log.
**Not available:** `io`, `os.execute`, `debug`, `package`, `dofile`, `loadfile`. Use `xmod.fs` for files, `xmod.vault` / `xmod.kv`
for data, `xmod.query` for network and SQL.

##### Safety limits

| limit | value | |
|---|---|---|
| Script call timeout | `xmod_script_timeout` = **100 ms** (`0` = off) | A watchdog thread aborts any single script call (event handler, timer, command) that runs longer. Plugin loading gets 10× (min 1 s). Time spent inside an extension's synchronous native function does not count (0.4.2+). It costs nothing on the normal path. It cannot interrupt one long C function (e.g. a huge `string.rep`). |
| Lua memory | **96 MB** | for the whole Lua state |
| Errors | **25** | a plugin that raises 25 errors is disabled automatically; others keep running. `xmod plugins` shows why. |

##### Errors

Errors are logged with a traceback to the server console (also on a listen server), the Metamod log and
`addons/xmod/data/xmod_errors.log`. A report shows the plugin + file, the message, **the source line with its neighbours**, a
plain-language **hint** and the call chain. Misspelled functions get *"did you mean xmod.msg.chat?"*.
At load time every `xmod.*` name in your file is checked:
```
plugins/x.lua:12: 'xmod.msg.chatt' does not exist - did you mean xmod.msg.chat ?
```
`xmod check` re-checks every file without running it.

##### Ownership follows the code

A function of your plugin that a library calls back (a Nexus `on_click`, a `menu` `on_select`) still counts as **your**
plugin for `xmod.player.data`, timers, `xmod.on`, commands and logs (0.3.1+).

#### Per-player state

`xmod.player.data(id)` returns a Lua table private to your plugin, cleared when the player connects or disconnects.
Alternatively keep your own `local state = {}` keyed by id and clear it in `client_disconnect`.

#### Bots

**Bots are real players for xmod** (`xmod.player.is_bot(id)` is true). ReGameDLL/CS bots bypass Metamod's ClientConnect, so
xmod registers them from the engine's `CreateFakeClient`: `client_connect` fires with ip `127.0.0.1`, `client_putinserver`
fires at the bot's first think, and any client edict xmod missed is registered lazily. `xmod.player.all()` includes bots;
`xmod.msg.chat/hud(0, …)` skip them. Ham hooks on `player` are also installed into the bot vtable at the bot's first think
(the very first bot spawn can be missed).

#### Message safety (why you never crash with "message already in progress")

GoldSrc allows only **one** open network message. xmod makes this safe:
- A game message that has `message:<Name>` listeners is captured; your handlers run while **no** message is open; then it is
  replayed (or dropped if a handler returned `true`). Inside any `message:*` handler you may call `xmod.msg.*`,
  `xmod.player.kill`, `give_item`, `set_team`, …
- `xmod.msg.begin() … finish()` is buffered and sent atomically at `finish()`; if the script errors in between, the half
  message is discarded.
- If Lua ever runs while a pass-through message is open, sending natives are queued and flushed right after that message
  ends (their return values are then assumed successful).

#### Talking between plugins

```lua
-- plugin A
xmod.export("shop.add_money", function(id, amount) ... return true end)

-- plugin B
if xmod.has_export("shop.add_money") then
  local ok = xmod.call("shop.add_money", id, 500)
end

-- or custom events: any name that is not a built-in event
xmod.emit("shop_bought", id, "ak47")           -- plugin A
xmod.on("shop_bought", function(id, item) ... end)   -- plugin B
```

#### Writing a library

Put `lib/<name>.lua`, end it with `return M`. Libraries are loaded once on the first `require`, shared by all plugins, and run
as their own pseudo-plugin (handlers a library registers belong to the library). This is why libraries like `codex` never
register `xmod.on` handlers for you — you write them in your plugin.

```lua
-- lib/mymath.lua
local M = {}
function M.lerp(a, b, t) return a + (b - a) * t end
return M
```
```lua
local mm = require("mymath")
```


## Configuration files

> Wiki: https://github.com/ghibolariuandrei97-del/xmod/wiki/Configuration-Files


| file | what |
|---|---|
| `xmod.cfg` | cvars, executed on every map start (before the `config` event) |
| `plugins.ini` | plugins to load |
| `plugins-<name>.ini` | more plugin lists shipped by packages (read after `plugins.ini`, alphabetical) |
| `extensions.ini` | Lua namespaces of extensions |
| `extensions-<name>.ini` | more namespaces shipped by packages (`extensions-codex.ini` → `codex`, `extensions-modcreator.ini` → `mc`) |
| `users.ini` | admins — [Admin System](https://github.com/ghibolariuandrei97-del/xmod/wiki/Admin-System) |
| `maps.ini` | maps for votes and the admin map menu (falls back to `mapcycle.txt`) |
| `ads.ini` | server ad lines |
| `query.ini` | [xmod_query](https://github.com/ghibolariuandrei97-del/xmod/wiki/xmod-Query): database profiles, allow-lists, limits |
| `xmod_debug.cfg` | settings of the diagnostics plugin |
| `xbots.cfg`, `xbots.ini`, `xbots_chat.ini` | [xbots](https://github.com/ghibolariuandrei97-del/xmod/wiki/xbots) |
| `xzombie.cfg`, `plugins-xzombie.ini` | the XZombie mod |

Packages never need to edit your own files: they ship `plugins-<name>.ini` and `extensions-<name>.ini` (xmod 0.4.2+).
A package can ship a disabled entry (`;modcreator/mc_demo.lua`) that you enable by removing the `;`.

#### Core cvars (`xmod.cfg`)

| cvar | default | |
|---|---|---|
| `xmod_script_timeout` | 100 | ms a single script call may run (0 = off; loading gets 10×) |
| `xmod_async_threads` | 4 | worker threads for async extension functions (1–16) |
| `xmod_async_budget_ms` | 2 | ms per frame spent delivering async results |
| `xmod_async_queue_max` | 4096 | max pending async jobs |
| `xmod_language` · `xmod_lang_players` · `xmod_lang_setinfo` | en · 1 · 1 | [translator](https://github.com/ghibolariuandrei97-del/xmod/wiki/Library-translator) |
| admin cvars | | [Admin System](https://github.com/ghibolariuandrei97-del/xmod/wiki/Admin-System) |

#### `xmod.cfg`

```ini
// xmod settings - executed on every map start (before the 'config' event)
xmod_script_timeout 100       // ms a single script call may run before it is aborted (0 = off, loading gets 10x)
xmod_async_threads 4          // worker threads for extension async functions (xmod.query etc.), 1-16
xmod_async_budget_ms 2        // ms per frame spent delivering async results to Lua
xmod_async_queue_max 4096     // max pending async jobs
xmod_show_activity 2          // 0 = silent, 1 = "ADMIN: ...", 2 = "ADMIN name: ..."
xmod_default_access z
xmod_admin_join_msg 1
xmod_flood_time 0.75
xmod_gag_default 600
xmod_vote_enabled 1
xmod_vote_time 120
xmod_vote_maps 5
xmod_extend_step 15
xmod_extend_max 90
xmod_vote_ratio 0.5
xmod_ads_interval 90
xmod_ads_mode 0
xmod_reserved_slots 0
xmod_killstreaks 1
```

#### `plugins.ini`

```ini
; xmod plugins - one Lua file from addons/xmod/plugins/ per line (subfolders allowed, '#' or ';' start a comment)
; Order matters only for plugins that call each other at load time.
; Add-on packages may ship their own configs/plugins-<name>.ini (loaded after this file, like AMXX plugins-*.ini).

; --- administration ---
admin.lua              ; users.ini admins, xmod_who, xmod_addadmin ...
admin_cmds.lua         ; kick / ban / slay / slap / map / cvar / rcon / fun commands
admin_chat.lua         ; say / csay / psay / "say @text" / gag
admin_menus.lua        ; say /admin
votes.lua              ; votemap / votekick / custom votes

; --- server utilities ---
mapmanager.lua         ; nextmap, timeleft, end-of-map vote, extend
antiflood.lua
scrollmsg.lua          ; server ads from configs/ads.ini
adminslots.lua         ; reserved slots (xmod_reserved_slots)
killstreaks.lua        ; first blood / streaks

; --- Nexus (client extension, built into xmod; players need the Nexus client.dll - see client/INSTALL.txt) ---
nexus/nexus_fx.lua         ; say /fx    - zoom, shake, drunk, freeze, glow, 3D zones, lights, particles
nexus/nexus_wheel.lua      ; say /test  - radial "power wheel" menu with cooldown bars
nexus/nexus_song.lua       ; say /song  - open a song on YouTube (the player confirms with Y)
;nexus/nexus_motd.lua      ; clickable 3-page MOTD shown on join (+ say /motd)
;nexus/nexus_demo.lua      ; custom HUD, name tags, damage numbers, shop (say /shop)

; --- demos ---
hello.lua
menu_demo.lua
;xmod_debug.lua         ; diagnostics + benchmarks -> data/xmod_debug.log  (see configs/xmod_debug.cfg)
;examples/ham_demo.lua
;examples/reapi_demo.lua
;examples/entity_demo.lua
;examples/query_demo.lua   ; needs the xmod_query extension
;examples/metalog_demo.lua ; lib/metalog.lua: say /mlog, console: metalog status
;examples/translator_demo.lua ; lib/translator.lua + lang/translator_demo.txt: say /lang /hp /kills /team
```

#### `extensions.ini`

```ini
; Lua namespaces provided by xmod extensions (Metamod plugins listed AFTER xmod in addons/metamod/plugins.ini).
; A namespace listed here exists from the start (as a stable table), so scripts may write  local q = xmod.query  at load time.
; Functions appear in it when the extension attaches; calling one before that raises a clear "extension not loaded" error.
; Nexus is built into xmod since 0.4 - it needs no line here (and no line in metamod/plugins.ini).
; An extension package may also ship its own configs/extensions-<name>.ini (read after this file, like AMXX plugins-*.ini).
query
```

#### `maps.ini`

```ini
; maps used by the map vote and the admin map menu (one per line). If this file has no valid maps, mapcycle.txt is used.
de_dust2
de_inferno
de_nuke
de_train
cs_italy
de_aztec
cs_assault
```

#### `ads.ini`

```ini
; one message per line; placeholders: %map% %timeleft% %players% %max% %nextmap% %time%
Welcome! Type {g}/menu{y} for the demo menu and {g}/me{y} for your stats.
Current map: {t}%map%{y} - time left: {t}%timeleft%{y} - players: %players%/%max%
Need an admin? Type {g}@your message{y} in chat.
```

#### `query.ini`

```ini
; xmod_query settings  (extension: addons/xmod/dlls/xmod_query_mm_i386.so / xmod_query_mm.dll - list it AFTER xmod in addons/metamod/plugins.ini)
; A line starting with ; or # is a comment. After a value, " ; text" (space before and after the ;) is a comment too;
; a ';' or '#' glued to other characters is part of the value, so passwords like  p@ss;word#1  work.
; Reload without restart:  xmod.query.reload_config()   (open connections keep working)
;
; Scripts NEVER see host/user/password: they only ask for a profile by name ->  xmod.query.open("main", function(err, db) ... end)

[settings]
max_rows            = 10000          ; rows returned per SQL result (extra rows are dropped and result.truncated = true)
max_response_bytes  = 1048576        ; HTTP body / socket read limit per request
default_timeout     = 10             ; seconds, used when a script gives no timeout
max_timeout         = 60             ; a script can never ask for more than this
max_connections     = 8              ; open DB connections per profile
max_sockets         = 16             ; open persistent TCP sockets (tcp_open)

; WHO may scripts talk to?  Comma separated patterns, * and ? wildcards, optional :port.
; THE DEFAULT IS * (everything) - restrict it if you run scripts you did not write!  Examples:
;   http_allow   = api.example.com, *.mycompany.net, 127.0.0.1
;   socket_allow = 127.0.0.1:27015, game.example.com:*
; With a restricted http_allow, redirects are not followed (the 3xx answer is returned instead).
http_allow          = *
socket_allow        = *

; log_requests  = 1                            ; log every outgoing HTTP request (method + host:port)
; ca_file       = /path/to/cacert.pem          ; CA bundle for HTTPS via libcurl (default: the system store)
; curl_library  = /usr/lib32/libcurl.so.4      ; Linux: explicit 32-bit libcurl (HTTPS needs it; plain http works without)
; mysql_library = /usr/lib32/libmariadb.so.3   ; explicit 32-bit MySQL/MariaDB client library (otherwise common names are tried)

; ---------------------------------------------------------------------------------------------------------------
; database profiles:  [db:NAME]   driver = sqlite | mysql
[db:main]
driver = sqlite
file   = xmod.db                     ; stored in addons/xmod/data/ (no path tricks allowed); use :memory: for a throw-away database
; wal  = 0                           ; journal_mode=WAL is on by default

; [db:stats]
; driver   = mysql
; host     = 127.0.0.1
; port     = 3306
; user     = xmod
; pass     = change-me
; database = xmod
; charset  = utf8mb4
; timeout  = 5                       ; connect timeout, seconds
; read_timeout = 30
```

#### `xmod_debug.cfg`

```ini
# xmod_debug settings (key = value; '#' or ';' start a comment). Read when the server starts.
log_file        = xmod_debug.log   # written to addons/xmod/data/
append          = 0                # 0 = start a fresh log at every server start, 1 = keep appending
max_log_kb      = 8192             # rotate to xmod_debug_1.log, _2.log ... after this size
report_interval = 10               # seconds between PERFORMANCE REPORTS
flush_interval  = 2                # seconds between log file writes (each write opens/closes the file)
autostats       = 1                # 1 = measure every hooked event (cheap: 2 clock reads per call)
log_players     = 1                # connect / putinserver / disconnect / infochanged
log_chat        = 1
log_commands    = 1                # every client console command
log_messages    = 1                # hook ~30 common user messages (counts + first samples)
log_damage      = 1                # Ham/ReAPI damage lines (one log line per damage event)
hot_sample      = 3                # log only the first N occurrences of hot events (touch, cmd_start, messages ...)
ham_log         = 1                # Ham observers (spawn / killed / takedamage on players)
reapi_log       = 1                # ReAPI observers (needs ReGameDLL; skipped automatically otherwise)
warn_cpu_pct    = 10               # WARN line if one event uses more than this % of a core in Lua
warn_max_ms     = 5                # WARN line if a single call took longer than this many ms

# ---- AddToFullPack stress test (the hottest hook in GoldSrc: every entity x every client x every frame) ----
# The hook can only be installed at server start, so set atfp_register=1 and RESTART the server. Then switch workload live with: xmod_dbg mode <0-3>
atfp_register   = 0
atfp_mode       = 1                # 0 idle | 1 counter | 2 lookups | 3 real Lua work (culls far entities, glows teammates) | 4 NATIVE hide table (no Lua per entity)
atfp_hide_dist  = 3000             # mode 3: non-player entities farther than this are hidden from the client (demo - affects gameplay!)
```

#### `extensions-codex.ini`

```ini
; Codex (xmod_codex extension): makes the xmod.codex namespace exist from the start, so scripts can write
; local C = xmod.codex at load time. Shipped by the Codex package - xmod reads every configs/extensions-*.ini.
codex
```

#### `plugins-codex.ini`

```ini
; Codex scripts - shipped by the Codex package (xmod loads every configs/plugins-*.ini after plugins.ini).
codex_tools.lua            ; "codex" server console command (codex help)
codex_research.lua         ; "codex_research" console command: catalog of every function / vtable / field (data/codex_gamedata*.txt)
;examples/codex_demo.lua   ; demo: GiveNamedItem hook, money limit (CODEX_README.md)
```

#### `extensions-modcreator.ini`

```ini
; ModCreator (modcreator extension): makes the xmod.mc namespace exist from the start, so scripts and
; lib/modcreator.lua can use it at load time. Shipped by the ModCreator package - xmod reads every configs/extensions-*.ini.
mc
```

#### `plugins-modcreator.ini`

```ini
; ModCreator - demo mod and examples (all OFF by default: remove the ";" to switch one on, then change the map).
; Your own mod: put it in plugins/<yourmod>/ and list it here or in plugins.ini. The library itself (lib/modcreator.lua)
; is loaded by require("modcreator") and needs no line.
;modcreator/mc_demo.lua
;modcreator/examples/mc_ex_npc.lua
;modcreator/examples/mc_ex_weapon.lua
;modcreator/examples/mc_ex_koth.lua
```

#### `users.ini` (header)

```ini
; xmod admins  (AMX Mod X compatible format)
; "auth" "password" "access flags" "account flags"
; Examples (remove the leading ; and edit):
; "STEAM_0:1:12345678"  ""         "abcdefghijklmnopqrstu"  "ce"
; "192.168.1.50"        ""         "abcdefghijklmnopqrstu"  "de"
; "Andrew"              "secret"   "abcdefghijklmnopqrstu"  "a"
; "[MOD]"               "clanpass" "bcefijmu"               "ab"
```
Flags: [Admin System](https://github.com/ghibolariuandrei97-del/xmod/wiki/Admin-System).

#### `addons/metamod/plugins.ini`

```ini
linux addons/xmod/dlls/xmod_mm_i386.so            ; xmod FIRST
linux addons/xmod/dlls/xmod_query_mm_i386.so      ; then extensions
linux addons/xmod/dlls/xmod_codex_mm_i386.so
linux addons/xmod/dlls/modcreator_mm_i386.so
linux addons/xmod/dlls/xmod_bots_mm_i386.so
; Windows: win32 addons/xmod/dlls/xmod_mm.dll, xmod_query_mm.dll, xmod_codex_mm.dll, modcreator_mm.dll, xmod_bots_mm.dll
```
[xcmd](https://github.com/ghibolariuandrei97-del/xmod/wiki/xcmd) keeps these lines in a managed block (`; ---- xcmd managed ... ----`) and never touches the rest of the file.


## The admin system

> Wiki: https://github.com/ghibolariuandrei97-del/xmod/wiki/Admin-System


xmod ships a complete AMXX-compatible admin system as normal Lua plugins:

| plugin | |
|---|---|
| `admin.lua` | reads `configs/users.ini`, gives access flags, `xmod_who`, `xmod_addadmin` … |
| `admin_cmds.lua` | kick / ban / slay / slap / team / map / cvar / rcon / fun commands |
| `admin_chat.lua` | say / csay / hsay / psay / `@text` / gag |
| `admin_menus.lua` | `say /admin` menu |
| `votes.lua` | votemap / votekick / custom votes |
| `mapmanager.lua` | nextmap, timeleft, end-of-map vote, extend |
| `antiflood.lua` · `scrollmsg.lua` · `adminslots.lua` · `killstreaks.lua` | chat flood protection · server ads · reserved slots · first blood / streaks |

#### `configs/users.ini`

```
"auth" "password" "access flags" "account flags"
```

```ini
"STEAM_0:1:12345678"  ""         "abcdefghijklmnopqrstu"  "ce"
"192.168.1.50"        ""         "abcdefghijklmnopqrstu"  "de"
"Andrew"              "secret"   "abcdefghijklmnopqrstu"  "a"
"[MOD]"               "clanpass" "bcefijmu"               "ab"
```
Players give their password with `setinfo _pw "password"` in their console. `xmod_reloadadmins` re-reads the file.

##### Access flags

| flag | | flag | |
|---|---|---|---|
| `a` | immunity (cannot be targeted) | `j` | votes |
| `b` | reserved slot | `k` | sv_password |
| `c` | kick | `l` | rcon |
| `d` | ban / unban | `m` | fun (hp, god, noclip, teleport, give…) |
| `e` | slay / slap / team / gag | `n`–`t` | free for your own plugins |
| `f` | map / restart | `u` | admin menu |
| `g` | cvars | `z` | normal user (everybody gets `z` through `xmod_default_access`) |
| `h` | configs / admin management | | |
| `i` | admin chat / say commands | | |

##### Account flags

| flag | |
|---|---|
| `a` | kick the player if the password is wrong |
| `b` | auth is a clan tag (name prefix) |
| `c` | auth is a SteamID |
| `d` | auth is an IP address |
| `e` | do not check the password |
| none of b/c/d | auth is the exact player name |

#### Commands

Every command exists as `xmod_<name>` **and** `amx_<name>` (client and server console).

**Admins:** `xmod_who` · `xmod_admins` · `xmod_reloadadmins` · `xmod_addadmin <auth> <access> [pass] [flags]` · `xmod_removeadmin <auth>`

**Moderation:** `kick` · `ban` · `addban` · `unban` · `slay` · `slap` · `team` · `swap` · `nick` · `map` · `restart` · `cvar` · `cfg` · `rcon` ·
`votemap` · `votekick` · `vote` · `cancelvote` · `say` · `csay` · `hsay` · `psay` · `chat` · `gag` · `ungag`

**Fun:** `hp` · `armor` · `money` · `god` · `noclip` · `freeze` · `blind` · `give` · `teleport` · `bring` · `goto`

**Targets:** part of a name, `#userid`, `STEAM_…`, and groups `@all @t @ct @spec @alive @dead @bots @me`.

**Chat:** `/admin` opens the admin menu · `@text` talks to online admins.

```
amx_kick Bob "bad language"
amx_ban #12 60 "camping"
amx_slap @t 5
amx_hp @ct 200
amx_give Andrew weapon_awp
amx_map de_inferno
```

#### Cvars

| cvar | default | |
|---|---|---|
| `xmod_show_activity` | 2 | 0 silent · 1 "ADMIN: …" · 2 "ADMIN name: …" |
| `xmod_default_access` | z | flags everybody gets |
| `xmod_admin_join_msg` | 1 | announce admins joining |
| `xmod_flood_time` | 0.75 | antiflood seconds |
| `xmod_gag_default` | 600 | gag seconds |
| `xmod_vote_enabled` · `xmod_vote_time` · `xmod_vote_maps` · `xmod_vote_ratio` | 1 · 120 · 5 · 0.5 | end-of-map vote |
| `xmod_extend_step` · `xmod_extend_max` | 15 · 90 | map extension minutes |
| `xmod_ads_interval` · `xmod_ads_mode` | 90 · 0 | ads from `configs/ads.ini` |
| `xmod_reserved_slots` | 0 | |
| `xmod_killstreaks` | 1 | |

#### Using the admin system from your plugin

```lua
-- access checks
if xmod.player.has_access(id, "d") then ... end
xmod.cmd.client("myp_admin", "u", fn)                 -- only admins with 'u'

-- exports
xmod.call("admin.kick", admin_id, target_id, "reason")
xmod.call("admin.ban", admin_id, target_id, minutes, "reason")
xmod.call("admin.slay", admin_id, target_id)
xmod.call("admin.slap", admin_id, target_id, damage)
xmod.call("admin.team", admin_id, target_id, 1 | 2 | 3)
xmod.call("admin.map", admin_id, "de_dust2")
local maps = xmod.call("maps.list")
xmod.call("admin.reload")
```
`admin_id` may be 0 (the server). Use flags `n`–`t` for your own features (e.g. `t` = VIP).


## Troubleshooting & FAQ

> Wiki: https://github.com/ghibolariuandrei97-del/xmod/wiki/Troubleshooting


#### Where are the errors?

| place | what |
|---|---|
| server console | everything (also on a listen server) |
| `addons/xmod/data/xmod_errors.log` | every Lua error with source line, hint and call chain |
| Metamod log | load problems |
| `xmod plugins` | which plugins are DISABLED and why |
| `xmod check` | syntax + every `xmod.*` name of every file, without running |
| `addons/xmod/data/logs/*.md` | [metalog](https://github.com/ghibolariuandrei97-del/xmod/wiki/Library-metalog) logs (`metalog errors`, `metalog tail <name>`) |
| `data/xmod_debug.log` | the diagnostics plugin `xmod_debug.lua` |
| `cl_dlls/nexus_load.log` (player) | Nexus client loading |
| `~/.xcmd/last.log` | the last [xcmd](https://github.com/ghibolariuandrei97-del/xmod/wiki/xcmd) run |

An error report looks like this (the line, its neighbours, a hint and the call chain):
```
ERROR in plugin "shop" (plugins/shop.lua) - event client_putinserver
    plugins/shop.lua:42: attempt to index a nil value (local 'd')
       41 |   local d = data[id]
    >> 42 |   d.money = d.money + 100
       43 | end
    hint: 'd' is nil, so 'd.something' / 'd[...]' cannot be read. Check that it was set (and spelled the same everywhere)
    called from: plugins/shop.lua:42 (function 'give')  <-  plugins/shop.lua:60 (a function)
```
Hints exist for the common Lua mistakes: nil values, maths on text, `..` with nil, comparing different types, wrong argument types, endless recursion,
timeouts, missing `end` / `then` / `do`, and misspelled names (*"did you mean xmod.msg.chat ?"*).

#### Common problems

**`meta list` doesn't show xmod / shows BADF**
- The line in `addons/metamod/plugins.ini` is wrong: `linux addons/xmod/dlls/xmod_mm_i386.so` / `win32 addons/xmod/dlls/xmod_mm.dll`.
- Metamod itself isn't loaded: check `liblist.gam` (`gamedll_linux "addons/metamod/dlls/metamod_i386.so"`).
- 64-bit libraries cannot load: GoldSrc is 32-bit.

**"xmod.X does not exist - did you mean …"**: a typo; the message gives the right name.

**"attempt to call … not available: the extension providing 'query' / 'codex' / 'mc' is not loaded"**
- You called an extension function at the **top level** of the file. Move it into `config`/`init`/an event/a command (or `cx.ready` / `MC.ready`).
- Or the extension's Metamod line is missing / placed **before** xmod.

**"script timeout: a single call ran longer than 100 ms"**: a loop that takes too long. Split work over timers, or raise `xmod_script_timeout` (not recommended).

**My plugin was disabled**: it raised 25 errors. Fix the error and `xmod reload`. `xmod plugins` shows the last reason.

**Cvar values are wrong at load time**: the top level runs before `xmod.cfg`. Read cvars inside handlers or in `config`.

**`xmod.precache.*` returns 0**: called outside the `precache` event, the file is missing on the server, `sound/` prefix given to `sound()`, or the 512 limit.
The log line says which. After adding files, restart the map (precache doesn't run on `xmod reload`).

**`add_to_full_pack` handler never runs**: it must be registered at the plugin's top level **when the server starts** — restart the server.

**`reapi:*` error when registering**: ReGameDLL is not installed, or the hook name is wrong — check `xmod.reapi.available()` and `xmod.reapi.list()`.

**`ham:*` error**: unknown function name (`xmod.ham.list()`), or a function with Vector-by-value arguments (use ReAPI).

**A timer callback crashes with "invalid player"**: the player left. Always `if not xmod.player.connected(id) then return end` first.

**Chat text is cut**: chat lines are limited to ~186 bytes.

**HUD messages overwrite each other**: use different `channel` values (1–4). For many HUD items use [Nexus](https://github.com/ghibolariuandrei97-del/xmod/wiki/Nexus).

**Bots don't trigger `client_connect`**: they do (ip `127.0.0.1`), and `client_putinserver` fires at their first think. A Ham hook can miss the very first bot spawn.

**Nexus things don't show**
- The player doesn't have the client (`N.has(id)` false) — `nexus_info` in his console, `cl_dlls/nexus_load.log`.
- You built the HUD in `client_putinserver` — use `N.on_ready` (also re-fires after each map change).
- Images not drawn: software renderer (`N.info(id).gl == false`), or the file isn't on the client (precache it).

**Codex: "'X' is not resolved"**: `codex info X` / `cx.describe("X")` shows why each method failed. Windows has no symbols → use `xref` or `sig`.
**Codex: "'X' crashed"**: the definition is wrong (conv, args, this). Fix it, then `codex.reset("X")`.

**ModCreator: NPC doesn't move**: spawned inside a wall or without ground; steps > 18 units; try `movement = "fly"`. Check `npc.state`.

**xcmd map shows no players**: the agent isn't installed / old, or the rcon password isn't set. No picture: `--maps <your cstrike/maps>`.

#### FAQ

**Can xmod run together with AMX Mod X?** Yes, both are Metamod plugins. Avoid hooking the same things twice.

**Does it work on a Windows listen server?** Yes — host from the game, xmod loads through Metamod like on a dedicated server.

**Stock CS or ReGameDLL?** Both. ReGameDLL adds the `reapi:*` hooks and `MC.round.block_end`.

**Do players need to install anything?** No. Only Nexus features need the Nexus client; everything else is server side.

**How fast is Lua?** A hooked Lua call costs ~0.1–0.6 µs plus your code. Keep per-frame/per-entity hooks tiny; decide at low frequency, apply natively.
See [Fullpack & Performance](https://github.com/ghibolariuandrei97-del/xmod/wiki/API-Fullpack-Performance).

**Can I use `io`/`os.execute`/`require` of C modules?** No (sandbox). Use `xmod.fs`, `xmod.vault`, `xmod.query`, or write an [extension](https://github.com/ghibolariuandrei97-del/xmod/wiki/Writing-Extensions).

**Can a plugin create new entity classes?** Not new C++ classes; use `info_target` + `think:/touch:` events, or `MC.ent.class` in ModCreator.

**How do I share code between plugins?** A library in `lib/` (`require`), `xmod.export`/`xmod.call`, or custom events.

**Can an AI write plugins for me?** Yes: give it `xmod_skills.md` (and `codex_skills.md`, `modcreator_skills.md`, `xmod_skills_bots.md` when needed). They list every
function, so the AI doesn't invent APIs.

**How do I publish a mod so others can install it with xcmd?** Put `mymod_1.0.zip` (with `addons/xmod/…`) in the repository root and add it to `xcmd.json` —
see [xcmd](https://github.com/ghibolariuandrei97-del/xmod/wiki/xcmd).


---

# Appendices — hooks, the function index, default configuration


## Appendix A — ReAPI hookchains (event `reapi:<Hook>[:post]`)
Use `xmod.on("reapi:<Name>", fn)` / `xmod.on("reapi:<Name>:post", fn)`.
Args are passed to `fn` in order; `(mod)` args can be changed with `xmod.hook.set_arg(n, value)` (n counts after `this`). Return `xmod.HC_SUPERCEDE, value` to skip the original. Post hooks get the return value as an extra last arg.

| Hook | Args | Returns |
|---|---|---|
| `CBasePlayer_Spawn` | this:ent | - |
| `CBasePlayer_Precache` | this:ent | - |
| `CBasePlayer_ObjectCaps` | this:ent | int |
| `CBasePlayer_Classify` | this:ent | int |
| `CBasePlayer_TraceAttack` | this:ent, ent, float, vec{x,y,z}, nil, int | - |
| `CBasePlayer_TakeDamage` | this:ent, ent, ent, float(mod), int | int |
| `CBasePlayer_TakeHealth` | this:ent, float, int | int |
| `CBasePlayer_Killed` | this:ent, ent, int | - |
| `CBasePlayer_AddPoints` | this:ent, int, int | - |
| `CBasePlayer_AddPointsToTeam` | this:ent, int, int | - |
| `CBasePlayer_AddPlayerItem` | this:ent, ent | int |
| `CBasePlayer_RemovePlayerItem` | this:ent, ent | int |
| `CBasePlayer_GiveAmmo` | this:ent, int, string, int | int |
| `CBasePlayer_ResetMaxSpeed` | this:ent | - |
| `CBasePlayer_Jump` | this:ent | - |
| `CBasePlayer_Duck` | this:ent | - |
| `CBasePlayer_PreThink` | this:ent | - |
| `CBasePlayer_PostThink` | this:ent | - |
| `CBasePlayer_UpdateClientData` | this:ent | - |
| `CBasePlayer_ImpulseCommands` | this:ent | - |
| `CBasePlayer_RoundRespawn` | this:ent | - |
| `CBasePlayer_Blind` | this:ent, float, float, float, int | - |
| `CBasePlayer_Observer_IsValidTarget` | this:ent, int, int | ent |
| `CBasePlayer_SetAnimation` | this:ent, int | - |
| `CBasePlayer_GiveDefaultItems` | this:ent | - |
| `CBasePlayer_GiveNamedItem` | this:ent, string | ent |
| `CBasePlayer_AddAccount` | this:ent, int, int, int | - |
| `CBasePlayer_GiveShield` | this:ent, int | - |
| `CBasePlayer_SetClientUserInfoModel` | this:ent, string, string | - |
| `CBasePlayer_SetClientUserInfoName` | this:ent, string, string | int |
| `CBasePlayer_HasRestrictItem` | this:ent, int, int | int |
| `CBasePlayer_DropPlayerItem` | this:ent, string | ent |
| `CBasePlayer_DropShield` | this:ent, int | ent |
| `CBasePlayer_OnSpawnEquip` | this:ent, int, int | - |
| `CBasePlayer_Radio` | this:ent, string, string, int, int | - |
| `CBasePlayer_Disappear` | this:ent | - |
| `CBasePlayer_MakeVIP` | this:ent | - |
| `CBasePlayer_MakeBomber` | this:ent | int |
| `CBasePlayer_StartObserver` | this:ent, vec{x,y,z}, vec{x,y,z} | - |
| `CBasePlayer_GetIntoGame` | this:ent | int |
| `CBaseAnimating_ResetSequenceInfo` | this:ent | - |
| `GetForceCamera` | ent | int |
| `PlayerBlind` | ent, ent, ent, float, float, int, vec{x,y,z} | - |
| `RadiusFlash_TraceLine` | ent, ent, ent, vec{x,y,z}, vec{x,y,z}, nil | - |
| `RoundEnd` | int, int, float | int |
| `InstallGameRules` | - | nil |
| `PM_Init` | nil | - |
| `PM_Move` | nil, int | - |
| `PM_AirMove` | int | - |
| `HandleMenu_ChooseAppearance` | ent, int | - |
| `HandleMenu_ChooseTeam` | ent, int | int |
| `ShowMenu` | ent, int, int, int, string | - |
| `ShowVGUIMenu` | ent, int, int, string | - |
| `BuyGunAmmo` | ent, ent, int | int |
| `BuyWeaponByWeaponID` | ent, int | ent |
| `InternalCommand` | ent, string, string | - |
| `CSGameRules_FShouldSwitchWeapon` | ent, ent | int |
| `CSGameRules_GetNextBestWeapon` | ent, ent | int |
| `CSGameRules_FlPlayerFallDamage` | ent | float |
| `CSGameRules_FPlayerCanTakeDamage` | ent, ent | int |
| `CSGameRules_PlayerSpawn` | ent | - |
| `CSGameRules_FPlayerCanRespawn` | ent | int |
| `CSGameRules_GetPlayerSpawnSpot` | ent | ent |
| `CSGameRules_ClientUserInfoChanged` | ent, string | - |
| `CSGameRules_PlayerKilled` | ent, ent, ent | - |
| `CSGameRules_DeathNotice` | ent, ent, ent | - |
| `CSGameRules_CanHavePlayerItem` | ent, ent | int |
| `CSGameRules_DeadPlayerWeapons` | ent | int |
| `CSGameRules_ServerDeactivate` | - | - |
| `CSGameRules_CheckMapConditions` | - | - |
| `CSGameRules_CleanUpMap` | - | - |
| `CSGameRules_RestartRound` | - | - |
| `CSGameRules_CheckWinConditions` | - | - |
| `CSGameRules_RemoveGuns` | - | - |
| `CSGameRules_GiveC4` | - | ent |
| `CSGameRules_ChangeLevel` | - | - |
| `CSGameRules_GoToIntermission` | - | - |
| `CSGameRules_BalanceTeams` | - | - |
| `CSGameRules_OnRoundFreezeEnd` | - | - |
| `CSGameRules_CanPlayerHearPlayer` | ent, ent | int |
| `PM_UpdateStepSound` | - | - |
| `CBasePlayer_StartDeathCam` | this:ent | - |
| `CBasePlayer_SwitchTeam` | this:ent | - |
| `CBasePlayer_CanSwitchTeam` | this:ent, int | int |
| `CBasePlayer_ThrowGrenade` | this:ent, ent, vec{x,y,z}, vec{x,y,z}, float, int | ent |
| `CWeaponBox_SetModel` | this:ent, string | - |
| `CGrenade_DefuseBombStart` | this:ent, ent | - |
| `CGrenade_DefuseBombEnd` | this:ent, ent, int | - |
| `CGrenade_ExplodeHeGrenade` | this:ent, nil, int | - |
| `CGrenade_ExplodeFlashbang` | this:ent, nil, int | - |
| `CGrenade_ExplodeSmokeGrenade` | this:ent | - |
| `CGrenade_ExplodeBomb` | this:ent, nil, int | - |
| `ThrowHeGrenade` | ent, vec{x,y,z}, vec{x,y,z}, float, int, int | ent |
| `ThrowFlashbang` | ent, vec{x,y,z}, vec{x,y,z}, float | ent |
| `ThrowSmokeGrenade` | ent, vec{x,y,z}, vec{x,y,z}, float, int | ent |
| `PlantBomb` | ent, vec{x,y,z}, vec{x,y,z} | ent |
| `CBasePlayer_SetSpawnProtection` | this:ent, float | - |
| `CBasePlayer_RemoveSpawnProtection` | this:ent | - |
| `IsPenetrableEntity` | vec{x,y,z}, vec{x,y,z}, ent, ent | int |
| `CBasePlayer_HintMessageEx` | this:ent, string, float, int, int | int |
| `CBasePlayer_UseEmpty` | this:ent | - |
| `CBasePlayerWeapon_CanDeploy` | this:ent | int |
| `CBasePlayerWeapon_DefaultDeploy` | this:ent, string, string, int, string, int | int |
| `CBasePlayerWeapon_DefaultReload` | this:ent, int, int, float | int |
| `CBasePlayerWeapon_DefaultShotgunReload` | this:ent, int, int, float, float, string, string | int |
| `CBasePlayer_DropIdlePlayer` | this:ent, string | - |
| `CreateWeaponBox` | ent, ent, string, vec{x,y,z}, vec{x,y,z}, vec{x,y,z}, float, int | ent |
| `SpawnHeadGib` | ent | ent |
| `SpawnRandomGibs` | ent, int, int | - |
| `CGib_Spawn` | this:ent, string | - |
| `CGib_BounceGibTouch` | this:ent, ent | - |
| `CGib_WaitTillLand` | this:ent | - |
| `CBaseEntity_FireBullets` | this:ent, int, vec{x,y,z}, vec{x,y,z}, vec{x,y,z}, float, int, int, int, ent | - |
| `CBaseEntity_FireBuckshots` | this:ent, int, vec{x,y,z}, vec{x,y,z}, vec{x,y,z}, float, int, int, ent | - |
| `CBaseEntity_FireBullets3` | this:ent, vec{x,y,z}, vec{x,y,z}, float, float, int, int, int, float, ent, int, int | vec{x,y,z} |
| `CBasePlayer_Observer_SetMode` | this:ent, int | - |
| `CBasePlayer_Observer_FindNextPlayer` | this:ent, int, string | - |
| `CBasePlayer_Pain` | this:ent, int, int | - |
| `CBasePlayer_DeathSound` | this:ent | - |
| `CBasePlayer_JoiningThink` | this:ent | - |
| `FreeGameRules` | nil | - |
| `PM_LadderMove` | nil | - |
| `PM_WaterJump` | - | - |
| `PM_CheckWaterJump` | - | - |
| `PM_Jump` | - | - |
| `PM_Duck` | - | - |
| `PM_UnDuck` | - | - |
| `PM_PlayStepSound` | int, float | - |
| `PM_AirAccelerate` | nil, float, float | - |
| `ClearMultiDamage` | - | - |
| `AddMultiDamage` | ent, ent, float, int | - |
| `ApplyMultiDamage` | ent, ent | - |
| `BuyItem` | ent, int | - |
| `CSGameRules_Think` | - | - |
| `CSGameRules_TeamFull` | int | int |
| `CSGameRules_TeamStacked` | int, int | int |
| `CSGameRules_PlayerGotWeapon` | ent, ent | - |
| `CBotManager_OnEvent` | int, ent, ent | - |
| `CBasePlayer_CheckTimeBasedDamage` | this:ent | - |
| `CBasePlayer_EntSelectSpawnPoint` | this:ent | ent |
| `CBasePlayerWeapon_ItemPostFrame` | this:ent | - |
| `CBasePlayerWeapon_KickBack` | this:ent, float, float, float, float, float, float, int | - |
| `CBasePlayerWeapon_SendWeaponAnim` | this:ent, int, int | - |
| `CSGameRules_SendDeathMessage` | ent, ent, ent, ent, string, int, int | - |
| `CBasePlayer_PlayerDeathThink` | this:ent | - |
| `CBasePlayer_Observer_Think` | this:ent | - |
| `CBasePlayer_RemoveAllItems` | this:ent, int | - |
| `CBasePlayer_UpdateStatusBar` | this:ent | - |
| `CBasePlayer_TakeDamageImpulse` | this:ent, ent, float, float | - |
| `SendSayMessage` | ent, string, int, string, string, string, int, string, int | - |


## Appendix B — Ham functions (event `ham:<func>:<classname>[:post]`)
Use `xmod.on("ham:<func>:<classname>", fn)` / `...:post`. Examples of classnames: `player`, `weapon_ak47`, `func_door`, `info_target`.
The first arg of `fn` is always the entity (`this`); then the args below. Pre-hooks may return `xmod.HC_SUPERCEDE, value`; `xmod.hook.set_arg(n, v)` changes numeric args (n counts after `this`). Post hooks get the return value as extra last arg.

| Function | Args | Returns |
|---|---|---|
| `spawn` | - | - |
| `precache` | - | - |
| `keyvalue` | int | - |
| `objectcaps` | - | int |
| `activate` | - | - |
| `setobjectcollisionbox` | - | - |
| `classify` | - | int |
| `deathnotice` | ent | - |
| `takedamage` | ent, ent, float, int | int |
| `takehealth` | float, int | int |
| `killed` | ent, int | - |
| `bloodcolor` | - | int |
| `istriggered` | ent | int |
| `mymonsterpointer` | - | ent |
| `mysquadmonsterpointer` | - | ent |
| `gettogglestate` | - | int |
| `addpoints` | int, int | - |
| `addpointstoteam` | int, int | - |
| `addplayeritem` | ent | int |
| `removeplayeritem` | ent | int |
| `giveammo` | int, string, int | int |
| `getdelay` | - | float |
| `ismoving` | - | int |
| `overridereset` | - | - |
| `damagedecal` | int | int |
| `settogglestate` | int | - |
| `startsneaking` | - | - |
| `stopsneaking` | - | - |
| `oncontrols` | ent | int |
| `issneaking` | - | int |
| `isalive` | - | int |
| `isbspmodel` | - | int |
| `reflectgauss` | - | int |
| `hastarget` | int | int |
| `isinworld` | - | int |
| `isplayer` | - | int |
| `isnetclient` | - | int |
| `teamid` | - | string |
| `getnexttarget` | - | ent |
| `think` | - | - |
| `touch` | ent | - |
| `use` | ent, ent, int, float | - |
| `blocked` | ent | - |
| `respawn` | - | ent |
| `updateowner` | - | - |
| `fbecomeprone` | - | int |
| `illumination` | - | int |
| `fvisible` | ent | int |
| `changeyaw` | int | float |
| `hashumangibs` | - | int |
| `hasaliengibs` | - | int |
| `fademonster` | - | - |
| `gibmonster` | - | - |
| `getdeathactivity` | - | int |
| `becomedead` | - | - |
| `irelationship` | ent | int |
| `painsound` | - | - |
| `reportaistate` | - | - |
| `monsterinitdead` | - | - |
| `look` | int | - |
| `bestvisibleenemy` | - | ent |
| `finviewcone` | ent | int |
| `player_jump` | - | - |
| `player_duck` | - | - |
| `player_prethink` | - | - |
| `player_postthink` | - | - |
| `player_shouldfadeondeath` | - | int |
| `player_impulsecommands` | - | - |
| `player_updateclientdata` | - | - |
| `item_addtoplayer` | ent | int |
| `item_addduplicate` | ent | int |
| `item_candeploy` | - | int |
| `item_deploy` | - | int |
| `item_canholster` | - | int |
| `item_holster` | int | - |
| `item_updateiteminfo` | - | - |
| `item_preframe` | - | - |
| `item_postframe` | - | - |
| `item_drop` | - | - |
| `item_kill` | - | - |
| `item_attachtoplayer` | ent | - |
| `item_primaryammoindex` | - | int |
| `item_secondaryammoindex` | - | int |
| `item_updateclientdata` | ent | int |
| `item_getweaponptr` | - | ent |
| `item_itemslot` | - | int |
| `weapon_extractammo` | ent | int |
| `weapon_extractclipammo` | ent | int |
| `weapon_addweapon` | - | int |
| `weapon_playemptysound` | - | int |
| `weapon_resetemptysound` | - | - |
| `weapon_isusable` | - | int |
| `weapon_primaryattack` | - | - |
| `weapon_secondaryattack` | - | - |
| `weapon_reload` | - | - |
| `weapon_weaponidle` | - | - |
| `weapon_retireweapon` | - | - |
| `weapon_shouldweaponidle` | - | int |
| `weapon_usedecrement` | - | int |
| `cstrike_restart` | - | - |
| `cstrike_roundrespawn` | - | - |
| `cstrike_item_candrop` | - | int |
| `cstrike_item_isweapon` | - | int |
| `cstrike_item_getmaxspeed` | - | float |
| `cstrike_weapon_sendweaponanim` | int, int | - |
| `cstrike_player_resetmaxspeed` | - | - |
| `cstrike_player_isbot` | - | int |
| `cstrike_player_ontouchingweapon` | ent | - |


## Appendix C — Index of every xmod Lua function and constant (generated from the running build)

Every name below exists in xmod 0.4.5 (with Nexus built in and the xmod_query extension loaded). Sections above explain each one.
`x` is an alias of `xmod`. Extension functions (`xmod.query.*`) exist only when that extension is loaded.

- **`xmod.async`**: `cancel` · `stats`
- **`xmod`**: `call` · `emit` · `error` · `exec` · `export` · `flags` · `gametime` · `has_export` · `is_dedicated` · `log` · `map` · `map_valid` · `maxentities` · `maxplayers` · `off` · `on` · `plugins` · `register` · `server_print` · `time`
- **`xmod.cmd`**: `client` · `say` · `server`
- **`xmod.cvar`**: `create` · `exists` · `get` · `int` · `num` · `query_client` · `set` · `watch`
- **`xmod.ent`**: `classname` · `create` · `find` · `find_sphere` · `get` · `remove` · `set` · `set_model` · `set_origin` · `set_size` · `spawn` · `valid`
- **`xmod.ext`**: `available` · `list`
- **`xmod.fs`**: `exists` · `exists_game` · `read` · `read_game` · `write`
- **`xmod.fullpack`**: `clear` · `get_render` · `hide` · `hide_all` · `native` · `set_effects` · `set_origin` · `set_render`
- **`xmod.ham`**: `list`
- **`xmod.hook`**: `set_arg`
- **`xmod.kv`**: `del` · `get` · `keys` · `save` · `set`
- **`xmod.mem`**: `get_float` · `get_int` · `set_float` · `set_int`
- **`xmod.msg`**: `angle` · `begin` · `block` · `byte` · `char` · `chat` · `coord` · `entity` · `fade` · `finish` · `hud` · `long` · `print` · `shake` · `short` · `show_menu` · `string`
- **`xmod.nexus`**: `anim` · `camera` · `clear` · `cursor` · `del` · `effect` · `entity` · `fov` · `has` · `info` · `input` · `keys` · `light` · `lua_add` · `lua_list` · `lua_remove` · `lua_send` · `lua_status` · `music` · `open_url` · `players` · `punch` · `reset` · `send` · `set` · `shake` · `shape` · `sound` · `sound3d` · `stats` · `sway`
- **`xmod.player`**: `access` · `alive` · `all` · `armor` · `connected` · `data` · `find` · `frags` · `give_item` · `has_access` · `health` · `infokey` · `ingame` · `ip` · `is_bot` · `kick` · `kill` · `money` · `name` · `origin` · `ping` · `set_access` · `set_armor` · `set_frags` · `set_health` · `set_infokey` · `set_money` · `set_origin` · `set_team` · `set_velocity` · `strip_weapons` · `steamid` · `team` · `team_name` · `userid` · `velocity` · `view_angles`
- **`xmod.precache`**: `generic` · `model` · `sound`
- **`xmod.reapi`**: `available` · `list`
- **`xmod.sound`**: `emit`
- **`xmod.stats`**: `enable` · `get` · `info` · `reset`
- **`xmod.timer`**: `after` · `cancel` · `every` · `times`
- **`xmod.trace`**: `contents` · `hull` · `line` · `line_n`
- **`xmod.vault`**: `list` · `open`
- **`xmod.query`**: `close` · `exec` · `http` · `http_get` · `http_post` · `open` · `profiles` · `reload_config` · `resolve` · `status` · `tcp_close` · `tcp_open` · `tcp_recv` · `tcp_request` · `tcp_send` · `udp_request`
- **`require("metalog")` → `ML`**: `new` · `get` · `list` · `flush_all` · `set_level` · `enabled` · `set_enabled` · `debug_only` · `dump` · `format` · `md_table` · `who` · `where` · `rebind` · `NOOP` · `CONFIG` · `LEVELS` · `VERSION` · `log`
- **`(logger log = ML.new(name))`**: `trace` · `debug` · `info` · `warn` · `error` · `dump` · `table` · `section` · `once` · `every` · `time` · `time_end` · `count` · `counts` · `bench` · `player` · `assert` · `try` · `wrap` · `fn` · `strip` · `trace_calls` · `is` · `set_level` · `get_level` · `path` · `flush`
- **`require("translator")` → `T`**: `load` · `new` · `dict` · `dicts` · `lang` · `set_lang` · `reset_lang` · `server_lang` · `languages` · `lang_name` · `menu` · `t` · `format` · `parse` · `code` · `plural_form` · `reload` · `common` · `NAMES` · `CONFIG` · `VERSION`
- **`(dictionary tr = T.load(name))`**: `tr(id, key, ...)` · `get` · `in_lang` · `chat` · `print` · `hud` · `console` · `plural` · `add` · `set` · `has` · `keys` · `langs_list` · `missing` · `reload` · `raw` · fields `name` `file` `langs`
- **`(vault object v = xmod.vault.open(name))`**: `set` · `get` · `has` · `remove` · `touch` · `timestamp` · `incr` · `keys` · `count` · `prune` · `clear` · `save` · `each`

Constants:
- **`xmod`**: `EF_BRIGHTLIGHT=2` · `EF_DIMLIGHT=8` · `EF_NODRAW=128` · `FL_CLIENT=8` · `FL_DUCKING=16384` · `FL_FAKECLIENT=8192` · `FL_FROZEN=4096` · `FL_GODMODE=64` · `FL_NOTARGET=128` · `FL_ONGROUND=512` · `FL_SPECTATOR=67108864` · `FX_DISTORT=15` · `FX_GLOWSHELL=19` · `FX_NONE=0` · `FX_PULSE_FAST=2` · `FX_PULSE_SLOW=1` · `HC_BREAK=2` · `HC_CONTINUE=0` · `HC_SUPERCEDE=1` · `IN_ATTACK=1` · `IN_ATTACK2=2048` · `IN_BACK=16` · `IN_DUCK=4` · `IN_FORWARD=8` · `IN_JUMP=2` · `IN_MOVELEFT=512` · `IN_MOVERIGHT=1024` · `IN_RELOAD=8192` · `IN_USE=32` · `MOVETYPE_FLY=5` · `MOVETYPE_NOCLIP=8` · `MOVETYPE_NONE=0` · `MOVETYPE_TOSS=6` · `MOVETYPE_WALK=3` · `RENDER_GLOW=3` · `RENDER_NORMAL=0` · `RENDER_TRANSADD=5` · `RENDER_TRANSALPHA=4` · `RENDER_TRANSCOLOR=1` · `RENDER_TRANSTEXTURE=2` · `SOLID_BBOX=2` · `SOLID_NOT=0` · `SOLID_TRIGGER=1` · `TEAM_CT=2` · `TEAM_SPEC=3` · `TEAM_T=1` · `TEAM_UNASSIGNED=0` · `TRACE_IGNORE_GLASS=256` · `TRACE_IGNORE_MONSTERS=1` · `TRACE_NORMAL=0` · `gamedir=gd` · `version=0.4.1`
- **`xmod.cvar`**: `ARCHIVE=1` · `PROTECTED=32` · `SERVER=4` · `SPONLY=64`
- **`xmod.mem`**: `LINUX_PLAYER=5`
- **`xmod.msg`**: `ALL=2` · `BROADCAST=0` · `INIT=3` · `ONE=1` · `ONE_UNRELIABLE=8` · `PAS=5` · `PVS=4` · `TEMPENTITY=23`
- **`xmod.sound`**: `CHAN_AUTO=0` · `CHAN_ITEM=3` · `CHAN_VOICE=2` · `CHAN_WEAPON=1`


## Appendix D — The default configuration files (`addons/xmod/configs/`)

### `xmod.cfg`
```
// xmod settings - executed on every map start (before the 'config' event)
xmod_script_timeout 100       // ms a single script call may run before it is aborted (0 = off, loading gets 10x)
xmod_async_threads 4          // worker threads for extension async functions (xmod.query etc.), 1-16
xmod_async_budget_ms 2        // ms per frame spent delivering async results to Lua
xmod_async_queue_max 4096     // max pending async jobs
xmod_show_activity 2          // 0 = silent, 1 = "ADMIN: ...", 2 = "ADMIN name: ..."
xmod_default_access z
xmod_admin_join_msg 1
xmod_flood_time 0.75
xmod_gag_default 600
xmod_vote_enabled 1
xmod_vote_time 120
xmod_vote_maps 5
xmod_extend_step 15
xmod_extend_max 90
xmod_vote_ratio 0.5
xmod_ads_interval 90
xmod_ads_mode 0
xmod_reserved_slots 0
xmod_killstreaks 1
```

### `plugins.ini`
```
; xmod plugins - one Lua file from addons/xmod/plugins/ per line (subfolders allowed, '#' or ';' start a comment)
; Order matters only for plugins that call each other at load time.
; Add-on packages may ship their own configs/plugins-<name>.ini (loaded after this file, like AMXX plugins-*.ini).

; --- administration ---
admin.lua              ; users.ini admins, xmod_who, xmod_addadmin ...
admin_cmds.lua         ; kick / ban / slay / slap / map / cvar / rcon / fun commands
admin_chat.lua         ; say / csay / psay / "say @text" / gag
admin_menus.lua        ; say /admin
votes.lua              ; votemap / votekick / custom votes

; --- server utilities ---
mapmanager.lua         ; nextmap, timeleft, end-of-map vote, extend
antiflood.lua
scrollmsg.lua          ; server ads from configs/ads.ini
adminslots.lua         ; reserved slots (xmod_reserved_slots)
killstreaks.lua        ; first blood / streaks

; --- Nexus (client extension, built into xmod; players need the Nexus client.dll - see client/INSTALL.txt) ---
nexus/nexus_fx.lua         ; say /fx    - zoom, shake, drunk, freeze, glow, 3D zones, lights, particles
nexus/nexus_wheel.lua      ; say /test  - radial "power wheel" menu with cooldown bars
nexus/nexus_song.lua       ; say /song  - open a song on YouTube (the player confirms with Y)
;nexus/nexus_motd.lua      ; clickable 3-page MOTD shown on join (+ say /motd)
;nexus/nexus_demo.lua      ; custom HUD, name tags, damage numbers, shop (say /shop)
;nexus/nexus_lua_demo.lua  ; NexusScript: Lua that runs on the player PC - HUD (F6), radar, shop window (F7)

; --- demos ---
hello.lua
menu_demo.lua
;xmod_debug.lua         ; diagnostics + benchmarks -> data/xmod_debug.log  (see configs/xmod_debug.cfg)
;examples/ham_demo.lua
;examples/reapi_demo.lua
;examples/entity_demo.lua
;examples/query_demo.lua   ; needs the xmod_query extension
;examples/metalog_demo.lua ; lib/metalog.lua: say /mlog, console: metalog status
;examples/translator_demo.lua ; lib/translator.lua + lang/translator_demo.txt: say /lang /hp /kills /team
```

### `extensions.ini`
```
; Lua namespaces provided by xmod extensions (Metamod plugins listed AFTER xmod in addons/metamod/plugins.ini).
; A namespace listed here exists from the start (as a stable table), so scripts may write  local q = xmod.query  at load time.
; Functions appear in it when the extension attaches; calling one before that raises a clear "extension not loaded" error.
; Nexus is built into xmod since 0.4 - it needs no line here (and no line in metamod/plugins.ini).
; An extension package may also ship its own configs/extensions-<name>.ini (read after this file, like AMXX plugins-*.ini).
query
```

### `users.ini`
```
; xmod admins  (AMX Mod X compatible format)
; "auth" "password" "access flags" "account flags"
;
; Access flags (what the admin may do):
;   a immunity (cannot be targeted)   b reserved slot      c kick               d ban / unban
;   e slay / slap / team / gag        f change map/restart g change cvars        h exec configs / manage admins
;   i admin chat / say commands       j start votes        k sv_password        l rcon access
;   m fun commands (hp, god, noclip, teleport, give...)    n-t free for your own plugins
;   u admin menu                      z normal user (given to everybody automatically)
;
; Account flags (how "auth" is matched):
;   a  kick the player if the password is wrong     b  "auth" is a clan tag (name prefix)
;   c  "auth" is a SteamID                          d  "auth" is an IP address
;   e  do not check the password
; With none of b/c/d the auth is matched against the exact player NAME.
; Players supply their password with   setinfo _pw "yourpassword"   in their console.
;
; Examples (remove the leading ; and edit):
; "STEAM_0:1:12345678"  ""         "abcdefghijklmnopqrstu"  "ce"
; "192.168.1.50"        ""         "abcdefghijklmnopqrstu"  "de"
; "Andrew"              "secret"   "abcdefghijklmnopqrstu"  "a"
; "[MOD]"               "clanpass" "bcefijmu"               "ab"
"STEAM_0:0:777" "" "ce" "ce"
"STEAM_0:0:777" "" "ce" "ce"
"STEAM_0:0:777" "" "ce" "ce"
"STEAM_0:0:777" "" "ce" "ce"
"STEAM_0:0:777" "" "ce" "ce"
```

### `query.ini`
```
; xmod_query settings  (extension: addons/xmod/dlls/xmod_query_mm_i386.so / xmod_query_mm.dll - list it AFTER xmod in addons/metamod/plugins.ini)
; A line starting with ; or # is a comment. After a value, " ; text" (space before and after the ;) is a comment too;
; a ';' or '#' glued to other characters is part of the value, so passwords like  p@ss;word#1  work.
; Reload without restart:  xmod.query.reload_config()   (open connections keep working)
;
; Scripts NEVER see host/user/password: they only ask for a profile by name ->  xmod.query.open("main", function(err, db) ... end)

[settings]
max_rows            = 10000          ; rows returned per SQL result (extra rows are dropped and result.truncated = true)
max_response_bytes  = 1048576        ; HTTP body / socket read limit per request
default_timeout     = 10             ; seconds, used when a script gives no timeout
max_timeout         = 60             ; a script can never ask for more than this
max_connections     = 8              ; open DB connections per profile
max_sockets         = 16             ; open persistent TCP sockets (tcp_open)

; WHO may scripts talk to?  Comma separated patterns, * and ? wildcards, optional :port.
; THE DEFAULT IS * (everything) - restrict it if you run scripts you did not write!  Examples:
;   http_allow   = api.example.com, *.mycompany.net, 127.0.0.1
;   socket_allow = 127.0.0.1:27015, game.example.com:*
; With a restricted http_allow, redirects are not followed (the 3xx answer is returned instead).
http_allow          = *
socket_allow        = *

; log_requests  = 1                            ; log every outgoing HTTP request (method + host:port)
; ca_file       = /path/to/cacert.pem          ; CA bundle for HTTPS via libcurl (default: the system store)
; curl_library  = /usr/lib32/libcurl.so.4      ; Linux: explicit 32-bit libcurl (HTTPS needs it; plain http works without)
; mysql_library = /usr/lib32/libmariadb.so.3   ; explicit 32-bit MySQL/MariaDB client library (otherwise common names are tried)

; ---------------------------------------------------------------------------------------------------------------
; database profiles:  [db:NAME]   driver = sqlite | mysql
[db:main]
driver = sqlite
file   = xmod.db                     ; stored in addons/xmod/data/ (no path tricks allowed); use :memory: for a throw-away database
; wal  = 0                           ; journal_mode=WAL is on by default

; [db:stats]
; driver   = mysql
; host     = 127.0.0.1
; port     = 3306
; user     = xmod
; pass     = change-me
; database = xmod
; charset  = utf8mb4
; timeout  = 5                       ; connect timeout, seconds
; read_timeout = 30
```

### `maps.ini`
```
; maps used by the map vote and the admin map menu (one per line). If this file has no valid maps, mapcycle.txt is used.
de_dust2
de_inferno
de_nuke
de_train
cs_italy
de_aztec
cs_assault
```

### `ads.ini`
```
; one message per line; placeholders: %map% %timeleft% %players% %max% %nextmap% %time%
Welcome! Type {g}/menu{y} for the demo menu and {g}/me{y} for your stats.
Current map: {t}%map%{y} - time left: {t}%timeleft%{y} - players: %players%/%max%
Need an admin? Type {g}@your message{y} in chat.
```

### `xmod_debug.cfg`
```
# xmod_debug settings (key = value; '#' or ';' start a comment). Read when the server starts.
log_file        = xmod_debug.log   # written to addons/xmod/data/
append          = 0                # 0 = start a fresh log at every server start, 1 = keep appending
max_log_kb      = 8192             # rotate to xmod_debug_1.log, _2.log ... after this size
report_interval = 10               # seconds between PERFORMANCE REPORTS
flush_interval  = 2                # seconds between log file writes (each write opens/closes the file)
autostats       = 1                # 1 = measure every hooked event (cheap: 2 clock reads per call)
log_players     = 1                # connect / putinserver / disconnect / infochanged
log_chat        = 1
log_commands    = 1                # every client console command
log_messages    = 1                # hook ~30 common user messages (counts + first samples)
log_damage      = 1                # Ham/ReAPI damage lines (one log line per damage event)
hot_sample      = 3                # log only the first N occurrences of hot events (touch, cmd_start, messages ...)
ham_log         = 1                # Ham observers (spawn / killed / takedamage on players)
reapi_log       = 1                # ReAPI observers (needs ReGameDLL; skipped automatically otherwise)
warn_cpu_pct    = 10               # WARN line if one event uses more than this % of a core in Lua
warn_max_ms     = 5                # WARN line if a single call took longer than this many ms

# ---- AddToFullPack stress test (the hottest hook in GoldSrc: every entity x every client x every frame) ----
# The hook can only be installed at server start, so set atfp_register=1 and RESTART the server. Then switch workload live with: xmod_dbg mode <0-3>
atfp_register   = 0
atfp_mode       = 1                # 0 idle | 1 counter | 2 lookups | 3 real Lua work (culls far entities, glows teammates) | 4 NATIVE hide table (no Lua per entity)
atfp_hide_dist  = 3000             # mode 3: non-player entities farther than this are hidden from the client (demo - affects gameplay!)
```


---

*End of xmod_ai_doc.md. Source: https://github.com/ghibolariuandrei97-del/xmod · Wiki: https://github.com/ghibolariuandrei97-del/xmod/wiki · Website: https://ghibolariuandrei97-del.github.io/xmod-website/*
