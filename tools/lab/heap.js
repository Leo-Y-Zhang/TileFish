// Lab: the memory of the multi-core browser build over whole games' endings, as the page asks for them.
//   node tools/lab/rev88_heap.js DIST GAMES SECONDS THREADS [FIRST-SEED]
"use strict";
const fs = require("fs"), path = require("path"), dist = path.resolve(process.argv[2]);
const [games, secs, threads, seed0] = [3, 4, 5, 6].map((i) => +(process.argv[i] || 1));
let memory = null;
const Memory = WebAssembly.Memory;
WebAssembly.Memory = function (...a) { const m = new Memory(...a); memory = memory || m; return m; };
WebAssembly.Memory.prototype = Memory.prototype;
const mb = () => (memory ? Math.round(memory.buffer.byteLength / 1048576) : -1);
require(path.join(dist, "tilefish-mt.js"))().then((m) => {
  m.FS.mkdir("/data");
  const L = process.env.LIST || "ENABLE";
  for (const f of [L + ".kwg", L + ".klv2", L + ".win"]) m.FS.writeFile("/data/" + f, fs.readFileSync(path.join(dist, "data", f)));
  const run = (c) => m.ccall("tf_run", "string", ["string"], [c]);
  run("lexicon /data/" + L + ".kwg");
  run("threads " + threads);
  console.log("begin: " + mb() + " MB");
  for (let g = 0; g < games; g++) {
    run("player static");
    run("new " + (seed0 + g));
    const said = [];
    for (let k = 0; k < 80; k++) {
      const st = JSON.parse(run("ui state").trim().split("\n").pop()).state;
      if (st.over) break;
      if (st.bag > 7) { run("auto 1"); continue; }
      run("player champion:time=" + secs);
      const t = performance.now();
      let out;
      try { out = run("auto 1"); } catch (e) {
        console.log("! THROWS in game " + g + " with " + st.bag + " in the bag, at " + mb() + " MB: " + e + "\n" + said.join(" "));
        process.exit(1);
      }
      const how = /\[([^\]]*)\]/.exec(out);
      said.push(st.bag + ":" + (how ? how[1].replace("pre-endgame", "peg").replace("simulation", "sim").replace("endgame", "eg") : "?") + "@" + mb() + "MB," + ((performance.now() - t) / 1000).toFixed(1) + "s");
      if (!how) console.log("! no move said: " + out.slice(0, 300));
    }
    console.log("game " + g + ": " + mb() + " MB  " + said.join(" "));
  }
  process.exit(0);
}).catch((e) => { console.log("! " + (e.stack || e)); process.exit(1); });
