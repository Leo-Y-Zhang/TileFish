// Lab: fresh first visits: which engine files are asked for before the page is isolated and after, and which engine answers?
//   node firststarts.js ROUNDS DELAY_MS MARK(0|1) NAME=DIST...      CHANNEL=chrome: the system's Chrome
// Each round is a new profile.  The page loads, its service worker reloads it once isolated, a position is opened, and the page
// says how many threads its engine has.  Then the same profile comes back (second visit).
// MARK=1: worker.js gets a line in front with which every worker says whether it is isolated and which engine it loads.
"use strict";
const http = require("http"), fs = require("fs"), path = require("path"), { chromium } = require("playwright");
const TYPES = { ".html": "text/html", ".js": "text/javascript", ".css": "text/css", ".wasm": "application/wasm", ".webmanifest": "application/manifest+json", ".svg": "image/svg+xml", ".png": "image/png", ".woff2": "font/woff2" };
const [rounds, delay, mark] = process.argv.slice(2, 5).map(Number), versions = process.argv.slice(5).map((a) => a.split("="));
const LINE = `{ const load = self.importScripts.bind(self), say = (t) => { try { fetch("mark?iso=" + self.crossOriginIsolated + "&name=" + (self.name || "") + "&" + t).catch(() => {}); } catch (e) {} };
self.importScripts = (...a) => { say("load=" + a[0].split("?")[0]); return load(...a); }; }\n`;
const POSITION = "15/15/15/15/15/15/15/5CAT7/15/15/15/15/15/15/15 AEINRST/ 5/0 0 lex ENABLE;";
const tally = (o, k) => { o[k] = (o[k] || 0) + 1; };
const show = (o) => Object.keys(o).sort().map((k) => o[k] + " x " + k).join("; ");
(async () => {
  const browser = await chromium.launch(process.env.CHANNEL ? { channel: process.env.CHANNEL } : {});
  console.log("BROWSER %s, %d rounds, %d ms delay, %s", browser.version(), rounds, delay, mark ? "worker.js marked" : "files as they are");
  const all = {};
  for (const [name] of versions) all[name] = { before: {}, after: {}, second: {}, engine: {}, workers: {}, errors: {} };
  for (let i = 0; i < rounds; i++) for (const [name, dist] of versions) {
    let doc = 0, visit = 1;
    const asked = { 0: [], 1: [], 2: [], 3: [] }, marks = [];
    const server = http.createServer((q, r) => {
      const u = new URL(q.url, "http://x");
      let p = decodeURIComponent(u.pathname);
      if (p === "/mark") { marks.push(u.search.slice(1)); r.writeHead(204); r.end(); return; }
      if (p === "/") { p = "/index.html"; if (visit === 1) doc++; else doc = 3; }
      if (/^\/tilefish.*\.(js|wasm)$/.test(p)) (asked[Math.min(doc, 3)] = asked[Math.min(doc, 3)] || []).push(p.slice(1));
      setTimeout(() => fs.readFile(path.join(dist, p), (e, d) => {
        r.writeHead(e ? 404 : 200, { "Content-Type": TYPES[path.extname(p)] || "application/octet-stream" });
        r.end(e ? "" : mark && p === "/worker.js" ? LINE + d : d);
      }), delay);
    });
    await new Promise((f) => server.listen(0, "127.0.0.1", f));
    const base = "http://localhost:" + server.address().port + "/", A = all[name];
    const ctx = await browser.newContext(), page = await ctx.newPage();
    page.on("pageerror", (e) => tally(A.errors, e.message.slice(0, 120)));
    page.on("console", (m) => { if (m.type() === "error" && !/404/.test(m.text())) tally(A.errors, m.text().slice(0, 120)); });
    const open = async () => {
      await page.waitForFunction(() => self.crossOriginIsolated, null, { timeout: 30000 });
      await page.waitForLoadState("load");
      await page.click('#start [data-v="analysis"]');
      await page.fill("#cgp-in", POSITION);
      await page.click("#btn-start");
      await page.waitForFunction(() => G && G.mode === "analysis" && S && !busy && S.board[7].includes("CAT"), null, { timeout: 60000 });
      return page.evaluate(() => engineThreads + " threads of " + navigator.hardwareConcurrency + ", isolated " + self.crossOriginIsolated);
    };
    const files = (a) => [...new Set(a || [])].sort().join(" ") || "none";
    try {
      await page.goto(base);
      tally(A.engine, "first visit: " + await open());
      tally(A.before, files(asked[1]));
      tally(A.after, files(asked[2]) + (doc > 2 ? " (and a further reload)" : ""));
      visit = 2;
      await page.goto(base);
      tally(A.engine, "second visit: " + await open());
      tally(A.second, files(asked[3]));
      for (const m of new Set(marks)) tally(A.workers, m.replace(/&name=em-pthread[^&]*/, "&name=thread"));
    } catch (e) { tally(A.errors, "ROUND FAILED: " + e.message.split("\n")[0]); }
    await ctx.close();
    server.close();
  }
  for (const [name] of versions) {
    const A = all[name];
    console.log("%s\n   asked for before isolation: %s\n   asked for after isolation:  %s\n   asked for at a second visit: %s\n   engine: %s%s\n   errors: %s", name, show(A.before), show(A.after), show(A.second), show(A.engine),
      mark ? "\n   workers said (rounds): " + show(A.workers) : "", show(A.errors) || "none");
  }
  await browser.close();
})();
