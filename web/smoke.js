// CI check for the browser build: plays whole games through the `ui` commands under
// Node, the human side taking the engine's own hints, so every phase runs: simulation,
// the one-tile pre-endgame and the endgame solver.   node web/smoke.js [GAMES]
"use strict";
const fs = require("fs");
const path = require("path");
const Tilefish = require("./dist/tilefish.js");

function check(cond, what) {
  if (!cond) {
    console.error("FAIL: " + what);
    process.exit(1);
  }
}

Tilefish().then((m) => {
  const data = path.join(__dirname, "dist", "data");
  m.FS.mkdir("/data");
  // The gzipped copies the page downloads unpack to exactly the files themselves.
  for (const f of ["ENABLE.kwg", "ENABLE.klv2", "OXENDICT.kwg", "OXENDICT.klv2", "CEL.kwg", "CEL.klv2"])
    check(Buffer.compare(require("zlib").gunzipSync(fs.readFileSync(path.join(data, f + ".gz"))), fs.readFileSync(path.join(data, f))) === 0, f + ".gz unpacks to " + f);
  // The files the page loads: the free lists compiled to .kwg by web/build.sh.
  for (const f of ["ENABLE.kwg", "ENABLE.klv2", "ENABLE.win"]) m.FS.writeFile("/data/" + f, fs.readFileSync(path.join(data, f)));
  const run = (c) => m.ccall("tf_run", "string", ["string"], [c]);
  const ui = (c) => JSON.parse(run("ui " + c).trim().split("\n").pop());
  check(/ENABLE: 168551 words/.test(run("lexicon /data/ENABLE.kwg")), "ENABLE loads");
  // The one-tile pre-endgame searches on the calling thread in this single-threaded
  // build.  A deterministic static player plays both sides until one tile is left.
  run("player static");
  let peg = null;
  for (let seed = 1; seed <= 40 && !peg; seed++) {
    run("new " + seed);
    for (let k = 0; k < 60; k++) {
      const st = ui("state").state;
      if (st.over) break;
      if (st.bag === 1) {
        run("player static+");  // static play plus the endgame and pre-endgame solvers
        peg =JSON.parse(run("go 0.3 json").trim().split("\n").pop());
        break;
      }
      run("auto 1");
    }
  }
  check(peg && /pre-endgame/.test(peg.method), "one tile in the bag runs the pre-endgame solver");
  console.log("pre-endgame: " + peg.best + " (" + peg.method + ")");
  // With 2 to 7 tiles in the bag the champion tries every legal move, here and on several cores.
  // With 2 or 3 and a second for the move the solver tries them with all sets of tiles in the bag.
  const few = (call, most = 7, ms = 400, count = /"wide":(\d+)/, least = 30) => {
    for (let seed = 1; seed <= 40; seed++) {
      call("player static");
      call("new " + seed);
      for (let k = 0; k < 60; k++) {
        const st = JSON.parse(call("ui state").trim().split("\n").pop()).state;
        if (st.over || st.bag < 2) break;
        if (st.bag <= most) {
          call("player champion");
          const said = call("go movetime " + ms), n = count.exec(said);
          return n && +n[1] >= least && /\nbestmove \S+/.test(said) ? n[1] : 0;
        }
        call("auto 1");
      }
    }
    return 0;
  };
  const tried = few(run);
  check(tried, "few tiles in the bag: every legal move begins");
  const solved = few(run, 3, 1500, /"sets":(?:36|120),.*"endgames":(\d+)/);
  check(solved, "two or three tiles in the bag: the solver chooses");
  console.log("few tiles in the bag: " + tried + " moves tried; " + solved + " endgames with two or three");
  run("player champion");
  const games = +(process.argv[2] || 2);
  for (let g = 0; g < games; g++) {
    let r = ui("new " + (g % 2 ? "second" : "first") + " " + (11 + g));
    check(r.ok && r.state.rack.length === 7 && r.state.bag === 86, "new game deals 7 tiles each");
    const list = ui("moves 12");
    check(list.ok && list.moves.length === 12 && list.moves[0].equity >= list.moves[11].equity, "moves lists the static best first");
    let turns = 0, phases = new Set(), inferred = false;
    while (!r.state.over && turns < 80) {
      if (r.state.yourTurn) {
        const h = ui("hint 0.2");
        check(h.ok && h.hint.moves.length > 0, "hint returns candidates");
        phases.add(h.hint.method);
        if (h.hint.exact && /endgame/.test(h.hint.method))
          check(Array.isArray(h.hint.line) && h.hint.line[0] === h.hint.best, "a solved endgame's hint gives its best line: " + JSON.stringify(h.hint.line));
        const c = ui("check " + h.hint.best);
        check(c.ok || /^(exch|pass)/.test(h.hint.best), "the engine's own hint passes check: " + h.hint.best + " " + c.error);
        r = ui("move " + h.hint.best);
        check(r.ok, "hint move is accepted: " + h.hint.best + " " + r.error);
      } else {
        r = ui("bot sim:time=0.2");
        check(r.ok, "engine move: " + r.error);
        const last = r.state.history[r.state.history.length - 1];
        if (!inferred && !r.state.over && r.state.bag > 0 && last.type === "play" && last.tiles < 7) {
          // What the engine probably kept: chances for the tiles, beside a plain draw's.
          inferred = true;
          const inf = ui("infer 0.3");
          check(inf.ok && inf.kept === 7 - last.tiles && inf.tiles.length > 0 && inf.tiles.every((t) => t.p >= 0 && t.p <= 1 && t.base >= 0 && t.base <= 1) &&
            inf.leaves.length > 0 && inf.leaves.every((l) => l.leave.length === inf.kept), "infer estimates the tiles kept: " + JSON.stringify(inf).slice(0, 300));
        }
      }
      turns++;
    }
    const s = r.state;
    check(s.over, "game ends within 80 turns");
    check(typeof s.botRack === "string", "engine rack revealed at the end");
    const onBoard = s.board.join("").replace(/\./g, "").length;
    check(onBoard + s.rack.length + s.botRack.length + s.bag === 100, "100 tiles accounted for");
    // The last mover's total includes the end-of-game rack adjustment.
    const last = s.history[s.history.length - 1];
    check(last.total === (last.who === "you" ? s.you : s.bot), "the last total matches the score");
    check(!ui("move pass").ok && !ui("bot").ok, "no moves after the end");
    // The commands behind the easier levels, the word preview and the analysis board.
    const ms = ui("moves 5");
    check(!ms.ok && /over/.test(ms.error), "no move list once the game is over");
    // The first word played: the engine, searching against the clock, sometimes opens with an exchange.
    const moves = ui("record").moves, word = moves.findIndex((m) => !/^(exch|pass)/.test(m));
    const j = ui("judge " + word + " " + moves[word] + " 0");
    check(j.ok && j.score > 0 && j.words.length > 0 && j.words.every((w) => w.ok), "judge checks the first word again: " + moves[word] + " " + JSON.stringify(j));
    // The game review's verdicts: the move's own estimate, the scores and the alternatives,
    // in the simulated middle game and in the solved endgame alike.
    for (const n of [0, s.history.length - 1]) {
      const v = ui("review " + n + " 0.2");
      check(v.ok && typeof v.bestScore === "number" && typeof v.playedScore === "number" && v.alts.length > 0 && typeof v.playedWin === "number",
        "review of move " + (n + 1) + " has the played move's estimate and alternatives: " + JSON.stringify(v).slice(0, 300));
      if (v.exact) check(Array.isArray(v.line) && v.line[0] === v.best && Array.isArray(v.playedLine) && v.playedLine[0] === v.played,
        "a solved endgame's review gives the best line and the line after the move played: " + JSON.stringify(v).slice(0, 300));
    }
    console.log("game " + (g + 1) + ": " + s.you + "-" + s.bot + " in " + turns + " turns; hint methods: " + [...phases].join(", "));
    // Take-back and replay: the exact move record rebuilds the identical game (the seed fixes
    // every draw), and taking two moves back then replaying them changes nothing.
    const game = (st) => JSON.stringify(Object.assign({}, st, { win: undefined }));  // the estimate is not part of the game
    const rec = ui("record").moves;
    check(rec.length === s.history.length, "the record has every move");
    check(ui("undo").ok && ui("undo").ok, "take back two moves");
    for (const mv of rec.slice(-2)) check(ui("force " + mv).ok, "replay " + mv);
    check(game(ui("state").state) === game(s), "take-back then replay restores the identical game");
    ui("new " + (g % 2 ? "second" : "first") + " " + (11 + g));
    for (const mv of rec) check(ui("force " + mv).ok, "replay from the seed: " + mv);
    check(game(ui("state").state) === game(s), "seed plus record rebuilds the identical game");
    const imp = ui("gcg");
    m.FS.writeFile("/data/g.gcg", imp.gcg);
    const back = ui("import /data/g.gcg");
    check(back.ok && JSON.stringify(back.state.board) === JSON.stringify(s.board) && back.state.moves === s.history.length, "GCG export then import gives the same board and moves");
    check(ui("review 0 0.1").ok, "an imported record that gives its racks is judged");
  }
  // A record without racks (a down move's coordinate starts with its column), or with a rack
  // that does not hold the tiles played, is read, but its moves are not judged: there is no
  // rack to judge them from.
  m.FS.writeFile("/data/r.gcg", "#player1 a A\n#player2 b B\n>a: 8D RETAINS +66 66\n>b: E7 B.D +7 7\n>a: AEIOU?? 9G AXE +20 86\n");
  const rr = ui("import /data/r.gcg");
  check(rr.ok && rr.state.moves === 3, "a record without racks is read: " + JSON.stringify(rr).slice(0, 200));
  for (const n of [0, 1, 2]) {
    const v = ui("review " + n + " 0.1");
    check(!v.ok && /does not give the rack/.test(v.error), "move " + (n + 1) + " of a record without its rack is not judged: " + JSON.stringify(v).slice(0, 200));
  }
  // With 7 tiles in the bag a hint and a review go by the search that plays: J9 EH for 30, which leaves 5 of them, is a mistake, and
  // the plays of the list are worth what the review says.
  m.FS.writeFile("/data/e.gcg", fs.readFileSync(path.join(__dirname, "..", "docs", "example.gcg")));
  check(ui("import /data/e.gcg").ok, "example.gcg is read");
  const late = ui("review 18 1.5");
  check(late.ok && late.played === "J9 EH" && late.winLoss > 0.03 && Math.abs(late.bestWin - late.playedWin - late.winLoss) < 0.001 && late.alts[0].move === late.best &&
    late.alts.every((a) => a.win < late.bestWin + 0.03), "a move with 7 tiles in the bag is judged beside the best: " + JSON.stringify(late).slice(0, 400));
  ui("rewind 18");
  ui("seat 0");
  const few7 = ui("hint 1.5");
  check(few7.ok && few7.hint.moves.length > 5 && few7.hint.moves.slice(0, 5).every((a) => a.win < few7.hint.moves[0].win + 0.03) &&
    !few7.hint.moves.slice(0, 3).some((a) => a.move === "J9 EH"), "and a hint there names better ones: " + JSON.stringify(few7).slice(0, 400));
  // The Oxford-spelling list loads with its own leave values and win model, and plays.
  for (const f of ["OXENDICT.kwg", "OXENDICT.klv2", "OXENDICT.win"]) m.FS.writeFile("/data/" + f, fs.readFileSync(path.join(data, f)));
  const ox = run("lexicon /data/OXENDICT.kwg");
  check(/OXENDICT: 188980 words/.test(ox) && /OXENDICT\.klv2/.test(ox) && /OXENDICT\.win/.test(ox), "OXENDICT loads with its leaves and win model");
  let r = ui("new first 5");
  for (let k = 0; k < 4 && !r.state.over; k++) {
    const h = ui("hint 0.2");
    check(h.ok && ui("move " + h.hint.best).ok, "OXENDICT: hint move is accepted");
    r = ui("bot sim:time=0.2");
    check(r.ok, "OXENDICT: engine move: " + r.error);
  }
  console.log("OXENDICT: " + r.state.you + "-" + r.state.bot + " after 4 moves each");
  // So does the Common English Lexicon.
  for (const f of ["CEL.kwg", "CEL.klv2", "CEL.win"]) m.FS.writeFile("/data/" + f, fs.readFileSync(path.join(data, f)));
  const cel = run("lexicon /data/CEL.kwg");
  check(/CEL: 68135 words/.test(cel) && /CEL\.klv2/.test(cel) && /CEL\.win/.test(cel), "CEL loads with its leaves and win model");
  r = ui("new first 6");
  for (let k = 0; k < 4 && !r.state.over; k++) {
    const h = ui("hint 0.2");
    check(h.ok && ui("move " + h.hint.best).ok, "CEL: hint move is accepted");
    r = ui("bot sim:time=0.2");
    check(r.ok, "CEL: engine move: " + r.error);
  }
  console.log("CEL: " + r.state.you + "-" + r.state.bot + " after 4 moves each");
  // Tournament rules: a phony comes off as a scoreless turn, a challenge bonus stays with its
  // move, and the record replays both exactly.
  let challenged = false;
  for (let seed = 11; seed < 40; seed++) {
    const st = ui("new first " + seed).state, tiles = st.rack.replace(/\?/g, "");
    let ph = null;
    for (const a of tiles) for (const b of tiles) {
      const c = ph ? null : ui("check 8H " + a + b);
      if (c && !c.ok && /^not in the lexicon/.test(c.error)) ph = "8H " + a + b;
    }
    if (!ph) continue;
    const off = ui("phony " + ph);
    check(off.ok && off.state.you === 0 && off.state.rack === st.rack && off.state.history[0].type === "phony", "a phony comes off: " + JSON.stringify(off).slice(0, 160));
    const b = ui("bot static");
    if (b.state.history[1].type !== "play") continue;
    const words = ui("lastwords").words;
    const won = ui("bonus " + 5 * words.length);
    check(won.ok && won.state.bot === b.state.bot + 5 * words.length, "a challenge bonus goes to the challenged play");
    const rec = ui("record").moves, gcg = ui("gcg").gcg;
    ui("new first " + seed);
    for (const m of rec) check(ui("force " + m).ok, "the record replays: " + m);
    const again = ui("state").state;
    check(again.bot === won.state.bot && again.you === 0 && JSON.stringify(again.board) === JSON.stringify(won.state.board), "the replay is the same game");
    check(/ -- -\d+ 0\n/.test(gcg) && /\(challenge\) \+\d+ \d+\n/.test(gcg), "the GCG has the withdrawn phony and the challenge");
    console.log("challenges: " + ph + " off, then " + rec[1]);
    challenged = true;
    break;
  }
  check(challenged, "a game with a phony and a challenge was played");
  // The multi-core build (used where the page is cross-origin isolated) gives the same
  // fixed-work checksum on one thread and on two, and plays through the ui commands.
  const single = run("lexicon /data/ENABLE.kwg") && run("benchsim 0 1 1000").match(/checksum ([\d.-]+)/)[1];
  require("./dist/tilefish-mt.js")().then((mt) => {
    mt.FS.mkdir("/data");
    for (const f of ["ENABLE.kwg", "ENABLE.klv2", "ENABLE.win"]) mt.FS.writeFile("/data/" + f, fs.readFileSync(path.join(data, f)));
    const mrun = (c) => mt.ccall("tf_run", "string", ["string"], [c]);
    check(/ENABLE: 168551 words/.test(mrun("lexicon /data/ENABLE.kwg")), "multi-core build loads ENABLE");
    for (const n of [1, 2]) {
      const c = mrun("benchsim 0 " + n + " 1000").match(/checksum ([\d.-]+)/)[1];
      check(c === single, "multi-core build, " + n + " thread(s): checksum " + c + " = " + single);
    }
    mrun("threads 2");
    let st = JSON.parse(mrun("ui new first 9").trim().split("\n").pop());
    for (let k = 0; k < 6 && !st.state.over; k++) {
      const h = JSON.parse(mrun("ui hint 0.2").trim().split("\n").pop());
      check(h.ok, "multi-core hint");
      st = JSON.parse(mrun("ui move " + h.hint.best).trim().split("\n").pop());
      check(st.ok, "multi-core move " + h.hint.best);
      st = JSON.parse(mrun("ui bot sim:time=0.2").trim().split("\n").pop());
      check(st.ok, "multi-core engine move");
    }
    check(few(mrun), "few tiles in the bag: every legal move begins, on 2 threads");
    check(few(mrun, 3, 1500, /"sets":(?:36|120),.*"endgames":(\d+)/), "two or three tiles in the bag: the solver chooses, on 2 threads");
    console.log("multi-core: " + st.state.you + "-" + st.state.bot + " after 6 moves each on 2 threads");
    // An endgame solved with a budget in nodes (the daily endgame) gives the same answer on
    // the one-core build and on the multi-core build's two threads.
    const eg = "7V4FAG/7If1RUIN1/7MOZeTTAS/8U5L/4URBANISE2O/8D5P/5Q2R3T1P/4JAGGY3ORE/4ETH5WAD/4L1E4VEX1/M3L1R1COOED2/I1NAY1A4L2F/A1EN2O4D2E/O1NOCK3BITERS/WHEN3TUI4S EEII/ 366/403 0 lex ENABLE;";
    const egHint = (call) => { call("ui cgp " + eg); const h = JSON.parse(call("ui hint 0 nodes=200000").trim().split("\n").pop()); return h.ok && h.hint.exact && JSON.stringify([h.hint.best, h.hint.line, h.hint.moves.map((x) => [x.move, x.value])]); };
    const eg1 = egHint(run), eg2 = egHint(mrun);
    check(eg1 && eg1 === eg2, "an endgame with a node budget is solved the same on one core and on two threads: " + eg1 + " / " + eg2);
    console.log("ok");
    process.exit(0);
  });
});
