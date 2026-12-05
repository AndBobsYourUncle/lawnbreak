#!/usr/bin/env python3
"""lb: a command-line Lawnbreak client with its own key, signing requests exactly like the iOS app
(firmware/core/auth.hpp). Handy for scripts, tests and a second "phone".

  lb.py --key ~/.lawnbreak/key.pem URL status
  lb.py URL join 'lawnbreak://join?...' "Maria"        redeem an invite with this key
  lb.py URL run 4 10                                   run zone 4 for 10 minutes
  lb.py URL get /api/activity                          any GET
  lb.py URL call PUT /api/rain-delay '{"days":1}'      any request
  lb.py URL claim "Nick"                               start a claim (then turn the dial OFF and back to AUTO)
  lb.py --relay wss://relay.example --box HEX --id lb-1234 - status
                                                       the same, from anywhere: through the relay's encrypted tunnel
                                                       (URL "-"; --box is the module's tunnel key from /api/info)

Needs: pip install cryptography websockets
"""
import argparse, hashlib, json, os, sys, time, urllib.parse, urllib.request
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec
from cryptography.hazmat.primitives.asymmetric.utils import decode_dss_signature


def load_key(path):
    path = os.path.expanduser(path)
    if os.path.exists(path):
        return serialization.load_pem_private_key(open(path, "rb").read(), None)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    k = ec.generate_private_key(ec.SECP256R1())
    with open(path, "wb") as f:
        f.write(k.private_bytes(serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8, serialization.NoEncryption()))
    os.chmod(path, 0o600)
    return k


def pub_hex(k):
    n = k.public_key().public_numbers()
    return (n.x.to_bytes(32, "big") + n.y.to_bytes(32, "big")).hex()


def sign_headers(k, method, path, data):
    ts = str(int(time.time()))
    msg = f"{method}\n{path}\n{ts}\n{hashlib.sha256(data).hexdigest()}".encode()
    r, s = decode_dss_signature(k.sign(msg, ec.ECDSA(hashes.SHA256())))
    return {"x-lb-key": pub_hex(k)[:16], "x-lb-time": ts, "x-lb-sig": (r.to_bytes(32, "big") + s.to_bytes(32, "big")).hex()}


class Tunnel:
    """The phone side of the encrypted tunnel through a relay (firmware/core/tunnel.hpp)."""

    def __init__(self, relay, module_id, box_hex):
        from websockets.sync.client import connect
        from cryptography.hazmat.primitives.kdf.hkdf import HKDF
        self.ws = connect(relay.rstrip("/") + "/c/" + module_id, open_timeout=10)
        S = bytes.fromhex(box_hex)
        e = ec.generate_private_key(ec.SECP256R1())
        en = e.public_key().public_numbers()
        e_pub = en.x.to_bytes(32, "big") + en.y.to_bytes(32, "big")
        self.ws.send(b"\x01" + e_pub)
        hs = self.ws.recv(timeout=10)
        assert hs[0] == 2, "bad handshake reply"
        f_pub = hs[1:65]
        pt = lambda raw: ec.EllipticCurvePublicNumbers(int.from_bytes(raw[:32], "big"), int.from_bytes(raw[32:], "big"), ec.SECP256R1()).public_key()
        ikm = e.exchange(ec.ECDH(), pt(S)) + e.exchange(ec.ECDH(), pt(f_pub))
        okm = HKDF(hashes.SHA256(), 64, None, b"lawnbreak tunnel v1" + e_pub + f_pub + S).derive(ikm)
        from cryptography.hazmat.primitives.ciphers.aead import ChaCha20Poly1305
        self.c2m, self.m2c = ChaCha20Poly1305(okm[:32]), ChaCha20Poly1305(okm[32:])
        self.n_in, self.n_out, self.next_id = 0, 0, 1
        assert self._open(hs[65:]) == b"lawnbreak", "the module didn't prove it holds its key"

    @staticmethod
    def _nonce(n):
        return b"\0\0\0\0" + n.to_bytes(8, "little")

    def _open(self, sealed):
        p = self.m2c.decrypt(self._nonce(self.n_in), sealed, b"")
        self.n_in += 1
        return p

    def send(self, obj):
        self.ws.send(b"\x03" + self.c2m.encrypt(self._nonce(self.n_out), json.dumps(obj).encode(), b""))
        self.n_out += 1

    def recv(self, timeout=10):
        f = self.ws.recv(timeout=timeout)
        assert f[0] == 3
        return json.loads(self._open(f[1:]))

    def request(self, k, method, path, body=None):
        import base64
        data = json.dumps(body).encode() if body is not None else b""
        i = self.next_id
        self.next_id += 1
        self.send({"id": i, "m": method, "p": path, "h": sign_headers(k, method, path, data), "b": base64.b64encode(data).decode()})
        while True:
            r = self.recv()
            if r.get("id") == i and "s" in r:
                return r["s"], json.loads(base64.b64decode(r.get("b", "")) or b"{}")


TUNNEL = None


def request(base, k, method, path, body=None):
    if TUNNEL:
        return TUNNEL.request(k, method, path, body)
    data = json.dumps(body).encode() if body is not None else b""
    h = sign_headers(k, method, path, data)
    req = urllib.request.Request(base.rstrip("/") + path, data=data if body is not None else None, method=method)
    for name, v in h.items():
        req.add_header(name, v)
    if body is not None:
        req.add_header("Content-Type", "application/json")
    try:
        with urllib.request.urlopen(req, timeout=10) as resp:
            return resp.status, json.loads(resp.read() or b"{}")
    except urllib.error.HTTPError as e:
        return e.code, json.loads(e.read() or b"{}")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--key", default="~/.lawnbreak/key.pem")
    ap.add_argument("--relay", help="reach the module through this relay (wss://...)")
    ap.add_argument("--box", help="the module's tunnel key (box, from /api/info)")
    ap.add_argument("--id", help="the module's id (from /api/info)")
    ap.add_argument("url")
    ap.add_argument("cmd", choices=["status", "whoami", "join", "run", "get", "call", "pubkey", "claim"])
    ap.add_argument("args", nargs="*")
    a = ap.parse_args()
    k = load_key(a.key)
    global TUNNEL
    if a.relay:
        TUNNEL = Tunnel(a.relay, a.id, a.box)
    if a.cmd == "claim":
        code, r = request(a.url, k, "POST", "/api/claim", {"key": pub_hex(k), "name": a.args[0] if a.args else "lb.py"})
        print(code, json.dumps(r)); sys.exit(0 if code < 400 else 1)
    if a.cmd == "pubkey":
        print(pub_hex(k)); return
    if a.cmd == "status":
        code, r = request(a.url, k, "GET", "/api/status")
    elif a.cmd == "whoami":
        code, r = request(a.url, k, "GET", "/api/whoami")
    elif a.cmd == "join":
        q = dict(urllib.parse.parse_qsl(urllib.parse.urlparse(a.args[0]).query))
        code, r = request(a.url, k, "POST", "/api/invites/redeem", {"secret": q["s"], "key": pub_hex(k), "name": a.args[1] if len(a.args) > 1 else "lb.py"})
    elif a.cmd == "run":
        code, r = request(a.url, k, "POST", f"/api/zones/{a.args[0]}/run", {"minutes": int(a.args[1])})
    elif a.cmd == "get":
        code, r = request(a.url, k, "GET", a.args[0])
    else:
        code, r = request(a.url, k, a.args[0], a.args[1], json.loads(a.args[2]) if len(a.args) > 2 else None)
    print(code, json.dumps(r)[:600])
    sys.exit(0 if code < 400 else 1)


if __name__ == "__main__":
    main()
