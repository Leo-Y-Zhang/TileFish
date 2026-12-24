// Lab: the browser build with few tiles in the bag: a legal answer in time, on one core and on several.   node tools/lab/rev88_web.js POSITIONS
"use strict";
const fs = require("fs"), path = require("path"), dist = path.join(__dirname, "..", "..", "web", "dist");
const positions = fs.readFileSync(process.argv[2], "utf8").trim().split("\n").map((l) => { const [kind, bag, ...cgp] = l.split(" "); return { kind, bag, cgp: cgp.join(" ") }; });
const load = (m) => {
  m.FS.mkdir("/data");
  for (const f of ["ENABLE.kwg", "ENABLE.klv2", "ENABLE.win"]) m.FS.writeFile("/data/" + f, fs.readFileSync(path.join(dist, "data", f)));
  const run = (c) => m.ccall("tf_run", "string", ["string"], [c]);
  run("lexicon /data/ENABLE.kwg");
  return run;
};
const look = (name, run, ms) => {
  const by = {};
  for (const p of positions) {
    run("cgp " + p.cgp);
    run("player champion");
    const t = performance.now();
    let said;
    try { said = run("go movetime " + ms); } catch (e) { console.log("! THROWS " + name + " " + ms + " " + e + "\n    " + p.cgp); throw e; }
    const took = performance.now() - t, best = /\nbestmove (.*)/.exec("\n" + said), legal = JSON.parse(run("ui state").trim().split("\n").pop());
    const k = by[p.kind + " " + p.bag] = by[p.kind + " " + p.bag] || { took: [], solver: 0 };
    k.took.push(took);
    k.solver += /"endgames"/.test(said);
    if (!best) console.log("! NO MOVE " + name + " " + p.cgp + "\n" + said.slice(0, 300));
    if (took > 1.2 * ms + 20) console.log("! TOOK " + took.toFixed(0) + " of " + ms + " ms, " + name + ", " + p.kind + " " + p.bag + (/"endgames"/.test(said) ? ", solver" : "") + "\n    " + p.cgp);
  }
  for (const [k, v] of Object.entries(by)) console.log((name + "           ").slice(0, 12) + ms + " ms  " + (k + "              ").slice(0, 14) + " most " + Math.max(...v.took).toFixed(0) + "  all " + v.took.map((x) => x.toFixed(0)).join(" ") + "  solver " + v.solver);
};
require(path.join(dist, "tilefish.js"))().then((m) => {
  const run = load(m);
  look("one core", run, 1000);
  look("one core", run, 100);
  return require(path.join(dist, "tilefish-mt.js"))().then((mt) => {
    const mrun = load(mt);
    for (const n of [2, 4]) { mrun("threads " + n); look(n + " threads", mrun, 1000); }
    mrun("threads 4"); look("4 threads", mrun, 3000);
    process.exit(0);
  });
}).catch((e) => { console.log("! " + (e.stack || e)); process.exit(1); });
