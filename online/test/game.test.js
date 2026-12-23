import { test } from "node:test";
import assert from "node:assert/strict";
import { BAG } from "../src/rules.js";
import { arrive, deadline, expire, move, newGame, resign, view } from "../src/game.js";
import { buildGraph } from "../src/words.js";

const graph = buildGraph(["AA", "AB", "BAA", "CAT", "CATS"]);
const people = [{ pid: 1, hash: "h1", name: "A", rating: 1500, provisional: true }, { pid: 2, hash: "h2", name: "B", rating: 1500, provisional: true }];
const start = (clock = "10", more = {}) => newGame({ id: "g", clock, rated: true, lexicon: "CEL", friend: false, seats: people, ...more }, 1000, () => 0);
const both = (g, now = 1000) => { arrive(g, 0, now); arrive(g, 1, now); return g; };
const MIN = 60000;

test("each player draws seven tiles and none is lost", () => {
  const g = start();
  assert.deepEqual(g.racks.map((r) => r.length), [7, 7]);
  assert.equal([...g.bag, ...g.racks[0], ...g.racks[1]].sort().join(""), [...BAG].sort().join(""));
});

test("the clocks of a live game start when both have come, and only the mover's runs", () => {
  const g = start();
  assert.equal(g.phase, "waiting");
  assert.equal(move(g, 0, { t: "pass", turn: 0 }, 2000, graph, () => 0).error, "not_started");
  arrive(g, 0, 5000);
  assert.equal(g.phase, "waiting");
  assert.equal(view(g, 0, [true, false], 9000).rack, "");
  arrive(g, 1, 11000);
  assert.equal(g.phase, "playing");
  assert.equal(deadline(g), 11000 + 10 * MIN);
  assert.deepEqual(move(g, 0, { t: "pass", turn: 0 }, 21000, graph, () => 0), {});
  assert.deepEqual(g.left, [10 * MIN - 10000, 10 * MIN]);
  assert.deepEqual(view(g, 0, [true, true], 24000).left, [10 * MIN - 10000, 10 * MIN - 3000]);
  move(g, 1, { t: "pass", turn: 1 }, 26000, graph, () => 0);
  assert.equal(deadline(g), 26000 + 10 * MIN - 10000);
});

test("a live game nobody comes to is called off, later for friends", () => {
  const g = start(), f = start("10", { friend: true });
  arrive(g, 0, 2000);
  assert.equal(expire(g, 1000 + MIN - 1), false);
  assert.equal(expire(g, 1000 + MIN), true);
  assert.deepEqual([g.result.reason, g.result.winner], ["called_off", -1]);
  assert.equal(expire(f, 1000 + MIN), false);
  assert.equal(expire(f, 1000 + 5 * MIN), true);
});

test("whoever runs out of time loses, whatever the score", () => {
  const g = both(start());
  g.scores = [90, 10];
  assert.equal(expire(g, 1000 + 10 * MIN), true);
  assert.deepEqual([g.result.reason, g.result.winner, g.result.final, g.left[0]], ["time", 1, [90, 10], 0]);
  assert.equal(move(g, 0, { t: "pass", turn: 0 }, 1000 + 10 * MIN, graph, () => 0).error, "game_over");
  assert.equal(deadline(g), null);
});

test("daily games give every move its own time; one that never began is called off", () => {
  const DAY = 24 * 60 * MIN;
  const g = start("1d");
  assert.equal(g.phase, "playing");
  move(g, 0, { t: "pass", turn: 0 }, 1000 + DAY - 1, graph, () => 0);
  assert.deepEqual(g.left, [DAY, DAY]);
  assert.equal(deadline(g), 1000 + 2 * DAY - 1);
  const h = structuredClone(g);
  expire(g, 1000 + 2 * DAY);
  assert.deepEqual([g.result.reason, g.result.winner], ["called_off", -1]);
  move(h, 1, { t: "pass", turn: 1 }, 2000 + DAY, graph, () => 0);
  expire(h, 2000 + 2 * DAY);
  assert.deepEqual([h.result.reason, h.result.winner], ["time", 1]);
});

test("a play moves tiles, points and the turn; a wrong one changes nothing", () => {
  const g = both(start());
  g.racks = ["CATSXYZ", "AABBCCD"];
  const before = JSON.stringify(g);
  const play = (tiles, turn = 0) => ({ t: "play", turn, tiles });
  assert.equal(move(g, 1, { t: "pass", turn: 0 }, 2000, graph, () => 0).error, "not_your_turn");
  assert.equal(move(g, 0, play([[110, "C"], [111, "A"], [112, "T"]], 1), 2000, graph, () => 0).error, "stale");
  assert.equal(move(g, 0, play([[110, "C"], [111, "A"], [112, "X"]]), 2000, graph, () => 0).error, "not_words");
  assert.equal(JSON.stringify(g), before);
  assert.deepEqual(move(g, 0, play([[112, "T"], [110, "C"], [111, "A"]]), 2000, graph, () => 0), {});
  assert.deepEqual([g.scores, g.mover, g.turn, g.racks[0].length, g.bag.length], [[10, 0], 1, 1, 7, 83]);
  assert.deepEqual(g.history[0], { n: 0, by: 0, type: "play", score: 10, total: 10, left: 10 * MIN - 1000, rack: "CATSXYZ", tiles: [[110, "C"], [111, "A"], [112, "T"]], words: ["CAT"] });
});

test("an exchange needs seven tiles in the bag and puts the old tiles back after drawing", () => {
  const g = both(start());
  g.racks[0] = "QVUAEIO";
  g.bag = "ABCDEFG";
  assert.equal(move(g, 0, { t: "exchange", turn: 0, tiles: "QQ" }, 2000, graph, () => 0).error, "not_your_tiles");
  assert.deepEqual(move(g, 0, { t: "exchange", turn: 0, tiles: "QVU" }, 2000, graph, () => 0), {});
  assert.deepEqual([g.racks[0], g.bag], ["AEIOABC", "DEFGQVU"]);
  g.bag = "ABCDEF";
  assert.equal(move(g, 1, { t: "exchange", turn: 1, tiles: g.racks[1][0] }, 2000, graph, () => 0).error, "few_tiles");
});

test("playing out with an empty bag gains the other rack", () => {
  const g = both(start());
  g.racks = ["CAT", "QI?"];
  g.bag = "";
  move(g, 0, { t: "play", turn: 0, tiles: [[110, "C"], [111, "A"], [112, "T"]] }, 2000, graph, () => 0);
  assert.deepEqual(g.result, { reason: "out", winner: 0, final: [21, -11], adjust: [11, -11], racks: ["", "QI?"], rating: null });
});

test("six scoreless turns in a row end the game and cost each player the own rack", () => {
  const g = both(start());
  g.racks = ["QAA", "??"];
  g.bag = "";
  for (let i = 0; i < 6; ++i) {
    assert.equal(g.phase, "playing");
    move(g, i % 2, { t: "pass", turn: i }, 2000, graph, () => 0);
  }
  assert.deepEqual(g.result, { reason: "scoreless", winner: 1, final: [-12, 0], adjust: [-12, 0], racks: ["QAA", "??"], rating: null });
});

test("resigning loses, on either player's turn; before the start it calls the game off", () => {
  const g = both(start()), w = start();
  resign(g, 1, 2000);
  assert.deepEqual([g.result.reason, g.result.winner], ["resign", 0]);
  assert.equal(resign(g, 0, 2000).error, "game_over");
  resign(w, 0, 2000);
  assert.deepEqual([w.result.reason, w.result.winner], ["called_off", -1]);
});

test("a player sees the own rack and swap, never the other's before the end", () => {
  const g = both(start());
  g.racks = ["QVUAEIO", "ZZZZZZZ"];
  move(g, 0, { t: "exchange", turn: 0, tiles: "QVU" }, 2000, graph, () => 0);
  const [a, b] = [0, 1].map((s) => view(g, s, [true, true], 3000));
  assert.equal(a.history[0].swap, "QVU");
  assert.equal(b.history[0].swap, undefined);
  assert.equal(b.history[0].rack, undefined);
  assert.equal(b.history[0].count, 3);
  assert.ok(!JSON.stringify(a).includes("ZZZ"));
  assert.ok(!JSON.stringify(b).includes(g.racks[0]) && !JSON.stringify(b).includes("QVU"));
  for (const v of [a, b]) assert.ok(!JSON.stringify(v).includes(g.bag) && !("bag" in v && typeof v.bag !== "number") && !JSON.stringify(v).includes("hash"));
  resign(g, 0, 4000);
  const end = view(g, 1, [true, true], 5000);
  assert.equal(end.history[0].swap, "QVU");
  assert.deepEqual(end.result.racks, g.racks);
});
