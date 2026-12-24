// The lobby and the games on this machine, for work on the page:   node dev/server.js [PORT]
// Everything is in memory and gone when it stops.  Speaks just enough of the WebSocket
// protocol (RFC 6455) for a browser on the same machine; the real server is src/worker.js.
import { createHash } from "node:crypto";
import { createServer } from "node:http";
import { allowed, route } from "../src/routes.js";
import { Socket, World } from "./local.js";

const PORT = +process.argv[2] || 8788, MAGIC = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
const world = new World();

const frame = (kind, data) => {
  const n = data.length;
  const head = n < 126 ? Buffer.from([0x80 | kind, n]) : n < 65536 ? Buffer.from([0x80 | kind, 126, n >> 8, n & 255]) : Buffer.concat([Buffer.from([0x80 | kind, 127, 0, 0, 0, 0]), Buffer.from([n >>> 24, (n >> 16) & 255, (n >> 8) & 255, n & 255])]);
  return Buffer.concat([head, data]);
};

const server = createServer((req, res) => {
  const to = route(new URL(req.url, "http://localhost").pathname);
  res.writeHead(to?.status ? 200 : 404, { "content-type": "application/json", "access-control-allow-origin": "*" });
  res.end(to?.status ? '{"ok":true,"v":1}' : "{}");
});

server.on("upgrade", (req, tcp) => {
  const to = route(new URL(req.url, "http://localhost").pathname), key = req.headers["sec-websocket-key"];
  if (!key || !to?.object || !allowed(req.headers.origin)) return tcp.end("HTTP/1.1 403 Forbidden\r\n\r\n");
  tcp.write(`HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: ${createHash("sha1").update(key + MAGIC).digest("base64")}\r\n\r\n`);
  tcp.setNoDelay(true);
  const ws = new Socket(
    (data) => tcp.write(frame(1, Buffer.from(data))),
    (code, reason) => tcp.end(frame(8, Buffer.concat([Buffer.from([code >> 8, code & 255]), Buffer.from(reason || "")]))),
  );
  const lost = () => world.lost(ws);
  let have = Buffer.alloc(0), queue = Promise.resolve();
  tcp.on("data", (more) => {
    have = Buffer.concat([have, more]);
    while (have.length >= 6) {
      const kind = have[0] & 15, short = have[1] & 127, head = short < 126 ? 2 : short === 126 ? 4 : 10;
      if (have.length < head + 4) return;
      const n = short < 126 ? short : short === 126 ? have.readUInt16BE(2) : Number(have.readBigUInt64BE(2));
      if (!(have[0] & 128) || !(have[1] & 128) || n > 1e6) return void (lost(), tcp.destroy());  // in parts, not masked, too long
      if (have.length < head + 4 + n) return;
      const mask = have.subarray(head, head + 4), data = Buffer.from(have.subarray(head + 4, head + 4 + n)).map((b, i) => b ^ mask[i & 3]);
      have = have.subarray(head + 4 + n);
      if (kind === 8) { lost(); tcp.end(frame(8, data)); return; }
      if (kind === 9) tcp.write(frame(10, data));
      if (kind === 1) queue = queue.then(() => world.receive(ws, data.toString())).catch((e) => console.error(e));
    }
  });
  tcp.on("close", lost);
  tcp.on("error", lost);
  world.connect(to.object, ws);
});

setInterval(() => world.ring().catch((e) => console.error(e)), 250);
server.listen(PORT, "127.0.0.1", () => console.log(`ws://localhost:${PORT}/v1/lobby`));
