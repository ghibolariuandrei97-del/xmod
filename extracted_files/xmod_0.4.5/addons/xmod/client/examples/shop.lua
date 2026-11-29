-- examples/shop.lua - a real window with the ui library: tabs, a list, a buy button, a slider (NexusScript).
-- The client only ASKS ("buy"); the server checks money and gives the item. Never trust the client.
local ui = nx.require("ui")
local items = {}            -- from the server: { {id, name, price}, ... }
local money = 0

local win = ui.window { title = "Nexus Shop", w = 380, h = 300 }
local cash = win:add(ui.label { x = 0, y = 0, text = "Money: $0", font = 18, markup = true })
local list = win:add(ui.list { x = 0, y = 30, w = 348, h = 150, items = {} })
local buy = win:add(ui.button { x = 0, y = 192, w = 160, text = "Buy", on_click = function()
  local it = items[list.selected or 0]
  if it then nx.send("buy", it[1]) else ui.toast("Pick an item first", { color = "orange" }) end
end })
win:add(ui.button { x = 188, y = 192, w = 160, text = "Close", on_click = function() ui.close(win) end })
local vol = win:add(ui.slider { x = 0, y = 236, w = 220, min = 0, max = 100, step = 5, value = storage.get("shop_vol", 60), format = "click volume %d%%",
  on_change = function(v) storage.set("shop_vol", v); ui.theme.click_volume = v / 100 end })

local function refresh()
  cash.text = "Money: ^3$" .. money
  local rows = {}
  for i, it in ipairs(items) do rows[i] = (money >= it[3] and "^7" or "^1") .. it[2] .. "  -  $" .. it[3] end
  list.items = rows
end

nx.receive("shop", function(v) if type(v) == "table" then items = v.items or items; money = v.money or money; refresh() end end)
nx.receive("money", function(v) money = tonumber(v) or money; refresh() end)
nx.receive("bought", function(v) ui.toast("^2Bought: ^7" .. tostring(v), { time = 2 }); sound.play("items/gunpickup2.wav") end)
nx.receive("denied", function(v) ui.toast("^1" .. tostring(v), { time = 2 }) end)

nx.on("key", function(k, down)
  if down and k == input.keynum("F7") then ui.toggle(win); return true end
end)
refresh()
ui.theme.click_volume = vol.value / 100
