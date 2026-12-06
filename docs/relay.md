# Remote access: relays and the encrypted tunnel

Status: built 2026-11-25.

## The idea

A relay is a **blind, swappable pipe**, and nobody has to use one Lawnbreak runs.
- **How it connects:** the module dials out to a relay its owner chose, and phones connect to the same relay from anywhere. Nothing at home is opened to the internet.
- **What the relay sees:** everything through it is end-to-end encrypted between the phone and the module, so the relay only passes along ciphertext. It can't read schedules, see who is who, or send commands.
- **Who runs it:** the owner, someone they trust, or nobody (Tailscale). Switching is one setting. A hosted Lawnbreak relay could exist later as an optional convenience, never a requirement.

```
 phone ── wss ──▶ relay ◀── wss ── module ── controller
   └────────── end-to-end encrypted tunnel ──────────┘
```

## Ways to get a relay

**From the app (the main way):** Settings → Remote access → Set up remote access. The app installs this relay on the owner's own free Cloudflare account through Cloudflare's API (`ios/LawnbreakKit/Sources/LawnbreakKit/CloudflareRelay.swift`, with `relay/src` bundled as `Relay/`; `RelayFilesTests` keeps them identical).
- **The owner:** taps Connect Cloudflare, which opens Cloudflare's token page pre-filled (Workers Scripts: Edit, Account Settings: Read, all accounts). They sign in or sign up, tap Create, and paste the token back.
- **The app:** `GET /user/tokens/verify`, then `GET /accounts` (the first account). It uploads `PUT /accounts/{id}/workers/scripts/lawnbreak-relay` as multipart: a `metadata` part with `main_module`, `compatibility_date`, the `ROOMS` Durable Object binding and, the first time only, the `v1` SQLite migration (SQLite Durable Objects are on the free plan), plus `worker.js` and `protocol.js` as `application/javascript+module`. It gives the account a workers.dev name if it has none (`PUT /accounts/{id}/workers/subdomain`), enables the script there (`POST …/scripts/lawnbreak-relay/subdomain`), and points the module at `wss://lawnbreak-relay.<name>.workers.dev`.
- **The token** is used for that and then dropped.
- **Tested** against a stand-in for the API (`CloudflareRelayTests`). Cloudflare's docs were checked 2026-11-26. Two details weren't documented: which permission `GET /accounts` needs, and what a missing workers.dev name returns. Both are handled either way.

1. **Cloudflare Workers** (free plan): `relay/` deploys with `wrangler deploy` or a "Deploy to Cloudflare" button once the repo is public. It's one Durable Object per module, and hibernating WebSockets mean an idle module costs nothing.
2. **Docker / Node:** `relay/Dockerfile` or `node relay/src/node.js`, behind any HTTPS reverse proxy.
3. **No relay: Tailscale or Headscale.** Put the phone and the module on the same tailnet and add the controller by its Tailscale address.
4. **Someone you trust:** a landscaper or a friend. It's just as blind.

## Relay protocol (`relay/src/protocol.js`)

**Endpoints:**
- `wss://<relay>/m/<moduleId>`: the module connects here, and its first message is `{"t":"hello","token":"<hex>"}`. The relay remembers the first token a module id presents, storing only its SHA-256 hash; later connections must match.
- `wss://<relay>/c/<moduleId>`: a phone connects here. While the module is offline the phone is refused, with close code 4404 or HTTP 404.

**Messages:**
- **Relay → module:** `{"t":"open","c":N}` and `{"t":"close","c":N}` as phones come and go, plus binary `[4-byte channel][payload]`.
- **Module → relay:** the same binary format, or `{"t":"close","c":N}` to drop a phone.
- **Phones** send and receive bare payloads.
- **Keepalive:** the module sends the text `ping`, which Cloudflare answers without waking the Durable Object.

## The tunnel (`firmware/core/tunnel.*`, `ios/LawnbreakKit/Sources/LawnbreakKit/RelayTunnel.swift`, `tools/lb.py`)

**Keys:**
- Each module has a static P-256 key, its **box**. It's made on first boot and published in `/api/info`.
- Phones learn the box on the home network, or from an invite, and pin it.

**Handshake:**
```
phone  -> 0x01 | e_pub(64)
module -> 0x02 | f_pub(64) | ChaCha20-Poly1305(k_m2c, n=0, "lawnbreak")    key confirmation
ikm = ECDH(e, S_box) || ECDH(e, f)          (ephemeral-static + ephemeral-ephemeral)
okm = HKDF-SHA256(ikm, salt="", info="lawnbreak tunnel v1" | e_pub | f_pub | S_pub, 64)
k_c2m = okm[0:32], k_m2c = okm[32:64]
```

**Frames:** `0x03 | ChaCha20-Poly1305(key, nonce = 0x00000000 | counter(8, little-endian), aad = "")`, with a separate counter in each direction. Any frame that fails to decrypt (tampered, replayed or out of order) ends the session.

**Requests inside the tunnel** are the same signed requests as on the home network (`docs/api.md`, Access), so roles and zone limits apply unchanged:
```
{"id":1,"m":"GET","p":"/api/status","h":{"x-lb-key":…,"x-lb-time":…,"x-lb-sig":…},"b":"<base64 body>"}
 -> {"id":1,"s":200,"t":"application/json","b":"<base64>"}
"p":"/api/events" -> {"id":n,"s":200}, then {"id":n,"ev":"<status json>"} on each change; {"id":n,"cancel":true} stops it
```

**What this protects against:**
- **A relay operator or eavesdropper** sees only ciphertext.
- **A relay posing as the module** fails the key confirmation, because it doesn't hold the box key.
- **An outsider who reaches the module** through any relay still needs a grant, since every request is signed.
- **Recorded sessions** can't be decrypted later, even if someone gets the box key, because each session also uses ephemeral keys on both sides.

## The module side

- **Turning it on:** `PUT /api/relay {"url":"wss://…"}`, owner only, and only once the controller is claimed. `""` turns remote access off. The module makes a relay token the first time it uses a relay address, and keeps it while remote access is off and through an ownership reset, so turning it back on with the same relay works (the relay accepts only the first token it saw for that module). A different address gets a new token. Reinstalling the firmware with **erase** loses the token, and that relay then refuses the module; use a different relay address, or clear the module's entry from the relay's storage.
- **Checking it:** `GET /api/relay` returns `{url, connected, error, last}`; `last` is the relay it was on before it was turned off, which the app offers as **Turn back on** (cleared by an ownership reset, so a new owner isn't offered the last owner's relay), and `/api/info` includes `relay` and `box` so invites can carry them.
- **The connection:** `firmware/net/relay_client.cpp` is a WebSocket client with TLS through OpenSSL on the Pi (built with `RB_TLS`; it checks the certificate and the hostname). It reconnects with back-off, pings every 25 seconds, and runs the tunnel's status pushes every 250 ms.

## Tests

- **Module:** `firmware/test/test_core.cpp` has crypto checks against RFC 8439, 4231 and 5869 plus OpenSSL, and an in-process tunnel test. 128/128.
- **Relay:** `relay/test/relay.test.js` is one suite for both runtimes: Node 14/14, and Cloudflare's runtime via `wrangler dev` 13/13.
- **End to end on 2026-11-25:**
  - A simulated controller connected to the Node relay; `lb.py` (owner) controlled it only through the tunnel; a stranger was refused; a wrong box key failed the handshake.
  - The iOS app, invited with an unreachable home address, joined through the relay and ran via relay.

## Not yet

- Several relays per module.
