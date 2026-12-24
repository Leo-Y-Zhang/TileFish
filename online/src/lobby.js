// The lobby: accounts, offers, pairing, friend links, ratings and the record of finished games.
//
// A live offer is kept with the connection that made it, so it costs no storage and is gone
// when the player is; daily offers and friend links are stored.
//
// deps: {now(), rand(n), hash(key), newKey(), newId(), newCode(), games: {create(id, terms), leave(id, pid)}}
import { CLOCKS } from "./game.js";
import { LOBBY, failure } from "./messages.js";
import { makeName } from "./names.js";
import { bestFor, nextPair } from "./pairing.js";
import { NEW, provisional, rate } from "./rating.js";
import { Sockets, facts, hangUp, say } from "./sockets.js";

const DAY = 24 * 60 * 60000, WEEK = 7 * DAY, KEEP = 90 * DAY;
// What one day may cost, so that the free plan's own limits are never met (see README.md).
export const LIMITS = { accounts: 1500, games: 1200, connections: 1500, tabs: 4, offers: 5, openOffers: 500, dailyGames: 20, offersAnHour: 20 };

const SCHEMA = `
CREATE TABLE IF NOT EXISTS players (pid INTEGER PRIMARY KEY, hash TEXT UNIQUE, name TEXT UNIQUE, live TEXT, daily TEXT, liveGames INTEGER, dailyGames INTEGER);
CREATE TABLE IF NOT EXISTS offers (n INTEGER PRIMARY KEY, offer TEXT, pid INTEGER, clock TEXT, rated INTEGER, lexicon TEXT, code TEXT, since INTEGER);
CREATE TABLE IF NOT EXISTS games (n INTEGER PRIMARY KEY, id TEXT UNIQUE, a INTEGER, b INTEGER, clock TEXT, rated INTEGER, lexicon TEXT, started INTEGER, ended INTEGER, mover INTEGER, due INTEGER, record TEXT);
CREATE INDEX IF NOT EXISTS games_a ON games (a, ended);
CREATE INDEX IF NOT EXISTS games_b ON games (b, ended);
CREATE TABLE IF NOT EXISTS days (day INTEGER PRIMARY KEY, accounts INTEGER, games INTEGER);`;

const GONE = { name: "Deleted player", rating: null, provisional: false };

export class Lobby extends Sockets {
  constructor(ctx, deps, limits = LIMITS) {
    super(ctx, deps, LOBBY);
    this.limits = limits;
    if (!this.sql("SELECT name FROM sqlite_master WHERE name = 'days'").length)
      for (const line of SCHEMA.split(";").filter((l) => l.trim())) this.sql(line);
    this.stored = this.sql("SELECT * FROM offers").map((o) => ({ ...o, rated: !!o.rated }));  // daily offers and links
    this.paces = new Map();
  }

  sql(text, ...values) {
    return this.ctx.storage.sql.exec(text, ...values).toArray();
  }

  // --- players ---

  player(pid) {
    const p = pid && this.sql("SELECT * FROM players WHERE pid = ?", pid)[0];
    return p ? { ...p, live: JSON.parse(p.live), daily: JSON.parse(p.daily) } : null;
  }
  shown(p, clock) {
    if (!p) return GONE;
    const r = CLOCKS[clock].live ? p.live : p.daily;
    return { name: p.name, rating: Math.round(r.r), provisional: provisional(r) };
  }
  you(p) {
    const kind = (r, games) => ({ rating: Math.round(r.r), provisional: provisional(r), games });
    return { name: p.name, live: kind(p.live, p.liveGames), daily: kind(p.daily, p.dailyGames) };
  }
  socketsOf(...pids) {
    return this.open().filter((ws) => pids.includes(facts(ws).pid));
  }

  // Counts an account or a game against today's limit; false when it is reached.
  count(what) {
    const day = Math.floor(this.deps.now() / DAY);
    const row = this.sql("SELECT * FROM days WHERE day = ?", day)[0];
    if (row && row[what] >= this.limits[what]) return false;
    if (row) this.sql(`UPDATE days SET ${what} = ${what} + 1 WHERE day = ?`, day);
    else this.sql("INSERT INTO days VALUES (?, ?, ?)", day, +(what === "accounts"), +(what === "games"));
    return true;
  }

  register(ws, m) {
    if (facts(ws).pid) return { error: "bad_message" };
    if (!this.count("accounts")) return { error: "full" };
    const { now, rand, newKey, hash } = this.deps;
    const key = newKey(), fresh = JSON.stringify(NEW);
    for (let i = 0; i < 20; ++i) {
      const name = makeName(rand), pid = 1 + rand(2 ** 47);  // never the number of a deleted player
      if (this.sql("SELECT pid FROM players WHERE name = ? UNION ALL SELECT pid FROM players WHERE pid = ?", name, pid).length) continue;
      this.sql("INSERT INTO players VALUES (?, ?, ?, ?, ?, 0, 0)", pid, hash(key), name, fresh, fresh);
      ws.serializeAttachment({ ...facts(ws), pid });
      return void say(ws, { t: "account", id: m.id, key, you: this.you(this.player(pid)), now: now() });
    }
    return { error: "full" };
  }

  async forget(ws, m, pid) {
    for (const g of this.active(pid)) await this.deps.games.leave(g.id, pid);
    this.withdraw(pid, () => true);
    this.sql("DELETE FROM players WHERE pid = ?", pid);
    say(ws, { t: "forgotten", id: m.id });
    for (const o of this.socketsOf(pid)) {
      o.serializeAttachment({ since: facts(o).since, hello: true });
      hangUp(o, 1000, "forgotten");
    }
  }

  // --- offers ---

  offers() {
    return [...this.present().map((ws) => facts(ws).offer).filter(Boolean), ...this.stored.filter((o) => !o.code)];
  }

  // As others see it, or as its maker does.
  offerShown({ offer, pid, clock, rated, lexicon, since, code, by }, mine) {
    const o = { offer, clock, rated, lexicon, since };
    return mine ? (code ? { ...o, code } : o) : { ...o, by: by || this.shown(this.player(pid), clock) };
  }

  tellOffers(add, gone) {
    if (!add.length && !gone.length) return;
    const all = this.open(), shown = add.map((o) => [o.pid, this.offerShown(o)]);
    for (const ws of all)
      say(ws, { t: "offers", add: shown.filter(([pid]) => pid !== facts(ws).pid).map(([, o]) => o), gone, online: all.length });
  }

  // Takes back a player's offers that `which` picks.
  withdraw(pid, which) {
    const gone = [];
    for (const ws of this.socketsOf(pid)) {
      const { offer, ...rest } = facts(ws);
      if (!offer || !which(offer)) continue;
      ws.serializeAttachment(rest);
      gone.push(offer.offer);
    }
    this.stored = this.stored.filter((o) => {
      if (o.pid !== pid || !which(o)) return true;
      this.sql("DELETE FROM offers WHERE n = ?", o.n);
      if (!o.code) gone.push(o.offer);
      return false;
    });
    this.tellOffers([], gone);
  }

  active(pid) {
    return this.sql("SELECT * FROM games WHERE a = ? AND ended IS NULL UNION ALL SELECT * FROM games WHERE b = ? AND ended IS NULL", pid, pid);
  }

  // Why this player may not start another game with this clock, or null.
  hindrance(pid, clock) {
    const games = this.active(pid);
    if (!CLOCKS[clock].live) return games.filter((g) => !CLOCKS[g.clock].live).length >= this.limits.dailyGames ? { error: "too_many" } : null;
    const game = games.find((g) => CLOCKS[g.clock].live);
    return game ? { error: "in_game", game: game.id } : null;
  }

  tooManyOffers(pid) {
    const now = this.deps.now(), recent = (this.paces.get(pid) || []).filter((t) => t > now - 60 * 60000);
    if (this.paces.size > 5000) this.paces.clear();
    this.paces.set(pid, [...recent, now].slice(-this.limits.offersAnHour));
    return recent.length >= this.limits.offersAnHour;
  }

  async offer(ws, m, pid) {
    const link = m.t === "invite", live = CLOCKS[m.clock].live;
    const no = this.hindrance(pid, m.clock);
    if (no) return no;
    if (this.tooManyOffers(pid)) return { error: "too_fast" };
    const { clock, rated, lexicon } = m, p = this.player(pid), since = this.deps.now();
    const o = { offer: this.deps.newId().slice(0, 12), pid, clock, rated, lexicon, since };
    const rating = (q) => (live ? q.live.r : q.daily.r);
    if (!link) {
      const waiting = this.offers().filter((w) => w.clock === clock && w.pid !== pid).map((w) => ({ ...w, rating: w.rating ?? rating(this.player(w.pid)) }));
      const best = bestFor({ ...o, rating: rating(p) }, waiting, since);
      if (best) return this.pair(best, pid, ws, m.id);
    }
    if (live && !link) {
      this.withdraw(pid, (w) => CLOCKS[w.clock].live && !w.code);
      ws.serializeAttachment({ ...facts(ws), offer: { ...o, rating: rating(p), by: this.shown(p, clock) } });
    } else {
      if (this.stored.filter((w) => w.pid === pid && !w.code === !link).length >= this.limits.offers) return { error: "too_many" };
      if (this.stored.length >= this.limits.openOffers) return { error: "full" };
      if (link) o.code = this.deps.newCode();
      const [{ n }] = this.sql("INSERT INTO offers (offer, pid, clock, rated, lexicon, code, since) VALUES (?, ?, ?, ?, ?, ?, ?) RETURNING n", o.offer, pid, clock, +rated, lexicon, o.code || null, since);
      this.stored.push({ ...o, n });
    }
    if (link) say(ws, { t: "invited", id: m.id, offer: o.offer, code: o.code });
    else say(ws, { t: "ok", id: m.id, offer: o.offer });
    if (!link) this.tellOffers([o], []);
    await this.plan();
  }

  async take(o, pid, ws, id) {
    if (!o) return { error: "gone" };
    if (o.pid === pid) return { error: "own_offer" };
    return this.hindrance(pid, o.clock) || (this.hindrance(o.pid, o.clock) ? { error: "gone" } : this.pair(o, pid, ws, id));
  }

  // --- games ---

  // Starts the game of an offer with the player who takes it (by request `asked` on `by`).
  async pair(o, pid, by, asked) {
    const seats = this.deps.rand(2) ? [o.pid, pid] : [pid, o.pid];
    const made = await this.begin({ clock: o.clock, rated: !!o.rated, lexicon: o.lexicon, friend: !!o.code }, seats, () => {
      this.withdraw(o.pid, (w) => w.offer === o.offer || (CLOCKS[o.clock].live && CLOCKS[w.clock].live && !w.code));
      if (CLOCKS[o.clock].live) this.withdraw(pid, (w) => CLOCKS[w.clock].live && !w.code);
    }, by, asked);
    return made.error ? made : undefined;
  }

  async begin(terms, pids, settled, by, asked) {
    const players = pids.map((pid) => this.player(pid));
    if (players.includes(null)) return { error: "gone" };
    if (!this.count("games")) return { error: "full" };
    const id = this.deps.newId(), now = this.deps.now(), { clock, rated, lexicon } = terms, live = CLOCKS[clock].live;
    this.sql("INSERT INTO games (id, a, b, clock, rated, lexicon, started, mover, due) VALUES (?, ?, ?, ?, ?, ?, ?, 0, ?)", id, ...pids, clock, +rated, lexicon, now, live ? null : now + CLOCKS[clock].ms);
    settled();
    try {
      await this.deps.games.create(id, { id, ...terms, seats: players.map((p) => ({ pid: p.pid, hash: p.hash, ...this.shown(p, clock) })) });
    } catch {
      this.sql("DELETE FROM games WHERE id = ?", id);
      return { error: "full" };
    }
    players.forEach((p, seat) => {
      for (const ws of this.socketsOf(p.pid)) say(ws, { t: "start", id: ws === by ? asked : undefined, game: id, opponent: this.shown(players[1 - seat], clock), clock, rated, lexicon });
    });
    return { game: id };
  }

  // Called by a game: both players want another one.
  async rematch(id) {
    const g = this.sql("SELECT * FROM games WHERE id = ?", id)[0];
    if (!g) return { error: "gone" };
    if (this.hindrance(g.a, g.clock) || this.hindrance(g.b, g.clock)) return { error: "in_game" };
    return this.begin({ clock: g.clock, rated: !!g.rated, lexicon: g.lexicon, friend: false }, [g.b, g.a], () => {});
  }

  // Called by a daily game after every move.
  turn(id, mover, due) {
    const g = this.sql("SELECT a, b FROM games WHERE id = ?", id)[0];
    if (!g) return;
    this.sql("UPDATE games SET mover = ?, due = ? WHERE id = ?", mover, due, id);
    [g.a, g.b].forEach((pid, seat) => {
      for (const ws of this.socketsOf(pid)) say(ws, { t: "turn", game: id, yourTurn: seat === mover, deadline: due });
    });
  }

  // Called by a game when it is over, possibly more than once; answers with the ratings.
  async finished(id, record) {
    const g = this.sql("SELECT * FROM games WHERE id = ?", id)[0];
    if (!g) return null;
    if (g.ended) return JSON.parse(g.record).result.rating;
    const { winner, reason } = record.result, now = this.deps.now();
    if (reason === "called_off") this.sql("DELETE FROM games WHERE n = ?", g.n);
    else {
      const pids = [g.a, g.b], players = pids.map((pid) => this.player(pid)), kind = CLOCKS[g.clock].live ? "live" : "daily";
      let rating = null;
      if (g.rated && players[0] && players[1]) {
        const before = players.map((p) => p[kind]), after = rate(...before, winner < 0 ? 0.5 : winner === 0 ? 1 : 0, now);
        rating = after.map((r, i) => ({ before: Math.round(before[i].r), after: Math.round(r.r) }));
        after.forEach((r, i) => { players[i][kind] = r; });
      }
      for (const p of players) if (p) this.sql(`UPDATE players SET ${kind} = ?, ${kind}Games = ${kind}Games + 1 WHERE pid = ?`, JSON.stringify(p[kind]), p.pid);
      // The names stay out of the record, so that deleting a player deletes the name everywhere.
      const kept = { ...record, players: record.players.map(({ name, ...rest }) => rest), result: { ...record.result, rating } };
      this.sql("UPDATE games SET ended = ?, record = ? WHERE n = ?", now, JSON.stringify(kept), g.n);
      record = kept;
    }
    for (const ws of this.socketsOf(g.a, g.b)) say(ws, { t: "over", game: id });
    await this.plan();
    return record.result.rating;
  }

  gamesShown(pid) {
    return this.active(pid).map((g) => {
      const seat = g.a === pid ? 0 : 1, live = CLOCKS[g.clock].live;
      return { game: g.id, opponent: this.shown(this.player(seat ? g.a : g.b), g.clock), clock: g.clock, rated: !!g.rated, lexicon: g.lexicon, live, yourTurn: live ? null : g.mover === seat, deadline: g.due };
    });
  }

  history(ws, m, pid) {
    const before = m.before ?? Number.MAX_SAFE_INTEGER;
    const rows = ["a", "b"].flatMap((side) => this.sql(`SELECT * FROM games WHERE ${side} = ? AND ended < ? ORDER BY ended DESC LIMIT 21`, pid, before));
    const games = rows.sort((x, y) => y.ended - x.ended).slice(0, 20).map((g) => {
      const seat = g.a === pid ? 0 : 1;
      return { game: g.id, opponent: this.shown(this.player(seat ? g.a : g.b), g.clock), clock: g.clock, rated: !!g.rated, lexicon: g.lexicon, seat, ended: g.ended, result: JSON.parse(g.record).result };
    });
    say(ws, { t: "history", id: m.id, games, more: rows.length > 20 });
  }

  record(ws, m, pid) {
    const g = this.sql("SELECT * FROM games WHERE id = ?", m.game)[0];
    if (!g || !g.ended || (g.a !== pid && g.b !== pid)) return { error: "gone" };
    const state = JSON.parse(g.record);
    const players = [g.a, g.b].map((p, i) => {
      const who = this.player(p);
      return who ? { name: who.name, ...state.players[i] } : GONE;
    });
    say(ws, { t: "record", id: m.id, game: g.id, state: { t: "state", ...state, seat: g.a === pid ? 0 : 1, players } });
  }

  // --- connections ---

  connect(ws) {
    this.welcome(ws, this.limits.connections);
  }

  hello(ws, m) {
    const p = m.key ? this.player(this.sql("SELECT pid FROM players WHERE hash = ?", this.deps.hash(m.key))[0]?.pid) : null;
    if (m.key && !p) {
      say(ws, failure("unknown_key", m.id));
      return hangUp(ws, 4003, "unknown key");
    }
    ws.serializeAttachment({ ...facts(ws), hello: true, pid: p ? p.pid : null });
    if (p) this.replaceOldest(this.socketsOf(p.pid), this.limits.tabs);
    const open = this.offers(), pid = p && p.pid;
    say(ws, {
      t: "welcome", id: m.id, v: 1, now: this.deps.now(), you: p && this.you(p),
      offers: open.filter((o) => o.pid !== pid).map((o) => this.offerShown(o)),
      mine: p ? [...open, ...this.stored.filter((o) => o.code)].filter((o) => o.pid === pid).map((o) => this.offerShown(o, true)) : [],
      games: p ? this.gamesShown(pid) : [], online: this.open().length,
    });
  }

  async handle(ws, m) {
    if (m.t === "hello") return this.hello(ws, m);
    if (m.t === "register") return this.register(ws, m);
    const pid = facts(ws).pid, link = m.code && this.stored.find((o) => o.code === m.code);
    if (m.t === "look") {
      if (!link) return { error: "gone" };
      const { by, clock, rated, lexicon } = this.offerShown(link);
      return void say(ws, { t: "invitation", id: m.id, by, clock, rated, lexicon, yours: link.pid === pid });
    }
    if (!pid) return { error: "need_account" };
    switch (m.t) {
      case "seek":
      case "invite": return this.offer(ws, m, pid);
      case "accept": return this.take(this.offers().find((o) => o.offer === m.offer), pid, ws, m.id);
      case "join": return this.take(link, pid, ws, m.id);
      case "cancel": {
        const mine = [...this.offers(), ...this.stored].some((o) => o.offer === m.offer && o.pid === pid);
        if (!mine) return { error: "gone" };
        this.withdraw(pid, (o) => o.offer === m.offer);
        return void say(ws, { t: "ok", id: m.id });
      }
      case "history": return this.history(ws, m, pid);
      case "record": return this.record(ws, m, pid);
      case "forget": return this.forget(ws, m, pid);
    }
  }

  closed(ws) {
    const { offer, ...rest } = facts(ws);
    if (!offer) return;
    ws.serializeAttachment(rest);
    this.tellOffers([], [offer.offer]);
  }

  // --- what happens by itself ---

  // The next moment something is due: two offers come to suit each other, an offer grows old,
  // finished games reach their 90 days (looked at once a day).
  async plan() {
    const pair = nextPair(this.offers().filter((o) => o.rating !== undefined));
    const old = Math.min(...this.stored.map((o) => o.since + WEEK));
    const now = this.deps.now();
    await this.wakeBy(Math.min(pair ? Math.max(pair.at, now) : Infinity, old, (Math.floor(now / DAY) + 1) * DAY + 3 * 60 * 60000));
  }

  async alarm() {
    const now = this.deps.now();
    for (let i = 0; i < 50; ++i) {
      const next = nextPair(this.offers().filter((o) => o.rating !== undefined));
      if (!next || next.at > now) break;
      const problem = await this.pair(next.a, next.b.pid);
      if (problem) {  // today's limit: these two need not be tried again and again
        for (const ws of this.socketsOf(next.a.pid, next.b.pid)) say(ws, failure(problem.error));
        this.withdraw(next.a.pid, (o) => o.offer === next.a.offer);
        this.withdraw(next.b.pid, (o) => o.offer === next.b.offer);
      }
    }
    for (const o of this.stored.filter((w) => w.since + WEEK <= now)) this.withdraw(o.pid, (w) => w === o);
    this.sql("DELETE FROM games WHERE n IN (SELECT n FROM games ORDER BY n LIMIT 2000) AND ended < ?", now - KEEP);
    this.sql("DELETE FROM days WHERE day < ?", Math.floor(now / DAY) - 7);
    await this.plan();
  }
}
