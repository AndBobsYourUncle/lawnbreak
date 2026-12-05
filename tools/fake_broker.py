#!/usr/bin/env python3
"""A stand-in MQTT broker for testing the module's Home Assistant link without one (tools/fake_broker.py).
Accepts one client, records what it publishes and subscribes to, then sends commands like Home Assistant would:
  python3 tools/fake_broker.py PORT 'topic=payload' ...   (commands sent 2 s after the client subscribes)
Prints every PUBLISH it receives as  PUB [retained] topic payload"""
import socket, sys, time, select

def enc_len(n):
    out = bytearray()
    while True:
        b = n % 128; n //= 128
        out.append(b | (0x80 if n else 0))
        if not n: return bytes(out)

def read_packet(s):
    h = s.recv(1)
    if not h: return None
    mult, n = 1, 0
    while True:
        b = s.recv(1)[0]; n += (b & 127) * mult; mult *= 128
        if not b & 128: break
    body = b''
    while len(body) < n:
        chunk = s.recv(n - len(body))
        if not chunk: return None
        body += chunk
    return h[0] >> 4, h[0] & 15, body

port = int(sys.argv[1]); commands = [a.split('=', 1) for a in sys.argv[2:]]
srv = socket.socket(); srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1); srv.bind(('127.0.0.1', port)); srv.listen(1)
conn, _ = srv.accept(); conn.settimeout(30)
subscribed_at, sent = None, False
end = time.time() + float(__import__('os').environ.get('BROKER_SECONDS', '12'))
while time.time() < end:
    if subscribed_at and not sent and time.time() - subscribed_at > 2:
        for t, p in commands:
            body = len(t).to_bytes(2, 'big') + t.encode() + p.encode()
            conn.sendall(bytes([0x30]) + enc_len(len(body)) + body)
            print('SENT', t, p, flush=True)
        sent = True
    r, _, _ = select.select([conn], [], [], 0.2)
    if not r: continue
    pk = read_packet(conn)
    if pk is None: print('CLOSED', flush=True); break
    typ, flags, body = pk
    if typ == 1:
        cid_len = int.from_bytes(body[10:12], 'big')
        print('CONNECT', body[12:12 + cid_len].decode(), 'flags', hex(body[7]), flush=True)
        conn.sendall(b'\x20\x02\x00\x00')
    elif typ == 3:
        tl = int.from_bytes(body[:2], 'big')
        print('PUB', 'retained' if flags & 1 else '', body[2:2 + tl].decode(), body[2 + tl:].decode()[:300], flush=True)
    elif typ == 8:
        pid = body[:2]; i = 2; topics = []
        while i < len(body):
            tl = int.from_bytes(body[i:i + 2], 'big'); topics.append(body[i + 2:i + 2 + tl].decode()); i += 3 + tl
        print('SUBSCRIBE', topics, flush=True)
        conn.sendall(b'\x90' + enc_len(2 + len(topics)) + pid + b'\x00' * len(topics))
        subscribed_at = time.time()
    elif typ == 12:
        conn.sendall(b'\xd0\x00')
conn.close()
