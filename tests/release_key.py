"""A signing key for tests, in plain Python (P-256): it signs update.json the way tools/sign-release.ps1 does.
Only for tests: it isn't careful with its secrets."""
import base64, hashlib, secrets

P = 2**256 - 2**224 + 2**192 + 2**96 - 1
N = 0xffffffff00000000ffffffffffffffffbce6faada7179e84f3b9cac2fc632551
G = (0x6b17d1f2e12c4247f8bce6e563a440f277037d812deb33a0f4a13945d898c296, 0x4fe342e2fe1a7f9b8ee7eb4a7c0f9e162bce33576b315ececbb6406837bf51f5)


def add(a, b):
    if a is None or b is None:
        return a or b
    if a[0] == b[0] and (a[1] + b[1]) % P == 0:
        return None
    m = ((3 * a[0] * a[0] - 3) * pow(2 * a[1], -1, P) if a == b else (b[1] - a[1]) * pow(b[0] - a[0], -1, P)) % P
    x = (m * m - a[0] - b[0]) % P
    return x, (m * (a[0] - x) - a[1]) % P


def times(k, p):
    r = None
    while k:
        if k & 1:
            r = add(r, p)
        p, k = add(p, p), k >> 1
    return r


def text(a, b):
    return base64.b64encode(a.to_bytes(32, "big") + b.to_bytes(32, "big")).decode()


class Key:
    def __init__(self):
        self.d = secrets.randbelow(N - 1) + 1
        self.public = text(*times(self.d, G))

    def sign(self, data):
        e = int.from_bytes(hashlib.sha256(data).digest(), "big")
        while True:
            k = secrets.randbelow(N - 1) + 1
            r = times(k, G)[0] % N
            s = pow(k, -1, N) * (e + r * self.d) % N
            if r and s:
                return text(r, s).encode()


def right(public, data, signature):
    k, s = base64.b64decode(public), base64.b64decode(signature)
    q = int.from_bytes(k[:32], "big"), int.from_bytes(k[32:], "big")
    r, s = int.from_bytes(s[:32], "big"), int.from_bytes(s[32:], "big")
    w, e = pow(s, -1, N), int.from_bytes(hashlib.sha256(data).digest(), "big")
    p = add(times(e * w % N, G), times(r * w % N, q))
    return p is not None and p[0] % N == r
