-- ui: a widget toolkit for Nexus client scripts (runs on the player's PC).
-- Server side:   N.lua.lib("ui")  then  N.lua.file("myui", "myplugin/myui.lua")      Client side:   local ui = nx.require("ui")
--
--   local win = ui.window { title = "Shop", w = 360, h = 260 }               -- centred, draggable, closable
--   win:add(ui.label { x = 16, y = 16, text = "Money: $800" })
--   win:add(ui.button { x = 16, y = 50, w = 150, text = "Buy AK-47", on_click = function() nx.send("buy", "ak47") end })
--   win:add(ui.slider { x = 16, y = 96, w = 200, min = 0, max = 100, value = 50, on_change = function(v) end })
--   win:add(ui.textbox { x = 16, y = 130, w = 220, placeholder = "your clan tag", on_submit = function(t) end })
--   ui.open(win)                      -- shows it and the mouse cursor;  ui.close(win) / the X button hides it
--   ui.toast("Saved!", { color = "green" })
--   ui.tween(obj, "alpha", 255, 0.3) -- animates any number field
-- Widgets: window panel label button checkbox slider textbox progress list tabs image.  Every widget: x y w h visible tooltip, :add(child), :remove().
-- Text options are called font (size in px), e.g. ui.label { text = "x", font = 20 }.
-- Positions are pixels relative to the parent (the window's content area); sizes scale with ui.scale() (the player's nexus_scale).
local ui = { version = "1.0" }
local T = {
  bg = { 16, 18, 26, 238 }, title = { 28, 32, 46, 255 }, panel = { 30, 34, 48, 235 }, border = { 72, 82, 112, 255 }, accent = { 255, 190, 60, 255 },
  text = { 236, 238, 244, 255 }, dim = { 150, 156, 172, 255 }, field = { 10, 12, 18, 255 }, hover = { 255, 255, 255, 22 }, press = { 0, 0, 0, 60 },
  good = { 80, 200, 120, 255 }, bad = { 230, 80, 80, 255 }, radius = 6, font = 15, title_h = 30, pad = 10, click_sound = "common/wpn_select.wav",
}
ui.theme = T
local roots, toasts, tweens = {}, {}, {}
local focus, pressed, hovered, drag = nil, nil, nil, nil
local function k() local _, _, u = nx.screen(); return u end
function ui.scale() return k() end
local function safe(fn, ...) if not fn then return end; local ok, err = pcall(fn, ...); if not ok then print("ui callback error: " .. tostring(err)) end end
local function col(c, a) if a and type(c) == "table" then return { c[1], c[2], c[3], math.floor((c[4] or 255) * a) } end; return c end

-- ---------------------------------------------------------------- base widget
local W = {}; W.__index = W
local function new(kind, o)
  o = o or {}; o.kind = kind; o.children = o.children or {}; o.x = o.x or 0; o.y = o.y or 0; if o.visible == nil then o.visible = true end
  return setmetatable(o, W)
end
function W:add(c) c.parent = self; self.children[#self.children + 1] = c; return c end
function W:remove() local p = self.parent; if not p then ui.close(self) return end; for i, c in ipairs(p.children) do if c == self then table.remove(p.children, i) break end end; self.parent = nil end
function W:abs() local s = k(); local x, y = self.x * s, self.y * s; local p = self.parent
  while p do local px, py = p:content_origin(); x, y = x + px, y + py; p = p.parent end; return x, y end
function W:content_origin() local x, y = self:abs(); return x, y end
function W:size() local s = k(); return (self.w or 100) * s, (self.h or 24) * s end
function W:hit(mx, my) local x, y = self:abs(); local w, h = self:size(); return mx >= x and my >= y and mx < x + w and my < y + h end
function W:draw_children(a) for _, c in ipairs(self.children) do if c.visible then c:draw(a) end end end
function W:draw(a) self:draw_children(a) end
function W:find(mx, my)                                    -- deepest visible widget under the mouse
  for i = #self.children, 1, -1 do local c = self.children[i]; if c.visible then local f = c:find(mx, my); if f then return f end end end
  if self.interactive and self:hit(mx, my) then return self end
  return nil
end

-- ---------------------------------------------------------------- window / panel
local Win = setmetatable({}, { __index = W }); Win.__index = Win
function ui.window(o)
  o = new("window", o); setmetatable(o, Win); o.w = o.w or 320; o.h = o.h or 220; o.alpha = 0; o.interactive = true
  if o.closable == nil then o.closable = true end; if o.draggable == nil then o.draggable = true end
  if not o.x or o.x == 0 then local sw, sh = nx.screen(); o.x = (sw / k() - o.w) / 2; o.y = (sh / k() - o.h) / 2 end
  return o
end
function Win:content_origin() local s = k(); local x, y = self.x * s, self.y * s; return x + T.pad * s, y + (T.title_h + T.pad) * s end
function Win:abs() local s = k(); return self.x * s, self.y * s end
function Win:draw(a)
  local s = k(); local x, y = self.x * s, self.y * s; local w, h = self.w * s, self.h * s; a = (self.alpha or 255) / 255
  draw.rounded(x - 1, y - 1, w + 2, h + 2, T.radius * s + 1, col(T.border, a)); draw.rounded(x, y, w, h, T.radius * s, col(T.bg, a))
  draw.gradient(x, y, w, T.title_h * s, col(T.title, a), col(T.bg, a))
  draw.text(x + T.pad * s, y + T.title_h * s / 2, self.title or "", { size = T.font * s, color = col(T.accent, a), valign = "middle", shadow = true })
  if self.closable then local cx, cy = x + w - 22 * s, y + 7 * s; local hov = ui._over_close == self
    draw.rounded(cx, cy, 16 * s, 16 * s, 3 * s, col(hov and T.bad or { 255, 255, 255, 30 }, a)); draw.text(cx + 8 * s, cy + 8 * s, "x", { size = 12 * s, align = "center", valign = "middle", color = col(T.text, a) }) end
  local _, oy = self:content_origin(); draw.clip(x, oy - T.pad * s / 2, w, h - (T.title_h + T.pad / 2) * s)
  self:draw_children(a); draw.unclip()
end
function ui.panel(o) o = new("panel", o); o.w = o.w or 200; o.h = o.h or 100
  function o:draw(a) local x, y = self:abs(); local w, h = self:size(); draw.rounded(x, y, w, h, T.radius * k(), col(self.color or T.panel, a)); self:draw_children(a) end
  return o end

-- ---------------------------------------------------------------- simple widgets
function ui.label(o) o = new("label", o)
  function o:size() local s = k(); local w, h = draw.text_size(tostring(self.text or ""), (self.font or T.font) * s, self.markup); return self.w and self.w * s or w, h end
  function o:draw(a) local x, y = self:abs(); draw.text(x, y, tostring(self.text or ""), { size = (self.font or T.font) * k(), color = col(self.color or T.text, a), markup = self.markup, shadow = self.shadow, wrap = self.w and self.w * k() or nil, align = self.align }) end
  return o end
function ui.image(o) o = new("image", o); o.w = o.w or 64; o.h = o.h or 64
  function o:draw(a) local x, y = self:abs(); local w, h = self:size(); draw.image(self.path, x, y, w, h, { color = col(self.color or { 255, 255, 255, 255 }, a), angle = self.angle }) end
  return o end
function ui.button(o) o = new("button", o); o.w = o.w or 120; o.h = o.h or 30; o.interactive = true
  function o:draw(a) local x, y = self:abs(); local w, h = self:size(); local s = k()
    local base = self.disabled and { 60, 62, 70, 255 } or (self.color or { 52, 60, 86, 255 })
    draw.rounded(x, y, w, h, T.radius * s, col(base, a))
    if hovered == self and not self.disabled then draw.rounded(x, y, w, h, T.radius * s, col(T.hover, a)) end
    if pressed == self then draw.rounded(x, y, w, h, T.radius * s, col(T.press, a)) end
    draw.text(x + w / 2, y + h / 2, tostring(self.text or ""), { size = (self.font or T.font) * s, align = "center", valign = "middle", color = col(self.disabled and T.dim or T.text, a), markup = self.markup }) end
  function o:click() if not self.disabled then if T.click_sound then sound.play(T.click_sound, T.click_volume or 0.6) end; safe(self.on_click, self) end end
  return o end
function ui.checkbox(o) o = new("checkbox", o); o.w = o.w or 200; o.h = o.h or 22; o.interactive = true; o.value = o.value and true or false
  function o:draw(a) local x, y = self:abs(); local s = k(); local b = 18 * s
    draw.rounded(x, y + 2 * s, b, b, 4 * s, col(T.field, a)); draw.outline(x, y + 2 * s, b, b, col(hovered == self and T.accent or T.border, a), 1)
    if self.value then draw.rounded(x + 4 * s, y + 6 * s, b - 8 * s, b - 8 * s, 2 * s, col(T.accent, a)) end
    draw.text(x + b + 8 * s, y + 11 * s, tostring(self.text or ""), { size = T.font * s, valign = "middle", color = col(T.text, a) }) end
  function o:click() self.value = not self.value; safe(self.on_change, self.value, self) end
  return o end
function ui.progress(o) o = new("progress", o); o.w = o.w or 200; o.h = o.h or 12; o.value = o.value or 0
  function o:draw(a) local x, y = self:abs(); local w, h = self:size(); local v = math.max(0, math.min(1, self.value))
    draw.rounded(x, y, w, h, h / 2, col(T.field, a)); if v > 0 then draw.rounded(x, y, math.max(h, w * v), h, h / 2, col(self.color or T.good, a)) end
    if self.text then draw.text(x + w / 2, y + h / 2, self.text, { size = math.max(10, h - 2), align = "center", valign = "middle", color = col(T.text, a), shadow = true }) end end
  return o end
function ui.slider(o) o = new("slider", o); o.w = o.w or 200; o.h = o.h or 22; o.interactive = true; o.min = o.min or 0; o.max = o.max or 1; o.value = o.value or o.min
  function o:set_from_mouse(mx) local x = self:abs(); local w = self:size(); local t = math.max(0, math.min(1, (mx - x) / w)); local v = self.min + (self.max - self.min) * t
    if self.step then v = math.floor(v / self.step + 0.5) * self.step end; if v ~= self.value then self.value = v; safe(self.on_change, v, self) end end
  function o:press(mx) self:set_from_mouse(mx) end
  function o:drag(mx) self:set_from_mouse(mx) end
  function o:draw(a) local x, y = self:abs(); local w, h = self:size(); local s = k(); local t = (self.value - self.min) / math.max(1e-9, self.max - self.min)
    draw.rounded(x, y + h / 2 - 3 * s, w, 6 * s, 3 * s, col(T.field, a)); draw.rounded(x, y + h / 2 - 3 * s, w * t, 6 * s, 3 * s, col(T.accent, a))
    draw.circle(x + w * t, y + h / 2, 8 * s, col((hovered == self or pressed == self) and { 255, 255, 255, 255 } or T.text, a))
    local f = self.format; local txt = f and (type(f) == "function" and f(self.value) or string.format(f, self.value)) or nil
    if txt then draw.text(x + w + 8 * s, y + h / 2, txt, { size = 13 * s, valign = "middle", color = col(T.dim, a) }) end end
  return o end
function ui.textbox(o) o = new("textbox", o); o.w = o.w or 200; o.h = o.h or 28; o.interactive = true; o.value = o.value or ""; o.max = o.max or 64
  function o:click() ui.focus(self) end
  function o:char(ch) if #self.value < self.max then self.value = self.value .. ch; safe(self.on_change, self.value, self) end end
  function o:keypress(key)
    if key == 127 then self.value = self.value:sub(1, -2); safe(self.on_change, self.value, self)
    elseif key == 13 then safe(self.on_submit, self.value, self); ui.focus(nil)
    elseif key == 27 then ui.focus(nil) end end
  function o:draw(a) local x, y = self:abs(); local w, h = self:size(); local s = k(); local f = focus == self
    draw.rounded(x, y, w, h, 4 * s, col(T.field, a)); draw.outline(x, y, w, h, col(f and T.accent or T.border, a), 1)
    local shown = self.password and string.rep("*", #self.value) or self.value
    draw.clip(x + 4 * s, y, w - 8 * s, h)
    if shown == "" and not f then draw.text(x + 8 * s, y + h / 2, self.placeholder or "", { size = T.font * s, valign = "middle", color = col(T.dim, a) })
    else local tw = draw.text_size(shown, T.font * s); local off = math.min(0, w - 16 * s - tw)
      draw.text(x + 8 * s + off, y + h / 2, shown, { size = T.font * s, valign = "middle", color = col(T.text, a) })
      if f and math.floor(nx.time() * 2) % 2 == 0 then draw.rect(x + 9 * s + off + tw, y + 6 * s, 2 * s, h - 12 * s, col(T.accent, a)) end end
    draw.unclip() end
  return o end
function ui.list(o) o = new("list", o); o.w = o.w or 200; o.h = o.h or 150; o.items = o.items or {}; o.row = o.row or 24; o.scroll = 0; o.interactive = true
  function o:press(mx, my) local x, y = self:abs(); local s = k(); local i = math.floor((my - y + self.scroll) / (self.row * s)) + 1
    if self.items[i] then self.selected = i; safe(self.on_select, i, self.items[i], self) end end
  function o:wheel(d) local s = k(); local max = math.max(0, #self.items * self.row * s - self.h * s); self.scroll = math.max(0, math.min(max, self.scroll - d * self.row * s * 2)) end
  function o:draw(a) local x, y = self:abs(); local w, h = self:size(); local s = k(); local rh = self.row * s
    draw.rounded(x, y, w, h, 4 * s, col(T.field, a)); draw.clip(x, y, w, h)
    local mx, my = input.mouse()
    for i, it in ipairs(self.items) do local ry = y + (i - 1) * rh - self.scroll
      if ry + rh >= y and ry <= y + h then
        if i == self.selected then draw.rect(x, ry, w, rh, col({ T.accent[1], T.accent[2], T.accent[3], 70 }, a))
        elseif hovered == self and my >= ry and my < ry + rh then draw.rect(x, ry, w, rh, col(T.hover, a)) end
        draw.text(x + 8 * s, ry + rh / 2, type(it) == "table" and tostring(it.text or it[1]) or tostring(it), { size = T.font * s, valign = "middle", color = col(T.text, a), markup = true }) end end
    draw.unclip()
    local total = #self.items * rh; if total > h then local bh = h * h / total; draw.rect(x + w - 4 * s, y + (h - bh) * self.scroll / (total - h), 3 * s, bh, col(T.border, a)) end end
  return o end
function ui.tabs(o) o = new("tabs", o); o.w = o.w or 300; o.h = o.h or 200; o.tabs = o.tabs or {}; o.current = o.current or 1; o.interactive = true
  for _, t in ipairs(o.tabs) do if t.panel then t.panel.parent = o end end
  function o:content_origin() local x, y = W.abs(self); return x, y + 30 * k() end
  function o:press(mx, my) local x, y = W.abs(self); local s = k(); if my > y + 28 * s then return end
    local tx = x; for i, t in ipairs(self.tabs) do local tw = draw.text_size(t.title, T.font * s) + 24 * s; if mx >= tx and mx < tx + tw then self.current = i; safe(self.on_change, i, self) end; tx = tx + tw + 4 * s end end
  function o:find(mx, my) local t = self.tabs[self.current]; if t and t.panel then local f = t.panel:find(mx, my); if f then return f end end; if self:hit(mx, my) then return self end end
  function o:draw(a) local x, y = W.abs(self); local w, h = self:size(); local s = k(); local tx = x
    for i, t in ipairs(self.tabs) do local tw = draw.text_size(t.title, T.font * s) + 24 * s
      draw.rounded(tx, y, tw, 26 * s, 4 * s, col(i == self.current and T.accent or T.panel, a)); draw.text(tx + tw / 2, y + 13 * s, t.title, { size = T.font * s, align = "center", valign = "middle", color = col(i == self.current and { 20, 20, 20, 255 } or T.text, a) })
      tx = tx + tw + 4 * s end
    draw.rect(x, y + 28 * s, w, 2 * s, col(T.accent, a)); local t = self.tabs[self.current]; if t and t.panel then t.panel:draw(a) end end
  return o end

-- ---------------------------------------------------------------- open / close / focus
local function any_cursor() for _, r in ipairs(roots) do if r.visible and r.cursor ~= false then return true end end; return false end
function ui.open(w) for _, r in ipairs(roots) do if r == w then return w end end; roots[#roots + 1] = w; w.visible = true; w.alpha = 0; ui.tween(w, "alpha", 255, 0.15); input.cursor(any_cursor()); return w end
function ui.close(w) for i, r in ipairs(roots) do if r == w then table.remove(roots, i) break end end; if focus and focus ~= nil then ui.focus(nil) end; input.cursor(any_cursor()); safe(w.on_close, w) end
function ui.is_open(w) for _, r in ipairs(roots) do if r == w then return true end end; return false end
function ui.toggle(w) if ui.is_open(w) then ui.close(w) else ui.open(w) end end
function ui.focus(w) focus = w; input.text(w ~= nil) end
function ui.front(w) for i, r in ipairs(roots) do if r == w then table.remove(roots, i); roots[#roots + 1] = w; return end end end

-- ---------------------------------------------------------------- toasts and tweens
function ui.toast(text, o) o = o or {}; toasts[#toasts + 1] = { text = text, color = o.color, t0 = nx.time(), life = o.time or 3 }; if #toasts > 6 then table.remove(toasts, 1) end end
local EASE = { linear = function(t) return t end, out = function(t) return 1 - (1 - t) * (1 - t) end, inout = function(t) return t * t * (3 - 2 * t) end,
  back = function(t) local c = 1.70158; return 1 + (c + 1) * (t - 1) ^ 3 + c * (t - 1) ^ 2 end }
function ui.tween(obj, field, to, time, ease, done)
  for i = #tweens, 1, -1 do if tweens[i].obj == obj and tweens[i].field == field then table.remove(tweens, i) end end
  tweens[#tweens + 1] = { obj = obj, field = field, from = obj[field] or 0, to = to, t0 = nx.time(), time = math.max(0.001, time or 0.3), ease = EASE[ease or "out"] or EASE.out, done = done }
end

-- ---------------------------------------------------------------- events
nx.on("draw", function(sw, sh)
  local now = nx.time()
  for i = #tweens, 1, -1 do local t = tweens[i]; local p = math.min(1, (now - t.t0) / t.time); t.obj[t.field] = t.from + (t.to - t.from) * t.ease(p)
    if p >= 1 then table.remove(tweens, i); safe(t.done, t.obj) end end
  local mx, my, shown = input.mouse()
  hovered = nil; ui._over_close = nil
  if shown then for i = #roots, 1, -1 do local r = roots[i]; if r.visible and r:hit(mx, my) then
    local s = k(); if r.closable and mx >= r.x * s + r.w * s - 22 * s and my < r.y * s + 24 * s then ui._over_close = r end
    hovered = r:find(mx, my); break end end end
  if drag and drag.win then local s = k(); drag.win.x = (mx - drag.dx) / s; drag.win.y = (my - drag.dy) / s end
  if drag and drag.widget and drag.widget.drag then drag.widget:drag(mx, my) end
  for _, r in ipairs(roots) do if r.visible then r:draw(1) end end
  if hovered and hovered.tooltip and not drag then local s = k(); local tw, th = draw.text_size(hovered.tooltip, 13 * s)
    draw.rounded(mx + 14 * s, my + 14 * s, tw + 12 * s, th + 8 * s, 4 * s, { 0, 0, 0, 220 }); draw.text(mx + 20 * s, my + 18 * s, hovered.tooltip, { size = 13 * s }) end
  local s = k(); local y = 70 * s
  for i = #toasts, 1, -1 do local t = toasts[i]; local age = now - t.t0
    if age > t.life then table.remove(toasts, i) else
      local a = math.min(1, age * 6, (t.life - age) * 3); local tw, th = draw.text_size(t.text, 16 * s, true); local x = sw - tw - 40 * s + (1 - math.min(1, age * 5)) * 60 * s
      draw.rounded(x, y, tw + 24 * s, th + 14 * s, 6 * s, col(T.bg, a)); draw.rect(x, y, 4 * s, th + 14 * s, col(t.color or T.accent, a))
      draw.text(x + 14 * s, y + 7 * s, t.text, { size = 16 * s, color = col(T.text, a), markup = true }); y = y + th + 22 * s end end
end)
nx.on("mouse", function(btn, down, mx, my)
  if btn ~= 1 then return end
  if not down then if pressed and pressed:hit(mx, my) and pressed.click then pressed:click(mx, my) end; pressed = nil; drag = nil; return end
  for i = #roots, 1, -1 do local r = roots[i]
    if r.visible and r:hit(mx, my) then ui.front(r); local s = k()
      if r.closable and mx >= r.x * s + r.w * s - 22 * s and my < r.y * s + 24 * s then ui.close(r) return end
      local w = r:find(mx, my)
      if w and w ~= r then pressed = w; if w.press then w:press(mx, my) end; drag = { widget = w }; if focus ~= w then ui.focus(nil) end; return end
      if r.draggable and my < r.y * s + T.title_h * s then drag = { win = r, dx = mx - r.x * s, dy = my - r.y * s } end
      ui.focus(nil); return
    end end
  ui.focus(nil)
end)
nx.on("char", function(ch) if focus and focus.char then focus:char(ch) end end)
nx.on("key", function(key, down)
  if not down then return end
  if focus and focus.keypress and (key == 127 or key == 13 or key == 27) then focus:keypress(key); return true end
  if (key == 239 or key == 240) and #roots > 0 then local mx, my = input.mouse(); for i = #roots, 1, -1 do local r = roots[i]
    if r.visible and r:hit(mx, my) then local w = r:find(mx, my); if w and w.wheel then w:wheel(key == 240 and 1 or -1) end; return true end end end
end)
return ui
