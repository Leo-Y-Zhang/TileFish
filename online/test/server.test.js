// The lobby and the games together, as two or more pages see them.
import { test } from "node:test";
import assert from "node:assert/strict";
import { Socket, World, graph } from "../dev/local.js";
import { LIMITS } from "../src/lobby.js";
import { checkPlay } from "../src/rules.js";

const MIN = 60000, DAY = 24 * 60 * MIN;

// A page: connects, asks, and keeps every message it gets.
class Page {
  constructor(world, name = "lobby") {
    this.world = world;
    this.got = [];
    this.code = null;
    this.ids = 0;
    this.ws = new Socket((d) => this.got.push(d === "pong" ? d : JSON.parse(d)), (code) => (this.code = code));
    world.connect(name, this.ws);
  }
  async ask(t, more = {}) {
    const id = ++this.ids;
    world_calm(this.world);
    await this.world.receive(this.ws, JSON.stringify({ t, id, ...more }));
    return this.got.findLast((m) => m.id === id);
  }
  last(t) { return this.got.findLast((m) => m.t === t); }
}
const world_calm = (w) => { w.time += 500; };  // half a second between messages

function world(limits) {
  const w = new World({ now: () => w.time, limits: { ...LIMITS, ...limits } });
  w.time = Date.UTC(2027, 0, 5, 12);
  const pings = () => { for (const s of w.states.values()) for (const ws of s.sockets) if (!ws.silent) ws.heard = w.time; };
  w.go = async (ms) => {  // time passes, alarm by alarm, while the pages send their pings
    const end = w.time + ms;
    while (w.nextAlarm() <= end) {
      w.time = Math.max(w.time, w.nextAlarm());
      pings();
      await w.ring();
    }
    w.time = end;
    pings();
  };
  return w;
}
async function person(w, key) {
  const p = new Page(w);
  const hi = await p.ask("hello", { v: 1, ...(key ? { key } : {}) });
  if (key) p.you = hi.you;
  else {
    const a = await p.ask("register");
    p.key = a.key;
    p.you = a.you;
  }
  p.key ||= key;
  return p;
}
const terms = { clock: "10", rated: true, lexicon: "CEL" };
async function table(w, p, id) {
  const t = new Page(w, id);
  await t.ask("hello", { v: 1, key: p.key });
  return t;
}
async function game(w, a, b, more = {}) {
  await a.ask("seek", { ...terms, ...more });
  await b.ask("seek", { ...terms, ...more });
  const id = a.last("start").game;
  const t = [await table(w, a, id), await table(w, b, id)];
  return t[0].last("state").seat === 0 ? { id, t, seats: [a, b] } : { id, t: t.reverse(), seats: [b, a] };
}

test("a visitor looks around without an account; registering gives a key and a name", async () => {
  const w = world(), v = new Page(w);
  const hi = await v.ask("hello", { v: 1 });
  assert.deepEqual([hi.t, hi.you, hi.offers, hi.online], ["welcome", null, [], 1]);
  assert.equal((await v.ask("seek", terms)).code, "need_account");
  const a = await v.ask("register");
  assert.match(a.key, /^[\w-]{43}$/);
  assert.match(a.you.name, /^[A-Z][a-z]+ [A-Z][a-z]+ \d\d$/);
  assert.deepEqual(a.you.live, { rating: 1500, provisional: true, games: 0 });
  const again = await person(w, a.key);
  assert.equal(again.you.name, a.you.name);
  assert.ok(!JSON.stringify(w.object("lobby").sql("SELECT * FROM players")).includes(a.key));
});

test("wrong first words, wrong keys and old pages are turned away", async () => {
  const w = world();
  const a = new Page(w), b = new Page(w), c = new Page(w);
  assert.equal((await a.ask("register")).code, "bad_message");
  assert.equal((await b.ask("hello", { v: 1, key: "x".repeat(43) })).code, "unknown_key");
  assert.equal(b.code, 4003);
  assert.equal((await c.ask("hello", { v: 2 })).code, "old_page");
  assert.equal(c.code, 4001);
  w.time += 16000;
  new Page(w);
  assert.equal(a.code, 4001);  // never said hello
});

test("quick pairing: the second seek starts the game for both", async () => {
  const w = world(), a = await person(w), b = await person(w), c = await person(w);
  const mine = await a.ask("seek", terms);
  assert.equal(mine.t, "ok");
  const seen = c.last("offers");
  assert.deepEqual([seen.add[0].offer, seen.add[0].by.name], [mine.offer, a.you.name]);
  assert.equal(a.last("offers").add.length, 0);
  assert.ok(!JSON.stringify(seen).includes("pid"));
  await b.ask("seek", { ...terms, clock: "15" });
  assert.equal(b.last("start"), undefined);
  await b.ask("seek", terms);
  for (const [p, other] of [[a, b], [b, a]]) assert.equal(p.last("start").opponent.name, other.you.name);
  assert.equal(a.last("start").game, b.last("start").game);
  const hi = await new Page(w).ask("hello", { v: 1 });
  assert.deepEqual(hi.offers, []);  // b's other offer went too
});

test("an open offer is taken by anyone but its maker, and goes with its maker", async () => {
  const w = world(), a = await person(w), b = await person(w), c = await person(w);
  const { offer } = await a.ask("seek", terms);
  assert.equal((await a.ask("accept", { offer })).code, "own_offer");
  const twin = await person(w, a.key);
  assert.equal((await twin.ask("accept", { offer })).code, "own_offer");
  assert.equal((await b.ask("accept", { offer: "nothing" })).code, "gone");
  assert.equal((await b.ask("accept", { offer })).t, "start");
  assert.equal(a.last("start").id, undefined);
  assert.ok(a.last("start") && twin.last("start") && b.last("start"));
  assert.equal((await c.ask("accept", { offer })).code, "gone");
  const d = await person(w), o = await d.ask("seek", { ...terms, lexicon: "ENABLE" });
  w.lost(d.ws);
  assert.deepEqual(c.last("offers").gone, [o.offer]);
  assert.equal((await c.ask("accept", { offer: o.offer })).code, "gone");
});

test("a page that has gone silent is not here, and its offer is not given away", async () => {
  const w = world(), a = await person(w), b = await person(w), { t } = await game(w, a, b), c = await person(w), d = await person(w);
  await c.ask("seek", { ...terms, lexicon: "ENABLE" });
  t[1].ws.silent = c.ws.silent = true;
  await w.go(3 * MIN);
  await t[0].ask("sync");
  assert.deepEqual(t[0].last("state").here, [true, false]);
  assert.equal((await d.ask("seek", { ...terms, lexicon: "ENABLE" })).t, "ok");
  assert.equal(d.last("start"), undefined);
});

test("the same key never plays itself, by pairing, offer or link", async () => {
  const w = world(), a = await person(w), twin = await person(w, a.key);
  await a.ask("seek", terms);
  await twin.ask("seek", terms);
  await twin.ask("seek", { ...terms, clock: "1d" });
  await a.ask("seek", { ...terms, clock: "1d" });
  const { code } = await a.ask("invite", terms);
  assert.equal((await twin.ask("join", { code })).code, "own_offer");
  assert.equal(a.last("start"), undefined);
  assert.equal(twin.last("start"), undefined);
});

test("ratings far apart are paired after a wait, by the alarm", async () => {
  const w = world(), a = await person(w), b = await person(w);
  w.object("lobby").sql("UPDATE players SET live = json_set(live, '$.r', 1900) WHERE name = ?", b.you.name);
  await a.ask("seek", terms);
  await b.ask("seek", terms);
  assert.equal(b.last("start"), undefined);
  w.sleep();
  await w.go(15000);
  assert.equal(b.last("start"), undefined);
  await w.go(10000);
  assert.equal(b.last("start").game, a.last("start").game);
});

test("a friend link: look, join, once, for seven days", async () => {
  const w = world(), a = await person(w), b = await person(w), c = await person(w);
  const { code } = await a.ask("invite", { ...terms, rated: false });
  assert.match(code, /^[a-hjkmnp-z2-9]{16}$/);
  const v = new Page(w);
  const hi = await v.ask("hello", { v: 1 });
  assert.deepEqual(hi.offers, []);  // links are not listed
  const inv = await v.ask("look", { code });
  assert.deepEqual([inv.by.name, inv.clock, inv.rated, inv.yours], [a.you.name, "10", false, false]);
  assert.equal((await a.ask("look", { code })).yours, true);
  await b.ask("join", { code });
  assert.equal(b.last("start").game, a.last("start").game);
  assert.equal((await c.ask("join", { code })).code, "gone");
  const second = await c.ask("invite", { ...terms, clock: "3d" });
  w.sleep();
  await w.go(8 * DAY);
  assert.equal((await b.ask("look", { code: second.code })).code, "gone");
});

test("a whole rated game: moves, end, ratings, history and record", async () => {
  const w = world(), a = await person(w), b = await person(w);
  const { id, t, seats } = await game(w, a, b);
  assert.equal(t[0].last("state").phase, "playing");
  for (let turn = 0; turn < 6; ++turn) assert.equal((await t[turn % 2].ask("pass", { turn })).t, "ok");
  const ends = t.map((p) => p.last("state"));
  assert.equal(ends[0].phase, "over");
  assert.equal(ends[0].result.reason, "scoreless");
  const { winner, rating } = ends[0].result;
  assert.equal(rating[0].before, 1500);
  if (winner >= 0) assert.ok(rating[winner].after > 1500 && rating[1 - winner].after < 1500);
  const again = await person(w, seats[0].key);
  assert.equal(again.you.live.games, 1);
  assert.equal(again.you.live.rating, rating[0].after);
  const h = await again.ask("history");
  assert.deepEqual([h.games.length, h.games[0].game, h.games[0].opponent.name, h.games[0].seat, h.more], [1, id, seats[1].you.name, 0, false]);
  const r = await again.ask("record", { game: id });
  assert.deepEqual([r.state.history.length, r.state.players[1].name, r.state.result.racks.length], [6, seats[1].you.name, 2]);
  const c = await person(w);
  assert.equal((await c.ask("record", { game: id })).code, "gone");
  // Nothing stored is counted twice when the game reports again.
  await w.object("lobby").finished(id, structuredClone(r.state));
  assert.equal((await person(w, seats[0].key)).you.live.games, 1);
});

test("wrong moves are refused by name and change nothing", async () => {
  const w = world(), { t } = await game(w, await person(w), await person(w));
  const s = t[0].last("state"), have = s.rack.replace(/\?/g, "")[0], lack = [..."QZJXKVW"].find((l) => !s.rack.includes(l));
  const code = async (p, kind, more) => (await p.ask(kind, more)).code;
  assert.equal(await code(t[1], "pass", { turn: 0 }), "not_your_turn");
  assert.equal(await code(t[0], "pass", { turn: 5 }), "stale");
  assert.equal(t[0].got.at(-1).t, "state");
  assert.equal(await code(t[0], "play", { turn: 0, tiles: [[112, lack], [113, lack]] }), "not_your_tiles");
  assert.equal(await code(t[0], "play", { turn: 0, tiles: [[0, have]] }), "bad_placement");
  assert.equal(await code(t[0], "rematch", { on: true }), "not_started");
  assert.equal(await code(t[0], "chat", { text: "hello" }), "bad_message");
  assert.equal(t[0].last("state").turn, 0);
});

test("a stranger, a visitor and a wrong address do not get into a game", async () => {
  const w = world(), { id } = await game(w, await person(w), await person(w)), c = await person(w);
  const x = new Page(w, id);
  assert.equal((await x.ask("hello", { v: 1, key: c.key })).code, "unknown_key");
  assert.equal(x.code, 4003);
  const y = new Page(w, id);
  assert.equal((await y.ask("hello", { v: 1 })).code, "unknown_key");
  assert.equal(new Page(w, "A".repeat(22)).code, 4004);
  assert.equal(w.states.get("A".repeat(22)).writes, 0);
});

test("lost connections: the clock runs on, the state comes back, time decides", async () => {
  const w = world(), a = await person(w), b = await person(w), { id, t, seats } = await game(w, a, b);
  await t[0].ask("pass", { turn: 0 });
  w.lost(t[1].ws);
  assert.deepEqual(t[0].last("state").here, [true, false]);
  await w.go(3 * MIN);
  w.sleep();
  const back = await table(w, seats[1], id);
  assert.ok(Math.abs(back.last("state").left[1] - 7 * MIN) < 5000);
  assert.deepEqual(t[0].last("state").here, [true, true]);
  assert.equal((await person(w, seats[1].key)).last("welcome").games[0].game, id);
  assert.equal((await seats[1].ask("seek", terms)).code, "in_game");
  await w.go(8 * MIN);
  assert.deepEqual([t[0].last("state").result.reason, t[0].last("state").result.winner], ["time", 0]);
  await w.go(11 * MIN);
  assert.equal(t[0].code, 1000);
  assert.equal(w.states.get(id).kept.size, 0);
});

test("a game nobody comes to is called off: no rating, no record", async () => {
  const w = world(), a = await person(w), b = await person(w);
  await a.ask("seek", terms);
  await b.ask("seek", terms);
  const id = a.last("start").game, t = await table(w, a, id);
  assert.equal(t.last("state").phase, "waiting");
  await w.go(2 * MIN);
  assert.equal(t.last("state").result.reason, "called_off");
  assert.equal(a.last("over").game, id);
  assert.deepEqual((await a.ask("history")).games, []);
  assert.equal((await a.ask("seek", terms)).t, "ok");
});

test("rematch: both must ask, the seats change", async () => {
  const w = world(), { t, seats } = await game(w, await person(w), await person(w));
  await t[0].ask("resign");
  await t[1].ask("rematch", { on: true });
  assert.deepEqual(t[0].last("state").rematch, [false, true]);
  assert.equal(t[0].last("next"), undefined);
  await t[1].ask("rematch", { on: false });
  await t[0].ask("rematch", { on: true });
  assert.equal(t[0].last("next"), undefined);
  await t[1].ask("rematch", { on: true });
  const id = t[0].last("next").game;
  assert.equal(t[1].last("next").game, id);
  assert.equal((await table(w, seats[0], id)).last("state").seat, 1);
});

test("daily games: offers outlive the page, the lobby says whose turn it is", async () => {
  const w = world(), a = await person(w), b = await person(w), daily = { ...terms, clock: "1d" };
  await a.ask("seek", daily);
  w.lost(a.ws);
  w.sleep();
  await w.go(DAY);
  await b.ask("seek", daily);
  const id = b.last("start").game, back = await person(w, a.key), g = back.last("welcome").games[0];
  assert.deepEqual([g.game, g.live, typeof g.yourTurn], [id, false, "boolean"]);
  const first = g.yourTurn ? back : b, second = g.yourTurn ? b : back;
  const t = await table(w, first, id);
  await t.ask("pass", { turn: 0 });
  assert.deepEqual([second.last("turn").yourTurn, first.last("turn").yourTurn], [true, false]);
  const u = await table(w, second, id);
  await u.ask("pass", { turn: 1 });
  await w.go(DAY + MIN);
  assert.deepEqual([u.last("state").result.reason, u.last("state").result.winner], ["time", 1]);
  const you = (await person(w, a.key)).you;
  assert.deepEqual([you.daily.games, you.live.games], [1, 0]);
});

test("deleting the data resigns games and removes key, name and rating everywhere", async () => {
  const w = world(), a = await person(w), b = await person(w), { t, seats, id } = await game(w, a, b);
  const [gone, stays] = seats;
  await gone.ask("seek", { ...terms, clock: "3d" });
  await gone.ask("invite", { ...terms, clock: "3d" });
  assert.equal((await gone.ask("forget")).t, "forgotten");
  assert.equal(gone.code, 1000);
  assert.deepEqual([t[1].last("state").result.reason, t[1].last("state").result.winner], ["resign", 1]);
  assert.ok(t[1].last("state").result.rating[1].after > 1500);
  const x = new Page(w);
  assert.equal((await x.ask("hello", { v: 1, key: gone.key })).code, "unknown_key");
  assert.deepEqual((await stays.ask("history")).games[0].opponent, { name: "Deleted player", rating: null, provisional: false });
  assert.equal((await stays.ask("record", { game: id })).state.players[0].name, "Deleted player");
  const all = ["players", "offers", "games", "days"].map((n) => JSON.stringify(w.object("lobby").sql("SELECT * FROM " + n))).join();
  assert.ok(!all.includes(gone.you.name));
  assert.equal(w.object("lobby").stored.length, 0);
});

test("records go after 90 days", async () => {
  const w = world(), { t, seats } = await game(w, await person(w), await person(w));
  await t[0].ask("resign");
  await w.go(89 * DAY);
  assert.equal((await (await person(w, seats[0].key)).ask("history")).games.length, 1);
  await w.go(3 * DAY);
  assert.equal((await (await person(w, seats[0].key)).ask("history")).games.length, 0);
});

test("limits: a day's accounts and games, offers, daily games, connections, speed", async () => {
  const w = world({ accounts: 3, games: 1, connections: 6 });
  const a = await person(w), b = await person(w), c = await person(w), d = new Page(w);
  await d.ask("hello", { v: 1 });
  assert.equal((await d.ask("register")).code, "full");
  await a.ask("seek", terms);
  await b.ask("seek", terms);
  assert.ok(b.last("start"));
  const o = await c.ask("invite", { ...terms, clock: "1d" });
  assert.equal((await b.ask("join", { code: o.code })).code, "full");
  for (let i = 0; i < 4; ++i) assert.equal((await c.ask("invite", { ...terms, clock: "1d" })).t, "invited");
  assert.equal((await c.ask("invite", { ...terms, clock: "1d" })).code, "too_many");
  new Page(w);
  new Page(w);
  const late = new Page(w);
  assert.deepEqual([late.last("error").code, late.code], ["full", 4013]);
  const before = w.time;
  for (let i = 0; i < 40; ++i) await w.receive(a.ws, '{"t":"history"}');
  assert.equal(w.time, before);
  assert.equal(a.last("error").code, "too_fast");
  assert.equal(a.code, 4008);
  await w.go(DAY);  // the next day everything is open again
  assert.equal((await b.ask("join", { code: o.code })).t, "start");
});

// Finds a legal play by trying the words of a small list everywhere: slow, but independent of
// the server's memory of the game (it only knows what the page knows).
const WORDS = ["AE", "AT", "IN", "ON", "TEA", "EAR", "RAT", "TIE", "TOE", "NET", "SEA", "OAT", "ERA", "ION", "ATE", "TEN", "ONE", "RATE", "TONE", "STAR", "LINE", "IDEA", "GOAT", "DOG", "PIE", "HOE", "BEE", "MAD", "WIN", "FOE", "YES", "USE", "OUR", "ILL", "ADD", "EGG"];
function findPlay(s, lexicon) {
  for (const word of WORDS) for (let sq = 0; sq < 225; ++sq) for (const step of [1, 15]) {
    if (step === 1 ? (sq % 15) + word.length > 15 : sq + 15 * (word.length - 1) > 224) continue;
    const cells = [...word].map((l, i) => [sq + i * step, l]);
    if (cells.some(([q, l]) => s.board[q] !== "." && s.board[q].toUpperCase() !== l)) continue;
    let blanks = s.rack.split("?").length - 1;
    const left = [...s.rack], tiles = [];
    let ok = true;
    for (const [q, l] of cells) if (s.board[q] === ".") {
      if (left.includes(l)) { left.splice(left.indexOf(l), 1); tiles.push([q, l]); }
      else if (blanks-- > 0) tiles.push([q, l.toLowerCase()]);
      else ok = false;
    }
    if (ok && tiles.length && !checkPlay(s.board, s.rack, tiles, graph(lexicon)).error) return tiles;
  }
  return null;
}

test("ten games to the end, with nonsense, lost lines and sleep: nobody is ever told a secret", async () => {
  let seed = 7;
  const rnd = (n) => (seed = (seed * 48271) % 2147483647) % n;
  const w = world();
  let plays = 0, noise = 0;
  for (let k = 0; k < 10; ++k) {
    const { id, t, seats } = await game(w, await person(w), await person(w), { lexicon: ["CEL", "ENABLE", "OXENDICT"][k % 3] });
    const check = () => {
      // The truth, from the server's storage, against everything each page was sent since.
      const g = w.object(id).game;
      t.forEach((p, seat) => {
        for (const m of p.got.splice(0, p.got.length - 1)) if (m.t === "state") p.was = m;
        const m = p.got[0];
        if (m.t !== "state" || m.phase === "over") return;
        const other = g.seats[1 - seat];
        assert.deepEqual(Object.keys(m).sort(), ["bag", "board", "clock", "counts", "deadline", "game", "here", "history", ...(m.id ? ["id"] : []), "left", "lexicon", "mover", "now", "phase", "players", "rack", "rated", "rematch", "result", "scoreless", "scores", "seat", "t", "turn"].sort());
        assert.equal(m.rack, m.turn === g.turn ? g.racks[seat] : m.rack);
        assert.equal(typeof m.bag, "number");
        for (const h of m.history) if (h.by !== seat) assert.ok(!("rack" in h) && !("swap" in h));
        const text = JSON.stringify(m);
        for (const secret of [other.hash, g.seats[seat].hash, String(other.pid)]) assert.ok(!text.includes(secret));
      });
    };
    for (let guard = 0; guard < 400; ++guard) {
      const s = t[0].last("state") || t[0].was;
      if (s.phase === "over") break;
      const p = t[s.mover], mine = p.last("state") || p.was;
      if (rnd(4) === 0) {
        const junk = ["", "{", "[]", '{"t":"play","turn":0,"tiles":[[0,"A"]]}', '{"t":"state"}', '{"t":"exchange","turn":' + s.turn + ',"tiles":"ZZZZZZZ"}', '{"t":"sync","seat":1}', '{"t":"hello","v":1}', "\u0000", '{"t":"play","turn":' + s.turn + ',"tiles":[[112,"Q"],[112,"Q"]]}'][rnd(10)];
        w.time += 600;
        const before = JSON.stringify({ ...w.object(id).game, seen: 0 });
        await w.receive(t[rnd(2)].ws, junk);
        assert.equal(JSON.stringify({ ...w.object(id).game, seen: 0 }), before, junk);
        check();
        noise++;
        continue;
      }
      if (rnd(15) === 0) {
        const seat = rnd(2);
        w.lost(t[seat].ws);
        w.sleep();
        t[seat] = await table(w, seats[seat], id);
        check();
        continue;
      }
      if (rnd(3) === 0) w.sleep(id);
      const tiles = findPlay(mine, mine.lexicon);
      if (tiles) await p.ask("play", { turn: mine.turn, tiles });
      else if (mine.bag >= 7) await p.ask("exchange", { turn: mine.turn, tiles: mine.rack.slice(0, 1 + rnd(7)) });
      else await p.ask("pass", { turn: mine.turn });
      const after = w.object(id).game;
      assert.equal(after.turn, mine.turn + 1);
      const board = after.board.replace(/\./g, "").length;
      assert.equal(board + after.bag.length + after.racks[0].length + after.racks[1].length, 100);
      check();
      plays++;
    }
    const end = t[0].last("state") || t[0].was;
    assert.equal(end.phase, "over");
    assert.ok(["out", "scoreless"].includes(end.result.reason), end.result.reason);
  }
  assert.ok(plays > 200 && noise > 50, `${plays} moves, ${noise} pieces of nonsense`);
});
