// Safari's engine (WebKit) opens the example game on the built page and judges it, then judges its last moves again and again:
// the engine must not stop.  Until version 2.2.5 it did in two of three reviews, always with few tiles in the bag, when the memory
// that its threads share grew (web/worker.js).  About a minute.
//   npm install --no-save playwright@1.56.1 && npx playwright install --with-deps webkit     (once; Ubuntu 24.04 or macOS)
//   node web/webkit.js [ROUNDS [BROWSER]]      (after web/build.sh)
"use strict";
const http = require("http"), fs = require("fs"), path = require("path"), playwright = require("playwright");
const DIST = path.join(__dirname, "dist"), rounds = +(process.argv[2] || 3), kind = process.argv[3] || "webkit";
const TYPES = { ".html": "text/html", ".js": "text/javascript", ".css": "text/css", ".wasm": "application/wasm", ".svg": "image/svg+xml",
  ".png": "image/png", ".woff2": "font/woff2", ".webmanifest": "application/manifest+json" };
const server = http.createServer((req, res) => {
  let p = decodeURIComponent(new URL(req.url, "http://x").pathname);
  if (p.endsWith("/")) p += "index.html";
  const file = path.join(DIST, path.normalize(p));
  if (!file.startsWith(DIST) || !fs.existsSync(file) || fs.statSync(file).isDirectory()) { res.writeHead(404); res.end(); return; }
  res.writeHead(200, { "Content-Type": TYPES[path.extname(file)] || "application/octet-stream" });
  fs.createReadStream(file).pipe(res);
});
const said = [];
function check(good, what) {
  if (!good) throw new Error(what + (said.length ? "\n  the page said: " + said.slice(-5).join("\n  ") : ""));
  console.log("  ok    " + what);
}
(async () => {
  await new Promise((resolve) => server.listen(0, "127.0.0.1", resolve));
  const browser = await playwright[kind].launch();
  const page = await (await browser.newContext({ viewport: { width: 1280, height: 900 } })).newPage();
  page.on("console", (m) => { if (m.type() === "error") said.push(m.text().slice(0, 300)); });
  page.on("pageerror", (e) => said.push(e.message));
  await page.goto("http://localhost:" + server.address().port + "/");
  await page.waitForFunction(() => self.crossOriginIsolated, null, { timeout: 60000 });
  await page.evaluate(() => {
    localStorage.setItem("tilefish.reviewSecs", "0.3");
    window.stops = 0;
    const plain = window.engineFailed;
    window.engineFailed = (...a) => { window.stops++; return plain(...a); };
  });
  const game = fs.readFileSync(path.join(__dirname, "..", "docs", "example.gcg"));
  await page.setInputFiles("#file-in", { name: "example.gcg", mimeType: "text/plain", buffer: game });
  await page.waitForFunction(() => window.stops || (G && G.mode === "review" && S && S.history.length > 0 && !analysing && !busy && unjudged().length === 0), null, { timeout: 180000 });
  const seen = await page.evaluate(() => ({ stops: window.stops, threads: engineThreads, moves: S.history.length }));
  check(seen.threads > 1, browser.browserType().name() + " " + browser.version() + " runs the engine on " + seen.threads + " threads");
  check(!seen.stops, "the review judges all " + seen.moves + " moves and the engine does not stop");
  // The moves with 7 tiles in the bag at most: solvers on all threads, each with much to remember.
  const late = await page.evaluate(() => S.history.map((h, k) => k).filter((k) => 100 - 14 - rvBoards[k].join("").replace(/\./g, "").length <= 7));
  check(late.length > 4, late.length + " moves with few tiles in the bag");
  for (let r = 1; r <= rounds; r++) {
    for (const k of late) {
      const why = await page.evaluate((k) => ui("review " + k + " 1").then((v) => (v.ok ? "" : v.error), (e) => e.message), k);
      check(!why, "round " + r + ", move " + (k + 1) + (why ? ": " + why : ""));
    }
  }
  check(!(await page.evaluate(() => window.stops)), "the engine has not stopped");
  await browser.close();
  server.close();
})().catch((e) => { console.log("FAILED: " + (e.stack || e)); process.exit(1); });
