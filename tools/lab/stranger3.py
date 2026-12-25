"""A visitor plays: mistakes first, then a game to the end, its review, the link, a reload."""
import os, sys, time
from collections import Counter
from playwright.sync_api import sync_playwright
URL = "https://tilefishdev.github.io/TileFish/"
IOS = "Mozilla/5.0 (iPhone; CPU iPhone OS 18_5 like Mac OS X) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/18.5 Mobile/15E148 Safari/604.1"
AND = "Mozilla/5.0 (Linux; Android 15; Pixel 9) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/141.0.0.0 Mobile Safari/537.36"
job = int(os.environ["JOB"])
name, dev, theme, mode, level = [("webkit", "phone", "dark", "Play", "Beginner"), ("webkit", "laptop", "light", "Play", "Strong"), ("webkit", "phone", "light", "Practice", "Easy"), ("chromium", "phone", "light", "Play", "Strong"),
    ("chromium", "phone", "light", "Practice", "Casual"), ("firefox", "laptop", "dark", "Practice", "Easy"), ("webkit", "phone", "light", "Play", "Strong"), ("chromium", "laptop", "light", "Play", "Strong")][job]
WORDS = {w.strip().upper() for w in open("ENABLE.txt") if w.strip().isalpha()}
SHORT = [w for w in WORDS if 2 <= len(w) <= 7]
T = f"{name}-{dev}-{mode}-{level}"; log = open(f"out/{T}.log", "w"); n = 0


def say(*a):
    print(*a, file=log, flush=True)


def moves(rack, bd, longest=5):
    """Plays of words up to `longest` letters: [(cells, word)], cells = [(square, letter)] to put down."""
    at = lambda r, c: bd[r * 15 + c] if 0 <= r < 15 and 0 <= c < 15 else ""
    have = Counter(rack); out = []
    if not any(bd):
        return [([(7 * 15 + 7 + i, ch) for i, ch in enumerate(w)], w) for w in SHORT if len(w) <= longest and not Counter(w) - have]
    letters = {x for x in bd if x}
    fit = {L: [w for w in SHORT if len(w) <= longest and L in w and not Counter(w) - (have + Counter(L))] for L in letters}
    for q in range(225):
        L = bd[q]
        if not L: continue
        for w in fit[L]:
            for i, ch in enumerate(w):
                if ch != L: continue
                for dr, dc in ((0, 1), (1, 0)):
                    r, c = q // 15 - dr * i, q % 15 - dc * i; e = len(w)
                    if r < 0 or c < 0 or r + dr * (e - 1) > 14 or c + dc * (e - 1) > 14: continue
                    if at(r - dr, c - dc) or at(r + dr * e, c + dc * e): continue
                    cells, ok = [], True
                    for k, x in enumerate(w):
                        rr, cc = r + dr * k, c + dc * k; y = at(rr, cc)
                        if y:
                            ok = y == x
                        else:
                            cells.append((rr * 15 + cc, x)); s = x; a, b = rr - dc, cc - dr
                            while at(a, b): s = at(a, b) + s; a -= dc; b -= dr
                            a, b = rr + dc, cc + dr
                            while at(a, b): s += at(a, b); a += dc; b += dr
                            ok = len(s) == 1 or s in WORDS
                        if not ok: break
                    if ok and cells and not Counter(x for _, x in cells) - have: out.append((cells, w))
    return out


def hook(*e):
    import traceback; say("".join(traceback.format_exception(*e))[-900:]); sys.__excepthook__(*e)


sys.excepthook = hook
with sync_playwright() as p:
    b = getattr(p, name).launch()
    kw = dict(viewport={"width": 1366, "height": 648} if dev == "laptop" else {"width": 390, "height": 664}, locale="en-GB", timezone_id="Europe/London", color_scheme=theme)
    if dev == "phone": kw.update(has_touch=True, is_mobile=True, user_agent=IOS if name == "webkit" else AND, device_scale_factor=2)
    if name == "chromium": kw["permissions"] = ["clipboard-read", "clipboard-write"]
    c = b.new_context(**kw); pg = c.new_page(); pg.set_default_timeout(8000)
    pg.on("console", lambda m: say("CONSOLE", m.type, m.text[:300]) if m.type == "error" and "stylesheet" not in m.text else None)
    pg.add_init_script("if (navigator.clipboard) { const w = navigator.clipboard.writeText.bind(navigator.clipboard); navigator.clipboard.writeText = t => { window.__link = t; return w(t); }; }")
    pg.on("pageerror", lambda e: say("PAGEERROR", str(e)[:300])); pg.on("dialog", lambda d: (say("DIALOG", d.type, d.message), d.accept()))
    act = (lambda l: l.tap()) if dev == "phone" else (lambda l: l.click())
    t0 = time.time(); clicks = 0

    def shot(what):
        global n
        n += 1; pg.screenshot(path=f"out/{T}-{n:02d}-{what}.png")

    def tap(sel, what=None):
        global clicks
        try:
            act(pg.locator(sel).first); clicks += 1; pg.wait_for_timeout(180); return True
        except Exception as e:
            say("FAIL", what or sel, str(e)[:250].replace("\n", " ")); shot("FAIL"); return False

    board = lambda: pg.evaluate("[...document.querySelectorAll('#board [data-sq]')].map(e => { const t = e.querySelector('.ch'); return t ? t.textContent.trim().toUpperCase() : ''; })")
    rack = lambda: pg.evaluate("[...document.querySelectorAll('#rack .tile')].map(e => e.getAttribute('aria-label'))")
    status = lambda: pg.evaluate("['#status', '#toast', '#preview', '.preview', '#move-info', '#panel-hint', '#hint'].map(s => document.querySelector(s)).filter((e, i, a) => e && a.indexOf(e) == i && getComputedStyle(e).display != 'none').map(e => e.innerText.replace(/\\s+/g, ' ').trim()).filter(Boolean).join(' || ')")
    where = lambda: pg.evaluate("['#board', '#rack', '#btn-play'].map(s => { const r = document.querySelector(s).getBoundingClientRect(); return Math.round(r.x) + ',' + Math.round(r.y) + ',' + Math.round(r.width); }).join('  ') + '  scroll ' + scrollX + ',' + scrollY + ' width ' + document.documentElement.scrollWidth")
    playable = lambda: pg.locator("#btn-play").is_enabled()

    def put(cells, drag=False):
        for sq, ch in cells:
            tile = pg.locator(f'#rack .tile:not(.used)[aria-label="{ch}"]').first; to = pg.locator(f'#board [data-sq="{sq}"]')
            if drag and dev == "laptop":
                x, y = tile.bounding_box(), to.bounding_box(); pg.mouse.move(x["x"] + x["width"] / 2, x["y"] + x["height"] / 2); pg.mouse.down()
                pg.mouse.move(y["x"] + 5, y["y"] + 30, steps=6); pg.mouse.move(y["x"] + y["width"] / 2, y["y"] + y["height"] / 2, steps=3); pg.mouse.up()
            elif drag and name == "chromium":
                x, y = tile.bounding_box(), to.bounding_box(); s = c.new_cdp_session(pg); a = (x["x"] + x["width"] / 2, x["y"] + x["height"] / 2); z = (y["x"] + y["width"] / 2, y["y"] + y["height"] / 2)
                s.send("Input.dispatchTouchEvent", {"type": "touchStart", "touchPoints": [{"x": a[0], "y": a[1]}]})
                for k in range(1, 11):
                    s.send("Input.dispatchTouchEvent", {"type": "touchMove", "touchPoints": [{"x": a[0] + (z[0] - a[0]) * k / 10, "y": a[1] + (z[1] - a[1]) * k / 10}]}); pg.wait_for_timeout(16)
                    if k == 7 and n < 12: shot("dragging")
                s.send("Input.dispatchTouchEvent", {"type": "touchEnd", "touchPoints": []})
            else:
                act(to); pg.wait_for_timeout(80); act(tile)
            pg.wait_for_timeout(120)

    def watch(pg, what, t):
        """The review: every new line of its progress, and the red notice if it comes."""
        last = None; busy = 0
        while time.time() - t < 170:
            x = pg.evaluate("(document.querySelector('main').innerText.match(/Analysing move \\d+ of \\d+/) || [''])[0]"); y = pg.evaluate("[...document.querySelectorAll('body *')].filter(e => !e.children.length || e.id == 'banner').filter(e => e.offsetWidth && /stopped unexpectedly|out of memory/i.test(e.innerText)).map(e => e.innerText)[0] || ''")
            if y: say(f"   {what}: NOTICE after {time.time() - t:.0f}s at '{last}': {y}"); return
            if x: last = x; busy = time.time()
            elif time.time() - (busy or t) > 6: say(f"   {what}: finished after {busy - t if busy else 0:.0f}s, last '{last}'"); return
            pg.wait_for_timeout(400)
        say(f"   {what}: still at '{last}' after 170 s")

    def write(cells):
        """Touch the first square, then the tiles in order (or type them on the laptop)."""
        act(pg.locator(f'#board [data-sq="{cells[0][0]}"]')); pg.wait_for_timeout(200)
        for sq, ch in cells:
            if dev == "laptop": pg.keyboard.press(ch.lower())
            else: act(pg.locator(f'#rack .tile:not(.used)[aria-label="{ch}"]').first)
            pg.wait_for_timeout(200)

    def answer():
        """Wait until it is the visitor's turn again; log every text of the status line on the way."""
        t = time.time(); last = None
        while time.time() - t < 25:
            s = status()
            if s != last: say(f"      {time.time() - t:5.2f}s status: {s[:260]}"); last = s
            if pg.locator("#end").is_visible(): return False
            if "your move" in s.lower() and time.time() - t > .3: return True
            pg.wait_for_timeout(60)
        say("   NO ANSWER in 25 s"); shot("no-answer"); return True

    pg.goto(URL); pg.wait_for_selector("#btn-start", state="visible"); say(f"card visible after {time.time() - t0:.1f}s, words on it {len(pg.locator('#start').inner_text().split())}")
    for label in (mode, level):
        if label not in ("Play", "Strong"): act(pg.locator("#start").get_by_role("radio", name=label, exact=True).first)
    tap("#btn-start"); pg.wait_for_selector("#rack .tile >> nth=6"); say(f"rack visible after {time.time() - t0:.1f}s, clicks {clicks}")
    bd = board(); rk = rack(); say("rack", rk, where())

    # mistake 1: a good word in the wrong place (the first word must cover the middle)
    good = sorted(moves([x for x in rk if len(x) == 1], bd), key=lambda m: -len(m[1])) or [([(112, rk[0])], rk[0])]
    say("word", good[0][1]); far = [(sq - 60, ch) for sq, ch in good[0][0]]
    # as Help says: "tap a tile and then a square", at a person's speed
    act(pg.locator("#rack .tile").first); pg.wait_for_timeout(900); say("   touched the tile", rk[0], "-> on the board at once:", [i for i, x in enumerate(board()) if x]); shot("tile-touched")
    act(pg.locator('#board [data-sq="52"]')); pg.wait_for_timeout(900); say("   then touched square 4H -> tile is at:", [i for i, x in enumerate(board()) if x], status()); shot("then-square"); tap("#btn-recall")
    act(pg.locator("#rack .tile").first); pg.wait_for_timeout(500); act(pg.locator('#board [data-sq="112"]')); pg.wait_for_timeout(700); say("   after Recall: tile, then the middle square -> tile is at:", [i for i, x in enumerate(board()) if x], status()); shot("second-try"); tap("#btn-recall")
    write(far); say("   off the middle:", status(), "| Play enabled:", playable(), "|", where()); shot("off-middle")
    if playable(): tap("#btn-play"); say("   pressed Play:", status()); shot("off-middle-played")
    tap("#btn-recall"); say("   after Recall:", status(), rack())
    # mistake 2: a word that does not exist, on the middle
    bad = next((x for x in (rk[2:5], rk[4:7], rk[0:3]) if all(len(y) == 1 for y in x) and "".join(x) not in WORDS), rk[:3])
    write([(112 + i, ch) for i, ch in enumerate(bad)]); say("   not a word", bad, ":", status(), "| Play enabled:", playable()); shot("not-a-word")
    if playable(): tap("#btn-play"); pg.wait_for_timeout(400); say("   pressed Play:", status()); shot("not-a-word-played")
    # taking one tile back by touching it on the board
    act(pg.locator('#board [data-sq="112"]')); pg.wait_for_timeout(250); say("   touched the tile on the board:", "".join(board()[112:115]), rack()); tap("#btn-recall")
    # the first real move, tiles dragged
    (put(good[0][0], drag=True) if dev == "laptop" else write(good[0][0])); say("   dragged", good[0][1], "board:", "".join(board()), "|", status(), "| Play enabled:", playable(), "|", where()); shot("first-word")
    if "".join(board()) != good[0][1]:
        say("   DRAG did not put the word down"); tap("#btn-recall"); write(good[0][0]); say("   written:", "".join(board()), status())
    if not playable(): tap("#btn-recall"); tap("#btn-pass"); tap("#btn-pass")
    else: tap("#btn-play")
    say(f"first move played after {time.time() - t0:.1f}s of machine time"); shot("after-play"); answer(); shot("answered"); say("  ", where())

    turn = 1; passes = 0; over = False
    while turn < 40 and not over:
        if pg.locator("#end").is_visible(): break
        turn += 1; rk = rack(); bd = board()
        if turn == 2:  # tiles that touch nothing
            free = [q for q in (15, 16, 17)] if not any(bd[0:60]) else [211, 212, 213]
            use = [x for x in rk if len(x) == 1][:3]; put(list(zip(free, use))); say("turn 2, touching nothing:", status(), "| Play enabled:", playable()); shot("not-connected"); tap("#btn-recall")
        if turn == 3:  # exchange two tiles
            tap("#btn-exchange"); say("turn 3, Exchange pressed:", status(), "| buttons:", pg.evaluate("[...document.querySelectorAll('#controls button')].filter(e => e.offsetWidth).map(e => e.innerText.trim() + (e.disabled ? ' (off)' : '')).join(', ')")); shot("exchange")
            for i in (0, 1): act(pg.locator("#rack .tile").nth(i)); pg.wait_for_timeout(150)
            say("   two tiles picked:", status(), "| buttons:", pg.evaluate("[...document.querySelectorAll('#controls button')].filter(e => e.offsetWidth).map(e => e.innerText.trim() + (e.disabled ? ' (off)' : '')).join(', ')")); shot("exchange-picked")
            tap("#btn-play" if playable() else "#btn-exchange"); say("   done:", status(), rack()); over = not answer(); continue
        if mode == "Practice" and turn in (4, 5) and pg.locator("#btn-hint").is_visible():
            for i in range(3):
                tap("#btn-hint"); pg.wait_for_timeout(3500); say(f"   hint press {i + 1}:", status(), "| side:", pg.locator("aside").inner_text().replace("\n", " ")[:500]); shot(f"hint{i + 1}")
        if turn == 5:  # menus, then a reload in the middle of the game
            tap("#btn-help"); pg.wait_for_timeout(300); tap("#btn-help-close"); tap("#btn-new"); pg.wait_for_timeout(500); say("   New game pressed in the middle:", pg.locator("#start").inner_text().replace("\n", " ")[:260]); shot("new-in-game")
            say("   close button there:", pg.locator("#btn-start-close").is_visible()); (tap("#btn-start-close") if pg.locator("#btn-start-close").is_visible() else pg.keyboard.press("Escape")); before = "".join(board())
            pg.reload(); pg.wait_for_timeout(2500); shot("reloaded"); say("   reloaded, Resume there:", pg.locator("#btn-resume").is_visible())
            if pg.locator("#btn-resume").is_visible(): tap("#btn-resume"); pg.wait_for_timeout(1200)
            say("   same board after the reload:", before == "".join(board()), status()); rk = rack(); bd = board()
        ms = sorted(moves([x for x in rk if len(x) == 1], bd, 5 if turn < 8 else 7), key=lambda m: -len(m[0]))
        if not ms:
            say(f"turn {turn}: no play with {rk}, pass"); tap("#btn-pass"); pg.wait_for_timeout(200); say("   ", status()); passes += 1; pg.locator("#btn-pass").is_enabled() and tap("#btn-pass")
            if turn < 12: shot("pass")
        else:
            put(ms[0][0]); s = status(); w0 = where()
            if turn <= 7: say(f"turn {turn}: {ms[0][1]} with {rk} | {s} | Play enabled: {playable()} | {w0}")
            if turn in (4, 6): shot(f"turn{turn}")
            if not playable(): say("   REFUSED", ms[0], status()); shot("refused"); tap("#btn-recall"); tap("#btn-pass")
            else: tap("#btn-play")
        if passes > 6: break
        over = not answer()
        if turn == 6: shot("move6"); say("  ", where())
    say("turns", turn, "passes", passes); pg.wait_for_timeout(1500); shot("end"); say("end card:", pg.locator("#end").inner_text().replace("\n", " ")[:600] if pg.locator("#end").is_visible() else "none")
    if pg.locator("#btn-end-share").is_visible():
        tap("#btn-end-share"); pg.wait_for_timeout(500); say("share:", status(), "| end card:", pg.locator("#end").inner_text().replace("\n", " ")[-200:]); shot("shared")
        link = pg.evaluate("window.__link || ''"); say("LINK", link)
    if pg.locator("#btn-review").is_visible():
        tap("#btn-review"); t = time.time(); pg.wait_for_timeout(2500); shot("review-3s"); say("review 3 s:", pg.locator("main").inner_text().replace("\n", " ")[-900:])
        watch(pg, "own review", t); shot("review-done"); say("text:", pg.locator("main").inner_text().replace("\n", " ")[-1500:])
        for i in range(3): tap("#rv-prev")
        pg.wait_for_timeout(800); shot("review-back3")
    c.close()
    for eng in ("webkit", name) if name != "webkit" else ("webkit", "chromium"):  # the friend who gets the link
        k2 = dict(kw); k2.pop("permissions", None)
        q = getattr(p, eng).launch(); pg = q.new_context(**k2).new_page(); t = time.time(); pg.goto(link); pg.wait_for_timeout(3000); shot(f"link-{eng}"); watch(pg, "link in " + eng, t); shot(f"link-{eng}-done"); q.close()
    b.close()
