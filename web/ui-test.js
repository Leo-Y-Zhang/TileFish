// CI check of the page itself, not only the engine: drives the built page (web/dist) in a
// real browser through what a visitor does, and fails on any page error.  A Practice game
// is played with the page's own controls (a hint, a take-back), then to the end; the review
// judges both sides; the game's link opens in a fresh browser; the daily puzzle, the day's
// endgame and another endgame puzzle are solved; the cards keep the keyboard focus; a board
// set up by hand is analysed.  First, input from outside the page (a game file, a backup, a
// pasted position, the browser's storage, a game link) is shown to run no script, forge no
// engine answer, break no start-up and be refused at once when it is far too long.  A page
// visited once opens and plays with the site gone (`node web/ui-test.js offline`: only that; `first`: only the first visit).
//   npm install --no-save playwright@1.56.1   (once; it can use the system's Chrome)
//   node web/ui-test.js
"use strict";
const http = require("http");
const fs = require("fs");
const path = require("path");
let chromium;
try {
  ({ chromium } = require("playwright"));
} catch (e) {
  console.error("web/ui-test.js needs Playwright: npm install --no-save playwright@1.56.1");
  process.exit(2);
}

// Play becomes ready after checkPending receives engine validation and scoring.
const PLAY_READY_TIMEOUT = 60000;
// docs/example.gcg before move 20: four tiles in the bag.
const FEW_TILES = "7G6T/1XI2FOAL5I/1UN1G2MADWOMEN/2T1O1VETOED2K/2I1B2NEWT3E/2T1OP1E6R/1NU2Y1S6E/1ALLURES6D/1RE2A2BE5/1C1A1N2EH5/HOODY3L6/3I4t6/3P4E6/3I4R6/3CIGARS6 AAFIJUV/ 392/363 0";
const DIST = path.join(__dirname, "dist");
const TYPES = { ".html": "text/html", ".js": "text/javascript", ".css": "text/css", ".wasm": "application/wasm", ".json": "application/json",
  ".webmanifest": "application/manifest+json", ".svg": "image/svg+xml", ".png": "image/png", ".woff2": "font/woff2", ".txt": "text/plain" };
function serve() {
  const server = http.createServer((req, res) => {
    let p = decodeURIComponent(new URL(req.url, "http://x").pathname);
    if (p.endsWith("/")) p += "index.html";
    const file = path.join(DIST, path.normalize(p));
    if (!file.startsWith(DIST) || !fs.existsSync(file) || fs.statSync(file).isDirectory()) { res.writeHead(404); res.end(); return; }
    res.writeHead(200, { "Content-Type": TYPES[path.extname(file)] || "application/octet-stream" });
    fs.createReadStream(file).pipe(res);
  });
  return new Promise((resolve) => server.listen(0, "127.0.0.1", () => resolve(server)));
}

const errors = [];
const pageLogs = new WeakMap();
function check(cond, what) {
  if (!cond) throw new Error("FAIL: " + what);
  console.log("  ok    " + what);
}
function watch(page, tag) {
  const logs = { consoleMessages: [], pageErrors: [] };
  pageLogs.set(page, logs);
  page.on("pageerror", (e) => {
    logs.pageErrors.push(e.stack || e.message);
    errors.push(tag + " page error: " + e.message);
  });
  page.on("console", (m) => {
    logs.consoleMessages.push(m.type() + ": " + m.text());
    if (logs.consoleMessages.length > 20) logs.consoleMessages.shift();
    if (m.type() === "error") errors.push(tag + " console error: " + m.text());
  });
}
async function waitFor(page, label, wait) {
  try {
    return await wait();
  } catch (e) {
    if (e.name === "TimeoutError") {
      let timer;
      try {
        console.error("Timeout waiting for " + label);
        console.error("Page logs:", pageLogs.get(page));
        // Bound diagnostics too, in case the page no longer responds.
        const state = await Promise.race([
          page.evaluate(() => ({
            mode: typeof G === "undefined" ? null : G?.mode,
            busy: typeof busy === "undefined" ? null : busy,
            analysing: typeof analysing === "undefined" ? null : analysing,
            playDisabled: document.getElementById("btn-play")?.disabled ?? null,
            pendingTiles: typeof pending === "undefined" ? null : pending.size,
          })),
          new Promise((resolve) => { timer = setTimeout(() => resolve("page state unavailable after 5 s"), 5000); }),
        ]);
        console.error("Page state:", state);
      } catch (diagnosticError) {
        // A closed page or failed evaluation must not replace the original timeout.
        try { console.error("Could not collect page state:", diagnosticError.message); } catch (_) { /* best effort */ }
      } finally {
        clearTimeout(timer);
      }
    }
    throw e;
  }
}
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

async function launch() {
  try { return await chromium.launch(); } catch (e) { return chromium.launch({ channel: "chrome" }); }  // Playwright's own browser, else the system's Chrome
}

// ---------- untrusted input ----------
// A game file, a backup, a pasted position, the browser's storage and a game link all come
// from outside the page.  None may run script in it (each payload here would set
// window.__xss), reach the engine as more than one command, keep the page from starting, or
// keep it busy for long.  Each case has a fresh browser context; a failed check is noted and
// the other cases still run.
const XSS = (n) => "<img src=x onerror=window.__xss=" + n + ">";
const longGcg = (n) => "#character-encoding UTF-8\n#player1 a a\n#player2 b b\n" +
  Array.from({ length: n }, (_, i) => ">" + (i % 2 ? "b" : "a") + ": AEINRST - +0 0\n").join("");
async function untrustedInput(browser, base) {
  const failed = [];
  const expect = (cond, what) => {
    console.log((cond ? "  ok    " : "  FAIL  ") + what);
    if (!cond) failed.push(what);
  };
  const until = (page, fn, arg, ms) => page.waitForFunction(fn, arg, { timeout: ms }).then(() => true, () => false);
  const clean = (page) => page.evaluate(() => window.__xss === undefined);
  // Each case: a fresh context, the page cross-origin isolated (its one reload), quick reviews.
  const scenario = async (tag, fn) => {
    const ctx = await browser.newContext({ viewport: { width: 1280, height: 900 } });
    try {
      const page = await ctx.newPage();
      watch(page, tag);
      await page.goto(base);
      await waitFor(page, tag + " service worker isolation", () => page.waitForFunction(() => self.crossOriginIsolated, null, { timeout: 30000 }));
      await page.evaluate(() => localStorage.setItem("tilefish.reviewSecs", "0.3"));
      await fn(page, errors.length);
    } catch (e) {
      expect(false, tag + ": " + e.message.split("\n")[0]);
    } finally {
      await ctx.close();
    }
  };

  // A Tilefish file whose verdict carries markup in a number's place (the review's example).
  await scenario("file page", async (page, errs) => {
    const file = { version: 1, seed: 1, mode: "practice", level: "strong", lexicon: "ENABLE", clockMin: 0, firstSide: 0, human: 0, used: [0, 0], over: true,
      record: [{ move: "pass", side: 0 }], verdicts: { 0: { rack: "AEINRST", played: "pass", best: "pass", bestScore: XSS(1) } } };
    await page.click('#start [data-v="analysis"]');
    await page.setInputFiles("#file-in", { name: "game.json", mimeType: "application/json", buffer: Buffer.from(JSON.stringify(file)) });
    const opened = await until(page, () => G && reviewAt >= 0 && !analysing && !busy && document.querySelector("#review .coach:not(.pending)"), null, 60000);
    await sleep(1000);
    expect(await clean(page), "a game file's verdict runs no script");
    expect(opened && errors.length === errs, "the game in that file still opens in the review and is judged");
    // Search time from a file or from storage stays within the page's own settings.
    const slow = { version: 1, seed: 7, mode: "practice", level: "strong", lexicon: "ENABLE", clockMin: 0, firstSide: 0, human: 0, think: "100000",
      used: [0, 0], over: false, record: [] };
    await page.click("#btn-new");
    await page.setInputFiles("#file-in", { name: "slow.json", mimeType: "application/json", buffer: Buffer.from(JSON.stringify(slow)) });
    const resumed = await until(page, () => G && G.mode === "practice" && G.seed === 7 && S && !busy && humanTurn(), null, 60000);
    const spec = await page.evaluate(() => (G && G.mode === "practice" ? botSpec() : ""));
    const t = +(/time=([\d.]+)/.exec(spec) || [])[1];
    expect(resumed && t > 0 && t <= 60, "a file's thinking time is kept within 60 s (" + spec + ")");
    const rs = await page.evaluate(() => { localStorage.setItem("tilefish.reviewSecs", "100000"); const s = reviewSecs(); localStorage.setItem("tilefish.reviewSecs", "0.3"); return s; });
    expect(rs > 0 && rs <= 3, "a stored review depth is kept within the page's own (" + rs + " s)");
    // A GCG file far longer than any game is refused before the engine reads it.
    await page.click("#btn-new");
    await page.setInputFiles("#file-in", { name: "long.gcg", mimeType: "text/plain", buffer: Buffer.from(longGcg(3000)) });
    const refused = await until(page, () => /too long|could not be read/i.test(document.getElementById("loading-text").textContent) && !document.getElementById("loading").hidden, null, 10000);
    expect(refused && (await page.evaluate(() => !(G && G.gcg))), "a GCG file of 3000 moves is refused at once");
  });

  // A backup with markup in its stats and in a game's verdicts, and an empty unfinished game.
  await scenario("backup page", async (page, errs) => {
    const at = "2026-12-01T10:00:00.000Z";
    const game = { id: "evil1", version: 1, seed: 1, mode: "practice", level: "strong", lexicon: "ENABLE", clockMin: 0, firstSide: 0, human: 0, used: [0, 0], over: true,
      record: [{ move: "pass", side: 0, used: [0, 0] }], result: { final: [0, 0], winner: -1, reason: "out", penalties: [0, 0], endedAt: at },
      verdicts: { 0: { rack: "AEINRST", played: "pass", best: "pass", bestScore: XSS(2), alts: [{ move: "pass", score: XSS(2), win: 0.5, value: 0 }] } } };
    const backup = { app: "tilefish", version: 1, saved: at,
      games: [{ id: "evil1", date: at, title: "Practice", names: ["You", "Tilefish"], final: [0, 0], game }],
      stats: [{ id: "evil1", d: at, mode: "practice", level: "strong", lex: "ENABLE", me: XSS(2), opp: 0, r: 1, bingos: 0, n: 1, best: { move: "8H AB", score: XSS(2) }, acc: null, assisted: false }],
      puzzles: { "2026-12-01": { solved: true, tries: 1, revealed: false, lex: "ENABLE", at, kind: "move", late: false } },
      current: {} };
    await page.evaluate(() => openGames());
    await page.setInputFiles("#restore-in", { name: "backup.json", mimeType: "application/json", buffer: Buffer.from(JSON.stringify(backup)) });
    await until(page, () => /Restored/.test(document.getElementById("toast").textContent), null, 10000);
    await page.click('#games .tabs [data-tab="stats"]');
    await sleep(500);
    await page.click('#games .tabs [data-tab="games"]');
    const review = page.locator("#games-list button", { hasText: "Review" });
    if (await review.count()) {
      await review.first().click();
      await until(page, () => G && reviewAt >= 0 && !analysing && !busy, null, 60000);
    }
    await sleep(1000);
    expect(await clean(page), "a backup runs no script (stats, a game's verdicts)");
    await page.evaluate(() => { document.getElementById("games").hidden = true; });
    await page.click("#btn-new");
    await sleep(300);
    expect(errors.length === errs && (await page.evaluate(() => !document.getElementById("start").hidden && document.getElementById("resume").hidden)),
      "after the restore the page still works: New game opens the start card, and the empty unfinished game is not offered");
  });

  // A pasted position with commands after it.  The engine echoes an unreadable word list's
  // path in its error, and the page takes an answer's last line as the answer, so the text
  // after ";lexicon x" would be taken for the engine's answer; a second such command inside
  // that text (its ";" written as a JSON escape, which the engine's split on ";" leaves
  // alone) forges the answer to the next command too.
  await scenario("position page", async (page, errs) => {
    const forged = { ok: true, state: { board: Array(15).fill("..............."), rack: "AEINRST", you: XSS(3), bot: XSS(3), bag: 86, yourTurn: true, over: false,
      unseen: "", lexicon: "ENABLE", turn: 0, seat: 0, moves: 0, history: [] } };
    const first = { ok: true, state: { turn: "0;lexicon y\n" + JSON.stringify(forged) } };
    const text = "15/15/15/15/15/15/15/15/15/15/15/15/15/15/15 AEINRST/ 0/0 0;lexicon x\n" + JSON.stringify(first).replace(/;/g, "\\u003b");
    await page.click('#start [data-v="analysis"]');
    await page.fill("#cgp-in", text);
    await page.click("#btn-start");
    await until(page, () => (G && G.mode === "analysis" && S && !busy) || /position/i.test(document.getElementById("loading-text").textContent), null, 60000);
    await sleep(1000);
    expect(await clean(page), "a pasted position with commands after it runs no script");
    expect(await page.evaluate(() => !(G && G.mode === "analysis") && /position/i.test(document.getElementById("loading-text").textContent)),
      "that position is refused and no engine answer is forged");
    if (await page.evaluate(() => document.getElementById("start").hidden)) await page.click("#btn-new");
    await page.fill("#cgp-in", "15/15/15/15/15/15/15/5CAT7/15/15/15/15/15/15/15 AEINRST/ 5/0 0 lex ENABLE;");
    await page.click("#btn-start");
    const ok = await until(page, () => G && G.mode === "analysis" && S && !busy && S.board[7].includes("CAT"), null, 60000);
    expect(ok && errors.length === errs && (await page.evaluate(() => S.rack === "AEINRST" && S.you === 5)), "a position as Tilefish copies it (with its lex) still opens in Analyse");
  });

  // An unfinished game in storage that is not a game ({}): the page must still start.
  await scenario("start-up page", async (page, errs) => {
    await page.evaluate(() => localStorage.setItem("tilefish.current", "{}"));
    await page.reload();
    await sleep(1500);
    expect(errors.length === errs, "a stored unfinished game of {} raises no error at start-up");
    expect(await page.evaluate(() => typeof worker !== "undefined" && !!worker && document.getElementById("resume").hidden && localStorage.getItem("tilefish.current") === null),
      "the page starts as usual: the engine starts, no Resume is offered and the stored game is dropped");
    await page.click('#start [data-v="practice"]');
    await page.click('#start [data-v="ENABLE"]');
    await page.click('#start [data-name="clock"] [data-v="0"]');
    await page.click("#btn-start");
    expect(await until(page, () => G && G.mode === "practice" && S && !busy, null, 60000), "a new game starts");
  });

  // A game link whose record holds thousands of moves (each one re-read by the engine).
  await scenario("long link page", async (page, errs) => {
    const p = { v: 1, l: "ENABLE", m: "review", h: 0, g: longGcg(3000) };
    const link = base + "#game=z" + require("zlib").deflateRawSync(Buffer.from(JSON.stringify(p))).toString("base64url");
    await page.goto("about:blank");
    const t0 = Date.now();
    await page.goto(link);
    const refused = await until(page, () => /could not be read/.test(document.getElementById("toast").textContent), null, 15000);
    const ms = Date.now() - t0;
    expect(refused && errors.length === errs && (await page.evaluate(() => !(G && G.gcg) && location.hash === "")),
      "a game link of 3000 moves is refused at once (" + ms + " ms)");
  });
  return failed;
}

// A browser without WebAssembly's vector instructions (older than Chrome 91, Firefox 89 or Safari 16.4) is given the
// one-core engine at once, without a failed start or an error, and works.
async function oldBrowser(server, base) {
  const old = { args: ["--js-flags=--no-enable-sse4-1"] };
  let browser;
  try { browser = await chromium.launch(old); } catch (e) { browser = await chromium.launch({ ...old, channel: "chrome" }); }
  const asked = [], note = (req) => asked.push(req.url), before = errors.length;
  server.on("request", note);
  try {
    const page = await browser.newPage();
    watch(page, "old browser");
    await page.goto(base);
    await waitFor(page, "old browser service worker isolation", () => page.waitForFunction(() => self.crossOriginIsolated, null, { timeout: 30000 }));
    const vectors = await page.evaluate((m) => WebAssembly.validate(new Uint8Array(m)),
      [0, 97, 115, 109, 1, 0, 0, 0, 1, 5, 1, 96, 0, 1, 123, 3, 2, 1, 0, 10, 10, 1, 8, 0, 65, 0, 253, 15, 253, 98, 11]);
    if (vectors && !process.env.CI) {  // the switch is for Intel and AMD processors
      console.log("  skipped: this machine's browser has no switch for vector instructions");
      return;
    }
    check(!vectors, "an old browser's lack of vector instructions is really tested");
    await page.click('#start [data-v="analysis"]');
    await page.fill("#cgp-in", "15/15/15/15/15/15/15/5CAT7/15/15/15/15/15/15/15 AEINRST/ 5/0 0 lex ENABLE;");
    await page.click("#btn-start");
    await waitFor(page, "old browser analysis", () => page.waitForFunction(() => G && G.mode === "analysis" && S && !busy && S.board[7].includes("CAT"), null, { timeout: 60000 }));
    const engines = asked.filter((u) => u.includes("tilefish"));
    check(engines.some((u) => u.includes("/tilefish.wasm")) && !engines.some((u) => u.includes("tilefish-mt")) && errors.length === before,
      "an old browser gets the one-core engine at once, without an error, and opens a position");
  } finally {
    server.off("request", note);
    await browser.close();
  }
}

// A visitor who has played here before has no network now: the site is really gone (its server is shut), and the page
// has to open from its own copies, with the engine on several cores and the same word list.
async function offline(browser) {
  const server = await serve();
  const base = "http://localhost:" + server.address().port + "/";
  const ctx = await browser.newContext({ viewport: { width: 1280, height: 900 } });
  const play = async (page, label) => {
    await waitFor(page, label + ": service worker isolation", () => page.waitForFunction(() => self.crossOriginIsolated, null, { timeout: 30000 }));
    for (const sel of ['[data-v="practice"]', '[data-v="casual"]', '[data-v="ENABLE"]', '[data-name="clock"] [data-v="0"]']) await page.click("#start " + sel);
    await page.click("#btn-start");
    await waitFor(page, label + ": game starts", () => page.waitForFunction(() => S && !busy && humanTurn(), null, { timeout: 60000 }));
    await page.click("#btn-hint");
    await waitFor(page, label + ": hint", () => page.waitForFunction(() => !busy && !document.getElementById("hints").hidden, null, { timeout: 30000 }));
    return page.evaluate(() => S.rack.length === 7 && S.bag === 86 && S.lexicon === "ENABLE");
  };
  try {
    const first = await ctx.newPage();
    watch(first, "first visit");
    await first.goto(base);
    check(await play(first, "first visit"), "a visitor plays with a network");
    await first.close();
    server.closeAllConnections();
    await new Promise((resolve) => server.close(resolve));
    const gone = await new Promise((resolve) => http.get(base, (res) => { res.resume(); resolve(false); }).on("error", () => resolve(true)));
    check(gone, "then the site is gone");
    const later = await ctx.newPage(), before = errors.length;
    later.on("pageerror", (e) => errors.push("without a network, page error: " + e.message));
    await later.goto(base);
    check((await play(later, "without a network")) && errors.length === before, "without a network the page opens, starts a game and gives a hint");
  } finally {
    if (server.listening) { server.closeAllConnections(); server.close(); }
    await ctx.close();
  }
}

// Somebody who opens the page for the first time, on a small laptop and on a phone, in the space that a browser's own bars leave.
async function firstVisit(browser, base) {
  for (const [width, height, touch] of [[1366, 640, false], [390, 660, true]]) {
    const ctx = await browser.newContext({ viewport: { width, height }, hasTouch: touch }), page = await ctx.newPage(), where = width + " x " + height;
    watch(page, "first visit " + where);
    await page.goto(base + "?seed=2026");
    await waitFor(page, "first visit: service worker isolation", () => page.waitForFunction(() => self.crossOriginIsolated, null, { timeout: 30000 }));
    await sleep(500);
    const card = await page.evaluate(() => { const r = document.getElementById("btn-start").getBoundingClientRect(); return { top: r.top, bottom: r.bottom, high: innerHeight, level: settings.level, lists: [...document.querySelectorAll('[data-name="lexicon"] button')].map((b) => b.dataset.v) }; });
    check(card.top >= 0 && card.bottom <= card.high && card.level === "easy" && card.lists[0] === "ENABLE" && card.lists.indexOf("CSW24") > 2,
      where + ": Start game is in sight without scrolling, a friendly opponent is chosen, and the free lists come first (button " + Math.round(card.top) + " to " + Math.round(card.bottom) + " of " + card.high + ")");
    // A list one has to bring oneself: the reason stands in sight, and the next visit begins with a list that works.
    await page.click('#start [data-v="CSW24"]');
    await page.click("#btn-start");
    await waitFor(page, "first visit: the reason", () => page.waitForFunction(() => /your copy of this word list/i.test(document.getElementById("loading-text").textContent), null, { timeout: 60000 }));
    const reason = await page.evaluate(() => { const r = document.getElementById("loading-text").getBoundingClientRect(); return r.top >= 0 && r.bottom <= innerHeight; });
    await page.reload();
    await waitFor(page, "first visit: a list that works", () => page.waitForFunction(() => self.crossOriginIsolated && settings.lexicon === "ENABLE", null, { timeout: 30000 }));
    check(reason, where + ": why Collins cannot be played yet is in sight, and the next visit begins with a free list");
    // The first tile waits for its square; the next ones follow; Recall forgets the square.
    await page.click("#btn-start");
    await waitFor(page, "first visit: game starts", () => page.waitForFunction(() => S && !busy && humanTurn(), null, { timeout: 60000 }));
    const slot = await page.evaluate(() => rack.findIndex((t) => t.ch !== "?")), other = await page.evaluate((s) => rack.findIndex((t, i) => i !== s && t.ch !== "?"), slot);
    const put = () => page.evaluate(() => [...pending.keys()]), press = (sel) => (touch ? page.tap(sel) : page.click(sel));
    await press('.sq[data-sq="112"]');
    const across = await page.evaluate(() => { const c = cursor; cursor = { sq: 112, down: false, offered: true }; return c && !c.down; });
    check(across, where + ": the first touch on the middle square writes across");
    await press('#rack [data-slot="' + slot + '"]');
    const none = await put();
    await press('.sq[data-sq="110"]');
    await waitFor(page, "first visit: the engine's word on one tile", () => page.waitForFunction(() => checked, null, { timeout: 20000 }));
    const one = await put(), said = await page.textContent("#status");
    check(none.length === 0 && one.length === 1 && one[0] === 110 && /rest of your word/.test(said) && !(await page.$("#status .bad")), where + ": a tapped tile waits for its square, and one tile is no mistake yet (" + said + ")");
    await page.click("#btn-recall");
    await press('.sq[data-sq="112"]');
    await press('#rack [data-slot="' + slot + '"]');
    await press('#rack [data-slot="' + other + '"]');
    const two = await put();
    await page.click("#btn-recall");
    await press('#rack [data-slot="' + slot + '"]');
    check(two.join() === "112,113" && (await put()).length === 0, where + ": tiles follow from a touched square, and Recall forgets it");
    await ctx.close();
  }
  // The level was Strong for everybody who had not chosen one: it stays so for them, and a new visitor's stays Easy.
  const ctx = await browser.newContext(), page = await ctx.newPage();
  watch(page, "returning player");
  await page.goto(base);
  await waitFor(page, "returning player: service worker isolation", () => page.waitForFunction(() => self.crossOriginIsolated, null, { timeout: 30000 }));
  const level = async () => { await page.reload(); await page.waitForFunction(() => typeof settings === "object"); return page.evaluate(() => settings.level); };
  await page.evaluate(() => localStorage.setItem("tilefish.stats", "[]"));
  const before = await level();
  await page.evaluate(() => { localStorage.removeItem("tilefish.stats"); localStorage.removeItem("tilefish.level"); });
  await level();
  await page.click("#btn-start");
  await waitFor(page, "returning player: game starts", () => page.waitForFunction(() => S && !busy && humanTurn(), null, { timeout: 60000 }));
  await page.evaluate(() => localStorage.setItem("tilefish.stats", "[]"));
  const after = await level();
  check(before === "strong" && after === "easy", "a player with games from before keeps the level Strong, and one who began at Easy keeps Easy (" + before + ", " + after + ")");
  await ctx.close();
}

(async () => {
  if (process.argv[2] === "offline" || process.argv[2] === "first") {
    const only = await launch();
    try {
      if (process.argv[2] === "offline") await offline(only);
      else { const site = await serve(); await firstVisit(only, "http://localhost:" + site.address().port + "/"); site.closeAllConnections(); site.close(); }
    } catch (e) { console.error(e.message); process.exitCode = 1; } finally { await only.close(); }
    process.exit();  // (a server may still be listening after a failure)
  }
  const server = await serve();
  const base = "http://localhost:" + server.address().port + "/";
  const browser = await launch();
  const ctx = await browser.newContext({ viewport: { width: 1280, height: 900 } });
  await ctx.grantPermissions(["clipboard-read", "clipboard-write"], { origin: base.slice(0, -1) });
  const p = await ctx.newPage();
  watch(p, "page");
  try {
    const failed = await untrustedInput(browser, base);
    check(failed.length === 0, "untrusted input runs no script, forges no engine answer, breaks no start-up and is refused when far too long" +
      (failed.length ? ":\n    " + failed.join("\n    ") : ""));

    await oldBrowser(server, base);
    await offline(browser);
    await firstVisit(browser, base);

    // The page makes itself cross-origin isolated on the first visit (one reload).
    await p.goto(base + "?seed=2026");
    await waitFor(p, "service worker isolation", () => p.waitForFunction(() => self.crossOriginIsolated, null, { timeout: 30000 }));
    check(true, "the page is cross-origin isolated (service worker)");
    await sleep(500);
    await p.evaluate(() => localStorage.setItem("tilefish.reviewSecs", "0.3"));
    await p.click('#start [data-v="practice"]');
    await p.click('#start [data-v="casual"]');
    await p.click('#start [data-v="ENABLE"]');
    await p.click('#start [data-name="clock"] [data-v="0"]');
    await p.click("#btn-start");
    const myTurn = (label) => waitFor(p, label, () => p.waitForFunction(() => S && !busy && (humanTurn() || G.over), null, { timeout: 60000 }));
    await myTurn("practice game starts");
    check(await p.evaluate(() => S.rack.length === 7 && S.bag === 86), "a Practice game starts with seven tiles each");

    // A hint, its third step, its first move put on the board, and Play.
    await p.click("#btn-hint");
    await waitFor(p, "practice hint", () => p.waitForFunction(() => !busy && !document.getElementById("hints").hidden, null, { timeout: 30000 }));
    await p.click("#hint-more");
    await p.click("#hint-more");
    await p.click("#hints [data-move]");
    await waitFor(p, "practice hinted move ready to play", () => p.waitForFunction(() => !document.getElementById("btn-play").disabled, null, { timeout: PLAY_READY_TIMEOUT }));
    await p.click("#btn-play");
    await myTurn("practice reply to hinted move");
    check(await p.evaluate(() => S.history.length === 2), "a hinted move is played and Tilefish answers");
    await p.click("#btn-takeback");
    await waitFor(p, "practice take-back", () => p.waitForFunction(() => S && !busy && G.record.length === 0, null, { timeout: 30000 }));
    check(true, "take-back returns to the start");

    // To the end with the best static move each turn, through the page's own playMove.
    for (let i = 0; i < 80; i++) {
      await myTurn("practice turn " + (i + 1));
      if (await p.evaluate(() => G.over)) break;
      const mv = await p.evaluate(async () => (await ui("moves 1")).moves[0].move);
      await p.evaluate((m) => playMove(m), mv);
    }
    await waitFor(p, "game end card", () => p.waitForSelector("#end:not([hidden])", { timeout: 30000 }));
    check(true, "the game ends with its card: " + (await p.textContent("#end-title")) + " " + (await p.textContent("#end-score")));

    // The review judges both sides (a Practice game arrives with its own moves rated).
    await p.click("#btn-review");
    await waitFor(p, "game review judgements", () => p.waitForFunction(() => !analysing && unjudged().length === 0, null, { timeout: 240000 }));
    const judged = await p.evaluate(() => [Object.keys(G.verdicts).length, S.history.length, document.querySelectorAll(".acc-n").length]);
    check(judged[0] === judged[1] && judged[2] === 2, "the review judges all " + judged[1] + " moves and gives both accuracies");

    // The game's link, opened in a fresh browser, shows the same game in the review.
    await p.click('#exports button:has-text("Copy game link")');
    await sleep(300);
    const link = await p.evaluate(() => navigator.clipboard.readText());
    check(/#game=z[A-Za-z0-9_-]+$/.test(link), "Copy game link gives a #game= link (" + link.length + " characters)");
    const ctx2 = await browser.newContext({ viewport: { width: 1280, height: 900 } });
    const q = await ctx2.newPage();
    watch(q, "link page");
    await q.goto(base);
    await waitFor(q, "link page service worker isolation", () => q.waitForFunction(() => self.crossOriginIsolated, null, { timeout: 30000 }));
    await q.evaluate(() => localStorage.setItem("tilefish.reviewSecs", "0.3"));
    await q.goto(link);
    await waitFor(q, "linked game review judgements", () => q.waitForFunction(() => G && G.mode === "review" && S && S.history.length > 0 && !analysing && unjudged().length === 0, null, { timeout: 240000 }));
    check(await q.evaluate(() => S.history.length) === judged[1] && (await q.evaluate(() => location.hash)) === "", "the link opens the same game, judged, and clears the address");

    // The engine stops in the middle of a review: the review goes on by itself.  At one move the command ends in an error inside the
    // worker, whose answer comes first and the browser's own notice after it, as in Safari; at another there is only the notice.
    await q.evaluate(() => {
      window.stopAt = (moves) => {
        window.stops = [];
        const start = window.plainStart = window.plainStart || window.startWorker;
        const watched = () => {
          const w = worker, post = w.postMessage.bind(w);
          w.postMessage = (m) => {
            const k = +(/^ui review (\d+) /.exec(m.run || "") || [])[1], how = window.stops.includes(k) ? null : moves[k];
            if (!how) return post(m);
            window.stops.push(k);
            if (how === "answer") { post({ id: m.id, run: { length: 1 } }); setTimeout(() => { if (w.onerror) w.onerror({ preventDefault() {} }); }, 400); }
            else { w.terminate(); w.onerror({ preventDefault() {} }); }
          };
        };
        window.startWorker = () => { start(); watched(); };
        watched();
        G.verdicts = {};
        analyseGame(0.3);
      };
      window.stopAt({ 5: "answer", 9: "notice" });
    });
    await waitFor(q, "review after the engine stopped", () => q.waitForFunction(() => window.stops.length === 2 && !analysing && !busy && unjudged().length === 0, null, { timeout: 120000 }));
    check(await q.evaluate(() => document.getElementById("banner").hidden && Object.values(G.verdicts).every((v) => v.ok) && Object.keys(G.verdicts).length === S.history.length),
      "a review goes on by itself when the engine stops, and no move is left out");
    // Something newer takes the place of that restart: first Stop, then another game.
    const restarting = () => waitFor(q, "restart in the review", () => q.waitForFunction(() => window.stops.length === 1 && loadedLex === null, null, { timeout: 60000 }));
    await q.evaluate(() => window.stopAt({ 2: "answer" }));
    await restarting();
    await q.evaluate(() => stopAnalysis());
    await sleep(500);
    check(await q.evaluate(() => document.getElementById("banner").hidden && !analysing && !busy && !!S && reviewAt >= 0), "Stop during that restart ends the review without an error");
    const kept = await q.evaluate(() => { window.kept = Object.assign(snapshotForSave(), { id: "kept" }); window.stopAt({ 2: "answer" }); return S.history.length; });
    await restarting();
    await q.evaluate(() => { openSaved(window.kept, true); });
    await waitFor(q, "a game opened during the restart", () => q.waitForFunction((n) => G.id === "kept" && S && S.history.length === n && !busy && !analysing && unjudged().length === 0, kept, { timeout: 60000 }));
    check(await q.evaluate(() => document.getElementById("banner").hidden && document.getElementById("start").hidden), "a game opened during that restart is there, whole");
    await q.evaluate(() => { window.startWorker = window.plainStart; window.kept = snapshotForSave(); });
    // It stops in a hint, in the setting-up of a puzzle and while it judges a move there.  Without Retry the next game has a fresh engine.
    const stopIn = (command) => q.evaluate((command) => {
      const w = worker, post = w.postMessage.bind(w);
      window.old = w;
      w.postMessage = (m) => { if ((m.run || "").startsWith(command)) { w.postMessage = post; post({ id: m.id, run: { length: 1 } }); } else post(m); };
    }, command);
    const banner = (what) => waitFor(q, what, () => q.waitForFunction(() => !document.getElementById("banner").hidden, null, { timeout: 60000 }));
    const mine = (what) => waitFor(q, what, () => q.waitForFunction(() => S && !busy && humanTurn() && document.getElementById("banner").hidden, null, { timeout: 60000 }));
    await q.evaluate(() => { settings.mode = "practice"; settings.level = "beginner"; settings.first = "first"; return startGame(); });
    await mine("a game after the review");
    await stopIn("ui hint");
    await q.evaluate(() => { hint(); });
    await banner("the engine stops in a hint");
    await q.evaluate(() => { startGame(); });
    await mine("the next game after a stop");
    await q.evaluate(() => { hint(); });
    await waitFor(q, "a hint in the next game", () => q.waitForFunction(() => hintState && !busy, null, { timeout: 60000 }));
    check(await q.evaluate(() => worker !== window.old && document.getElementById("banner").hidden), "after a stop the next game has a fresh engine, also without Retry");
    await stopIn("ui hint");
    await q.evaluate(() => { openPuzzle(true, "move"); });
    await banner("the engine stops while a puzzle is set up");
    await q.click("#banner-retry");
    await mine("the puzzle after Retry");
    const ready = await q.evaluate(() => !!G.puzzle.answer && G.puzzle.daily === dayKey(new Date()) && G.record.length === G.puzzle.at && S.history.length === G.puzzle.at);
    await stopIn("ui review");
    await q.evaluate(() => { playMove(G.puzzle.answer); });
    await banner("the engine stops while it judges a move of the puzzle");
    await q.click("#banner-retry");
    await mine("the puzzle after the second Retry");
    check(ready && (await q.evaluate(() => G.puzzle.tries === 0 && S.history.length === G.puzzle.at)), "a puzzle comes back whole when the engine stops, and the move it was judging does not count");
    await q.evaluate(() => { openSaved(window.kept, true); });
    await waitFor(q, "back to the review", () => q.waitForFunction((n) => G.id === "kept" && S && S.history.length === n && !busy && !analysing && unjudged().length === 0, kept, { timeout: 60000 }));

    // "Analyse from here", then a hint in the analysis.
    await q.evaluate(() => enterReview(6));
    await sleep(200);
    const unjudgedTold = await q.evaluate(() => { const v = G.verdicts; G.verdicts = {}; const t = reportText(); G.verdicts = v; return [t, S.history[5].move, rvBoards[5].join("/").replace(/\.+/g, (m) => String(m.length))]; });
    check(unjudgedTold[0].includes("\nReview: move 6, " + unjudgedTold[1] + ", not judged") && unjudgedTold[0].includes("\nPosition: " + unjudgedTold[2] + " "),
      "a report from a move without a verdict shows the board before that move, not the last one");
    const told = await q.evaluate(() => { const v = verdictAt(5); openReport(); const t = document.getElementById("report-text").textContent; document.getElementById("report").hidden = true; return { t, rack: v.rack, played: v.played }; });
    check(told.t.includes(" " + told.rack + "/ ") && told.t.includes("\nReview: move 6, played " + told.played + ", Tilefish's choice "), "a report from the review names the move shown and its position: " +
      told.t.split("\n").slice(2, 4).join(" | "));
    await q.click("#rv-analyse");
    await q.click("#setup-go");
    await waitFor(q, "analysis from review", () => q.waitForFunction(() => G && G.mode === "analysis" && S && !busy, null, { timeout: 60000 }));
    await q.click("#btn-hint");
    await waitFor(q, "analysis hint", () => q.waitForFunction(() => !busy && !document.getElementById("hints").hidden, null, { timeout: 30000 }));
    check(true, "Analyse from here opens the position, and a hint answers in it");

    // With 4 tiles in the bag a hint is the solver's, as Tilefish's own move is, and says which moves are level.
    if (await q.evaluate(() => document.getElementById("start").hidden)) await q.click("#btn-new");
    await q.click('#start [data-v="analysis"]');
    await q.fill("#cgp-in", FEW_TILES);
    await q.click("#btn-start");
    await waitFor(q, "position with 4 tiles in the bag", () => q.waitForFunction(() => G && G.mode === "analysis" && S && !busy && S.bag === 4, null, { timeout: 60000 }));
    await q.click("#btn-hint");
    await waitFor(q, "hint with 4 tiles in the bag", () => q.waitForFunction(() => !busy && !document.getElementById("hints").hidden, null, { timeout: 30000 }));
    await q.click("#hint-more");
    await q.click("#hint-more");
    const late = await q.evaluate(() => ({ moves: hintState.h.moves.slice(0, 5), method: hintState.h.method, threads: engineThreads, foot: document.querySelector("#hints .hint-foot span").textContent,
      close: [...document.querySelectorAll("#hints .hint-row .wp")].map((e) => e.textContent.startsWith("\u2248")) }));
    const level = late.moves.map((m, i) => i > 0 && late.moves[0].win - m.win < Math.max(0.01, m.gapMargin || 0));
    check((late.method === "pre-endgame" || late.threads < 3) && late.moves.length === 5 && late.moves[1].gapMargin >= 0 && JSON.stringify(level) === JSON.stringify(late.close) &&
      /margin of error/.test(late.foot) === late.moves.some((m) => m.gapMargin > 0.01) && /marks moves within 1%/.test(late.foot),
      "a hint with 4 tiles in the bag marks the moves that are level: " + JSON.stringify(late).slice(0, 500));
    await ctx2.close();

    // The daily puzzle: a weak move is refused, the answer solves it.
    await p.click("#btn-puzzle");
    await waitFor(p, "daily puzzle ready", () => p.waitForFunction(() => G && G.mode === "puzzle" && G.puzzle.answer && !busy && document.querySelector(".pz-task"), null, { timeout: 60000 }));
    const worst = await p.evaluate(async () => { const r = await ui("moves 40"); const ps = r.moves.filter((m) => !/^(exch|pass)/i.test(m.move)); return ps[ps.length - 1].move; });
    for (const mv of [worst, await p.evaluate(() => G.puzzle.answer)]) {
      await p.evaluate((m) => showHint(m), mv);
      await waitFor(p, "daily puzzle move ready to play: " + (mv === worst ? "weak move" : "answer"), () => p.waitForFunction(() => !document.getElementById("btn-play").disabled, null, { timeout: PLAY_READY_TIMEOUT }));
      await p.click("#btn-play");
      await waitFor(p, "daily puzzle attempt: " + (mv === worst ? "weak move" : "answer"), () => p.waitForFunction((n) => !busy && G.puzzle.tries === n, mv === worst ? 1 : 2, { timeout: 60000 }));
    }
    check(await p.evaluate(() => G.puzzle.solved && G.puzzle.tries === 2), "the daily puzzle refuses a weak move and takes the answer");

    // The day's endgame, from the daily puzzle's switch: solved by its answer, logged apart.
    await p.click('.pz-kind button[data-kind="endgame"]');
    await waitFor(p, "daily endgame ready", () => p.waitForFunction(() => G.puzzle.kind === "endgame" && G.puzzle.daily && G.puzzle.answer && !busy && document.querySelector(".pz-task"), null, { timeout: 300000 }));
    await p.evaluate((m) => showHint(m), await p.evaluate(() => G.puzzle.answer));
    await waitFor(p, "daily endgame answer ready to play", () => p.waitForFunction(() => !document.getElementById("btn-play").disabled, null, { timeout: PLAY_READY_TIMEOUT }));
    await p.click("#btn-play");
    await waitFor(p, "daily endgame attempt", () => p.waitForFunction(() => !busy && (G.puzzle.solved || G.puzzle.tries > 0), null, { timeout: 60000 }));
    check(await p.evaluate(() => G.puzzle.solved && !!store.json("puzzles", {})["eg:" + G.puzzle.daily] && /Daily endgame/.test(document.querySelector("#puzzle .panel-head").textContent)),
      "the day's endgame opens from the daily puzzle, is solved by its answer and logged apart");

    // An endgame puzzle (the next one, not a daily one), solved exactly, with the best line shown.
    await p.click("#pz-next");
    await waitFor(p, "next endgame ready", () => p.waitForFunction(() => G.puzzle.kind === "endgame" && !G.puzzle.daily && G.puzzle.answer && !busy && document.querySelector(".pz-task"), null, { timeout: 90000 }));
    await p.evaluate((m) => showHint(m), await p.evaluate(() => G.puzzle.answer));
    await waitFor(p, "next endgame answer ready to play", () => p.waitForFunction(() => !document.getElementById("btn-play").disabled, null, { timeout: PLAY_READY_TIMEOUT }));
    await p.click("#btn-play");
    await waitFor(p, "next endgame attempt", () => p.waitForFunction(() => !busy && (G.puzzle.solved || G.puzzle.tries > 0), null, { timeout: 60000 }));
    check(await p.evaluate(() => G.puzzle.solved && !!document.querySelector("#puzzle .coach-line")), "an endgame puzzle is solved by its answer, and its best line is shown");
    // Even when the answer goes out, a puzzle is not a game: no end card, nothing filed.
    await sleep(700);
    check(await p.evaluate(() => !G.over && document.getElementById("end").hidden && !store.json("games", []).some((g) => g.game.mode === "puzzle")),
      "a solved puzzle opens no end card and is not filed under Games");

    // A card takes the keyboard focus and keeps Tab inside itself; Help gives it back.
    await p.click("#btn-help");
    await sleep(100);
    await p.keyboard.press("Escape");
    await sleep(100);
    check(await p.evaluate(() => document.activeElement.id === "btn-help"), "Help, closed with Escape, gives the focus back to its button");
    await p.click("#btn-new");
    await sleep(100);
    for (let i = 0; i < 30; i++) await p.keyboard.press("Tab");
    check(await p.evaluate(() => document.getElementById("start").contains(document.activeElement)), "the start card keeps the keyboard focus inside itself");

    // A board set up by hand: a word, a rack, the analysis.
    await p.click('#start [data-v="analysis"]');
    await p.click("#btn-setup");
    await waitFor(p, "setup card", () => p.waitForSelector("#setup:not([hidden])", { timeout: 60000 }));
    await p.click('.sq[data-sq="' + (7 * 15 + 6) + '"]');
    await p.keyboard.type("QUIZ");
    await p.fill("#setup-rack", "aeinrst");
    await p.click("#setup-go");
    await waitFor(p, "hand-set board analysis", () => p.waitForFunction(() => G && G.mode === "analysis" && S && !busy, null, { timeout: 60000 }));
    check(await p.evaluate(() => S.board[7].includes("QUIZ") && S.rack === "AEINRST"), "a board set up by hand is analysed as entered");

    // A report: the card shows what goes into GitHub's form, word for word, and only links to it (they are not followed here).
    await p.click("#btn-report");
    const report = await p.evaluate(() => ({ text: document.getElementById("report-text").textContent,
      links: [...document.querySelectorAll("#report [data-form]")].map((a) => ({ to: new URL(a.href), kind: a.dataset.form, safe: a.target === "_blank" && a.rel === "noopener" }))
        .map((l) => ({ kind: l.kind, safe: l.safe, form: l.to.origin + l.to.pathname, template: l.to.searchParams.get("template"), details: l.to.searchParams.get("details") })) }));
    const release = /^#define TILEFISH_VERSION "([0-9.]+)"/m.exec(fs.readFileSync(path.join(__dirname, "..", "tilefish.cpp"), "utf8"))[1];
    check(report.text.startsWith("Tilefish " + release + " on the page, build ") && report.text.includes("\nPosition: 15/15/15/15/15/15/15/6QUIZ5/15/15/15/15/15/15/15 AEINRST/ 0/0 0\n"),
      "a report names the release and the position: " + report.text.replace(/\n/g, " | "));
    check(report.links.length === 3 && report.links.every((l) => l.safe && l.form === "https://github.com/TilefishDev/TileFish/issues/new" && l.template === l.kind + ".yml" && l.details === report.text &&
      /^ +id: details$/m.test(fs.readFileSync(path.join(__dirname, "..", ".github", "ISSUE_TEMPLATE", l.template), "utf8"))), "three forms open with exactly the lines the card shows");
    await p.keyboard.press("Escape");
    await sleep(100);
    check(await p.evaluate(() => document.getElementById("report").hidden && document.activeElement.id === "btn-report"), "Escape closes the report card and gives the focus back");

    // Tournament rules (WESPA, 5 points a word): words are not marked as they are placed, a
    // phony can be played and comes off, and challenging Tilefish's play costs 5 points a word.
    await p.click("#btn-new");
    await p.click('#start [data-v="practice"]');
    await p.click('#start [data-v="ENABLE"]');
    await p.click('#start [data-name="rules"] [data-v="wespa"]');
    await p.click('#start [data-name="wpen"] [data-v="5"]');
    check(await p.evaluate(() => settings.clock === "25" && settings.overtime === "wespa"), "WESPA rules bring a 25-minute clock with WESPA's overtime");
    await p.click('#start [data-name="clock"] [data-v="0"]');
    await p.click("#btn-start");
    await myTurn("tournament game starts");
    const phony = await p.evaluate(async () => {
      const rack = S.rack.replace(/\?/g, "");
      for (const a of rack) for (const b of rack) {
        const r = await ui("check 8H " + a + b);
        if (!r.ok && /^not in the lexicon/.test(r.error)) return "8H " + a + b;
      }
      return null;
    });
    check(!!phony, "a play with a word not in the list is found (" + phony + ")");
    await p.evaluate((m) => showHint(m), phony);
    await waitFor(p, "tournament phony ready to play", () => p.waitForFunction(() => !document.getElementById("btn-play").disabled, null, { timeout: PLAY_READY_TIMEOUT }));
    check(await p.evaluate(() => !document.querySelector("#status .bad, #status .wchip.bad") && !badSquares()), "under tournament rules the word is not marked as you place it");
    await p.click("#btn-play");
    await myTurn("tournament reply to phony");
    check(await p.evaluate(() => S.history[0].type === "phony" && S.you === 0 && G.record[0].move === "phony " + S.history[0].move),
      "the phony comes off and scores nothing, and the record keeps it");
    // Play on until Tilefish makes a play of tiles, then challenge it (all its words).
    for (let i = 0; i < 6 && !(await p.evaluate(() => canChallenge())); i++) {
      const mv = await p.evaluate(async () => (await ui("moves 1")).moves[0].move);
      await p.evaluate((m) => playMove(m), mv);
      await myTurn("tournament turn " + (i + 1));
    }
    const before = await p.evaluate(async () => ({ bot: S.bot, words: (await ui("lastwords")).words.length, n: G.record.length }));
    await p.click("#btn-challenge");
    if (before.words > 1) await p.click('#status [data-w="*"]');
    await waitFor(p, "tournament challenge points", () => p.waitForFunction((b) => S.bot === b.bot + 5 * b.words, before, { timeout: 10000 }));
    check(await p.evaluate((b) => / bonus \d+$/.test(G.record[b.n - 1].move) && document.getElementById("btn-challenge").disabled, before),
      "an unsuccessful challenge gives Tilefish 5 points a word (" + 5 * before.words + "), kept in the record");
    const linked = await p.evaluate(async () => JSON.stringify((await unpackGame(await packGame(G))).record.map((e) => e.move)) === JSON.stringify(G.record.map((e) => e.move)));
    check(linked, "a game link carries the phony and the challenge");
    // A take-back replays the record: the challenge's points stay with Tilefish's move.
    const mv2 = await p.evaluate(async () => (await ui("moves 1")).moves[0].move);
    await p.evaluate((m) => playMove(m), mv2);
    await myTurn("tournament reply before take-back");
    await p.click("#btn-takeback");
    await waitFor(p, "tournament take-back", () => p.waitForFunction((b) => S && !busy && G.record.length === b.n && S.history.length === b.n, before, { timeout: 30000 }));
    check(await p.evaluate((b) => S.bot === b.bot + 5 * b.words, before), "after a take-back the challenge's points are still Tilefish's");

    // A player's own copy of a tournament list: loaded from the device, kept there, played with
    // Tilefish's own leave values.  (ENABLE stands in for the player's copy of NWL 2023.)
    const seen = [];
    ctx.on("request", (r) => seen.push(r.url()));
    await p.click("#btn-new");
    await p.click('#start [data-v="practice"]');
    await p.click('#start [data-v="NWL23"]');
    check(await p.evaluate(() => !document.getElementById("own-row").hidden && /does not provide it/.test(document.getElementById("lex-note").textContent)),
      "NWL 2023 is not provided: the start card offers to load your own copy");
    // A file that is refused must not stay in the engine: the next game is played with the list chosen for it.
    await p.setInputFiles("#own-file", { name: "part.txt", mimeType: "text/plain", buffer: Buffer.from("AA\nAB\nQI\nZA\n") });
    await waitFor(p, "part of a list refused", () => p.waitForFunction(() => /not a word list/.test(document.getElementById("own-status").textContent), null, { timeout: 60000 }));
    await p.click('#start [data-v="ENABLE"]');
    await p.click("#btn-start");
    await myTurn("game after a refused list starts");
    const after = (await p.evaluate(() => call({ run: "lexicon" }))).trim();
    check(/ENABLE \(168551 words\)/.test(after), "a refused file leaves nothing in the engine: the next game has " + after);
    // The card is closed instead: the game behind it goes on as it was, also if Tilefish was thinking when the file was chosen.
    const part = { name: "part.txt", mimeType: "text/plain", buffer: Buffer.from("AA\nAB\nQI\nZA\n") };
    const inEngine = () => p.evaluate(async () => { const st = (await ui("state")).state; return st.lexicon === "ENABLE" && st.rack === S.rack && st.history.length === G.record.length && S.history.length === G.record.length; });
    const chooseList = async () => { await p.click("#btn-new"); await p.click('#start [data-v="NWL23"]'); await p.setInputFiles("#own-file", part); };
    const was = await p.evaluate(() => S.rack);
    await chooseList();
    await waitFor(p, "part of a list refused again", () => p.waitForFunction(() => /not a word list/.test(document.getElementById("own-status").textContent), null, { timeout: 60000 }));
    await p.click("#btn-start-close");
    await myTurn("the game behind the card");
    const same = (await p.evaluate(() => S.rack)) === was && (await inEngine());
    const think = async () => {
      const turns = await p.evaluate(async () => {
        const m = (await ui("moves 1")).moves[0].move, n = G.record.length, post = worker.postMessage.bind(worker);
        worker.postMessage = (x) => { if (!/^ui (bot|moves)/.test(x.run || "")) post(x); };  // this engine thinks for ever
        playMove(m);
        return n;
      });
      await waitFor(p, "Tilefish thinks", () => p.waitForFunction((n) => busy && G.record.length === n + 1 && S.turn !== G.human, turns, { timeout: 30000 }));
      await sleep(300);
      check(await p.evaluate(() => busy), "Tilefish is still thinking");
      return turns;
    };
    const turns = await think();
    await chooseList();
    await p.click("#btn-start-close");
    await myTurn("Tilefish's answer after the card");
    check(same && (await p.evaluate(() => G.record.length)) === turns + 2 && (await inEngine()), "a list loaded in the middle of a game leaves that game whole when the card is closed, also while Tilefish is thinking");
    // The same when the board editor is asked for with a list that is not here, while Tilefish thinks.
    const later = await think();
    await p.click("#btn-new");
    await p.click('#start [data-v="NWL23"]');
    await p.click('#start [data-v="analysis"]');
    await p.click("#btn-setup");
    await waitFor(p, "the editor's list is missing", () => p.waitForFunction(() => /your copy of this word list/i.test(document.getElementById("loading-text").textContent), null, { timeout: 30000 }));
    await p.click('#start [data-v="practice"]');
    await p.click("#btn-start-close");
    await myTurn("Tilefish's answer after the board editor");
    check((await p.evaluate(() => G.record.length)) === later + 2 && (await inEngine()), "the board editor, asked for while Tilefish is thinking and without its list, leaves the game whole");
    // A file that is read slowly: a game started meanwhile keeps its list.
    await p.click("#btn-new");
    await p.click('#start [data-v="NWL23"]');
    await p.evaluate(() => { window.plainRead = File.prototype.arrayBuffer; File.prototype.arrayBuffer = async function () { await new Promise((r) => setTimeout(r, 2500)); return window.plainRead.call(this); }; });
    await p.setInputFiles("#own-file", part);
    await p.click('#start [data-v="ENABLE"]');
    await p.click("#btn-start");
    await myTurn("game started while a file is read");
    await waitFor(p, "the file that came too late", () => p.waitForFunction(() => /choose the file again|not a word list/.test(document.getElementById("own-status").textContent), null, { timeout: 30000 }));
    await p.evaluate(() => { File.prototype.arrayBuffer = window.plainRead; });
    check(/ENABLE \(168551 words\)/.test(await p.evaluate(() => call({ run: "lexicon" }))) && (await inEngine()), "a file that is read slowly does not get under a game started meanwhile");
    await p.click("#btn-new");
    await p.click('#start [data-v="practice"]');
    await p.click('#start [data-v="NWL23"]');
    await p.setInputFiles("#own-file", { name: "my-nwl.txt", mimeType: "text/plain", buffer: fs.readFileSync(path.join(__dirname, "..", "ENABLE.txt")) });
    await waitFor(p, "own word list compiled", () => p.waitForFunction(() => /is ready: 168,551 words/.test(document.getElementById("own-status").textContent), null, { timeout: 120000 }));
    check(await p.evaluate(() => /NWL 2023 has 196,601 words and this file 168,551: it may be another edition, or not complete\.$/.test(document.getElementById("own-status").textContent)),
      "your own copy is read, compiled and kept on this device (168,551 words), and the page says that the edition has another number of words");
    await p.click('#start [data-name="rules"] [data-v="checked"]');
    await p.click('#start [data-name="clock"] [data-v="0"]');
    await p.click("#btn-start");
    await myTurn("game with own word list starts");
    const own = await p.evaluate(async () => ({ lex: S.lexicon, leaves: await call({ run: "leaves" }) }));
    const elsewhere = seen.filter((u) => !u.startsWith(base) && !u.startsWith("data:") && !u.startsWith("blob:"));
    check(own.lex === "NWL23" && /NWL23\.klv2/.test(own.leaves) && elsewhere.length === 0,
      "a game plays your copy with Tilefish's own NWL23 leave values, and nothing is fetched from another site (" + own.leaves.trim() + (elsewhere.length ? "; " + elsewhere.join(" ") : "") + ")");

    check(errors.length === 0, "no page or console errors" + (errors.length ? ":\n    " + errors.join("\n    ") : ""));
    console.log("ok");
    await browser.close();
    server.close();
    process.exit(0);
  } catch (e) {
    console.error(e.message);
    if (errors.length) console.error(errors.join("\n"));
    await browser.close();
    server.close();
    process.exit(1);
  }
})();
