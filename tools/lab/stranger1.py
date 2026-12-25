import json, os, sys, time
from playwright.sync_api import sync_playwright
URL = "https://tilefishdev.github.io/TileFish/"
IOS = "Mozilla/5.0 (iPhone; CPU iPhone OS 18_5 like Mac OS X) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/18.5 Mobile/15E148 Safari/604.1"
AND = "Mozilla/5.0 (Linux; Android 15; Pixel 9) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/141.0.0.0 Mobile Safari/537.36"
job = int(os.environ["JOB"]); name = ["chromium", "firefox", "webkit"][job]
LIST = """() => [...document.querySelectorAll('button,a,input,select,textarea,dialog,summary,[role],[tabindex]')].map(e => { const r = e.getBoundingClientRect(); const s = getComputedStyle(e);
 return [e.tagName.toLowerCase(), e.id, (e.className && e.className.baseVal === undefined ? e.className : ''), (e.getAttribute('aria-label') || e.innerText || e.value || '').slice(0, 60).replace(/\\s+/g, ' '), Math.round(r.x), Math.round(r.y), Math.round(r.width), Math.round(r.height), s.visibility + '/' + s.display, e.disabled ? 'disabled' : '', e.href || ''].join('|'); })"""
with sync_playwright() as p:
    b = getattr(p, name).launch()
    for dev, w, h in (("laptop", 1366, 768), ("phone", 390, 844)):
        for theme in ("light", "dark"):
            for slow in ((False, True) if name == "chromium" and theme == "light" else (False,)):
                kw = dict(viewport={"width": w, "height": h}, color_scheme=theme, locale="en-GB", timezone_id="Europe/London")
                if dev == "phone":
                    kw.update(has_touch=True, user_agent=IOS if name == "webkit" else AND, device_scale_factor=2)
                    if name != "firefox": kw["is_mobile"] = True
                c = b.new_context(**kw); pg = c.new_page(); tag = f"{name}-{dev}-{theme}" + ("-slow" if slow else "")
                log = []; sizes = []
                pg.on("console", lambda m: log.append(f"console {m.type}: {m.text[:300]}"))
                pg.on("pageerror", lambda e: log.append(f"pageerror: {str(e)[:300]}"))
                pg.on("requestfailed", lambda r: log.append(f"failed: {r.url} {r.failure}"))
                t0 = time.time()
                pg.on("requestfinished", lambda r: sizes.append((round(time.time() - t0, 2), r.url.split("TileFish/")[-1][:80])))
                if slow:
                    s = c.new_cdp_session(pg); s.send("Network.enable")
                    s.send("Network.emulateNetworkConditions", {"offline": False, "latency": 85, "downloadThroughput": 9e6 / 8, "uploadThroughput": 1.5e6 / 8})
                    s.send("Emulation.setCPUThrottlingRate", {"rate": 4 if dev == "phone" else 2})
                t0 = time.time()
                pg.goto(URL, wait_until="commit")
                for t in (1, 3, 10):
                    pg.wait_for_timeout(max(0, int((t0 + t - time.time()) * 1000)))
                    pg.screenshot(path=f"out/{tag}-{t}s.png")
                ov = pg.evaluate("[document.documentElement.scrollWidth, innerWidth, document.documentElement.scrollHeight, innerHeight]")
                res = pg.evaluate("performance.getEntriesByType('resource').map(r => [r.name.split('TileFish/').pop(), Math.round(r.startTime), Math.round(r.responseEnd), r.transferSize, r.encodedBodySize].join(' '))")
                open(f"out/{tag}.txt", "w").write("overflow %s\nLOG\n%s\nREQ\n%s\nRES\n%s\n" % (ov, "\n".join(log), "\n".join(map(str, sizes)), "\n".join(res)))
                if theme == "light" and not slow:
                    open(f"out/{tag}-list.txt", "w").write("\n".join(pg.evaluate(LIST)))
                    open(f"out/{tag}-aria.txt", "w").write(pg.locator("body").aria_snapshot())
                    pg.screenshot(path=f"out/{tag}-full.png", full_page=True)
                c.close()
    if name == "chromium":
        for dev, w, h in (("laptop", 1366, 768), ("phone", 390, 844)):
            c = b.new_context(viewport={"width": w, "height": h}, locale="en-GB"); pg = c.new_page()
            pg.goto("https://github.com/TilefishDev/TileFish", wait_until="load"); pg.wait_for_timeout(4000)
            for i in range(4):
                pg.screenshot(path=f"out/readme-{dev}-{i}.png"); pg.mouse.move(w * .35, 400); pg.mouse.wheel(0, h - 120); pg.wait_for_timeout(700)
            if dev == "laptop":
                open("out/readme.txt", "w").write(pg.locator("article.markdown-body").first.inner_text())
                open("out/readme-links.txt", "w").write("\n".join(pg.evaluate("[...document.querySelectorAll('article.markdown-body a')].map(a => a.innerText.trim().slice(0,60) + ' -> ' + a.href)")))
            c.close()
    b.close()
