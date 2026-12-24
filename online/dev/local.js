// The server on one machine, without Cloudflare: stand-ins for what a Durable Object is given
// (storage, one alarm, sockets that outlive the object's memory), and the lobby and the games
// put together with them.  Used by the tests and by dev/server.js.
import { readFileSync } from "node:fs";
import { DatabaseSync } from "node:sqlite";
import { hash, newCode, newId, newKey, rand } from "../src/chance.js";
import { Lobby } from "../src/lobby.js";
import { Table } from "../src/table.js";
import { openGraph } from "../src/words.js";

const graphs = new Map();
export function graph(name) {
  if (!graphs.has(name)) graphs.set(name, openGraph(new Uint8Array(readFileSync(new URL(`../lists/${name}.dawg`, import.meta.url))).buffer));
  return graphs.get(name);
}

// The state a Durable Object keeps while it sleeps.
class State {
  constructor() {
    this.sockets = new Set();
    this.at = null;
    this.kept = new Map();
    this.writes = 0;
    this.storage = {
      kv: { get: (k) => (this.kept.has(k) ? JSON.parse(this.kept.get(k)) : undefined), put: (k, v) => { this.writes++; this.kept.set(k, JSON.stringify(v)); } },
      sql: { exec: (text, ...values) => ({ toArray: () => this.run(text, values) }) },
      getAlarm: async () => this.at,
      setAlarm: async (at) => { this.writes++; this.at = at; },
      deleteAlarm: async () => { this.at = null; },
      deleteAll: async () => { this.kept.clear(); },
    };
  }
  run(text, values) {
    this.db ||= new DatabaseSync(":memory:");
    return this.db.prepare(text).all(...values).map((r) => ({ ...r }));
  }
  acceptWebSocket(ws) { this.sockets.add(ws); }
  getWebSockets() { return [...this.sockets]; }
  getWebSocketAutoResponseTimestamp(ws) { return ws.heard ? new Date(ws.heard) : null; }
}

// The server's end of a connection; `out(data)` and `bye(code, reason)` lead to the page.
export class Socket {
  constructor(out, bye) {
    this.out = out;
    this.bye = bye;
    this.gone = false;
  }
  send(data) {
    if (this.gone) throw new Error("closed");
    this.out(data);
  }
  close(code, reason) {
    if (this.gone) return;
    this.gone = true;
    this.state.sockets.delete(this);
    this.bye(code, reason);
  }
  serializeAttachment(v) { this.note = JSON.stringify(v); }
  deserializeAttachment() { return this.note ? JSON.parse(this.note) : null; }
}

export class World {
  constructor({ now = Date.now, limits } = {}) {
    this.now = now;
    this.limits = limits;
    this.states = new Map();
    this.awake = new Map();
  }
  // The lobby ("lobby") or a game (its id), woken from its state if it sleeps.
  object(name) {
    if (!this.states.has(name)) this.states.set(name, new State());
    if (!this.awake.has(name)) {
      const ctx = this.states.get(name), chance = { now: this.now, rand, hash };
      const later = (f) => async (...a) => structuredClone(await f(...a));  // as a call between objects does
      this.awake.set(name, name === "lobby"
        ? new Lobby(ctx, { ...chance, newKey, newId, newCode, games: { create: later((id, terms) => this.object(id).create(terms)), leave: later((id, pid) => this.object(id).leave(pid)) } }, this.limits)
        : new Table(ctx, { ...chance, graph, lobby: { finished: later((...a) => this.object("lobby").finished(...a)), turn: later((...a) => this.object("lobby").turn(...a)), rematch: later((...a) => this.object("lobby").rematch(...a)) } }));
    }
    return this.awake.get(name);
  }
  // Forgets everything held in memory, as an object that has gone to sleep does.
  sleep(name) {
    if (name) this.awake.delete(name);
    else this.awake.clear();
  }
  connect(name, ws) {
    const o = this.object(name);
    ws.state = this.states.get(name);
    ws.name = name;
    o.connect(ws);
  }
  receive(ws, data) {
    if (data === "ping") ws.heard = this.now();
    return ws.gone ? undefined : this.object(ws.name).receive(ws, data);
  }
  // The page has gone away.
  lost(ws) {
    if (ws.gone) return;
    this.object(ws.name).closed(ws);
    ws.gone = true;
    ws.state.sockets.delete(ws);
  }
  // Rings every alarm that is due.
  async ring() {
    for (const [name, s] of [...this.states]) {
      if (s.at === null || s.at > this.now()) continue;
      s.at = null;
      await this.object(name).alarm();
    }
  }
  nextAlarm() {
    return Math.min(Infinity, ...[...this.states.values()].map((s) => s.at ?? Infinity));
  }
}
