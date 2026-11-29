-- examples/radar.lua - a rotating mini radar (NexusScript).
-- Fair by design: it shows only the players the SERVER lists in "radar_team" (your team mates), and only positions the
-- client already has. The server decides what is visible, the client only draws it.
local mates = {}          -- [index] = true
nx.receive("radar_team", function(v) mates = type(v) == "table" and v or {} end)

local R, RANGE = 80, 1500  -- radius in px, world units shown

nx.on("draw", function(w, h)
  local cx, cy = w - R - 24, R + 48
  draw.circle(cx, cy, R, { 8, 12, 20, 170 })
  draw.circle(cx, cy, R, { 255, 255, 255, 60 }, { fill = false, width = 2 })
  draw.circle(cx, cy, R / 2, { 255, 255, 255, 25 }, { fill = false, width = 1 })
  draw.triangles({ cx, cy - 7, cx - 5, cy + 5, cx + 5, cy + 5 }, "white")
  local me = ent.local_index()
  local mx, my = ent.origin(me)
  if not mx then return end
  local _, yaw = view.angles()
  local a = math.rad(yaw - 90); local ca, sa = math.cos(a), math.sin(a)
  for _, p in ipairs(ent.players()) do
    if not p.me and p.origin and mates[p.index] then
      local dx, dy = p.origin[1] - mx, p.origin[2] - my
      -- rotate so "forward" is up
      local rx, ry = dx * ca + dy * sa, dx * sa - dy * ca
      local d = math.sqrt(rx * rx + ry * ry); local k = R / RANGE
      if d * k > R - 6 then k = (R - 6) / d end
      local px, py = cx + rx * k, cy + ry * k
      draw.circle(px, py, 4, { 90, 200, 255, 255 })
      if d < RANGE then draw.text(px, py - 14, p.name, { size = 11, align = "center", color = { 255, 255, 255, 170 } }) end
    end
  end
end)
