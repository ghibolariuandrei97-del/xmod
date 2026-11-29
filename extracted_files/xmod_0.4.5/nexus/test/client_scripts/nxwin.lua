-- opens a ui window with every widget (visual test of the ui library)
local ui = nx.require("ui")
local win = ui.window { title = "NexusScript UI", x = 380, y = 200, w = 360, h = 300 }
win:add(ui.label { x = 0, y = 0, text = "^3Hello^7 from a client script", markup = true })
local b = win:add(ui.button { x = 0, y = 28, w = 150, text = "Buy AK-47", tooltip = "$2700", on_click = function() nx.send("buy", "ak47") end })
win:add(ui.checkbox { x = 170, y = 32, text = "Night mode", value = true })
win:add(ui.slider { x = 0, y = 72, w = 200, min = 0, max = 100, value = 65, step = 1, format = "%d%%" })
win:add(ui.progress { x = 0, y = 104, w = 320, h = 14, value = 0.42, text = "XP 42%" })
local tb = win:add(ui.textbox { x = 0, y = 128, w = 220, placeholder = "clan tag", on_submit = function(t) nx.send("tag", t) end })
win:add(ui.list { x = 0, y = 166, w = 320, h = 70, items = { "^2de_dust2", "de_inferno", "de_nuke", "cs_office", "de_train" }, selected = 1 })
ui.open(win); win.alpha = 255
ui.toast("^2Connected^7 to the Nexus demo", { time = 30 })
nx.receive("win_test", function(v) if v == "type" then ui.focus(tb) end end)
return { win = win, button = b, textbox = tb }
