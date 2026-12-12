// xmod Studio — templates and ready-made examples. {NAME} = the plugin name the user typed.
const TEMPLATES = [
  {
    id: "empty", tag: "start", icon: "📄",
    title: { en: "Empty plugin", ro: "Plugin gol" },
    desc: { en: "The smallest correct plugin: name, a cvar, the config event.", ro: "Cel mai mic plugin corect: nume, un cvar, evenimentul config." },
    files: { "{NAME}.lua": `-- {NAME}.lua
xmod.register("{NAME}", "1.0", "me")

xmod.cvar.create("{NAME}_enabled", "1")

xmod.on("config", function()
  -- runs on every map after xmod.cfg: read your cvars here
  if xmod.cvar.int("{NAME}_enabled") == 0 then return end
  xmod.log("{NAME} is ready on " .. xmod.map())
end)
` },
  },
  {
    id: "chatcmd", tag: "start", icon: "💬",
    title: { en: "Chat command", ro: "Comandă de chat" },
    desc: { en: "say /hp shows your health, say /heal gives 100 HP to admins.", ro: "say /hp îți arată viața, say /heal dă 100 HP adminilor." },
    files: { "{NAME}.lua": `-- {NAME}.lua - chat commands
xmod.register("{NAME}", "1.0", "me")

-- everybody: /hp
xmod.cmd.say("/hp", "", function(id, args)
  xmod.msg.chat(id, "{g}[HP]{y} You have {t}" .. xmod.player.health(id) .. "{y} HP and {t}" .. xmod.player.armor(id) .. "{y} armor")
end, "shows your HP")

-- admins with the "e" flag: /heal
xmod.cmd.say("/heal", "e", function(id, args)
  if not xmod.player.alive(id) then
    return xmod.msg.chat(id, "{red}You must be alive.")
  end
  xmod.player.set_health(id, 100)
  xmod.msg.chat(0, "{g}" .. xmod.player.name(id) .. "{y} healed himself.")
end, "heals you (admin)")
` },
  },
  {
    id: "welcome", tag: "start", icon: "👋",
    title: { en: "Welcome message + ads", ro: "Mesaj de bun venit + reclame" },
    desc: { en: "Greets players 3 s after they join and shows a message every 2 minutes.", ro: "Salută jucătorii la 3 secunde după ce intră și arată un mesaj la 2 minute." },
    files: { "{NAME}.lua": `-- {NAME}.lua - welcome message and server ads
xmod.register("{NAME}", "1.0", "me")

local ADS = {
  "{g}[Server]{y} Type {t}/hp{y} to see your health.",
  "{g}[Server]{y} Visit our forum!",
  "{g}[Server]{y} Respect the other players.",
}

xmod.on("client_putinserver", function(id)
  if xmod.player.is_bot(id) then return end
  xmod.timer.after(3, function(pid)
    if not xmod.player.connected(pid) then return end      -- he may have left already
    xmod.msg.chat(pid, "{g}Welcome{y}, {t}" .. xmod.player.name(pid) .. "{y}! Have fun on " .. xmod.map())
  end, id)
end)

local n = 0
xmod.timer.every(120, function()
  n = n % #ADS + 1
  xmod.msg.chat(0, ADS[n])
end)
` },
  },
  {
    id: "admincmd", tag: "admin", icon: "🛡️",
    title: { en: "Admin command with targets", ro: "Comandă de admin cu ținte" },
    desc: { en: "amx_sethp <target> <hp> with @all @t @ct, immunity and activity messages.", ro: "amx_sethp <țintă> <hp> cu @all @t @ct, imunitate și mesaje de activitate." },
    files: { "{NAME}.lua": `-- {NAME}.lua - admin command: xmod_sethp / amx_sethp <target> <hp>
xmod.register("{NAME}", "1.0", "me")
local U = require("util")

U.cmd("sethp", "e", function(id, args)
  if not args[2] then
    return U.reply(id, "Usage: amx_sethp <name | #userid | @all | @t | @ct> <hp>")
  end
  local hp = tonumber(args[2])
  if not hp or hp < 1 then return U.reply(id, "HP must be a number above 0") end

  local list, err = U.target(id, args[1], { multi = true, alive = true })
  if not list then return U.reply(id, err) end

  for _, target in ipairs(list) do
    xmod.player.set_health(target, hp)
  end
  U.activity(id, "set the HP of " .. #list .. " player(s) to " .. hp)
end, "<target> <hp> - sets health")
` },
  },
  {
    id: "menu", tag: "menu", icon: "📋",
    title: { en: "Shop menu", ro: "Meniu de magazin" },
    desc: { en: "say /shop opens a menu; items cost money. Works with Nexus mouse menus too.", ro: "say /shop deschide un meniu; obiectele costă bani. Merge și cu meniurile cu mouse din Nexus." },
    files: { "{NAME}.lua": `-- {NAME}.lua - a simple shop
xmod.register("{NAME}", "1.0", "me")
local menu = require("menu")

local ITEMS = {
  { name = "Health +50",   cost = 1500, give = function(id) xmod.player.set_health(id, xmod.player.health(id) + 50) end },
  { name = "Armor 100",    cost = 1000, give = function(id) xmod.player.give_item(id, "item_assaultsuit") end },
  { name = "Deagle",       cost = 700,  give = function(id) xmod.player.give_item(id, "weapon_deagle") end },
  { name = "HE grenade",   cost = 300,  give = function(id) xmod.player.give_item(id, "weapon_hegrenade") end },
}

local function open_shop(id)
  local items = {}
  for i, it in ipairs(ITEMS) do
    items[#items + 1] = { it.name .. "  \\\\y$" .. it.cost, i }
  end
  menu.show(id, { title = "Shop - you have $" .. xmod.player.money(id), items = items,
    on_select = function(pid, label, index)
      local it = ITEMS[index]
      if not xmod.player.alive(pid) then return xmod.msg.chat(pid, "{red}Only alive players can buy.") end
      if xmod.player.money(pid) < it.cost then return xmod.msg.chat(pid, "{red}Not enough money.") end
      xmod.player.set_money(pid, xmod.player.money(pid) - it.cost)
      it.give(pid)
      xmod.msg.chat(pid, "{g}[Shop]{y} You bought {t}" .. it.name)
    end })
end

xmod.cmd.say("/shop", "", function(id) open_shop(id) end, "opens the shop")
` },
  },
  {
    id: "ranks", tag: "data", icon: "🏆",
    title: { en: "Levels & XP (saved)", ro: "Nivele și XP (salvate)" },
    desc: { en: "XP for kills, levels, saved by SteamID with xmod.vault. say /level.", ro: "XP pe kill, nivele, salvate pe SteamID cu xmod.vault. say /level." },
    files: { "{NAME}.lua": `-- {NAME}.lua - levels and XP, saved with xmod.vault
xmod.register("{NAME}", "1.0", "me")

local vault = xmod.vault.open("{NAME}")
local XP_PER_KILL, XP_PER_HS = 10, 5
local function needed(level) return 50 + level * 25 end

local function load(id)
  local d = xmod.player.data(id)
  d.rank = vault:get(xmod.player.steamid(id), { level = 1, xp = 0 })
  return d.rank
end
local function rank(id) return xmod.player.data(id).rank or load(id) end
local function save(id) if xmod.player.connected(id) then vault:set(xmod.player.steamid(id), rank(id)) end end

xmod.on("client_putinserver", load)
xmod.on("client_disconnect", save)

-- DeathMsg args: { killer, victim, headshot, weapon }
xmod.on("message:DeathMsg", function(name, dest, ent, a)
  local killer, victim, hs = a[1], a[2], a[3]
  if killer < 1 or killer == victim or not xmod.player.connected(killer) then return end
  local r = rank(killer)
  r.xp = r.xp + XP_PER_KILL + (hs == 1 and XP_PER_HS or 0)
  while r.xp >= needed(r.level) do
    r.xp = r.xp - needed(r.level)
    r.level = r.level + 1
    xmod.msg.chat(0, "{g}" .. xmod.player.name(killer) .. "{y} reached level {t}" .. r.level .. "{y}!")
  end
end)

xmod.cmd.say("/level", "", function(id)
  local r = rank(id)
  xmod.msg.chat(id, ("{g}[Level]{y} Level {t}%d{y}, XP {t}%d/%d"):format(r.level, r.xp, needed(r.level)))
end, "shows your level")

xmod.on("map_end", function() for _, id in ipairs(xmod.player.all()) do save(id) end end)
` },
  },
  {
    id: "ham", tag: "hooks", icon: "🪝",
    title: { en: "Damage hook (Ham)", ro: "Hook pe damage (Ham)" },
    desc: { en: "Headshot-only knife bonus, no fall damage, damage numbers in chat.", ro: "Bonus la cuțit, fără damage la cădere, damage afișat în chat." },
    files: { "{NAME}.lua": `-- {NAME}.lua - change damage with a Ham hook
xmod.register("{NAME}", "1.0", "me")

local DMG_FALL = 32
xmod.cvar.create("{NAME}_knife_mult", "2.0")

-- pre hook: runs BEFORE the damage is applied; arg 3 = damage, arg 4 = damage bits
xmod.on("ham:takedamage:player", function(victim, inflictor, attacker, damage, bits)
  if bits & DMG_FALL ~= 0 then
    return xmod.HC_SUPERCEDE, 0                     -- no fall damage at all
  end
  if attacker >= 1 and attacker <= xmod.maxplayers() and attacker == inflictor then
    -- weapon in hand: knife?
    if xmod.ent.get(attacker, "weaponmodel"):find("knife") then
      xmod.hook.set_arg(3, damage * xmod.cvar.num("{NAME}_knife_mult"))
    end
  end
end)

-- post hook: runs AFTER, the last argument is the return value
xmod.on("ham:takedamage:player:post", function(victim, inflictor, attacker, damage, bits)
  if attacker >= 1 and attacker <= xmod.maxplayers() and attacker ~= victim then
    xmod.msg.print(attacker, "center", ("-%d"):format(math.floor(damage)))
  end
end)
` },
  },
  {
    id: "nexushud", tag: "nexus", icon: "🖥️",
    title: { en: "HUD with Nexus", ro: "HUD cu Nexus" },
    desc: { en: "A modern HUD box with level text and an animated XP bar (players with Nexus).", ro: "Un HUD modern cu text și bară de XP animată (jucătorii cu Nexus)." },
    files: { "{NAME}.lua": `-- {NAME}.lua - a Nexus HUD (players without Nexus simply don't see it)
xmod.register("{NAME}", "1.0", "me")
local N = require("nexus")

N.on_ready(function(id)
  N.rect(id, "{NAME}.bg",  { anchor = "bottomleft", px = 16, py = -16, pw = 230, ph = 46, color = {10, 14, 24, 170}, color2 = "gold", outline = true })
  N.text(id, "{NAME}.lvl", { anchor = "bottomleft", px = 28, py = -46, text = "Level 1", color = "gold", shadow = true, layer = 1 })
  N.bar(id,  "{NAME}.xp",  { anchor = "bottomleft", px = 28, py = -26, pw = 206, ph = 7, value = 0, color = "#4CE06A", layer = 1 })
end)

local xp = {}
xmod.on("message:DeathMsg", function(name, dest, ent, a)
  local killer = a[1]
  if killer < 1 or killer == a[2] or not N.has(killer) then return end
  xp[killer] = ((xp[killer] or 0) + 0.25) % 1
  N.anim(killer, "{NAME}.xp", { value = xp[killer], time = 0.4 })
  N.float_text(killer, { xmod.player.origin(a[2]) }, "+25 XP", { color = "yellow" })
end)
` },
  },
  {
    id: "nexusscript", tag: "nexus", icon: "✨",
    title: { en: "Client script (NexusScript)", ro: "Script pe client (NexusScript)" },
    desc: { en: "Lua that runs on the player's PC: an HP bar drawn every frame.", ro: "Lua care rulează pe PC-ul jucătorului: o bară de HP desenată la fiecare cadru." },
    files: {
      "{NAME}.lua": `-- {NAME}.lua - server side: sends the client script and the HP value
xmod.register("{NAME}", "1.0", "me")
local N = require("nexus")

N.lua.file("{NAME}", "{NAME}/hud.lua")      -- file: addons/xmod/client/{NAME}/hud.lua

xmod.on("ham:takedamage:player:post", function(victim)
  if N.has(victim) then N.lua.send(victim, "hp", xmod.player.health(victim)) end
end)
xmod.on("client_putinserver", function(id)
  xmod.timer.after(2, function(pid) if xmod.player.connected(pid) then N.lua.send(pid, "hp", 100) end end, id)
end)
`,
      "client/{NAME}/hud.lua": `-- runs on the PLAYER'S PC (NexusScript). Globals: nx, draw, view, input, sound, fx, storage
local hp, shown = 100, 100

nx.receive("hp", function(v) hp = v end)

nx.on("frame", function(dt)
  shown = shown + (hp - shown) * math.min(1, dt * 8)   -- smooth
end)

nx.on("draw", function(w, h)
  local x, y = 24, h - 64
  draw.rounded(x, y, 220, 40, 10, {10, 14, 24, 170})
  draw.rect(x + 12, y + 24, 196 * math.max(0, shown) / 100, 6, {230, 70, 70, 255})
  draw.text(x + 12, y + 6, ("HP %d"):format(hp), { size = 15, shadow = true })
end)
` },
  },
  {
    id: "sql", tag: "data", icon: "🗄️",
    title: { en: "Points in a database (SQL)", ro: "Puncte în baza de date (SQL)" },
    desc: { en: "SQLite/MySQL with xmod.query: +1 point per kill, say /points, top 5.", ro: "SQLite/MySQL cu xmod.query: +1 punct pe kill, say /points, top 5." },
    files: { "{NAME}.lua": `-- {NAME}.lua - points saved in a database (needs the xmod_query extension and a [db:main] profile in configs/query.ini)
xmod.register("{NAME}", "1.0", "me")

local db
xmod.on("config", function()
  if db or not xmod.ext.available("query") then return end
  xmod.query.open("main", function(err, h)
    if err then return xmod.error("{NAME}: " .. err) end
    db = h
    xmod.query.exec(db, "CREATE TABLE IF NOT EXISTS {NAME}(steamid TEXT PRIMARY KEY, name TEXT, points INTEGER NOT NULL DEFAULT 0)", function(e)
      if e then xmod.error(e) end
    end)
  end)
end)

xmod.on("message:DeathMsg", function(name, dest, ent, a)
  local killer = a[1]
  if not db or killer < 1 or killer == a[2] or xmod.player.is_bot(killer) then return end
  xmod.query.exec(db, "INSERT INTO {NAME}(steamid, name, points) VALUES(?, ?, 1) ON CONFLICT(steamid) DO UPDATE SET points = points + 1, name = excluded.name",
    { xmod.player.steamid(killer), xmod.player.name(killer) }, function(err) if err then xmod.error(err) end end)
end)

xmod.cmd.say("/points", "", function(id)
  if not db then return end
  xmod.query.exec(db, "SELECT points FROM {NAME} WHERE steamid = ?", { xmod.player.steamid(id) }, function(err, res)
    if err or not xmod.player.connected(id) then return end
    xmod.msg.chat(id, "{g}[Points]{y} You have {t}" .. (res.rows[1] and res.rows[1].points or 0) .. "{y} points")
  end)
end)

xmod.cmd.say("/top", "", function(id)
  if not db then return end
  xmod.query.exec(db, "SELECT name, points FROM {NAME} ORDER BY points DESC LIMIT 5", function(err, res)
    if err or not xmod.player.connected(id) then return end
    for i, row in ipairs(res.rows) do
      xmod.msg.chat(id, ("{g}%d.{y} %s - {t}%d"):format(i, row.name, row.points))
    end
  end)
end)
` },
  },
  {
    id: "codex", tag: "advanced", icon: "🧬",
    title: { en: "Codex: game functions & fields", ro: "Codex: funcții și câmpuri din joc" },
    desc: { en: "Hook CBasePlayer::Jump, read m_iTeam / m_bHasDefuser by name, respawn with RoundRespawn.", ro: "Hook pe CBasePlayer::Jump, citește m_iTeam / m_bHasDefuser după nume, respawn cu RoundRespawn." },
    files: { "{NAME}.lua": `-- {NAME}.lua - Codex (needs the xmod_codex extension)
xmod.register("{NAME}", "1.0", "me")
local cx = require("codex")

local jumps = {}
cx.ready(function()
  cx.define({
    Player_Jump         = { conv = "thiscall", this = "entity", vindex = 76, args = {}, ret = "void" },
    Player_RoundRespawn = { conv = "thiscall", this = "entity", vindex = 84, args = {}, ret = "void" },
  })
  cx.hook("Player_Jump", { class = "player" })
end)

xmod.on("codex:Player_Jump", function(id) jumps[id] = (jumps[id] or 0) + 1 end)

xmod.cmd.say("/me", "", function(id)
  local team = cx.field(id, "m_iTeam")
  local kit  = cx.field(id, "m_bHasDefuser")
  xmod.msg.chat(id, ("{g}[Codex]{y} team %d, defuser %s, %d jumps"):format(team, tostring(kit), jumps[id] or 0))
end)

xmod.cmd.say("/respawn", "b", function(id)
  if xmod.player.alive(id) then return end
  local ok, err = cx.try("Player_RoundRespawn", id)
  if not ok then xmod.error("respawn: " .. tostring(err)) end
end)
` },
  },
  {
    id: "physics", tag: "advanced", icon: "📦",
    title: { en: "Physics: throw objects", ro: "Fizică: aruncă obiecte" },
    desc: { en: "say /bag spawns a physics backpack where you look; gravity gun on the knife.", ro: "say /bag creează un rucsac cu fizică unde te uiți; gravity gun pe cuțit." },
    files: { "{NAME}.lua": `-- {NAME}.lua - xmod_physics (needs the xmod_physics extension)
xmod.register("{NAME}", "1.0", "me")
local P = require("physics")

P.want("models/w_backpack.mdl")            -- every model you spawn must be precached

xmod.cmd.say("/bag", "", function(id)
  local r = P.aim(id, 300)
  if not r then return end
  local bag = P.prop("models/w_backpack.mdl", { r.pos[1], r.pos[2], r.pos[3] + 30 }, { mass = 15 })
  bag:push(0, 0, 300)
end)

P.gravgun()                                -- knife: right click grab, left click throw
` },
  },
  {
    id: "zombie", tag: "mod", icon: "🧟",
    title: { en: "Mod: simple zombie mode", ro: "Mod: zombie simplu" },
    desc: { en: "First infected after 15 s, knife-only zombies with more HP, infection on hit, humans win if they survive.", ro: "Primul infectat după 15 s, zombie doar cu cuțit și mai mult HP, infectare la lovitură." },
    files: { "{NAME}.lua": `-- {NAME}.lua - a small zombie mode (pure xmod)
xmod.register("{NAME}", "1.0", "me")

xmod.cvar.create("{NAME}_hp", "2000")
xmod.cvar.create("{NAME}_delay", "15")

local zombie = {}

local function make_zombie(id)
  zombie[id] = true
  xmod.player.strip_weapons(id)
  xmod.player.give_item(id, "weapon_knife")
  xmod.player.set_health(id, xmod.cvar.num("{NAME}_hp"))
  xmod.player.set_team(id, xmod.TEAM_T)
  xmod.ent.set(id, "rendermode", xmod.RENDER_NORMAL)
  xmod.msg.fade(id, 1, 0.5, 0, 0, 160, 0, 120)
  xmod.msg.chat(0, "{red}" .. xmod.player.name(id) .. "{y} is now a zombie!")
end

xmod.on("init", function() zombie = {} end)

-- a new round: after a delay, one random player becomes the first zombie
local function new_round()
  zombie = {}
  xmod.timer.after(xmod.cvar.num("{NAME}_delay"), function()
    local alive = {}
    for _, id in ipairs(xmod.player.all()) do if xmod.player.alive(id) then alive[#alive + 1] = id end end
    if #alive >= 2 then make_zombie(alive[math.random(#alive)]) end
  end)
end
if xmod.reapi.available() then
  xmod.on("reapi:CSGameRules_RestartRound:post", new_round)          -- ReGameDLL
else
  xmod.on("message:HLTV", function(name, dest, ent, a)               -- original game DLL: HLTV 0 0 = new round
    if a[1] == 0 and a[2] == 0 then new_round() end
  end)
end

-- a zombie hitting a human infects him
xmod.on("ham:takedamage:player", function(victim, inflictor, attacker, damage)
  if attacker >= 1 and attacker <= xmod.maxplayers() and zombie[attacker] and not zombie[victim] then
    make_zombie(victim)
    return xmod.HC_SUPERCEDE, 0
  end
end)

-- zombies can't pick up weapons
xmod.on("touch:weaponbox", function(ent, other)
  if other >= 1 and other <= xmod.maxplayers() and zombie[other] then return true end
end)

xmod.on("client_disconnect", function(id) zombie[id] = nil end)
` },
  },
  {
    id: "modcreator", tag: "mod", icon: "🛸",
    title: { en: "Mod: ModCreator (NPC waves)", ro: "Mod: ModCreator (valuri de NPC)" },
    desc: { en: "Custom teams, an NPC type, waves every round and a win rule (needs ModCreator).", ro: "Echipe proprii, un tip de NPC, valuri în fiecare rundă și o regulă de câștig." },
    files: { "{NAME}/{NAME}.lua": `-- {NAME}.lua - a ModCreator mod (needs the ModCreator extension)
xmod.register("{NAME}", "1.0", "me")
local MC = require("modcreator")

MC.teams.define {
  { key = "humans", name = "Humans", cs = 2, color = { 60, 160, 255 } },
  { key = "aliens", name = "Aliens", cs = 1, color = { 120, 255, 60 } },
}
MC.teams.friendly_fire(false)

MC.npc.register("drone", { model = "models/{NAME}/drone.mdl", team = "aliens", health = 80, speed = 260,
  attack = { damage = 10, range = 60, rate = 1.0 }, reward = { frags = 1, money = 200 } })

MC.round.block_end(true)
MC.round.on("new", function(n) MC.npc.remove_all() end)
MC.round.on("start", function()
  for i = 1, 6 do
    local x, y, z, yaw = MC.spawns.random("t")
    if x then MC.npc.spawn("drone", x, y, z, yaw) end
  end
end)
MC.round.win_check(function()
  if MC.teams.alive("humans") == 0 then return "aliens" end
end)
` },
  },
  {
    id: "translator", tag: "data", icon: "🌍",
    title: { en: "Multi-language plugin", ro: "Plugin în mai multe limbi" },
    desc: { en: "Texts in English and Romanian with translator (AMXX dictionary format), say /lang.", ro: "Texte în engleză și română cu translator (formatul de dicționar AMXX), say /lang." },
    files: {
      "{NAME}.lua": `-- {NAME}.lua - texts in several languages
xmod.register("{NAME}", "1.0", "me")
local T = require("translator")
local tr = T.load("{NAME}")              -- file: addons/xmod/lang/{NAME}.txt

xmod.cmd.say("/hello", "", function(id)
  tr:chat(id, "HELLO", xmod.player.name(id))
end)
`,
      "lang/{NAME}.txt": `[en]
HELLO = {g}Hello{y}, %s!

[ro]
HELLO = {g}Salut{y}, %s!
` },
  },
];
const TEMPLATE_TAGS = { start: { en: "Basics", ro: "Bază" }, admin: { en: "Admin", ro: "Admin" }, menu: { en: "Menus", ro: "Meniuri" },
  data: { en: "Data", ro: "Date" }, hooks: { en: "Hooks", ro: "Hook-uri" }, nexus: { en: "Nexus", ro: "Nexus" },
  advanced: { en: "Advanced", ro: "Avansat" }, mod: { en: "Mods", ro: "Moduri" } };
