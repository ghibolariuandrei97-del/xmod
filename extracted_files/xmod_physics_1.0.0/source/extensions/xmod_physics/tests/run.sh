#!/bin/sh
# xmod_physics tests: the real ReGameDLL cs.so + xmod + xmod_physics in a mini engine/Metamod (mock_px.cpp) with a generated
# BSP map, driven by px_test.lua.     GAMEDLL=/path/to/cs.so PXSO=/path/to/xmod_physics_mm_i386.so ./run.sh
set -e; cd "$(dirname "$0")"; R=$(cd ../../.. && pwd); H=$R/deps/hlsdk
GAMEDLL=${GAMEDLL:-/home/claude/deps/bins/rg/bin/linux32/cstrike/dlls/cs.so}
PXSO=${PXSO:-$R/build/extensions/xmod_physics/xmod_physics_mm_i386.so}
T=${KEEP:-$(mktemp -d)}; [ -n "$KEEP" ] || trap 'rm -rf $T' EXIT; rm -rf $T/run $T/addons; mkdir -p $T
mkdir -p $T/run/gd/models $T/run/gd/sprites $T/run/gd/sound/debris
cp -r $R/addons $T/addons; ln -s ../../addons $T/run/gd/addons
cp $PXSO $T/addons/xmod/dlls/
rm -f $T/addons/xmod/configs/plugins-*.ini $T/addons/xmod/configs/extensions-*.ini $T/addons/xmod/data/*.kv 2>/dev/null || true
echo physics > $T/addons/xmod/configs/extensions-physics.ini
if [ -n "$DEMO" ]; then printf 'physics/physics_demo.lua\nphysics/examples/ex_gravgun.lua\nphysics/examples/ex_seesaw.lua\nphysics/examples/ex_trigger.lua\nphysics/examples/ex_cannon.lua\n' > $T/addons/xmod/configs/plugins.ini; export PXDEMO=1
  for f in sprites/zerogxplode.spr models/w_backpack.mdl models/w_hegrenade.mdl models/metalplategibs.mdl models/glassgibs.mdl sound/debris/bustmetal1.wav sound/debris/bustglass1.wav; do echo x > $T/run/gd/$f; done
else echo "px_test.lua" > $T/addons/xmod/configs/plugins.ini; cp ${PXTEST:-px_test.lua} $T/addons/xmod/plugins/px_test.lua; fi
for f in models/px_crate.mdl models/woodgibs.mdl sprites/laserbeam.spr sound/debris/bustcrate1.wav; do echo x > $T/run/gd/$f; done
g++ -m32 -std=gnu++17 -g -w -I$R/include -I$H/dlls -I$H/engine -I$H/common -I$H/pm_shared -I$H/public mock_px.cpp -o $T/run/mock_px -ldl
export GAMEDLL PXLIB=../addons/xmod/dlls/xmod_physics_mm_i386.so; cd $T/run; RC=0; ./mock_px > $T/out.txt 2>&1 || RC=$?
grep -E "PXT|PX TEST|ENGINE ERROR|engine errors|rror|==|\[physics\]|jolt" $T/out.txt | grep -v "^\[log\] \[xmod\] loaded" | head -200
cp $T/out.txt ${TMPDIR:-/tmp}/px_test_out.txt
if [ -n "$DEMO" ]; then grep -E "error|rror|== say|\[physics|physics_demo" $T/out.txt | head -80; cp $T/out.txt ${TMPDIR:-/tmp}/px_demo_out.txt; ! grep -qE "\] [Ee]rror|lua:[0-9]+:|!!! ENGINE ERROR" $T/out.txt && [ $RC = 0 ] && echo "DEMO OK" || { echo "DEMO FAILED"; exit 1; }; exit 0; fi
grep -q "PX TEST DONE: [0-9]* passed, 0 failed" $T/out.txt && [ $RC = 0 ] && echo "ALL PHYSICS TESTS PASSED" || { echo "PHYSICS TESTS FAILED (rc=$RC, full log: ${TMPDIR:-/tmp}/px_test_out.txt)"; exit 1; }
