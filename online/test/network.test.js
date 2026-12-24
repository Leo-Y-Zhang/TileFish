// The server of dev/server.js over a real connection, with Node's own WebSocket as the page.
import { test } from "node:test";
import assert from "node:assert/strict";
import { spawn } from "node:child_process";
import { fileURLToPath } from "node:url";
import { allowed, route } from "../src/routes.js";

test("addresses and origins", () => {
  assert.deepEqual(route("/v1/lobby"), { object: "lobby" });
  assert.deepEqual(route("/v1/game/" + "a".repeat(22)), { object: "a".repeat(22) });
  for (const p of ["/", "/v1/game/", "/v1/game/lobby", "/v1/game/" + "a".repeat(23), "/v1/lobby/"]) assert.equal(route(p), null, p);
  for (const o of ["https://tilefishdev.github.io", "http://localhost:8000", "http://127.0.0.1:8000"]) assert.ok(allowed(o), o);
  for (const o of [undefined, "null", "https://evil.example", "https://tilefishdev.github.io.evil.example", "http://localhost.evil.example", "http://tilefishdev.github.io"]) assert.ok(!allowed(o), String(o));
});

test("two pages play over the network", { timeout: 20000 }, async (t) => {
  const port = 18000 + (process.pid % 2000);
  const server = spawn(process.execPath, [fileURLToPath(new URL("../dev/server.js", import.meta.url)), String(port)], { stdio: ["ignore", "pipe", "inherit"] });
  t.after(() => server.kill());
  await new Promise((go) => server.stdout.once("data", go));
  assert.deepEqual(await (await fetch(`http://localhost:${port}/v1/status`)).json(), { ok: true, v: 1 });
  const page = (path, origin = "http://localhost:8000") => {
    const ws = new WebSocket(`ws://localhost:${port}/v1/${path}`, { headers: { origin } }), got = [], waiting = [];
    const look = () => waiting.forEach((w, i) => { const m = got.find(w.want); if (m) { waiting.splice(i, 1); w.go(m); } });
    ws.onmessage = (e) => { got.push(e.data === "pong" ? { t: "pong" } : JSON.parse(e.data)); look(); };
    return {
      ws, got, ready: new Promise((go) => { ws.onopen = () => go(true); ws.onerror = () => go(false); }),
      closed: new Promise((go) => { ws.onclose = (e) => go(e.code); }),
      send: (m) => ws.send(typeof m === "string" ? m : JSON.stringify(m)),
      wait: (want) => new Promise((go) => { waiting.push({ want: typeof want === "string" ? (m) => m.t === want : want, go }); look(); }),
    };
  };
  assert.equal(await page("lobby", "https://evil.example").ready, false);
  const people = [];
  for (let i = 0; i < 2; ++i) {
    const p = page("lobby");
    await p.ready;
    p.send("ping");
    await p.wait("pong");
    p.send({ t: "hello", v: 1 });
    p.send({ t: "register" });
    p.key = (await p.wait("account")).key;
    p.send({ t: "seek", clock: "10", rated: true, lexicon: "CEL" });
    people.push(p);
  }
  const tables = [];
  for (const p of people) {
    const g = page("game/" + (await p.wait("start")).game);
    await g.ready;
    g.send({ t: "hello", v: 1, key: p.key });
    tables.push(g);
  }
  const s = await Promise.all(tables.map((g) => g.wait((m) => m.phase === "playing")));
  const mover = tables[s.findIndex((m) => m.seat === m.mover)], other = tables.find((g) => g !== mover);
  mover.send({ t: "exchange", turn: 0, tiles: s.find((m) => m.seat === m.mover).rack.slice(0, 3) });
  const seen = await other.wait((m) => m.turn === 1);
  assert.deepEqual([seen.history[0].count, seen.history[0].swap, seen.bag], [3, undefined, 86]);
  mover.ws.close();
  await other.wait((m) => m.here && m.turn === 1 && m.here.includes(false));
  const stranger = page("game/" + "a".repeat(22));
  assert.equal(await stranger.closed, 4004);
});
