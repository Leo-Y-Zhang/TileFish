// One game between two people, as a plain object that can be stored as JSON.  No Cloudflare
// here: the caller gives the time (`now`, milliseconds) and a fair source of chance
// (`rand(n)`: a whole number from 0 to n - 1).
import { BAG, EMPTY, checkPlay, points, take } from "./rules.js";

const MINUTE = 60000, DAY = 24 * 60 * MINUTE;
export const CLOCKS = {
  10: { live: true, ms: 10 * MINUTE },
  15: { live: true, ms: 15 * MINUTE },
  25: { live: true, ms: 25 * MINUTE },
  "1d": { live: false, ms: DAY },
  "3d": { live: false, ms: 3 * DAY },
};
export const LEXICONS = ["ENABLE", "OXENDICT", "CEL"];
const WAIT = MINUTE, WAIT_FRIEND = 5 * MINUTE;  // for both players of a live game to come

// terms: {id, clock, rated, lexicon, friend, seats: [{pid, hash, name, rating, provisional} x 2]}
export function newGame(terms, now, rand) {
  const { live, ms } = CLOCKS[terms.clock];
  const g = {
    ...terms, phase: live ? "waiting" : "playing", turn: 0, mover: 0, board: EMPTY, bag: BAG, racks: ["", ""],
    scores: [0, 0], scoreless: 0, left: [ms, ms], since: now, seen: [false, false], history: [], rematch: [false, false], result: null,
  };
  fill(g, 0, rand);
  fill(g, 1, rand);
  return g;
}

// Tiles are drawn by chance when they are needed, so the bag has no order that could leak.
function fill(g, seat, rand) {
  while (g.racks[seat].length < 7 && g.bag) {
    const at = rand(g.bag.length);
    g.racks[seat] += g.bag[at];
    g.bag = g.bag.slice(0, at) + g.bag.slice(at + 1);
  }
}

export const isLive = (g) => CLOCKS[g.clock].live;

// A player has connected.  The clocks of a live game start when both have.
export function arrive(g, seat, now) {
  if (g.seen[seat]) return false;
  g.seen[seat] = true;
  if (g.phase === "waiting" && g.seen[0] && g.seen[1]) {
    g.phase = "playing";
    g.since = now;
  }
  return true;
}

// When something must happen by itself: the end of the wait, or of the mover's time.
export function deadline(g) {
  if (g.phase === "waiting") return g.since + (g.friend ? WAIT_FRIEND : WAIT);
  if (g.phase === "playing") return g.since + g.left[g.mover];
  return null;
}

// Ends the game if its time is up.
export function expire(g, now) {
  const at = deadline(g);
  if (at === null || now < at) return false;
  const never = !isLive(g) && !g.history.some((h) => h.by === g.mover);
  if (g.phase === "waiting" || never) finish(g, "called_off", -1, [0, 0], at);
  else {
    if (isLive(g)) g.left[g.mover] = 0;
    finish(g, "time", 1 - g.mover, [0, 0], at);
  }
  return true;
}

function finish(g, reason, winner, adjust, now) {
  const final = g.scores.map((s, i) => s + adjust[i]);
  g.phase = "over";
  g.scores = final;
  g.result = { reason, winner: winner ?? (final[0] === final[1] ? -1 : final[0] > final[1] ? 0 : 1), final, adjust, racks: [...g.racks], rating: null };
  g.ended = now;
}

export function resign(g, seat, now) {
  if (g.phase === "over") return { error: "game_over" };
  if (g.phase === "waiting") finish(g, "called_off", -1, [0, 0], now);
  else finish(g, "resign", 1 - seat, [0, 0], now);
  return {};
}

// A move of the player in `seat`: {t: "play", tiles} | {t: "exchange", tiles} | {t: "pass"},
// each with the number of the turn it is meant for.  A refused move ({error}) changes nothing.
export function move(g, seat, m, now, graph, rand) {
  if (g.phase === "over") return { error: "game_over" };
  if (g.phase === "waiting") return { error: "not_started" };
  if (m.turn !== g.turn) return { error: "stale" };
  if (seat !== g.mover) return { error: "not_your_turn" };
  const rack = g.racks[seat];
  const h = { n: g.turn, by: seat, type: m.t, score: 0, total: 0, left: 0, rack };
  if (m.t === "play") {
    const p = checkPlay(g.board, rack, m.tiles, graph);
    if (p.error) return p;
    g.board = p.board;
    g.racks[seat] = p.rack;
    g.scores[seat] += p.score;
    h.score = p.score;
    h.tiles = [...m.tiles].sort((a, b) => a[0] - b[0]);
    h.words = p.words;
    fill(g, seat, rand);
  } else if (m.t === "exchange") {
    if (g.bag.length < 7) return { error: "few_tiles" };
    const kept = take(rack, m.tiles);
    if (kept === null) return { error: "not_your_tiles" };
    g.racks[seat] = kept;
    fill(g, seat, rand);  // the new tiles are drawn before the old ones go back
    g.bag += m.tiles;
    h.count = m.tiles.length;
    h.swap = m.tiles;
  }
  g.scoreless = h.score ? 0 : g.scoreless + 1;
  if (isLive(g)) g.left[seat] -= now - g.since;
  h.total = g.scores[seat];
  h.left = isLive(g) ? g.left[seat] : g.left[seat] - (now - g.since);
  g.history.push(h);
  g.turn += 1;
  g.mover = 1 - seat;
  g.since = now;
  if (m.t === "play" && !g.racks[seat]) {  // out of tiles, and so is the bag
    const gain = points(g.racks[1 - seat]), adjust = [gain, gain];
    adjust[1 - seat] = -gain;
    finish(g, "out", undefined, adjust, now);
  } else if (g.scoreless >= 6) {
    finish(g, "scoreless", undefined, g.racks.map((r) => -points(r) || 0), now);
  }
  return {};
}

const player = ({ name, rating, provisional }) => ({ name, rating, provisional });

// What the player in `seat` may see: the STATE message of docs/ONLINE.md.  The other rack, the
// tiles in the bag and the tiles the other player exchanged stay out until the game is over.
export function view(g, seat, here, now) {
  const over = g.phase === "over", left = [...g.left];
  if (g.phase === "playing") left[g.mover] = Math.max(0, left[g.mover] - (now - g.since));
  return {
    t: "state", game: g.id, turn: g.turn, phase: g.phase, seat, mover: g.mover, players: g.seats.map(player),
    clock: g.clock, rated: g.rated, lexicon: g.lexicon, board: g.board, rack: g.phase === "waiting" ? "" : g.racks[seat],
    counts: g.racks.map((r) => r.length), bag: g.bag.length, scores: g.scores, scoreless: g.scoreless,
    left, deadline: deadline(g), now, here,
    history: g.history.map((h) => {
      if (over || h.by === seat) return h;
      const { rack, swap, ...open } = h;
      return open;
    }),
    rematch: g.rematch, result: g.result,
  };
}
