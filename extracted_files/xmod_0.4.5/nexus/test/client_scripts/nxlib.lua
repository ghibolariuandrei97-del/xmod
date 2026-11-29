-- test library: returns a table for nx.require
local M = { name = "nxlib" }
function M.add(a, b) return a + b end
return M
