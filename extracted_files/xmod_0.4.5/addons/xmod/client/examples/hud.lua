-- examples/hud.lua - a modern HUD drawn by the player's own PC (NexusScript).
-- Sent by plugins/nexus/nexus_lua_demo.lua. The server sends the numbers ("stats"), the client draws them every frame,
-- smoothly animated, with zero network cost per frame. Toggle with F6.
local st = { hp = 100, ap = 0, money = 0, kills = 0, name = "", shown_hp = 100, shown_ap = 0, on = true, hits = {} }
local best = storage.get("best_kills", 0) or 0

nx.receive("stats", function(v)
  if type(v) ~= "table" then return end
  st.hp, st.ap, st.money, st.kills = v.hp or st.hp, v.ap or st.ap, v.money or st.money, v.kills or st.kills
  if st.kills > best then best = st.kills; storage.set("best_kills", best) end
end)
-- floating damage numbers: the server sends {x, y, z, dmg}
nx.receive("hit", function(v)
  if type(v) == "table" and #st.hits < 32 then st.hits[#st.hits + 1] = { p = { v[1], v[2], v[3] }, dmg = v[4], t0 = nx.time() }; view.punch(-0.6) end
end)

nx.on("key", function(k, down) if down and k == input.keynum("F6") then st.on = not st.on; return true end end)

local function lerp(a, b, t) return a + (b - a) * math.min(1, t) end
local function bar(x, y, w, h, frac, c1, c2, label)
  draw.rounded(x, y, w, h, h / 2, { 0, 0, 0, 150 })
  if frac > 0.01 then draw.rounded(x + 2, y + 2, math.max(h - 4, (w - 4) * frac), h - 4, (h - 4) / 2, c1) end
  draw.text(x + w / 2, y + h / 2, label, { size = h - 6, align = "center", valign = "middle", shadow = true, color = c2 })
end

nx.on("frame", function(dt)
  st.shown_hp = lerp(st.shown_hp, st.hp, dt * 8); st.shown_ap = lerp(st.shown_ap, st.ap, dt * 8)
end)

nx.on("draw", function(w, h)
  -- damage numbers float up and fade (3D position -> screen)
  local now = nx.time()
  for i = #st.hits, 1, -1 do
    local d = st.hits[i]; local age = now - d.t0
    if age > 1.2 then table.remove(st.hits, i) else
      local x, y = view.w2s(d.p[1], d.p[2], d.p[3] + 40 + age * 40)
      if x then draw.text(x, y, tostring(d.dmg), { size = 22 + (d.dmg >= 100 and 8 or 0), align = "center", shadow = true,
        color = { 255, d.dmg >= 100 and 60 or 210, 60, math.floor(255 * (1 - age / 1.2)) } }) end
    end
  end
  if not st.on then return end
  local x, y = 24, h - 92
  draw.gradient(x - 8, y - 10, 300, 82, { 10, 14, 24, 200 }, { 10, 14, 24, 0 }, true)
  local hpf = math.max(0, math.min(1, st.shown_hp / 100))
  local hc = hpf > 0.5 and { 70, 220, 110, 255 } or hpf > 0.25 and { 240, 200, 60, 255 } or { 240, 70, 60, 255 }
  bar(x, y, 280, 26, hpf, hc, "white", "HP " .. math.floor(st.shown_hp + 0.5))
  bar(x, y + 32, 280, 18, math.max(0, math.min(1, st.shown_ap / 100)), { 90, 150, 255, 255 }, "white", "Armor " .. math.floor(st.shown_ap + 0.5))
  draw.text(w - 24, h - 60, "$" .. st.money, { size = 28, align = "right", color = "gold", shadow = true })
  draw.text(w - 24, h - 28, "Kills " .. st.kills .. "   best " .. best, { size = 16, align = "right", color = { 220, 220, 220, 220 }, shadow = true })
  draw.text(w - 24, 16, "F6 hud  F7 shop", { size = 14, align = "right", color = { 255, 255, 255, 120 } })
end)
