import time
from playwright.sync_api import sync_playwright
url = open("/tmp/xs.url").read().split()[0]
with sync_playwright() as p:
    b = p.chromium.launch(executable_path="/usr/bin/google-chrome", args=["--no-sandbox"])
    pg = b.new_page(viewport={"width": 1366, "height": 768})
    c = pg.context.new_cdp_session(pg); c.send("Emulation.setCPUThrottlingRate", {"rate": 6})
    t0=time.time(); pg.goto(url); pg.wait_for_selector("body.ready", timeout=60000); print("boot x6 slower CPU:", round(time.time()-t0,2),"s")
    pg.evaluate("async () => { await XS.createFromTemplate(TEMPLATES.find(t=>t.id==='zombie'), 'z') }"); time.sleep(2)
    t0=time.time(); pg.keyboard.press("F5"); pg.wait_for_function("XS.report && XS.report.plugin && XS.report.plugin.name==='z'", timeout=60000); print("test run:", round(time.time()-t0,2),"s")
    pg.evaluate("() => { const e=XS.editor; e.setPosition({lineNumber: 5, column: 1}); e.focus(); }")
    t0=time.time(); pg.keyboard.type("local abc = xmod.player.health(1)\n", delay=0); print("typing 35 chars:", round(time.time()-t0,2),"s")
    m = pg.evaluate("() => performance.memory ? Math.round(performance.memory.usedJSHeapSize/1e6) : -1"); print("JS heap MB:", m)
    b.close()
