// Lab: pictures of the built page (web/dist): the foot, Help, the report card, a player's own list with its note.  node tools/lab/shots.js OUT
"use strict";
const http = require("http"), fs = require("fs"), path = require("path");
const { chromium } = require("playwright");
const DIST = path.join(__dirname, "..", "..", "web", "dist"), OUT = process.argv[2] || "out";
const TYPES = { ".html": "text/html", ".js": "text/javascript", ".css": "text/css", ".wasm": "application/wasm", ".svg": "image/svg+xml", ".png": "image/png", ".woff2": "font/woff2" };
(async () => {
  fs.mkdirSync(OUT, { recursive: true });
  const server = http.createServer((q, r) => {
    let p = decodeURIComponent(new URL(q.url, "http://x").pathname);
    if (p.endsWith("/")) p += "index.html";
    const f = path.join(DIST, path.normalize(p));
    if (!f.startsWith(DIST) || !fs.existsSync(f)) { r.writeHead(404); r.end(); return; }
    r.writeHead(200, { "Content-Type": TYPES[path.extname(f)] || "application/octet-stream" }); fs.createReadStream(f).pipe(r);
  });
  await new Promise((r) => server.listen(0, "127.0.0.1", r));
  const base = "http://localhost:" + server.address().port + "/";
  const browser = await chromium.launch({ channel: "chrome" });
  await Promise.all([[390, 844], [820, 1180], [1366, 768]].flatMap((size) => ["light", "dark"].map(async (theme) => {
    const ctx = await browser.newContext({ viewport: { width: size[0], height: size[1] }, colorScheme: theme, hasTouch: size[0] < 500 });
    const p = await ctx.newPage(), name = (x) => path.join(OUT, x + "-" + size[0] + "-" + theme + ".png");
    p.on("pageerror", (e) => console.log("page error " + size[0] + " " + theme + ": " + e.message));
    await p.goto(base + "?seed=2026");
    await p.waitForFunction(() => self.crossOriginIsolated, null, { timeout: 60000 });
    await p.waitForTimeout(1200);
    await p.screenshot({ path: name("start") });
    await p.click('#start [data-v="practice"]'); await p.click('#start [data-v="ENABLE"]'); await p.click('#start [data-name="clock"] [data-v="0"]'); await p.click("#btn-start");
    await p.waitForFunction(() => S && !busy && humanTurn(), null, { timeout: 120000 });
    await p.screenshot({ path: name("game") });
    await p.evaluate(() => document.querySelector(".foot").scrollIntoView());
    await p.waitForTimeout(300);
    await p.screenshot({ path: name("foot") });
    await p.click("#btn-report"); await p.waitForTimeout(400);
    await p.screenshot({ path: name("report") });
    console.log(size[0], theme, "sideways scrolling:", await p.evaluate(() => document.documentElement.scrollWidth > innerWidth), JSON.stringify(await p.evaluate(() => document.getElementById("report-text").textContent)).slice(0, 400));
    await p.keyboard.press("Escape");
    await p.click("#btn-help"); await p.waitForTimeout(400);
    await p.screenshot({ path: name("help") });
    await ctx.close();
  })));
  await browser.close(); server.close();
})().catch((e) => { console.error(e); process.exit(1); });
