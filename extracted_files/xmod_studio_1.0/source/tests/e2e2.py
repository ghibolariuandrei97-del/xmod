import sys, time, json
from playwright.sync_api import sync_playwright
url = open("/tmp/xs.url").read().split()[0]
errs = []
def shot(pg, n): pg.screenshot(path=f"/tmp/shots/{n}.png")
with sync_playwright() as p:
    b = p.chromium.launch(executable_path="/usr/bin/google-chrome", args=["--no-sandbox"])
    pg = b.new_page(viewport={"width": 1366, "height": 768})
    pg.on("console", lambda m: errs.append(m.type + ": " + m.text) if m.type in ("error",) else None)
    pg.on("pageerror", lambda e: errs.append("PAGEERROR " + str(e)))
    pg.goto(url); pg.wait_for_selector("body.ready", timeout=30000)
    # new plugin from template via the modal
    pg.click("#btn-new"); pg.wait_for_selector("#np-name")
    pg.fill("#np-name", "shop"); pg.click(".pick .opt[data-id=menu]"); pg.click("#np-ok")
    pg.wait_for_function("XS.tabs.length > 0"); time.sleep(1.5)
    shot(pg, "02_template")
    # type a buggy line at the end
    pg.evaluate("""() => { const m = XS.editor.getModel(); const n = m.getLineCount(); XS.editor.setPosition({lineNumber: n, column: 1}); XS.editor.focus(); }""")
    pg.keyboard.type("\nxmod.on(\"client_putinsrver\", function(id)\n  xmod.player.nmae(id)\n  if id != 1 then end\n")
    time.sleep(1.5)
    shot(pg, "03_errors")
    print("problems:", pg.inner_text("#panel-problems")[:800])
    # autocomplete: type xmod.player. and look at the suggestions
    pg.keyboard.type("xmod.player.he")
    time.sleep(1.0)
    shot(pg, "04_suggest")
    sug = pg.inner_text(".suggest-widget") if pg.query_selector(".suggest-widget.visible") else "NO WIDGET"
    print("suggest:", sug[:300].replace("\n", " | "))
    pg.keyboard.press("Tab"); time.sleep(0.6)
    line = pg.evaluate("() => { const m = XS.editor.getModel(); return m.getLineContent(XS.editor.getPosition().lineNumber) }")
    print("after tab:", repr(line))
    shot(pg, "05_params")
    b.close()
print("\n".join(errs[:30]))
