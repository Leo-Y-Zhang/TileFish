import os, time
from playwright.sync_api import sync_playwright
URL = "https://tilefishdev.github.io/TileFish/"
IOS = "Mozilla/5.0 (iPhone; CPU iPhone OS 18_5 like Mac OS X) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/18.5 Mobile/15E148 Safari/604.1"
AND = "Mozilla/5.0 (Linux; Android 15; Pixel 9) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/141.0.0.0 Mobile Safari/537.36"
job = int(os.environ["JOB"]); name, dev = [("chromium", "laptop"), ("chromium", "phone"), ("webkit", "phone"), ("firefox", "laptop")][job]
STRIP = """() => { const m = document.querySelector('main').cloneNode(true); m.querySelectorAll('#board > *').forEach((e, i) => { if (i > 2) e.remove(); }); return m.outerHTML.replace(/<svg.*?<\\/svg>/gs, '<svg/>').replace(/\\s+/g, ' '); }"""
VIS = "[...document.querySelectorAll('.sheet, .toast, #banner')].filter(e => getComputedStyle(e).display != 'none' && e.innerText.trim()).map(e => '#' + e.id + ': ' + e.innerText.replace(/\\s+/g, ' ').slice(0, 1500))"
with sync_playwright() as p:
    b = getattr(p, name).launch()
    # what is really visible: a browser's own bars take about 120 px of a 768 px laptop and 180 px of an 844 px phone
    kw = dict(viewport={"width": 1366, "height": 648} if dev == "laptop" else {"width": 390, "height": 664}, locale="en-GB", timezone_id="Europe/London")
    if dev == "phone":
        kw.update(has_touch=True, is_mobile=True, user_agent=IOS if name == "webkit" else AND, device_scale_factor=2)
    c = b.new_context(**kw); pg = c.new_page(); pg.set_default_timeout(8000)
    T = f"{name}-{dev}"; log = open(f"out/{T}.log", "w"); n = 0
    pg.on("pageerror", lambda e: print("PAGEERROR", str(e)[:300], file=log))
    pg.on("dialog", lambda d: (print("DIALOG", d.type, d.message, file=log), d.dismiss()))
    act = (lambda l: l.tap()) if dev == "phone" else (lambda l: l.click())
    start = pg.locator("#start")
    say = lambda *a: print(*a, file=log, flush=True)
    vis = lambda: pg.evaluate(VIS)

    def shot(what):
        global n
        n += 1; pg.screenshot(path=f"out/{T}-{n:02d}-{what}.png")

    def step(what, f):
        try:
            f(); say("OK", what)
        except Exception as e:
            say("FAIL", what, str(e)[:400]); shot("FAIL")

    def pick(label):
        step("choose " + label, lambda: act(start.get_by_role("radio", name=label, exact=True).first))
        pg.wait_for_timeout(500); say("   card:", start.inner_text().replace("\n", " / ")[:1800])

    pg.goto(URL); pg.wait_for_timeout(2500); shot("first")
    for label in ("Practice", "Two players", "Analyse", "Play", "Beginner", "Easy", "Champion", "Strong", "Common", "Oxford", "NWL 2023", "Collins 2024"):
        pick(label)
    shot("collins"); pg.locator("#btn-start").scroll_into_view_if_needed(); shot("collins-bottom")
    step("start with Collins", lambda: act(pg.locator("#btn-start"))); pg.wait_for_timeout(2500); shot("collins-start"); say("   now:", vis())
    pg.reload(); pg.wait_for_timeout(2500); say("   after reload:", vis())
    pick("NASPA")
    step("advanced", lambda: act(pg.locator("#start summary").first)); pg.wait_for_timeout(400)
    say("   card:", start.inner_text().replace("\n", " / ")[:3500]); shot("advanced")
    pg.evaluate("localStorage.clear()"); pg.reload(); pg.wait_for_timeout(2500)
    pg.keyboard.press("Escape"); pg.wait_for_timeout(400); shot("escape"); say("   after Escape:", vis()[:1])
    if not pg.locator("#btn-start").is_visible():
        act(pg.locator("#btn-new")); pg.wait_for_timeout(400)
    step("start", lambda: act(pg.locator("#btn-start"))); pg.wait_for_timeout(1500); shot("game"); say("   now:", vis())
    open(f"out/{T}-main.html", "w").write(pg.evaluate(STRIP))
    noncell = lambda: "\n".join(l for l in pg.locator("body").aria_snapshot().split("\n") if "gridcell" not in l)
    open(f"out/{T}-aria.txt", "w").write(noncell())
    step("help", lambda: act(pg.locator("#btn-help"))); pg.wait_for_timeout(700); shot("help")
    open(f"out/{T}-help.txt", "w").write(pg.locator("#help").inner_text())
    step("close help", lambda: act(pg.locator("#btn-help-close"))); pg.wait_for_timeout(300)
    step("games", lambda: act(pg.locator("#btn-games"))); pg.wait_for_timeout(700); shot("games"); say("   now:", vis())
    step("close games", lambda: act(pg.locator("#btn-games-close"))); pg.wait_for_timeout(300)
    step("puzzle", lambda: act(pg.locator("#btn-puzzle"))); pg.wait_for_timeout(1500); shot("puzzle"); say("   now:", vis())
    pg.wait_for_timeout(6000); shot("puzzle8s")
    open(f"out/{T}-puzzle.txt", "w").write(noncell()); open(f"out/{T}-puzzle.html", "w").write(pg.evaluate(STRIP))
    pg.reload(); pg.wait_for_timeout(2500); shot("reload"); say("   after reload:", vis())
    c.close(); b.close()
