// Every message a page may send, and the check it must pass before anything else looks at it.
import { CLOCKS, LEXICONS } from "./game.js";

export const VERSION = 1, LONGEST = 2048;
const whole = (min, max) => (v) => Number.isInteger(v) && v >= min && v <= max;
const text = (re) => (v) => typeof v === "string" && re.test(v);
const oneOf = (...a) => (v) => a.includes(v);
const maybe = (f) => (v) => v === undefined || f(v);
const yes = (v) => typeof v === "boolean";

const KEY = text(/^[\w-]{43}$/), GAME = text(/^[\w-]{22}$/), OFFER = text(/^[\w-]{1,24}$/), CODE = text(/^[a-hjkmnp-z2-9]{16}$/);
const TURN = whole(0, 1000);
const terms = { clock: (v) => typeof v === "string" && Object.hasOwn(CLOCKS, v), rated: yes, lexicon: oneOf(...LEXICONS) };
const tile = (v) => Array.isArray(v) && v.length === 2 && whole(0, 224)(v[0]) && text(/^[A-Za-z]$/)(v[1]);

const hello = { v: (v) => typeof v === "number", key: maybe(KEY) };
export const LOBBY = {
  hello, register: {}, seek: terms, accept: { offer: OFFER }, cancel: { offer: OFFER }, invite: terms,
  look: { code: CODE }, join: { code: CODE }, history: { before: maybe(whole(0, 1e15)) }, record: { game: GAME }, forget: {},
};
export const GAMES = {
  hello, play: { turn: TURN, tiles: (v) => Array.isArray(v) && v.length >= 1 && v.length <= 7 && v.every(tile) },
  exchange: { turn: TURN, tiles: text(/^[A-Z?]{1,7}$/) }, pass: { turn: TURN }, resign: {}, rematch: { on: yes }, sync: {},
};
export const isGameId = GAME;

// The message with its known fields only, or null.  kinds: LOBBY or GAMES.
export function read(data, kinds) {
  if (typeof data !== "string" || data.length > LONGEST) return null;
  let m;
  try { m = JSON.parse(data); } catch { return null; }
  if (!m || typeof m !== "object" || typeof m.t !== "string" || !Object.hasOwn(kinds, m.t)) return null;
  const out = { t: m.t };
  if (m.id !== undefined) {
    if (!whole(0, 1e9)(m.id)) return null;
    out.id = m.id;
  }
  for (const [name, good] of Object.entries(kinds[m.t])) {
    const v = Object.hasOwn(m, name) ? m[name] : undefined;
    if (!good(v)) return null;
    if (v !== undefined) out[name] = v;
  }
  return out;
}

// The number of a message that was refused, if it has one, so that the page knows which.
export function idOf(data) {
  if (typeof data !== "string" || data.length > LONGEST) return undefined;
  try {
    const { id } = JSON.parse(data);
    return whole(0, 1e9)(id) ? id : undefined;
  } catch { return undefined; }
}

const SAY = {
  bad_message: "That message made no sense to the server.",
  old_page: "This page is out of date: please reload it.",
  unknown_key: "This player no longer exists here.",
  need_account: "Playing needs a player name first.",
  too_fast: "That was a little fast: please wait a moment.",
  full: "The server has reached its limit for today. New games start again after midnight UTC.",
  gone: "That game or offer is no longer there.",
  own_offer: "This is your own offer: it needs another player.",
  in_game: "You are in a game already: please finish it first.",
  too_many: "You have reached the limit of open offers or games.",
  not_your_turn: "It is the other player's turn.",
  stale: "The game has moved on.",
  game_over: "The game is over.",
  not_started: "The game has not started yet.",
  not_your_tiles: "Those tiles are not on your rack.",
  bad_placement: "Tiles go in one line without gaps, joined to the tiles on the board; the first play covers the centre.",
  few_tiles: "An exchange needs at least 7 tiles in the bag.",
};

export function failure(error, id, more = {}) {
  const words = more.words;
  const message = error === "not_words" ? `${words.join(", ")} ${words.length > 1 ? "are" : "is"} not in the list.` : SAY[error];
  return { t: "error", ...(id === undefined ? {} : { id }), code: error, message, ...more };
}

// At most 10 messages at once and 2 a second after that.  bucket: {left, at}.
export function spend(bucket, now) {
  bucket.left = Math.min(10, bucket.left + ((now - bucket.at) / 1000) * 2);
  bucket.at = now;
  if (bucket.left < 1) return false;
  bucket.left -= 1;
  return true;
}
