// Lab: hundreds of endgames in one process of the multi-core browser build: does it stop, does it hang, what does it take?
//   node rev93_web.js DIST TWOBLANKS.tsv POSITIONS.tsv THREADS
"use strict";
const fs = require("fs"), path = require("path"), dist = path.resolve(process.argv[2]);
const threads = +process.argv[5];
let memory = null;
const Memory = WebAssembly.Memory;
WebAssembly.Memory = function (...a) { const m = new Memory(...a); memory = memory || m; return m; };
WebAssembly.Memory.prototype = Memory.prototype;
const mb = () => (memory ? Math.round(memory.buffer.byteLength / 1048576) : -1);
const read = (f) => fs.readFileSync(f, "utf8").trim().split("\n").map((l) => l.slice(l.indexOf("\t") + 1).trim());
require(path.join(dist, "tilefish-mt.js"))().then((m) => {
  m.FS.mkdir("/data");
  const L = process.env.LIST || "ENABLE";
  for (const f of [L + ".kwg", L + ".klv2", L + ".win"]) m.FS.writeFile("/data/" + f, fs.readFileSync(path.join(dist, "data", f)));
  const run = (c) => m.ccall("tf_run", "string", ["string"], [c]);
  run("lexicon /data/" + L + ".kwg");
  run("threads " + threads);
  console.log(L + ", " + threads + " threads, begin: " + mb() + " MB");
  for (const [name, file, every, n, secs] of [["both blanks", process.argv[3], 1, 200, 0.4], ["usual", process.argv[4], 5, 400, 0.1], ["usual, very short", process.argv[4], 3, 600, 0.001]]) {
    const late = [];
    let solved = 0, odd = 0, asked = 0;
    const all = read(file);
    for (let k = 0; k * every < all.length && k < n; k++) {
      const set = run("cgp " + all[k * every]);
      const t = performance.now();
      let out;
      try { out = run("endgame " + secs); } catch (e) {
        console.log("! THROWS at " + name + " " + k * every + ", " + mb() + " MB: " + e);
        process.exit(1);
      }
      late.push((performance.now() - t) / 1000 - secs);
      asked++;
      if (/\(exact\)/.test(out)) solved++;
      else if (!/not proven/.test(out)) { if (!odd++) console.log("! " + (set + out).slice(0, 250)); }
    }
    late.sort((a, b) => a - b);
    console.log(name + ": " + asked + " endgames of " + secs + " s, " + solved + " solved, " + odd + " without an answer; past the limit by " +
      (1000 * late[Math.floor(0.95 * (late.length - 1))]).toFixed(1) + " ms (95%), " + (1000 * late[late.length - 1]).toFixed(1) + " ms at most; " + mb() + " MB");
  }
  process.exit(0);
}).catch((e) => { console.log("! " + (e.stack || e)); process.exit(1); });
