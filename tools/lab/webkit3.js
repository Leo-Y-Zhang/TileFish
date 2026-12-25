// Lab: games played to the end and reviewed in WebKit, as the page does it, with the engine's memory after every answer.
//   node tools/lab/webkit.js [BROWSER] [GAMES] [REVIEW-SECS]     JOB picks level, seed and size
"use strict";
const http = require("http"), fs = require("fs"), path = require("path"), pw = require("playwright");
const DIST = path.join(__dirname, "..", "..", "web", "dist"), JOB = +(process.env.JOB || 0);
const kind = process.argv[2] || "webkit", games = +(process.argv[3] || 3), secs = process.argv[4] || "3";
const TYPES = { ".html": "text/html", ".js": "text/javascript", ".css": "text/css", ".wasm": "application/wasm", ".svg": "image/svg+xml", ".png": "image/png", ".woff2": "font/woff2" };
const t0 = Date.now(), log = (...a) => console.log(((Date.now() - t0) / 1000).toFixed(0).padStart(4) + " s", ...a);
(async () => {
  const server = http.createServer((q, r) => {
    let p = decodeURIComponent(new URL(q.url, "http://x").pathname);
    if (p.endsWith("/")) p += "index.html";
    const f = path.join(DIST, path.normalize(p));
    if (!f.startsWith(DIST) || !fs.existsSync(f)) { r.writeHead(404); r.end(); return; }
    r.writeHead(200, { "Content-Type": TYPES[path.extname(f)] || "application/octet-stream" }); fs.createReadStream(f).pipe(r);
  });
  await new Promise((r) => server.listen(0, "127.0.0.1", r));
  const base = "http://localhost:" + server.address().port + "/", browser = await pw[kind].launch();
  const level = "beginner", size = JOB % 2 ? { width: 1366, height: 768 } : { width: 390, height: 844 };
  let stopped = 0;
  for (let g = 0; g < games; g++) {
    const ctx = await browser.newContext({ viewport: size }), p = await ctx.newPage();
    const said = [];
    p.on("console", (m) => { if (/abort|terminate|memory|STACK|sent an error/i.test(m.text())) { said.push(m.text()); log("console:", m.text().slice(0, 5000)); } });
    p.on("pageerror", (e) => log("page error:", e.message));
    await p.goto(base + "?seed=" + (700 + 10 * JOB + g));
    await p.waitForFunction(() => self.crossOriginIsolated, null, { timeout: 60000 });
    await p.waitForTimeout(800);
    await p.evaluate((s) => localStorage.setItem("tilefish.reviewSecs", s), secs);
    for (const sel of ['[data-v="play"]', '[data-v="' + level + '"]', '[data-v="ENABLE"]', '[data-name="clock"] [data-v="0"]']) await p.click("#start " + sel);
    await p.click("#btn-start");
    const heap = () => p.evaluate(async () => { try { return (await call({ run: "heap" })).trim().split("\n").pop(); } catch (e) { return "no answer: " + e.message; } });
    const turn = () => p.waitForFunction(() => S && ((!busy && (humanTurn() || G.over)) || !document.getElementById("banner").hidden), null, { timeout: 240000 });
    const line = [];
    let turns = 0;
    for (;; turns++) {
      await turn();
      if (await p.evaluate(() => G.over || !document.getElementById("banner").hidden) || turns > 80) break;
      if (turns % 6 === 0) line.push(await heap());
      const mv = await p.evaluate(async () => (await ui("moves 1")).moves[0].move);
      await p.evaluate((m) => playMove(m), mv);
    }
    log("job " + JOB + " game " + g + " " + level + ": over after " + turns + " turns, threads " + (await p.evaluate(() => engineThreads)) + ", heap on the way " + line.join(" ") + ", at the end " + (await heap()));
    await p.waitForTimeout(500);
    await p.evaluate(() => { document.getElementById("end").hidden = true; enterReview(S.history.length); });
    await p.waitForTimeout(300);
    const n = await p.evaluate(() => S.history.length);
    const bags = await p.evaluate(() => S.history.map((h, k) => 100 - rvBoards[k].reduce((a, row) => a + row.replace(/\./g, "").length, 0) - 14));
    let bad = "", asked = 0; const heaps = [];
    for (let round = 0; round < 3 && !bad; round++) for (let k = 0; k < n && !bad; k++) {
      if (bags[k] > 7) continue;
      asked++;
      bad = await p.evaluate(async ([k, s]) => { try { const r = await ui("review " + k + " " + s); return r.ok ? "" : ""; } catch (e) { return e.message; } }, [k, secs]);
      const now = await heap(); if (!heaps.length || heaps[heaps.length - 1] !== now) heaps.push(now);
      if (bad) log("job " + JOB + " game " + g + ": STOPPED at move " + (k + 1) + " of " + n + ", tiles in the bag " + Math.max(0, bags[k]) + " (unseen " + (bags[k] + 7) + "), question " + asked);
    }
    if (!bad) log("job " + JOB + " game " + g + ": " + asked + " late questions answered, heap " + heaps.join(" "));
    stopped += !!bad;
    await ctx.close();
  }
  log("RESULT job " + JOB + ": " + stopped + " of " + games + " reviews stopped");
  await browser.close(); server.close();
})().catch((e) => { log("script failed:", e.stack || e); process.exit(1); });
