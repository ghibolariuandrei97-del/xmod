import time, json
from playwright.sync_api import sync_playwright
url = open("/tmp/xs.url").read().split()[0]
errs = []
def shot(pg, n): pg.screenshot(path=f"/tmp/shots/{n}.png")
def ev(pg, js): return pg.evaluate(js)
with sync_playwright() as p:
    b = p.chromium.launch(executable_path="/usr/bin/google-chrome", args=["--no-sandbox"])
    pg = b.new_page(viewport={"width": 1366, "height": 768})
    pg.on("console", lambda m: errs.append(m.type + ": " + m.text) if m.type == "error" else None)
    pg.on("pageerror", lambda e: errs.append("PAGEERROR " + str(e)))
    pg.goto(url); pg.wait_for_selector("body.ready", timeout=30000)
    # 1. a plugin with mistakes
    pg.click("#btn-new"); pg.fill("#np-name", "bad"); pg.click(".pick .opt[data-id=empty]"); pg.click("#np-ok")
    pg.wait_for_function("XS.tabs.length > 0"); time.sleep(0.8)
    ev(pg, """() => XS.editor.getModel().setValue(`xmod.register("bad", "1.0", "me")
xmod.on("client_putinsrver", function(id)
  xmod.msg.chat(id, "hi " .. xmod.player.nmae(id))
end)
xmod.cmd.say("/x", "", function(id)
  local t = nil
  print(t.x)
end)
`)""")
    time.sleep(1.2)
    shot(pg, "10_lint")
    print("PROBLEMS:", pg.inner_text("#panel-problems").replace("\n", " | ")[:600])
    # quick fix via code action
    pg.keyboard.press("F5"); time.sleep(2.5)
    shot(pg, "11_test_fail")
    print("OUTPUT:", pg.inner_text("#panel-output").replace("\n", " | ")[:900])
    # 2. hover docs
    ev(pg, """() => XS.editor.getModel().setValue('xmod.register("ok", "1.0", "me")\\nxmod.timer.every(5, function()\\n  xmod.msg.chat(0, "{g}hello")\\nend)\\n')""")
    time.sleep(0.8)
    box = pg.locator(".view-lines .view-line").nth(2).bounding_box()
    pg.mouse.move(box["x"] + 70, box["y"] + 8); time.sleep(1.5)
    shot(pg, "12_hover")
    hv = pg.query_selector(".monaco-hover:not(.hidden)")
    print("HOVER:", hv.inner_text()[:200].replace("\n", " | ") if hv else "none")
    # 3. test passes + chat panel
    pg.keyboard.press("Escape")
    pg.keyboard.press("F5"); time.sleep(2.5)
    print("OUTPUT2:", pg.inner_text("#panel-output").replace("\n", " | ")[:500])
    pg.click(".btab[data-panel=chat]"); time.sleep(0.4); shot(pg, "13_chat")
    # 4. library + doc
    pg.click(".act[data-view=library]"); pg.fill("#lib-filter", "set_health"); time.sleep(0.5)
    pg.click("#lib-list .item >> nth=0"); time.sleep(0.4); shot(pg, "14_library")
    pg.click("#doc-full"); time.sleep(1.5); shot(pg, "15_docs")
    # 5. examples + search
    pg.click(".act[data-view=examples]"); time.sleep(0.3); shot(pg, "16_examples")
    pg.click(".ex-card[data-id=ranks]"); pg.click("#np-ok"); time.sleep(1.5)
    pg.click(".act[data-view=search]"); pg.fill("#search-input", "xmod.player"); time.sleep(1.2); shot(pg, "17_search")
    print("SEARCH:", pg.inner_text("#search-results")[:150].replace("\n", " | "))
    # 6. light theme + romanian
    pg.click("#btn-theme"); pg.click("#btn-lang"); time.sleep(0.8)
    pg.keyboard.press("F5"); time.sleep(2.5)
    shot(pg, "18_light_ro")
    pg.click(".act[data-view=settings]"); time.sleep(0.3); shot(pg, "19_settings")
    # 7. save & reload persistence
    pg.keyboard.press("Control+s"); time.sleep(0.5)
    pg.reload(); pg.wait_for_selector("body.ready"); time.sleep(1.5)
    print("TABS after reload:", ev(pg, "() => XS.tabs.map(t => t.path)"))
    shot(pg, "20_reload")
    b.close()
print("ERRS:", "\n".join(errs[:20]))
