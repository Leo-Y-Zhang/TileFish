// Plays games through the site's own engine (the browser build) and through the server's rules
// side by side, and stops at the first difference:
//   node tools/compare-engine.js DIR [GAMES] [SEED]
// DIR holds tilefish.js, tilefish.wasm and the three .kwg files, from web/dist or the site.
// In every position it compares: all plays the engine lists (legal, same score); random plays,
// mostly wrong ones (same verdict, same words not in the list, same score); then one move is
// made in both (same scores, end of game and final deduction).
import { createRequire } from "node:module";
import { readFileSync } from "node:fs";
import { resolve } from "node:path";
import { checkPlay, take } from "../src/rules.js";
import { move, newGame } from "../src/game.js";
import { openGraph } from "../src/words.js";

const [dir, games = "60", seed = "1"] = process.argv.slice(2);
let x = +seed * 2654435761 >>> 0 || 1;  // a repeatable source of chance (xorshift)
const rand = (n) => { x ^= x << 13; x >>>= 0; x ^= x >>> 17; x ^= x << 5; x >>>= 0; return x % n; };
const pick = (a) => a[rand(a.length)];

const engine = await createRequire(import.meta.url)(resolve(dir, "tilefish.js"))();
engine.FS.mkdir("/data");
const run = (c) => engine.ccall("tf_run", "string", ["string"], [c]);
const ask = (c) => JSON.parse(run("ui " + c));
run("threads 1");

const coord = (s, down) => (down ? "ABCDEFGHIJKLMNO"[s % 15] + (Math.floor(s / 15) + 1) : Math.floor(s / 15) + 1 + "ABCDEFGHIJKLMNO"[s % 15]);
// "8D WO(R)D" in the engine's words -> [square, letter] pairs.
function tilesOf(text, board) {
  const [at, word] = text.split(" "), down = /^[A-O]/.test(at), n = +at.match(/\d+/)[0], c = at.match(/[A-O]/)[0].charCodeAt(0) - 65;
  return [...word.replace(/[()]/g, "")].map((l, i) => [(n - 1) * 15 + c + i * (down ? 15 : 1), l]).filter(([s]) => board[s] === ".");
}

const count = { positions: 0, listed: 0, tried: 0, legal: 0, notWords: 0, placement: 0, ends: {} };
function differ(what, ...more) {
  console.error("DIFFERENT:", what, ...more.map((m) => JSON.stringify(m)));
  process.exit(1);
}

for (const lexicon of ["ENABLE", "OXENDICT", "CEL"]) {
  engine.FS.writeFile(`/data/${lexicon}.kwg`, readFileSync(resolve(dir, lexicon + ".kwg")));
  run(`lexicon /data/${lexicon}.kwg`);
  const file = readFileSync(new URL(`../lists/${lexicon}.dawg`, import.meta.url));
  const graph = openGraph(file.buffer.slice(file.byteOffset, file.byteOffset + file.byteLength));
  for (let k = 0; k < +games; ++k) {
    ask(`new first ${rand(1e9)}`);
    const g = newGame({ id: "x", clock: "25", rated: false, lexicon, friend: false, seats: [{}, {}] }, 0, rand);
    g.phase = "playing";
    for (;;) {
      // The engine draws its own tiles; take over what it holds.
      for (const seat of [0, 1]) g.racks[seat] = ask("seat " + seat).state.rack;  // (sorted)
      const st = ask("seat " + g.mover).state;
      const rack = g.racks[g.mover], board = st.board.join("");
      if (board !== g.board) differ("board", board, g.board);
      count.positions++;
      const moves = ask("moves 400").moves, plays = moves.filter((m) => m.tiles);
      for (const m of plays) {
        const p = checkPlay(board, rack, tilesOf(m.move, board), graph);
        if (p.score !== m.score) differ("listed play", m, p, board, rack);
        count.listed++;
      }
      for (let i = 0; i < 60; ++i) {
        // A line of tiles from the rack (sometimes a listed play with one square moved or two
        // letters swapped, which is wrong in subtler ways).
        const down = rand(2) === 1, step = down ? 15 : 1, tiles = [...rack].sort(() => rand(3) - 1).slice(0, 1 + rand(rack.length));
        let s = rand(225);
        const line = down ? 14 - Math.floor(s / 15) : 14 - (s % 15);
        const text = [];
        let used = 0;
        const start = s;
        for (let j = 0; j <= line && used < tiles.length; ++j, s += step) {
          if (board[s] !== ".") { text.push(board[s]); continue; }
          const t = tiles[used++];
          text.push(t === "?" ? pick("aeinrst") : t);
        }
        for (; s < 225 && (down || s % 15) && board[s] !== "."; s += step) text.push(board[s]);
        let from = start;
        const before = (q) => (down ? q - 15 : q % 15 ? q - 1 : -1);
        while (before(from) >= 0 && board[before(from)] !== ".") { from = before(from); text.unshift(board[from]); }
        let word = text.join("");
        if (rand(3) === 0 && plays.length) {
          const base = pick(plays).move.split(" "), w = [...base[1].replace(/[()]/g, "")], a = rand(w.length), b = rand(w.length);
          [w[a], w[b]] = [w[b], w[a]];
          const parsed = tilesOf(base[0] + " " + w.join(""), board);
          compare(base[0] + " " + w.join(""), parsed);
        } else {
          // (A single tile is named in the direction in which it makes a word: named in the
          // other, the engine's typed moves count that tile once more.)
          if (word.length === 1) continue;
          compare(coord(from, down) + " " + word, tilesOf(coord(from, down) + " " + word, board));
        }
      }
      function compare(text, tiles) {
        if (!tiles.length) return;
        const theirs = ask("check " + text);
        // The engine reads a whole word, the server only the new tiles: where the letters that
        // are said to lie on the board do not, there is no play to compare.
        if (/already holds|letter mismatch|runs off|bad /.test(theirs.error)) return;
        const mine = checkPlay(board, rack, tiles, graph);
        count.tried++;
        if (theirs.ok !== !mine.error || (theirs.ok && theirs.score !== mine.score)) differ("tried play", text, theirs, mine, board, rack);
        if (theirs.ok) count.legal++;
        else if (/lexicon/.test(theirs.error) !== (mine.error === "not_words")) differ("reason", text, theirs, mine, board, rack);
        else if (mine.error === "not_words") {
          count.notWords++;
          const w = theirs.words.filter((v) => !(v.ok ?? v.valid)).map((v) => v.word.toUpperCase()).sort();
          if (String([...new Set(w)]) !== String([...mine.words].sort())) differ("words", text, theirs, mine, board, rack);
        } else count.placement++;
      }

      // One move in both: mostly good plays, some exchanges and passes.
      const r = rand(20), poor = k % 5 === 4;  // every fifth game is played badly, to see six scoreless turns
      let text = "pass", m = { t: "pass" };
      if (plays.length && !(poor ? r < 14 : r < 1)) {
        const p = plays[rand(Math.min(plays.length, 1 + rand(30)))];
        text = p.move;
        m = { t: "play", tiles: tilesOf(p.move, board) };
      } else if (st.bag >= 7 && r % 2) {
        const out = rack.slice(0, 1 + rand(rack.length));
        text = "exch " + out;
        m = { t: "exchange", tiles: out };
      }
      if (ask("check exch " + rack[0]).ok !== st.bag >= 7) differ("exchange limit", st.bag);
      const after = ask("force " + text).state;
      // The server draws the tiles the engine drew.
      const spent = m.t === "play" ? m.tiles.map(([, l]) => (l >= "a" ? "?" : l)) : m.t === "exchange" ? m.tiles : "";
      const drawn = take(ask("seat " + g.mover).state.rack, take(rack, spent));
      g.bag = drawn + "E".repeat(st.bag - drawn.length);
      const e = move(g, g.mover, { ...m, turn: g.turn }, 0, graph, () => 0);
      if (e.error) differ("move", text, e, board, rack);
      const shown = after.seat === 0 ? [after.you, after.bot] : [after.bot, after.you];
      if (after.over !== (g.phase === "over") || String(shown) !== String(g.scores)) differ("after", text, after, g);
      if (g.phase === "over") {
        count.ends[g.result.reason] = (count.ends[g.result.reason] || 0) + 1;
        break;
      }
    }
  }
}
console.log(`the same in ${+games * 3} games:`, JSON.stringify(count));
