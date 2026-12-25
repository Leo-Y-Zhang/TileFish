// The multi-core engine has 1 GB for everything.  Plays the ends of a few games as the page asks for them on a computer with
// eight cores, where every thread remembers plays, and fails if the engine stops or takes more than 900 MB.
//   node web/memory.js [GAMES [FIRST-SEED]]      (after web/build.sh; 40 s a game)
// Before 25 December 2026 it reached 1024 MB in the second game and stopped in the fourth or fifth.
"use strict";
const fs = require("fs"), path = require("path"), dist = path.join(__dirname, "dist");
const games = +(process.argv[2] || 3), first = +(process.argv[3] || 11), MOST = 900;
let memory = null;
const Memory = WebAssembly.Memory;
WebAssembly.Memory = function (...a) {
  const m = new Memory(...a);
  memory = memory || m;
  return m;
};
WebAssembly.Memory.prototype = Memory.prototype;
const mb = () => Math.round(memory.buffer.byteLength / 1048576);
const fail = (why) => {
  console.log("FAILED: " + why);
  process.exit(1);
};
require(path.join(dist, "tilefish-mt.js"))().then((m) => {
  m.FS.mkdir("/data");
  for (const f of ["ENABLE.kwg", "ENABLE.klv2", "ENABLE.win"]) m.FS.writeFile("/data/" + f, fs.readFileSync(path.join(dist, "data", f)));
  const run = (c) => m.ccall("tf_run", "string", ["string"], [c]);
  run("lexicon /data/ENABLE.kwg");
  run("threads 8");
  for (let g = 0; g < games; g++) {
    run("player static");
    run("new " + (first + g));
    let turns = 0, bag = 100;
    for (let k = 0; k < 80; k++) {
      const st = JSON.parse(run("ui state").trim().split("\n").pop()).state;
      if (st.over) break;
      bag = st.bag;
      if (bag > 7) {
        run("auto 1");
        continue;
      }
      run("player champion:time=5");
      let said = "";
      try {
        said = run("auto 1");
      } catch (e) {
        fail("the engine stopped in game " + (g + 1) + " with " + bag + " tiles in the bag, at " + mb() + " MB: " + e);
      }
      if (!/\[[^\]]*\]/.test(said)) fail("no move in game " + (g + 1) + ": " + said.slice(0, 300));
      turns++;
    }
    console.log("game " + (g + 1) + ": " + turns + " long searches, " + mb() + " MB");
    if (!turns) fail("no search with few tiles in the bag");
    if (mb() > MOST) fail("more than " + MOST + " MB");
  }
  console.log("ok");
  process.exit(0);
}).catch((e) => fail(e.stack || e));
