-- test HUD: requires nxlib, talks to the server, draws 2D + 3D, keeps a counter in storage
local lib = nx.require("nxlib")
local st = { msg = "waiting", ticks = 0, visits = 0 }
st.visits = (storage.get("visits", 0) or 0) + 1; storage.set("visits", st.visits)
nx.receive("hello", function(v)
  st.msg = v.text
  nx.send("pong", { sum = lib.add(v.n, 1), echo = v.list, script = nx.script(), visits = st.visits, deep = v.deep and v.deep.a and v.deep.a.b })
end)
nx.receive("big", function(v) nx.send("bigok", #v.s) end)
nx.every(0.25, function() st.ticks = st.ticks + 1 end)
nx.on("key", function(k, down) if k == input.keynum("k") and down then nx.send("key", k); return true end end)
nx.on("draw", function(w, h)
  draw.gradient(20, 20, 330, 140, { 20, 30, 70, 230 }, { 5, 5, 12, 235 })
  draw.outline(20, 20, 330, 140, "gold", 2)
  draw.text(32, 28, "NexusScript " .. nx.version, { size = 24, color = "gold", shadow = true })
  draw.text(32, 60, "server says: " .. tostring(st.msg), { size = 16 })
  draw.rounded(32, 96, 130, 34, 10, { 70, 190, 110, 255 })
  draw.text(97, 113, "Rounded", { size = 15, align = "center", valign = "middle", color = "black" })
  draw.circle(300, 112, 20, "red")
  draw.circle(300, 112, 26, "white", { fill = false, width = 2 })
  draw.line(180, 98, 260, 132, "cyan", 4)
  draw.poly({ 200, 150, 240, 150, 220, 125 }, { 255, 140, 0, 220 })
  draw.image("gfx/nexus/logo.png", w - 170, 30, 130, 130, { angle = 12 })
  draw.clip(400, 20, 120, 40); draw.text(400, 20, "clipped text that is much longer than the box", { size = 20, color = "cyan" }); draw.unclip()
  local x, y = view.w2s(250, 40, 17); if x then draw.circle(x, y, 6, "lime" == "lime" and { 0, 255, 0, 255 }) end
end)
nx.on("draw3d", function() draw3d.box({ 200, -60, -20 }, { 260, 0, 40 }, "magenta", { fill = true }); draw3d.line({ 100, 0, 0 }, { 300, 100, 60 }, "yellow", 3) end)
return st
