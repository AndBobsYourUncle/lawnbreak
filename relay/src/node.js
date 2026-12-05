// Self-hosted relay for Node.js / Docker:  node src/node.js   (PORT, DATA_DIR)
import http from "node:http";
import fs from "node:fs";
import path from "node:path";
import { WebSocketServer } from "ws";
import * as P from "./protocol.js";

const PORT = Number(process.env.PORT || 8787);
const DATA = process.env.DATA_DIR || "./data";
fs.mkdirSync(DATA, { recursive: true });
const tokensFile = path.join(DATA, "tokens.json");
const tokens = fs.existsSync(tokensFile) ? JSON.parse(fs.readFileSync(tokensFile, "utf8")) : {};
const saveTokens = () => fs.writeFileSync(tokensFile, JSON.stringify(tokens, null, 1));

/** One room per module id: the module's socket and the phones connected to it. */
const rooms = new Map();
const room = (id) => rooms.get(id) ?? rooms.set(id, { module: null, clients: new Map(), next: 1 }).get(id);

const server = http.createServer((req, res) => {
  res.writeHead(200, { "content-type": "text/plain" });
  res.end(P.landing);
});
const wss = new WebSocketServer({ noServer: true, maxPayload: P.MAX_FRAME });

server.on("upgrade", (req, socket, head) => {
  const m = /^\/(m|c)\/([^/?]+)/.exec(req.url || "");
  if (!m || !P.MODULE_ID.test(m[2])) return socket.destroy();
  wss.handleUpgrade(req, socket, head, (ws) => (m[1] === "m" ? onModule(ws, m[2]) : onClient(ws, m[2])));
});

function onModule(ws, id) {
  let ready = false;
  const timer = setTimeout(() => ready || ws.close(P.CLOSE_BAD_TOKEN, "no hello"), 10000);
  ws.on("message", async (data, isBinary) => {
    if (!isBinary && data.toString() === "ping") return ws.send("pong");   // as Cloudflare's auto-response: the module's keepalive
    const r = room(id);
    if (!ready) {
      let hello;
      try { hello = JSON.parse(data.toString()); } catch { return ws.close(P.CLOSE_BAD_TOKEN, "bad hello"); }
      if (hello.t !== "hello" || !hello.token) return ws.close(P.CLOSE_BAD_TOKEN, "bad hello");
      const h = await P.tokenHash(hello.token);
      if (!tokens[id]) { tokens[id] = h; saveTokens(); }
      if (tokens[id] !== h) return ws.close(P.CLOSE_BAD_TOKEN, "wrong token for this module");
      clearTimeout(timer);
      ready = true;
      if (r.module) r.module.close(P.CLOSE_REPLACED, "replaced by a new connection");
      for (const c of r.clients.values()) c.close(P.CLOSE_OFFLINE, "module reconnected");
      r.clients.clear();
      r.module = ws;
      ws.send(JSON.stringify({ t: "ok" }));
      return;
    }
    if (!isBinary) {
      try {
        const msg = JSON.parse(data.toString());
        if (msg.t === "close") { r.clients.get(msg.c)?.close(1000, "closed by module"); r.clients.delete(msg.c); }
      } catch {}
      return;
    }
    const f = P.splitChannel(data);
    if (f) r.clients.get(f.chan)?.send(f.payload, { binary: true });
  });
  ws.on("close", () => {
    clearTimeout(timer);
    const r = room(id);
    if (r.module !== ws) return;
    r.module = null;
    for (const c of r.clients.values()) c.close(P.CLOSE_OFFLINE, "module offline");
    r.clients.clear();
  });
}

function onClient(ws, id) {
  const r = room(id);
  if (!r.module) return ws.close(P.CLOSE_OFFLINE, "module offline");
  if (r.clients.size >= P.MAX_CLIENTS) return ws.close(P.CLOSE_FULL, "too many phones");
  const chan = r.next++;
  r.clients.set(chan, ws);
  r.module.send(JSON.stringify({ t: "open", c: chan }));
  ws.on("message", (data, isBinary) => {
    if (!isBinary || r.clients.get(chan) !== ws || !r.module) return;
    r.module.send(P.withChannel(chan, data), { binary: true });
  });
  ws.on("close", () => {
    if (r.clients.get(chan) !== ws) return;
    r.clients.delete(chan);
    r.module?.send(JSON.stringify({ t: "close", c: chan }));
  });
}

// keep idle connections alive through NATs and proxies
setInterval(() => wss.clients.forEach((ws) => ws.ping()), 30000).unref();
server.listen(PORT, () => console.log(`lawnbreak relay listening on :${PORT}, data in ${DATA}`));
