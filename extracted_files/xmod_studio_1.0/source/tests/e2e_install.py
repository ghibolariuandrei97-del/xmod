import time
from playwright.sync_api import sync_playwright
url = open("/tmp/xs.url").read().split()[0]
errs=[]
with sync_playwright() as p:
    b = p.chromium.launch(executable_path="/usr/bin/google-chrome", args=["--no-sandbox"])
    pg = b.new_page(viewport={"width": 1366, "height": 768})
    pg.on("pageerror", lambda e: errs.append(str(e)))
    pg.goto(url); pg.wait_for_selector("body.ready")
    pg.evaluate("() => { const s = JSON.parse(localStorage.getItem('xs.settings')||'{}'); s.serverDir='/tmp/fakesrv/cstrike'; localStorage.setItem('xs.settings', JSON.stringify(s)); }")
    pg.reload(); pg.wait_for_selector("body.ready"); time.sleep(1)
    pg.evaluate("async () => { await XS.createFromTemplate(TEMPLATES.find(t=>t.id==='translator'), 'hello') }"); time.sleep(1.2)
    pg.click("#btn-install"); time.sleep(1.5)
    pg.screenshot(path="/tmp/shots/21_install.png")
    print(pg.inner_text("#toasts"))
    b.close()
print(errs)
