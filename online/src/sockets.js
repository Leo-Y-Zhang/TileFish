// What the lobby and a game have in common: sockets that sleep with their object, one alarm,
// and the limits every connection is held to.  `ctx` is the state of a Durable Object, or a
// stand-in with the same methods (dev/local.js) for tests and for trying things on one machine.
import { failure, idOf, read, spend } from "./messages.js";

export const say = (ws, message) => {
  try { ws.send(JSON.stringify(message)); } catch { /* it has just closed */ }
};
export const hangUp = (ws, code, reason = "") => {
  try { ws.close(code, reason); } catch { /* it has just closed */ }
};
export const facts = (ws) => ws.deserializeAttachment() || {};

const HELLO_WITHIN = 15000, STRIKES = 20, SILENT = 150000;

export class Sockets {
  constructor(ctx, deps, kinds) {
    this.ctx = ctx;
    this.deps = deps;
    this.kinds = kinds;
    this.pace = new WeakMap();  // forgotten when the object sleeps, which is when all is calm
  }

  // Connections that have said hello.
  open(except) {
    return this.ctx.getWebSockets().filter((ws) => ws !== except && (ws.readyState ?? 1) === 1 && facts(ws).hello);
  }

  // Those of them that still send their "ping": a telephone that fell asleep or lost its
  // network leaves a connection behind that looks open for minutes.
  present(except) {
    const from = this.deps.now() - SILENT;
    return this.open(except).filter((ws) => (this.ctx.getWebSocketAutoResponseTimestamp(ws)?.getTime() ?? facts(ws).since) > from);
  }

  // Takes a new connection, unless there are `most` already; closes those that never said hello.
  welcome(ws, most) {
    const now = this.deps.now(), all = this.ctx.getWebSockets();
    this.ctx.acceptWebSocket(ws);
    ws.serializeAttachment({ since: now });
    for (const other of all) if (!facts(other).hello && now - facts(other).since > HELLO_WITHIN) hangUp(other, 4001, "no hello");
    if (all.length >= most) {
      say(ws, failure("full"));
      hangUp(ws, 4013, "full");
    }
  }

  // Keeps at most `most` connections of one player: the oldest goes.
  replaceOldest(mine, most) {
    mine.sort((a, b) => facts(a).since - facts(b).since).slice(0, Math.max(0, mine.length - most)).forEach((ws) => hangUp(ws, 4009, "another tab"));
  }

  // Checks a message and hands it to `handle`; what that returns is an error, or nothing.
  async receive(ws, data) {
    if (data === "ping") return ws.send("pong");  // answered before it gets here on the real server
    const now = this.deps.now();
    let pace = this.pace.get(ws);
    if (!pace) this.pace.set(ws, (pace = { left: 10, at: now, strikes: 0 }));
    const strike = (code, id) => {
      say(ws, failure(code, id));
      if (++pace.strikes >= STRIKES) hangUp(ws, 4008, "too many wrong messages");
    };
    if (!spend(pace, now)) return strike("too_fast");
    const m = read(data, this.kinds);
    if (!m) return strike("bad_message", idOf(data));
    if (m.t === "hello" ? facts(ws).hello : !facts(ws).hello) return strike("bad_message", m.id);
    if (m.t === "hello" && m.v !== 1) {
      say(ws, failure("old_page", m.id));
      return hangUp(ws, 4001, "old page");
    }
    const problem = await this.handle(ws, m, now);
    if (problem) say(ws, failure(problem.error, m.id, problem.words ? { words: problem.words } : problem.game ? { game: problem.game } : {}));
  }

  // One alarm serves everything.  It is only ever moved forward: one that comes too early
  // finds nothing to do and is set again, which costs less than moving it at every turn.
  async wakeBy(at) {
    if (at === null || at === Infinity) return;
    const set = await this.ctx.storage.getAlarm();
    if (set === null || set > at) await this.ctx.storage.setAlarm(at);
  }
}
