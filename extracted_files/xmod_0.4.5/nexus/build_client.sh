#!/bin/bash
# Builds the Nexus CLIENT (players' files): client.dll / client.so proxy + the example client plugin  ->  nexus/bin/
#   needs g++-multilib (Linux, -m32) and i686-w64-mingw32-g++ (Windows). HL SDK: ../deps/hlsdk (../fetch_deps.sh)
set -e; cd "$(dirname "$0")"; H="${HLSDK:-../deps/hlsdk}"; [ -d "$H/engine" ] || { echo "HL SDK not found at $H - run ../fetch_deps.sh"; exit 1; }
WHAT="${1:-all}"; mkdir -p bin
LUA="${LUADIR:-../deps/lua}"; [ -f "$LUA/lapi.c" ] || { echo "Lua 5.4 sources not found at $LUA - run ../fetch_deps.sh"; exit 1; }
CL_INC="-Iclient -I$LUA -I$H/engine -I$H/common -I$H/public -I$H/pm_shared -I$H/dlls -I$H/cl_dll"
# client Lua (NexusScript): Lua 5.4 compiled as C++ (errors unwind C++ frames), without io / package / debug / the stand-alone programs
LUA_SRC=$(for f in "$LUA"/*.c; do case "$(basename "$f")" in lua.c|luac.c|onelua.c|ltests.c|linit.c|liolib.c|loadlib.c|ldblib.c|lstrlib.c) ;; *) echo "$f";; esac; done; echo client/third_party/lstrlib_nx.c)
CXXF="-std=gnu++17 -O2 -fno-strict-aliasing -Wall -Wno-unused-function -Wno-misleading-indentation -Wno-write-strings -Wno-attributes -Wno-unknown-pragmas -Wno-endif-labels -Wno-parentheses"
SRC="client/proxy.cpp client/nexus_client.cpp client/nx_render.cpp client/nx_platform.cpp"
if [ "$WHAT" = linux ] || [ "$WHAT" = all ]; then
	mkdir -p bin/obj_l; for f in $LUA_SRC; do g++ -m32 -x c++ -std=gnu++17 -O2 -fPIC -fvisibility=hidden -w -DLUA_USE_LINUX -I"$LUA" -c "$f" -o bin/obj_l/$(basename "$f" .c).o; done
	g++ -m32 -shared -fPIC -fvisibility=hidden $CXXF $CL_INC $SRC bin/obj_l/*.o -o bin/client.so -static-libgcc -static-libstdc++ -ldl -lm -Wl,--no-undefined -Wl,--exclude-libs,ALL
	g++ -m32 -shared -fPIC -fvisibility=hidden $CXXF -Iinclude examples/client_plugin/fps_plugin.cpp -o bin/fps_plugin.so -static-libgcc -static-libstdc++ -Wl,--exclude-libs,ALL
fi
if [ "$WHAT" = windows ] || [ "$WHAT" = all ]; then
	M=i686-w64-mingw32-g++
	mkdir -p bin/obj_w; for f in $LUA_SRC; do $M -x c++ -std=gnu++17 -O2 -w -I"$LUA" -c "$f" -o bin/obj_w/$(basename "$f" .c).o; done
	$M -shared $CXXF $CL_INC $SRC bin/obj_w/*.o -o bin/client.dll -static -static-libgcc -static-libstdc++ -lshell32
	$M -shared $CXXF -Iinclude examples/client_plugin/fps_plugin.cpp -o bin/fps_plugin.dll -static -static-libgcc -static-libstdc++
fi
echo "OK: $(ls bin | tr '\n' ' ')"
