// Cloudflare's side: the addresses, and the two classes of Durable Object.  Everything they
// do is in lobby.js and table.js; here they are only given storage, sockets, chance and time.
import { DurableObject } from "cloudflare:workers";
import cel from "../lists/CEL.dawg";
import enable from "../lists/ENABLE.dawg";
import oxendict from "../lists/OXENDICT.dawg";
import { hash, newCode, newId, newKey, rand } from "./chance.js";
import { Lobby } from "./lobby.js";
import { allowed, route } from "./routes.js";
import { Table } from "./table.js";
import { openGraph } from "./words.js";

// Read once for all the games that share this process.
const GRAPHS = { CEL: openGraph(cel), ENABLE: openGraph(enable), OXENDICT: openGraph(oxendict) };
const given = { now: () => Date.now(), rand, hash };

class Base extends DurableObject {
  constructor(ctx, env, make) {
    super(ctx, env);
    this.core = make;
    ctx.setWebSocketAutoResponse(new WebSocketRequestResponsePair("ping", "pong"));
  }
  fetch() {
    const [page, server] = Object.values(new WebSocketPair());
    this.core.connect(server);
    return new Response(null, { status: 101, webSocket: page });
  }
  webSocketMessage(ws, data) { return this.core.receive(ws, data); }
  webSocketClose(ws, code, reason) {
    this.core.closed(ws);
    try { ws.close(code, reason); } catch { try { ws.close(); } catch { /* closed already */ } }
  }
  webSocketError(ws) { this.core.closed(ws); }
  alarm() { return this.core.alarm(); }
}

export class LobbyObject extends Base {
  constructor(ctx, env) {
    const games = (id) => env.GAMES.get(env.GAMES.idFromName(id));
    super(ctx, env, new Lobby(ctx, { ...given, newKey, newId, newCode, games: { create: (id, terms) => games(id).create(terms), leave: (id, pid) => games(id).leave(pid) } }));
  }
  finished(id, record) { return this.core.finished(id, record); }
  turn(id, mover, due) { return this.core.turn(id, mover, due); }
  rematch(id) { return this.core.rematch(id); }
}

export class GameObject extends Base {
  constructor(ctx, env) {
    const lobby = () => env.LOBBY.get(env.LOBBY.idFromName("lobby"));
    super(ctx, env, new Table(ctx, { ...given, graph: (name) => GRAPHS[name], lobby: { finished: async (...a) => lobby().finished(...a), turn: async (...a) => lobby().turn(...a), rematch: async (...a) => lobby().rematch(...a) } }));
  }
  create(terms) { return this.core.create(terms); }
  leave(pid) { return this.core.leave(pid); }
}

export default {
  async fetch(request, env) {
    const to = route(new URL(request.url).pathname), origin = request.headers.get("Origin");
    if (to?.status) return Response.json({ ok: true, v: 1 }, { headers: { "Access-Control-Allow-Origin": "*" } });
    if (!to) return new Response("Not found", { status: 404 });
    if (request.headers.get("Upgrade")?.toLowerCase() !== "websocket") return new Response("Expected a WebSocket", { status: 426 });
    if (!allowed(origin)) return new Response("Not from here", { status: 403 });
    // At most so many new connections a minute from one address.  Cloudflare counts them; the
    // address is not stored or logged here.
    const { success } = await env.CONNECTIONS.limit({ key: request.headers.get("CF-Connecting-IP") || "local" });
    if (!success) return new Response("Too many connections", { status: 429 });
    const space = to.object === "lobby" ? env.LOBBY : env.GAMES;
    return space.get(space.idFromName(to.object)).fetch(request);
  },
};
