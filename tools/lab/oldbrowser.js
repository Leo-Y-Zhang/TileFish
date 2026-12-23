// Lab: does the page work in a browser without WebAssembly's vector instructions?   node oldbrowser.js DIST_FOLDER
// Every case says whether they are really off, which engine files were asked for, and what the engine answers.
"use strict";
const http = require("http"), fs = require("fs"), path = require("path");
const { chromium, firefox } = require("playwright");
const DIST = path.resolve(process.argv[2]);
const TYPES = { ".html": "text/html", ".js": "text/javascript", ".css": "text/css", ".wasm": "application/wasm", ".webmanifest": "application/manifest+json", ".svg": "image/svg+xml", ".png": "image/png", ".woff2": "font/woff2", ".txt": "text/plain" };
const SIMD = [0, 97, 115, 109, 1, 0, 0, 0, 1, 5, 1, 96, 0, 1, 123, 3, 2, 1, 0, 10, 10, 1, 8, 0, 65, 0, 253, 15, 253, 98, 11];
const OFF = "--js-flags=--no-enable-sse4-1";
const cases = [
  ["Chromium as it is", () => chromium.launch(), false],
  ["Chromium, vector instructions off", () => chromium.launch({ args: [OFF] }), true],
  ["Firefox, vector instructions off", () => firefox.launch({ firefoxUserPrefs: { "javascript.options.wasm_simd": false, "javascript.options.wasm_simd_avx": false } }), true],
];
(async () => {
  let bad = 0;
  for (const [name, launch, off] of cases) {
    const asked = [], noise = [];
    const server = http.createServer((q, r) => {
      let p = decodeURIComponent(new URL(q.url, "http://x").pathname); if (p === "/") p = "/index.html";
      if (/worker\.js|tilefish.*\.(js|wasm)/.test(q.url)) asked.push(q.url);
      fs.readFile(path.join(DIST, p), (e, d) => { r.writeHead(e ? 404 : 200, { "Content-Type": TYPES[path.extname(p)] || "application/octet-stream" }); r.end(e ? "" : d); });
    });
    await new Promise((f) => server.listen(0, "127.0.0.1", f));
    const base = "http://localhost:" + server.address().port + "/";
    let browser;
    try {
      browser = await launch();
      const page = await browser.newPage();
      page.on("console", (m) => { if (m.type() === "error") noise.push(m.text().slice(0, 160)); });
      page.on("pageerror", (e) => noise.push("page error: " + e.message.slice(0, 160)));
      await page.goto(base);
      const isolated = await page.waitForFunction(() => self.crossOriginIsolated, null, { timeout: 30000 }).then(() => true, () => false);
      const simd = await page.evaluate((b) => WebAssembly.validate(new Uint8Array(b)), SIMD);
      await page.waitForTimeout(12000);
      const url = asked.filter((u) => u.includes("worker.js")).pop();
      const t0 = Date.now();
      const got = await page.evaluate((u) => new Promise((done) => {
        const w = new Worker(u), out = [];
        const end = setTimeout(() => done(["no answer in 90 s", ...out]), 90000);
        w.onerror = (e) => out.push("worker error: " + e.message);
        w.onmessage = (e) => { if (e.data.id === undefined) return; out.push(e.data.error ? "error: " + e.data.error : String(e.data.out || "").trim().slice(-150)); if (e.data.id === 2 || e.data.error) { clearTimeout(end); done(out); } };
        w.postMessage({ id: 1, load: "ENABLE" }); w.postMessage({ id: 2, run: "benchsim 0 1 300" });
      }), url);
      const files = [...new Set(asked.map((u) => u.split("?")[0]))].filter((u) => u.includes("tilefish")).join(" ");
      const works = got.some((x) => /checksum/.test(x)), one = files.includes("/tilefish.wasm");
      const ok = works && (off ? !simd && one : simd && !one);
      if (!ok) bad++;
      console.log("%s %s\n   vector instructions %s, isolated %s, engine files: %s\n   engine after %d ms: %s\n   page: %s\n   errors: %s", ok ? "ok   " : "CHECK", name, simd ? "on" : "off", isolated, files, Date.now() - t0, got.join(" | "),
        (await page.innerText("body")).replace(/\s+/g, " ").slice(0, 160), noise.length ? [...new Set(noise)].slice(0, 4).join(" || ") : "none");
    } catch (e) { bad++; console.log("CHECK %s: %s", name, e.message.split("\n")[0]); }
    if (browser) await browser.close();
    server.close();
  }
  process.exit(bad ? 1 : 0);
})();
