import sys, time, json
from playwright.sync_api import sync_playwright
url = open("/tmp/xs.url").read().split()[0]
errs = []
with sync_playwright() as p:
    b = p.chromium.launch(executable_path="/usr/bin/google-chrome", args=["--no-sandbox"])
    pg = b.new_page(viewport={"width": 1366, "height": 768})
    pg.on("console", lambda m: errs.append(m.type + ": " + m.text) if m.type in ("error", "warning") else None)
    pg.on("pageerror", lambda e: errs.append("PAGEERROR " + str(e)))
    t0 = time.time()
    pg.goto(url)
    pg.wait_for_selector("body.ready", timeout=30000)
    print("ready in", round(time.time() - t0, 2), "s")
    pg.screenshot(path="/tmp/shots/01_welcome.png")
    print("\n".join(errs[:30]))
    b.close()
