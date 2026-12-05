# Lawnbreak relay

A blind pipe between Lawnbreak modules and the phones that control them. Everything through it is end-to-end encrypted: the relay can't read or change anything. Run your own; it's small. The protocol is in `../docs/relay.md`.

## Cloudflare Workers (free plan)

```
npx wrangler login
npx wrangler deploy
```

Your relay is then `wss://lawnbreak-relay.<you>.workers.dev`. Paste that into the app under Settings → Remote access. (Once the repo is public, a "Deploy to Cloudflare" button will go here.)

## Docker

```
docker build -t lawnbreak-relay .
docker run -d --restart unless-stopped -p 8787:8787 -v lbrelay:/data lawnbreak-relay
```

Put it behind HTTPS (Caddy, Traefik, your NAS's reverse proxy, or a Cloudflare Tunnel). Phones and modules connect with `wss://`.

## Node

```
npm ci && npm start          # PORT=8787 DATA_DIR=./data
npm test                     # or: RELAY_URL=ws://127.0.0.1:8787 npm test, against a relay already running
```
