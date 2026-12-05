// The Lawnbreak relay protocol (docs/relay.md). The relay is a blind pipe: it pairs one module with the
// phones that want to reach it and forwards opaque, end-to-end encrypted frames. It never sees keys,
// schedules or commands.
//
//   wss://<relay>/m/<moduleId>   the module dials out here; first message {"t":"hello","token":"<hex>"}
//                                 (the first token a module id presents is remembered; later ones must match)
//   wss://<relay>/c/<moduleId>   a phone connects here; while the module is offline it's refused, either
//                                 with close code 4404 or as an HTTP 404 before the upgrade (Workers)
//
// Relay -> module: text {"t":"open","c":N} / {"t":"close","c":N} as phones come and go, and binary
// frames [4-byte channel, big-endian][payload] carrying each phone's frames. The module replies the same
// way, and may send {"t":"close","c":N} to drop a phone. Phones send and receive bare payloads.

export const MODULE_ID = /^[a-z0-9][a-z0-9-]{0,63}$/;
export const MAX_CLIENTS = 32;
export const MAX_FRAME = 64 * 1024;
export const CLOSE_OFFLINE = 4404;
export const CLOSE_BAD_TOKEN = 4401;
export const CLOSE_FULL = 4429;
export const CLOSE_REPLACED = 4409;

export async function tokenHash(token) {
  const d = await crypto.subtle.digest("SHA-256", new TextEncoder().encode(String(token)));
  return [...new Uint8Array(d)].map((b) => b.toString(16).padStart(2, "0")).join("");
}

export function withChannel(chan, payload) {
  const p = new Uint8Array(payload);
  const out = new Uint8Array(4 + p.length);
  new DataView(out.buffer).setUint32(0, chan);
  out.set(p, 4);
  return out;
}

export function splitChannel(frame) {
  const f = new Uint8Array(frame);
  if (f.length < 4) return null;
  return { chan: new DataView(f.buffer, f.byteOffset).getUint32(0), payload: f.subarray(4) };
}

export const landing = `Lawnbreak relay\n\nA blind pipe between Lawnbreak modules and the phones that control them.\nEverything passing through is end-to-end encrypted. Source: docs/relay.md in the Lawnbreak repo.\n`;
