import { test } from "node:test";
import assert from "node:assert/strict";
import { BAG, EMPTY, checkPlay, letterTimes, points, put, wordTimes } from "../src/rules.js";
import { buildGraph, hasWord, openGraph } from "../src/words.js";
import { readList } from "../tools/make-lists.js";

const small = buildGraph(["AA", "AB", "ABS", "BAA", "BAAS", "CAB", "CABS", "CAT", "CATS", "RETINAS", "SCAB", "TA"]);
const across = (square, word) => [...word].map((l, i) => [square + i, l]);
const down = (square, word) => [...word].map((l, i) => [square + 15 * i, l]);
const code = (board, rack, tiles) => checkPlay(board, rack, tiles, small).error;

test("the tiles: 100, worth 187 points", () => {
  assert.equal(BAG.length, 100);
  assert.equal(points(BAG), 187);
  assert.equal(points("Q?a"), 10);
});

test("premium squares: 8 triple words, 17 double words, 12 triple letters, 24 double letters", () => {
  const count = (f, n) => Array.from({ length: 225 }, (_, s) => f(s)).filter((x) => x === n).length;
  assert.deepEqual([count(wordTimes, 3), count(wordTimes, 2), count(letterTimes, 3), count(letterTimes, 2)], [8, 17, 12, 24]);
  assert.equal(wordTimes(112), 2);
});

test("a word graph knows its words and nothing else", () => {
  for (const w of ["AA", "CATS", "RETINAS"]) assert.ok(hasWord(small, w), w);
  for (const w of ["A", "C", "CA", "CATSS", "RETINA", "ZZ", "ETINAS"]) assert.ok(!hasWord(small, w), w);
  assert.throws(() => buildGraph(["B", "A"]));
  assert.throws(() => openGraph(new ArrayBuffer(8)));
});

test("a published list survives the graph, word for word", () => {
  const words = readList("CEL"), graph = buildGraph(words), known = new Set(words);
  assert.equal(words.length, 68135);
  assert.ok(words.every((w) => hasWord(graph, w)));
  for (const w of words) for (const x of [w.slice(1), w.slice(0, -1), w + "S", w[0] + w]) assert.equal(hasWord(graph, x), known.has(x), x);
});

test("the first play covers the centre with two tiles or more", () => {
  assert.equal(code(EMPTY, "CATSXYZ", across(0, "CAT")), "bad_placement");
  assert.equal(code(EMPTY, "CATSXYZ", across(112, "C")), "bad_placement");
  const p = checkPlay(EMPTY, "CATSXYZ", across(110, "CAT"), small);
  assert.deepEqual([p.score, p.words, p.rack], [10, ["CAT"], "SXYZ"]);
});

test("seven tiles earn 50 more", () => {
  // From 106 to 112: the T of the row's double letter square (108) counts twice, the centre doubles.
  assert.equal(checkPlay(EMPTY, "RETINAS", across(106, "RETINAS"), small).score, (7 + 1) * 2 + 50);
});

test("blanks count nothing and are spent as blanks", () => {
  const p = checkPlay(EMPTY, "CA?", across(110, "CAt"), small);
  assert.deepEqual([p.score, p.words, p.rack], [8, ["CAT"], ""]);
  assert.equal(code(EMPTY, "CAT", across(110, "CAt")), "not_your_tiles");
  assert.equal(code(EMPTY, "CA?", across(110, "CAT")), "not_your_tiles");
  assert.equal(code(EMPTY, "CAX", across(110, "CAA")), "not_your_tiles");
});

test("one line, no gap, connected, on empty squares", () => {
  const b = put(EMPTY, across(110, "CAT"));
  assert.equal(code(b, "SABC", [[113, "S"], [129, "A"]]), "bad_placement");
  assert.equal(code(b, "SABC", [[113, "S"], [115, "A"]]), "bad_placement");
  assert.equal(code(b, "SABC", across(0, "AB")), "bad_placement");
  assert.equal(code(b, "SABC", [[112, "S"]]), "bad_placement");
  assert.equal(code(b, "SABC", [[113, "S"], [113, "A"]]), "bad_placement");
  // Row 7 ends at 119 and row 8 starts at 120: neighbours in number, not on the board.
  const edge = put(EMPTY, across(112, "ABABABAB"));
  assert.equal(code(edge, "SAB", across(120, "SAB")), "bad_placement");
});

test("every word formed is checked and scored", () => {
  const b = put(EMPTY, across(110, "CAT"));
  const wrong = checkPlay(b, "SCABXYZ", down(83, "SCAB"), small);  // its A stands behind CAT
  assert.deepEqual([wrong.error, wrong.words], ["not_words", ["CATA"]]);
  const hook = checkPlay(b, "SCABXYZ", [[113, "S"]], small);
  assert.deepEqual([hook.words, hook.score, hook.rack], [["CATS"], 6, "CABXYZ"]);
  // CAB under CAT, one to the right: AC and TA are read downwards, B stands alone.
  const under = checkPlay(b, "CABXYZ", across(126, "CAB"), small);
  assert.deepEqual([under.error, under.words], ["not_words", ["AC"]]);
  // ABS down from the S of CATS scores both words, the new S in both.
  const both = checkPlay(b, "ABSX", down(83, "ABS"), small);
  assert.deepEqual([both.words, both.score], [["ABS", "CATS"], 1 + 3 * 2 + 1 + 6]);
});

test("a tile that joins lines both ways names the one across first", () => {
  const b = put(put(EMPTY, across(110, "CA")), down(82, "CA"));  // C 82, A 97, and 112 is free
  const p = checkPlay(b, "B", [[112, "B"]], small);
  assert.deepEqual([p.words, p.score], [["CAB", "CAB"], 2 * (3 + 1 + 3) * 2]);
});
