// Relay on Cloudflare Workers: one Durable Object per module id, using WebSocket hibernation so an idle
// module connection costs nothing between messages. Deploy with the button in README.md, or `wrangler deploy`.
import * as P from "./protocol.js";

export default {
  async fetch(req, env) {
    const url = new URL(req.url);
    const m = /^\/(m|c)\/([^/]+)$/.exec(url.pathname);
    if (!m || req.headers.get("Upgrade") !== "websocket") return new Response(P.landing, { headers: { "content-type": "text/plain" } });
    if (!P.MODULE_ID.test(m[2])) return new Response("bad module id", { status: 400 });
    return env.ROOMS.get(env.ROOMS.idFromName(m[2])).fetch(req);
  },
};

export class Room {
  constructor(state) {
    this.state = state;
    state.setWebSocketAutoResponse(new WebSocketRequestResponsePair("ping", "pong"));   // keepalives don't wake it
  }

  async fetch(req) {
    const role = new URL(req.url).pathname[1];   // "m" or "c"
    const [client, server] = Object.values(new WebSocketPair());
    if (role === "m") {
      this.state.acceptWebSocket(server, ["pending"]);
    } else {
      // Refused before the upgrade: a socket closed right after accepting never tells the phone why.
      const module = this.module();
      if (!module) return new Response("module offline", { status: 404 });
      if (this.state.getWebSockets("c").length >= P.MAX_CLIENTS) return new Response("too many phones", { status: 429 });
      {
        const chan = ((await this.state.storage.get("next")) ?? 1);
        await this.state.storage.put("next", chan + 1);
        this.state.acceptWebSocket(server, ["c", `c:${chan}`]);
        server.serializeAttachment({ chan });
        module.send(JSON.stringify({ t: "open", c: chan }));
      }
    }
    return new Response(null, { status: 101, webSocket: client });
  }

  module() { return this.state.getWebSockets("pending").find((ws) => this.isModule(ws)); }
  client(chan) { return this.state.getWebSockets(`c:${chan}`)[0]; }

  async webSocketMessage(ws, data) {
    const tags = this.state.getTags(ws);
    if (tags.includes("pending") && !this.isModule(ws)) {   // a module's first message is its hello
      let hello;
      try { hello = JSON.parse(data); } catch { return ws.close(P.CLOSE_BAD_TOKEN, "bad hello"); }
      if (hello.t !== "hello" || !hello.token) return ws.close(P.CLOSE_BAD_TOKEN, "bad hello");
      const h = await P.tokenHash(hello.token);
      const saved = await this.state.storage.get("token");
      if (!saved) await this.state.storage.put("token", h);
      else if (saved !== h) return ws.close(P.CLOSE_BAD_TOKEN, "wrong token for this module");
      for (const old of this.state.getWebSockets("pending"))
        if (old !== ws && this.isModule(old)) old.close(P.CLOSE_REPLACED, "replaced by a new connection");
      for (const c of this.state.getWebSockets("c")) c.close(P.CLOSE_OFFLINE, "module reconnected");
      ws.serializeAttachment({ module: true });   // tags are fixed at accept time, so the role lives here
      ws.send(JSON.stringify({ t: "ok" }));
      return;
    }
    if (this.isModule(ws)) {
      if (typeof data === "string") {
        try {
          const msg = JSON.parse(data);
          if (msg.t === "close") this.client(msg.c)?.close(1000, "closed by module");
        } catch {}
        return;
      }
      const f = P.splitChannel(data);
      if (f) this.client(f.chan)?.send(f.payload);
      return;
    }
    if (tags.includes("c") && typeof data !== "string") {
      const { chan } = ws.deserializeAttachment();
      this.module()?.send(P.withChannel(chan, data));
    }
  }

  isModule(ws) { return ws.deserializeAttachment()?.module === true; }

  async webSocketClose(ws) {
    if (this.isModule(ws)) {
      for (const c of this.state.getWebSockets("c")) c.close(P.CLOSE_OFFLINE, "module offline");
      return;
    }
    const a = ws.deserializeAttachment();
    if (a?.chan) this.module()?.send(JSON.stringify({ t: "close", c: a.chan }));
  }
}
