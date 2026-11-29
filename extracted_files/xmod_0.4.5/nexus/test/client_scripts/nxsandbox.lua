-- checks the sandbox from the inside and reports "ok" or what leaked
local leaks = {}
local function want(cond, what) if not cond then leaks[#leaks + 1] = what end end
want(io == nil, "io"); want(os.execute == nil, "os.execute"); want(os.getenv == nil, "os.getenv"); want(os.remove == nil, "os.remove")
want(dofile == nil, "dofile"); want(loadfile == nil, "loadfile"); want(require == nil, "require"); want(package == nil, "package")
want(debug == nil, "debug"); want(string.dump == nil, "string.dump")
local f, err = load("\27Lua\84\0\25\147\13\10\26\10"); want(f == nil, "bytecode load")
want(load("return 1 + 1")() == 2, "text load works")
want(not pcall(setmetatable, {}, { __gc = function() end }), "__gc refused")
want(getmetatable("") == false, "string metatable protected")
local ok2 = pcall(function() local s = string.rep("x", 200 * 1024 * 1024) end); want(not ok2, "memory limit")
want(type(os.time()) == "number" and type(os.date("%Y")) == "string", "os.time/date")
nx.send("sandbox", #leaks == 0 and "ok" or table.concat(leaks, ","))
