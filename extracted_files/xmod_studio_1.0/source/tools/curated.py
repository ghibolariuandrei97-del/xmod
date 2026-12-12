#!/usr/bin/env python3
"""Hand-written part of the xmod Studio API database: clean signatures, plain explanations and examples for the
functions people use most, plus lists the docs only have as prose (user messages, classnames, libraries)."""
import json, os

F = {}
def fn(name, sig, doc, ex=None, pkg="core", ret=None):
    F[name] = {"sig": sig, "doc": doc, "pkg": pkg}
    if ex: F[name]["example"] = ex
    if ret: F[name]["ret"] = ret

# ---------------------------------------------------------------- core
fn("xmod.register", 'xmod.register(name, version, author)', "Names your plugin. Put it on the first line of every plugin; `xmod plugins` shows it.",
   'xmod.register("My Plugin", "1.0", "me")')
fn("xmod.on", "xmod.on(event, fn [, priority])", "Runs `fn` every time `event` happens: engine events (`client_putinserver`, `chat`...), `message:<Name>`, `ham:<func>:<class>[:post]`, `reapi:<Hook>[:post]`, `codex:<Name>`, Nexus events or your own. Return `true` to block (where the event allows it). Higher priority runs first.",
   'xmod.on("client_putinserver", function(id)\n  xmod.msg.chat(id, "{g}Welcome{y}, " .. xmod.player.name(id))\nend)')
fn("xmod.off", "xmod.off(event, fn)", "Removes a handler added with `xmod.on` (pass the same function).")
fn("xmod.emit", "xmod.emit(event, ...) → nil|true|false", "Fires your own event so other plugins can listen with `xmod.on`.", 'xmod.emit("level_up", id, new_level)')
fn("xmod.export", "xmod.export(name, fn)", "Makes a function callable by other plugins with `xmod.call(name, ...)`.", 'xmod.export("myshop.give", function(id, item) ... end)')
fn("xmod.call", "xmod.call(name, ...) → results", "Calls a function another plugin exported with `xmod.export`.", 'local ok = xmod.call("myshop.give", id, "armor")')
fn("xmod.log", "xmod.log(text)", "Writes a line to the server log (with your plugin's name).", 'xmod.log("round started")')
fn("xmod.error", "xmod.error(text)", "Logs an error (console, Metamod log and data/xmod_errors.log) without stopping your plugin.")
fn("xmod.server_print", "xmod.server_print(text)", "Prints to the server console.")
fn("xmod.exec", "xmod.exec(command)", "Runs a server console command.", 'xmod.exec("mp_restartgame 1")')
fn("xmod.map", "xmod.map() → string", "Name of the current map.", 'if xmod.map() == "de_dust2" then ... end')
fn("xmod.maxplayers", "xmod.maxplayers() → int", "Number of player slots (players are ids 1..maxplayers).")
fn("xmod.time", "xmod.time() → seconds", "Seconds since the map started (float).")
fn("xmod.flags", 'xmod.flags("abc") → bitmask', "Converts access letters into a bitmask.")

fn("xmod.player.connected", "xmod.player.connected(id) → bool", "true if a player is connected on this slot (safe to call with any number).", 'if xmod.player.connected(id) then ... end')
fn("xmod.player.ingame", "xmod.player.ingame(id) → bool", "true once the player is fully in the game.")
fn("xmod.player.alive", "xmod.player.alive(id) → bool", "true if the player is alive.", 'if xmod.player.alive(id) then xmod.player.set_health(id, 100) end')
fn("xmod.player.all", "xmod.player.all() → {ids}", "List of the ids of all in-game players.", 'for _, id in ipairs(xmod.player.all()) do\n  xmod.msg.chat(id, "Hello!")\nend')
fn("xmod.player.name", "xmod.player.name(id) → string", "The player's name.")
fn("xmod.player.steamid", "xmod.player.steamid(id) → string", "SteamID (\"STEAM_0:1:123\"); bots get \"BOT\". Use it as the key for saved data.", 'v:set(xmod.player.steamid(id), data)')
fn("xmod.player.ip", "xmod.player.ip(id) → \"a.b.c.d:port\"", "The player's IP address and port.")
fn("xmod.player.userid", "xmod.player.userid(id) → int", "The #userid shown in `status`.")
fn("xmod.player.is_bot", "xmod.player.is_bot(id) → bool", "true for bots.")
fn("xmod.player.team", "xmod.player.team(id) → 0|1|2|3", "Team: 0 unassigned, 1 T, 2 CT, 3 spectator (also `xmod.TEAM_T`, `xmod.TEAM_CT`...).", 'if xmod.player.team(id) == xmod.TEAM_CT then ... end')
fn("xmod.player.set_team", "xmod.player.set_team(id, team)", "Moves the player to team 1 (T), 2 (CT) or 3 (spectator).")
fn("xmod.player.health", "xmod.player.health(id) → number", "Current HP.", 'xmod.msg.chat(id, "HP: " .. xmod.player.health(id))')
fn("xmod.player.set_health", "xmod.player.set_health(id, hp)", "Sets the player's HP.", 'xmod.player.set_health(id, 200)')
fn("xmod.player.armor", "xmod.player.armor(id) → number", "Current armor.")
fn("xmod.player.set_armor", "xmod.player.set_armor(id, armor)", "Sets the armor value.")
fn("xmod.player.frags", "xmod.player.frags(id) → int", "Kills (score).")
fn("xmod.player.set_frags", "xmod.player.set_frags(id, frags)", "Sets the score.")
fn("xmod.player.money", "xmod.player.money(id) → int", "Money (0–16000).", 'if xmod.player.money(id) < 3000 then return end')
fn("xmod.player.set_money", "xmod.player.set_money(id, money [, update_hud=1])", "Sets money and updates the money HUD.", 'xmod.player.set_money(id, xmod.player.money(id) + 500)')
fn("xmod.player.origin", "xmod.player.origin(id) → x, y, z", "Position in the world.", 'local x, y, z = xmod.player.origin(id)')
fn("xmod.player.set_origin", "xmod.player.set_origin(id, x, y, z)", "Teleports the player.")
fn("xmod.player.velocity", "xmod.player.velocity(id) → x, y, z", "Speed vector.")
fn("xmod.player.set_velocity", "xmod.player.set_velocity(id, x, y, z)", "Changes the speed (e.g. a jump pad).", 'local vx, vy = xmod.player.velocity(id)\nxmod.player.set_velocity(id, vx, vy, 600)')
fn("xmod.player.view_angles", "xmod.player.view_angles(id) → pitch, yaw, roll", "Where the player looks.")
fn("xmod.player.ping", "xmod.player.ping(id) → ping, loss", "Ping in ms and packet loss.")
fn("xmod.player.kill", "xmod.player.kill(id)", "Kills the player (like slay).")
fn("xmod.player.kick", "xmod.player.kick(id [, reason])", "Kicks the player with an optional reason.", 'xmod.player.kick(id, "AFK")')
fn("xmod.player.give_item", 'xmod.player.give_item(id, "weapon_ak47") → bool', "Gives a weapon, item or ammo (weapon_*, item_*, ammo_*).", 'xmod.player.give_item(id, "weapon_deagle")\nxmod.player.give_item(id, "item_assaultsuit")')
fn("xmod.player.strip_weapons", "xmod.player.strip_weapons(id)", "Removes every weapon and item (give weapon_knife back yourself).")
fn("xmod.player.access", "xmod.player.access(id) → bitmask", "The player's admin flags.")
fn("xmod.player.has_access", 'xmod.player.has_access(id, "flags") → bool', "true if the player has ALL the given access letters (from users.ini).", 'if not xmod.player.has_access(id, "d") then return end')
fn("xmod.player.find", "xmod.player.find(key) → id, hits", "Finds a player by part of the name, #userid or SteamID. `hits == 1` means a unique match.")
fn("xmod.player.data", "xmod.player.data(id) → table", "A table just for your plugin and this player, cleared when they leave.", 'local d = xmod.player.data(id)\nd.kills = (d.kills or 0) + 1')
fn("xmod.player.infokey", "xmod.player.infokey(id, key) → string", "Reads a setinfo key (e.g. \"_pw\", \"model\").")

fn("xmod.ent.create", "xmod.ent.create(classname) → ent|0", "Creates an entity (0 if it failed). Set its model/origin/size, then `xmod.ent.spawn`.", 'local e = xmod.ent.create("info_target")\nxmod.ent.set_model(e, "models/w_backpack.mdl")\nxmod.ent.set_origin(e, x, y, z)')
fn("xmod.ent.remove", "xmod.ent.remove(ent)", "Deletes an entity (not players).")
fn("xmod.ent.valid", "xmod.ent.valid(ent) → bool", "true if the entity exists.")
fn("xmod.ent.classname", "xmod.ent.classname(ent) → string", "The entity's class (\"player\", \"weapon_ak47\", \"func_door\"...).")
fn("xmod.ent.find", 'xmod.ent.find(start, value [, field="classname"]) → ent|0', "Finds the next entity after `start` whose field equals value. Start with 0 and loop.", 'local e = xmod.ent.find(0, "func_breakable")\nwhile e > 0 do\n  -- ...\n  e = xmod.ent.find(e, "func_breakable")\nend')
fn("xmod.ent.find_sphere", "xmod.ent.find_sphere(x, y, z, radius) → {ents}", "All entities inside a sphere.")
fn("xmod.ent.get", "xmod.ent.get(ent, field) → value", "Reads an entity field (health, gravity, origin, model, owner...). Vectors return 3 numbers.", 'local g = xmod.ent.get(id, "gravity")')
fn("xmod.ent.set", "xmod.ent.set(ent, field, value [, y, z])", "Writes an entity field.", 'xmod.ent.set(id, "gravity", 0.5)\nxmod.ent.set(id, "rendermode", xmod.RENDER_TRANSALPHA)')
fn("xmod.ent.set_model", "xmod.ent.set_model(ent, path)", "Sets the model (precache it first in the `precache` event).")
fn("xmod.ent.set_origin", "xmod.ent.set_origin(ent, x, y, z)", "Moves the entity.")
fn("xmod.ent.set_size", "xmod.ent.set_size(ent, minx, miny, minz, maxx, maxy, maxz)", "Sets the bounding box.")
fn("xmod.ent.spawn", "xmod.ent.spawn(ent)", "Calls the entity's Spawn (after create + settings).")

fn("xmod.msg.chat", "xmod.msg.chat(id|0, text [, sender])", "Coloured chat message. id 0 = everybody. Colours: {g} green, {t} team, {y} default, {red} {blue} {grey}; also ^4 ^3 ^1 and !g !t !y.", 'xmod.msg.chat(0, "{g}[Server]{y} Round {t}" .. n .. "{y} started")')
fn("xmod.msg.print", 'xmod.msg.print(id|0, "console"|"center"|"chat", text)', "Prints a plain message in the console, the centre of the screen or the chat.", 'xmod.msg.print(id, "center", "Go go go!")')
fn("xmod.msg.hud", "xmod.msg.hud(id|0, text, {r, g, b, x, y, hold, fadein, fadeout, channel, effect})", "HUD message. x/y −1 = centred, hold = seconds on screen.", 'xmod.msg.hud(id, "LEVEL UP!", { r = 255, g = 200, b = 0, x = -1, y = 0.3, hold = 3 })')
fn("xmod.msg.fade", "xmod.msg.fade(id|0, seconds, hold, flags, r, g, b, a)", "Screen fade (flash, blind, damage effect).")
fn("xmod.msg.shake", "xmod.msg.shake(id|0, amplitude, seconds, frequency)", "Shakes the screen.")
fn("xmod.msg.block", "xmod.msg.block(name, true|false)", "Stops a user message from being sent at all.", 'xmod.msg.block("HostagePos", true)')
fn("xmod.msg.begin", "xmod.msg.begin(dest, name_or_id [, x, y, z [, ent]])", "Starts a raw message; write values with byte/short/long/coord/string/entity, then `finish()`.")

fn("xmod.cmd.say", "xmod.cmd.say(trigger, flags, fn(id, args) [, description])", "A chat command (\"/shop\"). flags = admin letters needed (\"\" = everybody). Return false to let the text also appear in chat.",
   'xmod.cmd.say("/hp", "", function(id, args)\n  xmod.msg.chat(id, "You have " .. xmod.player.health(id) .. " HP")\nend, "shows your HP")')
fn("xmod.cmd.client", "xmod.cmd.client(name, flags, fn(id, args) [, description])", "A console command typed by players.", 'xmod.cmd.client("say_hello", "", function(id, args) ... end)')
fn("xmod.cmd.server", "xmod.cmd.server(name, fn(args) [, description])", "A server console / rcon command.", 'xmod.cmd.server("my_reload", function(args) xmod.log("reloaded") end)')

fn("xmod.cvar.create", "xmod.cvar.create(name, default [, flags])", "Creates a cvar (does nothing if it already exists). Read it in the `config` event.", 'xmod.cvar.create("myplugin_bonus", "500")')
fn("xmod.cvar.get", "xmod.cvar.get(name) → string", "Value as text.")
fn("xmod.cvar.num", "xmod.cvar.num(name) → number", "Value as a number.", 'local bonus = xmod.cvar.num("myplugin_bonus")')
fn("xmod.cvar.int", "xmod.cvar.int(name) → integer", "Value as an integer.")
fn("xmod.cvar.set", "xmod.cvar.set(name, value)", "Changes a cvar.")
fn("xmod.cvar.watch", "xmod.cvar.watch(name, fn(name, old, new))", "Calls fn when the cvar changes.")

fn("xmod.timer.after", "xmod.timer.after(seconds, fn, ...) → timer_id", "Runs fn once after some seconds (like set_task). Extra args are passed to fn. Check the player is still connected inside!", 'xmod.timer.after(3, function(pid)\n  if xmod.player.connected(pid) then xmod.msg.chat(pid, "Hi!") end\nend, id)')
fn("xmod.timer.every", "xmod.timer.every(seconds, fn, ...) → timer_id", "Runs fn repeatedly. Return false from fn to stop it.", 'xmod.timer.every(60, function()\n  xmod.msg.chat(0, "{g}Visit our site!")\nend)')
fn("xmod.timer.times", "xmod.timer.times(count, seconds, fn, ...) → timer_id", "Runs fn `count` times.")
fn("xmod.timer.cancel", "xmod.timer.cancel(timer_id)", "Stops a timer.")

fn("xmod.vault.open", "xmod.vault.open(name) → vault", "Opens (or creates) a saved store, like nVault but values can be tables. Use v:get / v:set / v:incr / v:each / v:prune.",
   'local v = xmod.vault.open("ranks")\nv:set(xmod.player.steamid(id), { level = 7, xp = 1234 })\nlocal data = v:get(xmod.player.steamid(id), {})')
fn("xmod.kv.get", "xmod.kv.get(store, key [, default]) → string", "Simple string key-value storage.")
fn("xmod.kv.set", "xmod.kv.set(store, key, value)", "Saves a string value.")
fn("xmod.fs.read", "xmod.fs.read(path) → string|nil", "Reads a file under addons/xmod/ (configs, data).", 'local txt = xmod.fs.read("configs/myplugin.txt")')
fn("xmod.fs.write", "xmod.fs.write(path, text [, append])", "Writes a file (only inside data/ and configs/).")
fn("xmod.precache.model", "xmod.precache.model(path) → index", "Precaches a model. Only inside xmod.on(\"precache\"). A missing file returns 0 instead of crashing.", 'xmod.on("precache", function()\n  xmod.precache.model("models/myplugin/crate.mdl")\nend)')
fn("xmod.precache.sound", "xmod.precache.sound(path) → index", "Precaches a sound (path below sound/). Only inside the precache event.")
fn("xmod.precache.generic", "xmod.precache.generic(path) → index", "Precaches any file so clients download it.")
fn("xmod.sound.emit", "xmod.sound.emit(ent, channel, sample [, volume, attenuation, flags, pitch])", "Plays a sound from an entity.", 'xmod.sound.emit(id, xmod.sound.CHAN_ITEM, "items/gunpickup2.wav")')
fn("xmod.trace.line", "xmod.trace.line(x1, y1, z1, x2, y2, z2 [, flags [, ignore]]) → result", "Traces a line; result has fraction, ent, x, y, z, nx, ny, nz.")
fn("xmod.hook.set_arg", "xmod.hook.set_arg(n, value)", "In a Ham / ReAPI / Codex pre-hook: changes argument n (1 = first after `this`).", 'xmod.on("ham:takedamage:player", function(victim, inflictor, attacker, dmg, bits)\n  xmod.hook.set_arg(3, dmg * 2)\nend)')
fn("xmod.reapi.available", "xmod.reapi.available() → bool", "true when ReGameDLL is loaded (reapi:* events work).")
fn("xmod.ext.available", 'xmod.ext.available(name) → bool', "true if an extension (query, codex, mc, physics, bot) is loaded.", 'if xmod.ext.available("query") then ... end')

# ---------------------------------------------------------------- Nexus (server)
P = "nexus"
fn("N.has", "N.has(id) → bool", "true if the player has the Nexus client ready.", pkg=P)
fn("N.on_ready", "N.on_ready(fn(id, info))", "Runs when a player's Nexus client is ready (every map). Build your HUD here.", 'N.on_ready(function(id)\n  N.text(id, "hud.hello", { text = "Hello!", x = 0.5, y = 0.1, anchor = "top", color = "gold" })\nend)', pkg=P)
fn("N.text", "N.text(id, name, props)", "Creates/updates a text element. Props: text, x, y, px, py, anchor, color, scale, shadow, outline, layer, markup...", 'N.text(id, "hud.lvl", { anchor = "bottomleft", px = 20, py = -40, text = "Level 1", color = "gold", shadow = true })', pkg=P)
fn("N.rect", "N.rect(id, name, props)", "Creates/updates a rectangle (pw/ph or w/h size, color, outline + color2 border).", 'N.rect(id, "hud.bg", { anchor = "bottomleft", px = 10, py = -10, pw = 220, ph = 40, color = {0, 0, 0, 160} })', pkg=P)
fn("N.bar", "N.bar(id, name, props)", "Creates/updates a progress bar (value 0..1, color, color2 = track).", 'N.bar(id, "hud.xp", { anchor = "bottomleft", px = 20, py = -20, pw = 200, ph = 6, value = 0.4, color = "#4CE06A" })', pkg=P)
fn("N.image", "N.image(id, name, props)", "Creates/updates an image (png/tga/bmp/jpg under the game folder).", pkg=P)
fn("N.set", "N.set(id, name, props)", "Changes only the given properties of an element.", 'N.set(id, "hud.lvl", { text = "Level " .. lvl })', pkg=P)
fn("N.anim", "N.anim(id, name, {prop = value, time, ease})", "Animates properties smoothly on the client (move, fade, scale, bar value).", 'N.anim(id, "hud.xp", { value = 0.8, time = 0.4 })', pkg=P)
fn("N.remove", "N.remove(id, name)", "Deletes an element.", pkg=P)
fn("N.clear", "N.clear(id [, group])", "Deletes all elements (or one group).", pkg=P)
fn("N.menu", "N.menu(id, {title, items, on_select, cursor})", "A mouse menu; players without Nexus get a classic menu with the same callback.", 'N.menu(id, { title = "Shop", cursor = true,\n  items = { {"AK-47", "ak"}, {"Armor", "armor"} },\n  on_select = function(p, label, value) ... end })', pkg=P)
fn("N.toast", "N.toast(id, text [, {time=3, color, y, scale, markup, box}])", "A message that slides in and fades out.", 'N.toast(id, "Achievement unlocked!")', pkg=P)
fn("N.float_text", "N.float_text(id, {x, y, z}, text [, {color, time=1, rise=40, scale, maxdist}])", "Text that rises and fades at a world position (damage numbers).", pkg=P)
fn("N.bind", "N.bind(id, key, fn(id, keynum, down) [, block])", "Reacts to a key without the player binding it (F1-F12, letters, MOUSE4...).", 'N.bind(id, "F3", function(p, k, down) if down then N.toast(p, "F3!") end end, true)', pkg=P)
fn("N.cursor", "N.cursor(id, on)", "Shows / hides the mouse cursor (for clickable elements).", pkg=P)
fn("N.shape", "N.shape(id|0, name, {type, ...})", "3D lines, boxes, circles, cylinders in the world (zones, lasers, markers).", 'N.shape(0, "zone", { type = "circle", center = {x, y, z}, radius = 150, color = {255, 60, 40, 200}, pulse = true, life = 10 })', pkg=P)
fn("N.light", "N.light(id, name, {pos | ent, offset, radius=200, color, life})", "A coloured dynamic light.", pkg=P)
fn("N.fov", "N.fov(id, fov [, seconds=0.25])", "Smooth zoom; N.fov(id, 0) restores.", pkg=P)
fn("N.shake", "N.shake(id [, degrees=2, frequency=12, seconds=0.8])", "Camera shake.", pkg=P)
fn("N.glow", "N.glow(viewer, ent [, color [, thickness=20]])", "A glowing outline around an entity, seen only by this player; N.glow(viewer, ent) removes it.", pkg=P)
fn("N.music", "N.music(id, path [, loop])", "Plays MP3 music for one player; N.music(id) stops it.", pkg=P)
fn("N.open_url", "N.open_url(id, url)", "Asks the player to open an https link (they must confirm).", pkg=P)
fn("N.lua.file", "N.lua.file(name, path) → slot", "Sends a client script from addons/xmod/client/<path> to every Nexus player; it runs on their PC.", 'N.lua.file("myhud", "myplugin/hud.lua")', pkg=P)
fn("N.lua.add", "N.lua.add(name, source) → slot", "Sends Lua source code as a client script.", pkg=P)
fn("N.lua.lib", 'N.lua.lib("ui") → slot', "Sends a shipped client library (e.g. ui: windows, buttons, lists).", pkg=P)
fn("N.lua.send", "N.lua.send(id|0, name, value) → count", "Sends a value to client scripts (received with nx.receive).", 'N.lua.send(id, "hp", xmod.player.health(id))', pkg=P)
fn("N.lua.on", "N.lua.on(name, fn(id, value))", "Receives values a client script sent with nx.send. Validate everything!", 'N.lua.on("buy", function(id, item)\n  if xmod.player.money(id) >= 1000 then ... end\nend)', pkg=P)

# ---------------------------------------------------------------- NexusScript (client)
P = "nexusscript"
fn("nx.on", "nx.on(event, fn)", "Client events: frame(dt), draw(w, h), draw3d(), resize, key(k, down, binding), char, mouse(btn, down, x, y), unload.", 'nx.on("draw", function(w, h)\n  draw.text(20, 20, "Hello from the client!")\nend)', pkg=P)
fn("nx.receive", "nx.receive(name, fn(value))", "Receives values the server sends with N.lua.send.", 'nx.receive("hp", function(v) hp = v end)', pkg=P)
fn("nx.send", "nx.send(name, value) → bool", "Sends a value to the server (N.lua.on). Rate limited: 20/s, 4 KB/s.", pkg=P)
fn("nx.timer", "nx.timer(seconds, fn) → id", "Runs fn once later.", pkg=P)
fn("nx.every", "nx.every(seconds, fn) → id", "Runs fn repeatedly.", pkg=P)
fn("nx.time", "nx.time() → seconds", "High-resolution time.", pkg=P)
fn("nx.screen", "nx.screen() → w, h, unit", "Screen size.", pkg=P)
fn("draw.rect", "draw.rect(x, y, w, h, colour)", "Filled rectangle (only inside nx.on(\"draw\")).", 'draw.rect(20, 20, 200, 30, {0, 0, 0, 160})', pkg=P)
fn("draw.rounded", "draw.rounded(x, y, w, h, radius, colour)", "Rectangle with rounded corners.", pkg=P)
fn("draw.outline", "draw.outline(x, y, w, h, colour [, thickness])", "Rectangle border.", pkg=P)
fn("draw.gradient", "draw.gradient(x, y, w, h, colour1, colour2 [, horizontal])", "Gradient rectangle.", pkg=P)
fn("draw.circle", "draw.circle(x, y, r, colour [, {fill, width, segments, from, to}])", "Circle or arc.", pkg=P)
fn("draw.line", "draw.line(x1, y1, x2, y2, colour [, width])", "Line.", pkg=P)
fn("draw.text", "draw.text(x, y, text [, {size, color, align, valign, shadow, outline}])", "Text. align: left/center/right; valign: top/middle/bottom.", 'draw.text(w / 2, 40, "Round 3", { size = 22, align = "center", shadow = true })', pkg=P)
fn("draw.text_size", "draw.text_size(text [, size [, markup]]) → w, h", "Measures text.", pkg=P)
fn("draw.image", "draw.image(path, x, y [, w, h [, {color, angle, additive}]])", "Draws an image.", pkg=P)
fn("draw3d.line", "draw3d.line(a, b, colour [, width])", "A line in the world (only inside nx.on(\"draw3d\")).", pkg=P)
fn("draw3d.box", "draw3d.box(mins, maxs, colour [, {fill, xray, width}])", "A box in the world.", pkg=P)
fn("view.w2s", "view.w2s(x, y, z) → sx, sy | nil", "World position to screen position (nil if behind you).", pkg=P)
fn("storage.get", "storage.get(key) → value", "Reads a value saved on the player's PC for this server.", pkg=P)
fn("storage.set", "storage.set(key, value)", "Saves a value on the player's PC (64 KB per server).", pkg=P)

# ---------------------------------------------------------------- Codex
P = "codex"
fn("cx.ready", "cx.ready(fn)", "Runs fn when Codex is ready (now, or when the map starts). Put every Codex call inside.", 'local cx = require("codex")\ncx.ready(function()\n  cx.define({ ... })\nend)', pkg=P)
fn("cx.define", "cx.define({ Name = {conv, this, args, ret, vindex|symbol|sig|xref ...} })", "Defines native functions by name (several at once).", 'cx.define({ Player_Jump = { conv = "thiscall", this = "entity", vindex = 76, args = {}, ret = "void" } })', pkg=P)
fn("cx.hook", "cx.hook(name [, {class = \"player\"}])", "Hooks a defined function; handle it with xmod.on(\"codex:<name>\", fn). With class = vtable hook.", 'cx.hook("Player_Jump", { class = "player" })\nxmod.on("codex:Player_Jump", function(id) ... end)', pkg=P)
fn("cx.try", "cx.try(name, ...) → ok, result|err", "Calls a native function safely (a crash becomes an error).", 'local ok, err = cx.try("Player_RoundRespawn", id)', pkg=P)
fn("cx.field", "cx.field(id, \"m_name\" [, index]) → value", "Reads any ReGameDLL member variable by name, on Linux and Windows (1,805 fields).", 'local team = cx.field(id, "m_iTeam")\nlocal kit = cx.field(id, "m_bHasDefuser")', pkg=P)
fn("cx.set_field", "cx.set_field(id, \"m_name\", value [, index])", "Writes a member variable by name.", 'cx.set_field(id, "m_iAccount", 16000)', pkg=P)
fn("cx.field_info", "cx.field_info(id|class, name) → info", "Class, type and Linux/Windows offset of a field.", pkg=P)
fn("cx.field_list", "cx.field_list(class|id) → {fields}", "Every field of a class (inherited first).", pkg=P)
fn("cx.class_of", "cx.class_of(id) → \"CBasePlayer\"", "C++ class of an entity.", pkg=P)
fn("codex.func", "codex.func{ name, module, conv, this, args, ret, symbol|sig|xref|vindex }", "Defines one native function.", 'xmod.codex.func{ name = "GR_CheckWin", module = "game", conv = "thiscall", this = "ptr", vindex = 67, ret = "void" }', pkg=P)
fn("codex.call", "codex.call(name, ...) → result", "Calls a defined native function.", pkg=P)
fn("codex.hook", "codex.hook(name [, opts])", "Hooks a defined native function.", pkg=P)

# ---------------------------------------------------------------- ModCreator
P = "mc"
fn("MC.teams.define", "MC.teams.define { {key, name, cs, color}, ... }", "Your own teams on top of the CS teams (cs = 1 T or 2 CT).", pkg=P)
fn("MC.npc.register", "MC.npc.register(name, {model, team, health, speed, attack, reward})", "Defines an NPC type.", pkg=P)
fn("MC.npc.spawn", "MC.npc.spawn(name, x, y, z [, yaw]) → ent", "Spawns an NPC.", pkg=P)
fn("MC.round.on", 'MC.round.on("new"|"start"|"end", fn)', "Round events.", pkg=P)
fn("MC.round.win_check", "MC.round.win_check(fn() → team_key|nil)", "Your own round win rule.", pkg=P)
fn("MC.weapons.register", "MC.weapons.register(name, {base, name, v_model, p_model, w_model, damage, clip, ammo, rate, sound, cost})", "A custom weapon (WeaponMod style).", pkg=P)
fn("MC.spawns.random", 'MC.spawns.random("t"|"ct") → x, y, z, yaw', "A random spawn point.", pkg=P)

# ---------------------------------------------------------------- physics
P = "physics"
fn("P.prop", "P.prop(model, {x, y, z} [, {mass, ...}]) → body", "A physics object from a .mdl (box fitted to the model). Precache the model with P.want first.", 'local b = P.prop("models/w_backpack.mdl", { x, y, z + 30 }, { mass = 15 })\nb:push(0, 0, 300)', pkg=P)
fn("P.want", "P.want(model)", "Precaches a model you will spawn (call at the top level of your plugin).", pkg=P)
fn("P.aim", "P.aim(id, distance) → hit|nil", "What the player looks at (hit.pos, hit.body...).", pkg=P)
fn("P.gravgun", "P.gravgun([opts])", "Enables the gravity gun (knife: right click grab, left click throw).", pkg=P)
fn("P.on", 'P.on(event, fn)', 'Physics events ("ready" every map, contacts...).', pkg=P)
fn("P.from_entity", "P.from_entity(ent, opts) → body", "Turns a brush entity of the map (func_breakable...) into a physics object.", pkg=P)

# ---------------------------------------------------------------- query
P = "query"
fn("xmod.query.open", "xmod.query.open(profile, fn(err, db))", "Opens a database profile from configs/query.ini ([db:NAME]). Async.", 'xmod.query.open("main", function(err, db)\n  if err then return xmod.error(err) end\n  -- use db\nend)', pkg=P)
fn("xmod.query.exec", "xmod.query.exec(db, sql [, {params}], fn(err, res))", "Runs SQL with ? placeholders (safe). res.rows[1].column, res.affected, res.insert_id.", 'xmod.query.exec(db, "SELECT points FROM pts WHERE steamid = ?", { xmod.player.steamid(id) }, function(err, res)\n  if err then return end\n  local pts = res.rows[1] and res.rows[1].points or 0\nend)', pkg=P)
fn("xmod.query.http_get", "xmod.query.http_get(url [, {timeout, headers}], fn(err, res))", "HTTP(S) GET; res.status, res.body, res.headers.", 'xmod.query.http_get("https://example.com/motd.txt", { timeout = 5 }, function(err, r)\n  if not err and r.status == 200 then xmod.log(r.body) end\nend)', pkg=P)
fn("xmod.query.http_post", "xmod.query.http_post(url, body [, opts], fn(err, res))", "HTTP(S) POST.", pkg=P)

NS = {
    "xmod": "The xmod API: everything a plugin can do on the server.",
    "xmod.player": "Players: name, team, health, money, position, kick, give items...",
    "xmod.ent": "Entities: create, find, read and write fields.",
    "xmod.msg": "Messages: coloured chat, HUD, centre print, screen fade/shake, raw user messages.",
    "xmod.cmd": "Commands: chat (/shop), console and server commands.",
    "xmod.cvar": "Cvars: create, read, change, watch.",
    "xmod.timer": "Timers: after / every / times (like set_task).",
    "xmod.vault": "Saved data with tables (nVault replacement).",
    "xmod.kv": "Simple string key-value storage.",
    "xmod.fs": "Read/write files in addons/xmod/data and configs.",
    "xmod.precache": "Precache models, sounds and files (only in the precache event).",
    "xmod.trace": "Trace lines and hulls in the world.",
    "xmod.query": "Async SQL (SQLite/MySQL), HTTP(S), TCP, UDP, DNS (xmod_query extension).",
    "xmod.codex": "Codex: call / hook / patch native game functions.",
    "xmod.mc": "ModCreator native layer (use MC = require(\"modcreator\")).",
    "xmod.physics": "xmod_physics native layer (use P = require(\"physics\")).",
    "xmod.bot": "xbots extension: bot control and navigation.",
    "xmod.nexus": "Nexus raw API (use N = require(\"nexus\")).",
    "N": "Nexus: HUDs, mouse menus, 3D shapes, lights, camera, client scripts.",
    "N.lua": "NexusScript: send Lua scripts that run on the player's PC.",
    "cx": "Codex helper library: require(\"codex\").",
    "MC": "ModCreator: whole mods (teams, NPCs, rounds, objectives, weapons).",
    "P": "Physics library: require(\"physics\").",
    "nx": "NexusScript client core (runs on the player's PC).",
    "draw": "NexusScript 2D drawing (inside nx.on(\"draw\")).",
    "draw3d": "NexusScript 3D drawing (inside nx.on(\"draw3d\")).",
}

MESSAGES = ["AmmoPickup", "AmmoX", "ArmorType", "BarTime", "BarTime2", "Battery", "BombDrop", "BombPickup", "BotProgress", "BotVoice",
    "Brass", "BuyClose", "ClCorpse", "Crosshair", "CurWeapon", "CZCareer", "CZCareerHUD", "Damage", "DeathMsg", "Fog", "ForceCam",
    "Geiger", "HideWeapon", "HLTV", "HostageK", "HostagePos", "InitHUD", "ItemPickup", "ItemStatus", "Location", "Money", "MOTD",
    "NVGToggle", "ReceiveW", "ReqState", "ResetHUD", "RoundTime", "SayText", "ScoreAttrib", "ScoreInfo", "ScreenFade", "ScreenShake",
    "SecAmmoVal", "SendAudio", "ServerName", "SetFOV", "ShadowIdx", "ShowMenu", "ShowTimer", "SpecHealth", "SpecHealth2", "Spectator",
    "StatusIcon", "StatusText", "StatusValue", "TaskTime", "TeamInfo", "TeamScore", "TextMsg", "Train", "TutorClose", "TutorLine",
    "TutorState", "TutorText", "VGUIMenu", "ViewMode", "VoiceMask", "WeaponList", "WeapPickup"]
CLASSNAMES = ["player", "worldspawn", "info_target", "info_player_start", "info_player_deathmatch", "weaponbox", "armoury_entity",
    "grenade", "hostage_entity", "func_door", "func_door_rotating", "func_breakable", "func_wall", "func_button", "func_bomb_target",
    "func_buyzone", "func_hostage_rescue", "func_vehicle", "func_tracktrain", "trigger_hurt", "trigger_multiple", "trigger_push",
    "env_sprite", "env_beam", "env_explosion", "ambient_generic", "light", "weapon_knife", "weapon_glock18", "weapon_usp",
    "weapon_p228", "weapon_deagle", "weapon_elite", "weapon_fiveseven", "weapon_m3", "weapon_xm1014", "weapon_mac10", "weapon_tmp",
    "weapon_mp5navy", "weapon_ump45", "weapon_p90", "weapon_galil", "weapon_famas", "weapon_ak47", "weapon_m4a1", "weapon_sg552",
    "weapon_aug", "weapon_scout", "weapon_awp", "weapon_g3sg1", "weapon_sg550", "weapon_m249", "weapon_hegrenade", "weapon_flashbang",
    "weapon_smokegrenade", "weapon_c4", "weapon_shield", "item_kevlar", "item_assaultsuit", "item_thighpack", "item_longjump",
    "item_battery", "item_healthkit"]
LIBS = {
    "util": {"alias": "U", "doc": "Helpers: targets (@all @t @ct), admin commands (U.cmd adds amx_ + xmod_), activity, logging."},
    "menu": {"alias": "menu", "doc": "Paged menus: require(\"menu\").show(id, {title, items, on_select})."},
    "vote": {"alias": "vote", "doc": "Votes with options and results."},
    "json": {"alias": "json", "doc": "json.encode(table) / json.decode(text)."},
    "query": {"alias": "Q", "doc": "Friendly wrapper over xmod.query."},
    "nexus": {"alias": "N", "doc": "Nexus: HUDs, menus, effects, client scripts."},
    "metalog": {"alias": "ML", "doc": "Debug + logging to Markdown files in data/logs/."},
    "translator": {"alias": "T", "doc": "Multi-language texts in the AMXX dictionary format (say /lang)."},
    "codex": {"alias": "cx", "doc": "Codex helpers: define, hook, try, field..."},
    "modcreator": {"alias": "MC", "doc": "ModCreator: whole mods in Lua."},
    "physics": {"alias": "P", "doc": "xmod_physics: objects, joints, cars, gravity gun."},
}
EVENTS = [
    {"name": "codex:<Name>", "args": "args of the native function", "doc": "A function hooked with cx.hook / codex.hook (pre). Add :post for after.", "pkg": "codex"},
    {"name": "nexus_ready", "args": "id, info", "doc": "The player's Nexus client is ready.", "pkg": "nexus"},
    {"name": "nexus_lua_msg", "args": "id, name, value", "doc": "A client script sent a value (nx.send).", "pkg": "nexus"},
]
json.dump({"functions": F, "namespaces": NS, "messages": MESSAGES, "classnames": CLASSNAMES, "libraries": LIBS, "events": EVENTS},
          open(os.path.join(os.path.dirname(__file__), "curated.json"), "w"), indent=1, ensure_ascii=False)
print(len(F), "curated functions")

# ---------------------------------------------------------------- libraries (util, menu, vote, json, query helper)
LIBF = [
 ("T.load", "T.load(name [, file]) → dictionary", "Loads lang/<name>.txt (AMXX dictionary format). Use the result: tr(id, KEY, ...) gives the text in the player's language, tr:chat(id|0, KEY, ...) sends it.", 'local T = require("translator")\nlocal tr = T.load("myplugin")\ntr:chat(id, "WELCOME", xmod.player.name(id))'),
 ("T.lang", "T.lang(id) → code", "The language code of a player (\"en\", \"ro\"...).", None),
 ("T.set_lang", "T.set_lang(id, code [, save = true]) → bool", "Changes a player's language (fires the lang_changed event).", None),
 ("T.menu", "T.menu(id)", "Opens the language menu for a player (same as say /lang).", None),
 ("T.t", "T.t(id, key, ...) → text", "Looks a key up in every dictionary (common first).", None),
 ("U.cmd", "U.cmd(name, flags, fn(id, args), description)", "Registers an admin command as xmod_<name> and amx_<name> (client + server console). id = 0 for the server console.", 'U.cmd("hp", "e", function(id, args)\n  local list = U.target(id, args[1], { multi = true })\n  ...\nend, "<target> <hp> - set HP")'),
 ("U.target", "U.target(caller, arg [, {multi, alive, dead, nobots, self}]) → list | nil, err", "Finds target players from text (name part, #userid, STEAM_, @all @t @ct @alive @dead @bots @me). Respects immunity.", None),
 ("U.target1", "U.target1(caller, arg [, opts]) → id | nil, err", "Like U.target but exactly one player.", None),
 ("U.reply", "U.reply(id, text)", "Replies in the console of the caller (or the server console for id 0).", None),
 ("U.say", "U.say(text)", "Chat message to everybody.", None),
 ("U.activity", "U.activity(admin, text)", "Shows an admin action (respects xmod_show_activity).", None),
 ("U.split", "U.split(s, sep) → {parts}", "Splits a string.", None), ("U.trim", "U.trim(s) → string", "Removes spaces at both ends.", None),
 ("U.clamp", "U.clamp(v, lo, hi) → number", "Limits a number.", None), ("U.fmt_time", "U.fmt_time(seconds) → \"m:ss\"", "Formats a time.", None),
 ("U.each_player", "U.each_player(fn(id))", "Calls fn for every in-game player.", None), ("U.count_humans", "U.count_humans() → int", "Number of human players.", None),
 ("U.is_admin", "U.is_admin(id) → bool", "true for admins.", None), ("U.timeleft", "U.timeleft() → seconds|nil", "Time left on the map.", None),
 ("menu.show", "menu.show(id, {title, items = {{\"Label\", value}, ...}, on_select = fn(id, label, value), timeout})", "A paged menu (7 items per page, 8 next, 9 back, 0 exit).", 'local menu = require("menu")\nmenu.show(id, { title = "Shop",\n  items = { {"Health (+50)", "hp"}, {"Armor", "armor"} },\n  on_select = function(id, label, value) ... end })'),
 ("menu.close", "menu.close(id)", "Closes the menu.", None), ("menu.is_open", "menu.is_open(id) → bool", "true while a menu is open.", None),
 ("vote.start", "vote.start{title, options = {...}, time = 15, voters = fn(id), on_done = fn(winner, counts, total)} → true | false, reason", "Starts a vote.", None),
 ("vote.running", "vote.running() → bool", "A vote is in progress.", None),
 ("json.encode", "json.encode(value [, pretty]) → string", "Table to JSON text.", None), ("json.decode", "json.decode(text) → value | nil, err", "JSON text to a table.", None),
]
for name, sig, doc, ex in LIBF:
    fn(name, sig, doc, ex, pkg="lib")
data = json.load(open(os.path.join(os.path.dirname(__file__), "curated.json")))
data["functions"].update({k: v for k, v in F.items()})
data["libraries"]["util"]["alias"] = "U"
json.dump(data, open(os.path.join(os.path.dirname(__file__), "curated.json"), "w"), indent=1, ensure_ascii=False)
print(len(F), "curated functions (with libraries)")
