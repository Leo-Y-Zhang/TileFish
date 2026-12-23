// The rules of a play, equal to the engine's (tilefish.cpp, section 2 and score_move): tiles,
// premium squares, where a play may go, which words it forms and what it scores.
//
// The board is a string of 225 characters, row by row: "." empty, "C" a tile, "c" a blank
// played as C.  Tiles of a play are [square, letter] pairs, a small letter spending a blank.
import { hasWord } from "./words.js";

export const EMPTY = ".".repeat(225);
export const CENTRE = 112;
const COUNT = { A: 9, B: 2, C: 2, D: 4, E: 12, F: 2, G: 3, H: 2, I: 9, J: 1, K: 1, L: 4, M: 2, N: 6, O: 8, P: 2, Q: 1, R: 6, S: 4, T: 6, U: 4, V: 2, W: 2, X: 1, Y: 2, Z: 1, "?": 2 };
const SCORE = { A: 1, B: 3, C: 3, D: 2, E: 1, F: 4, G: 2, H: 4, I: 1, J: 8, K: 5, L: 1, M: 3, N: 1, O: 1, P: 3, Q: 10, R: 1, S: 1, T: 1, U: 1, V: 4, W: 4, X: 8, Y: 4, Z: 10 };
export const BAG = Object.entries(COUNT).map(([l, n]) => l.repeat(n)).join("");

// = triple word, - double word, " triple letter, ' double letter
const LAYOUT =
  "=  '   =   '  =" +
  " -   \"   \"   - " +
  "  -   ' '   -  " +
  "'  -   '   -  '" +
  "    -     -    " +
  " \"   \"   \"   \" " +
  "  '   ' '   '  " +
  "=  '   -   '  =" +
  "  '   ' '   '  " +
  " \"   \"   \"   \" " +
  "    -     -    " +
  "'  -   '   -  '" +
  "  -   ' '   -  " +
  " -   \"   \"   - " +
  "=  '   =   '  =";
export const wordTimes = (s) => (LAYOUT[s] === "=" ? 3 : LAYOUT[s] === "-" ? 2 : 1);
export const letterTimes = (s) => (LAYOUT[s] === '"' ? 3 : LAYOUT[s] === "'" ? 2 : 1);

const worth = (tile) => SCORE[tile] || 0;  // blanks ("?" or a small letter) are worth nothing
export const points = (tiles) => [...tiles].reduce((sum, t) => sum + worth(t), 0);

export function put(board, tiles) {
  const b = [...board];
  for (const [square, tile] of tiles) b[square] = tile;
  return b.join("");
}

// `rack` without `tiles`, or null if they are not all on it.
export function take(rack, tiles) {
  const left = [...rack];
  for (const t of tiles) {
    const at = left.indexOf(t);
    if (at < 0) return null;
    left.splice(at, 1);
  }
  return left.join("");
}

// The squares before and after `s` in a line of `step` (1 across, 15 down), or -1 at the edge.
const next = (s, step) => (step === 1 ? (s % 15 < 14 ? s + 1 : -1) : s < 210 ? s + 15 : -1);
const back = (s, step) => (step === 1 ? (s % 15 > 0 ? s - 1 : -1) : s >= 15 ? s - 15 : -1);

// Checks a play of 1 to 7 tiles against the board, the rack and the word list.
// Good: {score, words, board, rack}, the first word being the main one.  Bad: {error, words?}.
export function checkPlay(board, rack, tiles, graph) {
  const left = take(rack, tiles.map(([, t]) => (t >= "a" ? "?" : t)));
  if (left === null) return { error: "not_your_tiles" };
  const bad = { error: "bad_placement" };
  const squares = tiles.map(([s]) => s).sort((a, b) => a - b);
  if (squares.some((s, i) => board[s] !== "." || s === squares[i - 1])) return bad;
  const after = put(board, tiles), fresh = new Set(squares);

  // A word: the unbroken line of tiles through `s`.
  const line = (s, step) => {
    while (back(s, step) >= 0 && after[back(s, step)] !== ".") s = back(s, step);
    const word = [];
    for (; s >= 0 && after[s] !== "."; s = next(s, step)) word.push(s);
    return word;
  };
  const first = squares[0], end = squares.at(-1);
  let step = Math.floor(first / 15) === Math.floor(end / 15) ? 1 : 15;
  if (squares.length === 1 && line(first, 1).length === 1) step = 15;  // one tile: across if that makes a word
  const main = line(first, step);
  if (!squares.every((s) => main.includes(s)) || main.length < 2) return bad;
  const sides = squares.map((s) => line(s, 16 - step)).filter((w) => w.length > 1);
  if (board === EMPTY ? !fresh.has(CENTRE) : main.length === squares.length && !sides.length) return bad;

  const formed = [main, ...sides];
  const words = formed.map((w) => w.map((s) => after[s]).join("").toUpperCase());
  const unknown = words.filter((w) => !hasWord(graph, w));
  if (unknown.length) return { error: "not_words", words: [...new Set(unknown)] };
  let score = tiles.length === 7 ? 50 : 0;
  for (const w of formed) {
    let sum = 0, times = 1;
    for (const s of w) {
      sum += worth(after[s]) * (fresh.has(s) ? letterTimes(s) : 1);
      if (fresh.has(s)) times *= wordTimes(s);
    }
    score += sum * times;
  }
  return { score, words, board: after, rack: left };
}
