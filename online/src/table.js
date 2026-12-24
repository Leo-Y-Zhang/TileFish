// One game with its two players' connections, clock and storage.  The rules are in game.js.
//
// deps: {now(), rand(n), hash(key), graph(lexicon), lobby: {finished, turn, rematch}}
import { arrive, deadline, expire, isLive, move, newGame, resign, view } from "./game.js";
import { GAMES, failure } from "./messages.js";
import { Sockets, facts, hangUp, say } from "./sockets.js";

const TABS = 3, CONNECTIONS = 20, AGAIN = 30000;
const STAYS = { live: 10 * 60000, daily: 24 * 60 * 60000 };  // for a rematch, after the end

export class Table extends Sockets {
  constructor(ctx, deps) {
    super(ctx, deps, GAMES);
    this.g = null;
  }

  get game() {
    return (this.g ||= this.ctx.storage.kv.get("game") || null);
  }
  save() {
    this.ctx.storage.kv.put("game", this.g);
  }

  // --- called by the lobby ---

  async create(terms) {
    if (this.game) return;
    this.g = newGame(terms, this.deps.now(), this.deps.rand);
    this.save();
    await this.wakeBy(deadline(this.g));
  }

  // The player deleted their data: a game in progress is lost.
  async leave(pid) {
    const g = this.game, seat = g ? g.seats.findIndex((s) => s.pid === pid) : -1;
    if (seat < 0 || g.phase === "over") return;
    resign(g, seat, this.deps.now());
    await this.changed();
  }

  // --- connections ---

  connect(ws) {
    this.welcome(ws, CONNECTIONS);
    if (!this.game) hangUp(ws, 4004, "no such game");
  }

  here(except) {
    const seats = this.present(except).map((ws) => facts(ws).seat);
    return [seats.includes(0), seats.includes(1)];
  }

  show(ws, id, here = this.here()) {
    say(ws, { ...view(this.game, facts(ws).seat, here, this.deps.now()), ...(id === undefined ? {} : { id }) });
    if (this.game.next) say(ws, { t: "next", game: this.game.next });
  }

  showAll(except) {
    const here = this.here(except);
    for (const ws of this.open(except)) this.show(ws, undefined, here);
  }

  async handle(ws, m, now) {
    const g = this.game;
    if (!g) return hangUp(ws, 4004, "no such game");
    if (expire(g, now)) await this.changed();
    if (m.t === "hello") {
      const hash = m.key ? this.deps.hash(m.key) : "", seat = g.seats.findIndex((s) => s.hash === hash);
      if (seat < 0) {
        say(ws, failure("unknown_key", m.id));
        return hangUp(ws, 4003, "not a player of this game");
      }
      const before = this.here();
      ws.serializeAttachment({ ...facts(ws), hello: true, seat });
      this.replaceOldest(this.open().filter((o) => facts(o).seat === seat), TABS);
      if (arrive(g, seat, now)) {
        this.save();
        await this.wakeBy(deadline(g));
      }
      this.show(ws, m.id);
      if (!before[seat]) for (const other of this.open(ws)) this.show(other);
      return;
    }
    const seat = facts(ws).seat;
    if (m.t === "sync") return this.show(ws, m.id);
    if (m.t === "rematch") return this.rematch(ws, seat, m);
    const problem = m.t === "resign" ? resign(g, seat, now) : move(g, seat, m, now, this.deps.graph(g.lexicon), this.deps.rand);
    if (problem.error === "stale") {
      say(ws, failure("stale", m.id));
      return this.show(ws);
    }
    if (problem.error) return problem;
    say(ws, { t: "ok", ...(m.id === undefined ? {} : { id: m.id }) });
    await this.changed();
  }

  async rematch(ws, seat, m) {
    const g = this.game;
    if (g.phase !== "over") return { error: "not_started" };
    if (g.next) return this.show(ws, m.id);
    g.rematch[seat] = m.on;
    say(ws, { t: "ok", ...(m.id === undefined ? {} : { id: m.id }) });
    if (g.rematch[0] && g.rematch[1] && !this.pairing) {
      this.pairing = true;
      const made = await this.deps.lobby.rematch(g.id).catch(() => ({ error: "full" }));
      this.pairing = false;
      if (made.game) g.next = made.game;
      else g.rematch = [false, false];
      this.save();
      if (made.error) for (const o of this.open()) say(o, failure(made.error));
    } else this.save();
    this.showAll();
  }

  closed(ws) {
    if (!this.game || !facts(ws).hello) return;
    if (!this.here(ws)[facts(ws).seat]) this.showAll(ws);
  }

  // --- after every change ---

  async changed() {
    const g = this.game;
    this.save();
    this.showAll();
    if (g.phase === "over") return this.report();
    await this.wakeBy(deadline(g));
    if (!isLive(g)) await this.deps.lobby.turn(g.id, g.mover, deadline(g)).catch(() => {});
  }

  // Tells the lobby how the game ended, until it has heard; ratings come back.
  async report() {
    const g = this.game;
    if (!g.reported) {
      try {
        const { t, seat, here, now, deadline: _, ...record } = view(g, 0, [false, false], g.ended);
        g.result.rating = await this.deps.lobby.finished(g.id, record);
        g.reported = true;
      } catch {
        return this.wakeBy(this.deps.now() + AGAIN);
      }
      this.save();
      if (g.result.rating) this.showAll();
    }
    await this.wakeBy(this.closesAt());
  }

  closesAt() {
    return this.g.ended + STAYS[isLive(this.g) ? "live" : "daily"];
  }

  async alarm() {
    const g = this.game, now = this.deps.now();
    if (!g) return;
    if (expire(g, now)) return this.changed();
    if (g.phase !== "over") return this.wakeBy(deadline(g));
    if (!g.reported || now < this.closesAt()) return this.report();
    for (const ws of this.ctx.getWebSockets()) hangUp(ws, 1000, "finished");
    this.g = null;
    await this.ctx.storage.deleteAlarm();
    await this.ctx.storage.deleteAll();
  }
}
