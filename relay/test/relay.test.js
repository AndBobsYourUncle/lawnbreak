// End-to-end test of the Node relay: a fake module and fake phones, real sockets.
import { spawn } from "node:child_process";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import WebSocket from "ws";
import * as P from "../src/protocol.js";

const PORT = 18000 + Math.floor(Math.random() * 1000);
const DATA = fs.mkdtempSync(path.join(os.tmpdir(), "lbrelay-"));
// RELAY_URL=ws://127.0.0.1:8787 tests a relay that's already running (e.g. `wrangler dev`) instead
const external = process.env.RELAY_URL;
const relay = external ? null : spawn(process.execPath, ["src/node.js"], { env: { ...process.env, PORT, DATA_DIR: DATA }, stdio: "pipe" });
let passed = 0, failed = 0;
const check = (ok, what) => { ok ? passed++ : (failed++, console.log("FAIL:", what)); };
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const url = (p) => (external || `ws://127.0.0.1:${PORT}`) + p;

function open(p) {
  return new Promise((res, rej) => {
    const ws = new WebSocket(url(p));
    ws.inbox = [];
    ws.closed = null;
    // a relay may refuse before the upgrade (HTTP 404 = module offline); treat it like the close code
    ws.on("unexpected-response", (_req, r) => { ws.closed = r.statusCode === 404 ? P.CLOSE_OFFLINE : r.statusCode; res(ws); });
    ws.on("message", (d, bin) => ws.inbox.push(bin ? new Uint8Array(d) : JSON.parse(d.toString())));
    ws.on("close", (code) => (ws.closed = code));
    ws.on("open", () => res(ws));
    ws.on("error", (e) => (ws.closed === null ? rej(e) : null));
  });
}
const next = async (ws, ms = 2000) => { for (let t = 0; t < ms && !ws.inbox.length; t += 10) await sleep(10); return ws.inbox.shift(); };
const closedWith = async (ws, ms = 2000) => { for (let t = 0; t < ms && ws.closed === null; t += 10) await sleep(10); return ws.closed; };

try {
  for (let i = 0; i < 100; i++) { try { await open("/c/x").then((w) => w.close()); break; } catch { await sleep(50); } }

  const early = await open("/c/home-1");
  check((await closedWith(early)) === P.CLOSE_OFFLINE, "a phone is refused while the module is offline");

  const mod = await open("/m/home-1");
  mod.send(JSON.stringify({ t: "hello", token: "s3cret" }));
  check((await next(mod))?.t === "ok", "module hello accepted (first token remembered)");

  const phone = await open("/c/home-1");
  const o = await next(mod);
  check(o?.t === "open" && o.c >= 1, "module told a phone opened");
  phone.send(new Uint8Array([1, 2, 3]));
  const f = await next(mod);
  const s = P.splitChannel(f);
  check(s && s.chan === o.c && [...s.payload].join() === "1,2,3", "phone frame reaches the module tagged with its channel");
  mod.send(P.withChannel(o.c, new Uint8Array([9, 8])));
  const back = await next(phone);
  check(back && [...back].join() === "9,8", "module frame reaches only that phone, untagged");

  const phone2 = await open("/c/home-1");
  const o2 = await next(mod);
  check(o2?.c !== o.c, "a second phone gets its own channel");
  mod.send(P.withChannel(o2.c, new Uint8Array([7])));
  check([...(await next(phone2))].join() === "7" && phone.inbox.length === 0, "frames don't leak between phones");

  phone.close();
  const c = await next(mod);
  check(c?.t === "close" && c.c === o.c, "module told when a phone leaves");
  mod.send(JSON.stringify({ t: "close", c: o2.c }));
  const dropped = await closedWith(phone2, 1500);
  // workerd's local dev server leaves the TCP side open after the close frame, so accept "closing" too
  check(dropped === 1000 || phone2.readyState === WebSocket.CLOSING, "module can drop a phone");

  const impostor = await open("/m/home-1");
  impostor.send(JSON.stringify({ t: "hello", token: "guess" }));
  check((await closedWith(impostor)) === P.CLOSE_BAD_TOKEN, "a different token for the same module id is refused");
  check(mod.closed === null, "...and the real module stays connected");

  mod.close();
  await sleep(100);
  const late = await open("/c/home-1");
  check((await closedWith(late)) === P.CLOSE_OFFLINE, "phones refused once the module leaves");
  const mod2 = await open("/m/home-1");
  mod2.send(JSON.stringify({ t: "hello", token: "s3cret" }));
  check((await next(mod2))?.t === "ok", "the module reconnects with its token");
  if (!external) check(JSON.parse(fs.readFileSync(path.join(DATA, "tokens.json"), "utf8"))["home-1"] !== "s3cret", "only a hash of the token is stored");
  mod2.close();
} catch (e) {
  failed++;
  console.log("ERROR", e);
} finally {
  relay?.kill();
  console.log(`${passed}/${passed + failed} relay checks passed`);
  process.exit(failed ? 1 : 0);
}
