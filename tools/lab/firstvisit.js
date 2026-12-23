// Lab: which engine files does a first visit ask for?   node firstvisit.js ROUNDS NAME=DIST...
"use strict";
const http = require("http"), fs = require("fs"), path = require("path"), { chromium } = require("playwright");
const TYPES = { ".html": "text/html", ".js": "text/javascript", ".css": "text/css", ".wasm": "application/wasm" };
(async () => {
  const seen = {}, browser = await chromium.launch();
  for (let i = 0; i < +process.argv[2]; i++) for (const a of process.argv.slice(3)) {
    const [name, dist] = a.split("="), asked = [];
    const server = http.createServer((q, r) => { let p = new URL(q.url, "http://x").pathname; if (p === "/") p = "/index.html"; if (/tilefish.*\.(js|wasm)/.test(p)) asked.push(p);
      fs.readFile(path.join(dist, p), (e, d) => { r.writeHead(e ? 404 : 200, { "Content-Type": TYPES[path.extname(p)] || "application/octet-stream" }); r.end(e ? "" : d); }); });
    await new Promise((f) => server.listen(0, "127.0.0.1", f));
    const ctx = await browser.newContext(), page = await ctx.newPage();
    await page.goto("http://localhost:" + server.address().port + "/");
    await page.waitForFunction(() => self.crossOriginIsolated, null, { timeout: 30000 });
    await page.waitForTimeout(1500);
    const k = name + ": " + [...new Set(asked)].join(" "); seen[k] = (seen[k] || 0) + 1;
    await ctx.close(); server.close();
  }
  await browser.close();
  for (const k of Object.keys(seen).sort()) console.log("VISIT %d x %s", seen[k], k);
})();
