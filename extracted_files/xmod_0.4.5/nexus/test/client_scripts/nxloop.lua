-- hostile: an endless loop hidden inside pcall, every frame. The watchdog must stop it each time and finally switch the script off.
nx.on("frame", function() pcall(function() while true do end end) end)
