#!/usr/bin/env python3
# test/fujiblast.py PORT LOG -- a stand-in FujiBlast server on 127.0.0.1,
# for test/run.sh's atari8-fujinet-blast (FujiNet's FujiBlast client over
# the netstream). Written from FujiBlast's stream protocol as its
# docs/PROTOCOL.md describes it (fujinet-fujiblast): COBS frames of type,
# payload and a Fletcher-16 sum, then a 0. It seats whoever says HELLO in
# a waiting room of its own (seat 0, the host), answers pings, credits,
# table lists and resyncs, and keeps to the protocol's window (192 encoded
# bytes not yet taken). It logs what it got and sent, a line each.
import socket
import sys
import threading

VERSION = 1
WINDOW = 192
MAX_PATCH = 125
W, H = 13, 11
OFF_NAMES, OFF_MAP, STATE = 56, 88, 247


def fletcher(data):
    s1 = s2 = 0
    for b in data:
        s1 = (s1 + b) % 255
        s2 = (s2 + s1) % 255
    return s1, s2


def cobs(data):
    out, block = bytearray(), bytearray()
    for b in data:
        if b == 0:
            out += bytes([len(block) + 1]) + block
            block = bytearray()
        else:
            block.append(b)
            if len(block) == 254:
                out += bytes([255]) + block
                block = bytearray()
    out += bytes([len(block) + 1]) + block
    return bytes(out) + b"\0"


def uncobs(data):
    out, i = bytearray(), 0
    while i < len(data):
        code = data[i]
        if code == 0 or i + code > len(data):
            return None
        out += data[i + 1:i + code]
        i += code
        if code < 255 and i < len(data):
            out.append(0)
    return bytes(out)


def frame(kind, payload=b""):
    body = bytes([ord(kind)]) + bytes(payload)
    return cobs(body + bytes(fletcher(body)))


def waiting_room(name):
    s = bytearray(STATE)
    s[2] = 3                    # rounds
    s[3] = 0                    # the host: seat 0
    s[5] = 0xFF                 # no result
    s[6] = 1                    # seated: seat 0
    s[9] = 1                    # the epoch
    s[10] = 1                   # seat 0's link is up
    s[16], s[17] = 16, 16       # seat 0 at tile (1, 1)
    s[16 + 4], s[16 + 5] = 2, 1     # range, bombs
    s[OFF_NAMES:OFF_NAMES + 8] = name[:8].ljust(8, b"\0")
    for y in range(H):
        for x in range(W):
            edge = x in (0, W - 1) or y in (0, H - 1)
            s[OFF_MAP + y * W + x] = 1 if edge or (x % 2 == 0 and y % 2 == 0) else 0
    return bytes(s)


class Client:
    def __init__(self, sock, log):
        self.sock, self.log = sock, log
        self.sent = self.taken = 0
        self.credit = None
        self.queue = []
        self.state = None
        self.lock = threading.Lock()

    def say(self, text):
        self.log.write(text + "\n")
        self.log.flush()

    def push(self, kind, payload=b""):
        self.queue.append(frame(kind, payload))

    def flush(self):
        while self.queue and self.sent - self.taken + len(self.queue[0]) <= WINDOW:
            f = self.queue.pop(0)
            self.sock.sendall(f)
            self.sent += len(f)

    def send_state(self):
        runs, at = [], 0
        while at < STATE:
            n = min(MAX_PATCH - 2, STATE - at)
            runs.append(bytes([at, n]) + self.state[at:at + n])
            at += n
        for r in runs:
            self.push("Q", r)
        self.push("C", b"\0")
        self.say("sent the state: %d patches and a commit" % len(runs))

    def got(self, f):
        if len(f) < 3 or bytes(fletcher(f[:-2])) != f[-2:]:
            self.say("a bad frame (%d bytes)" % len(f))
            return True
        kind, p = chr(f[0]), f[1:-2]
        if kind == "H":
            ver, table, name = p[0], p[2:10].rstrip(b"\0"), p[10:18].rstrip(b"\0")
            self.say("HELLO version %d table %s name %s" % (ver, table.decode("latin-1"), name.decode("latin-1")))
            if ver != VERSION:
                self.push("E", b"\2")
                return True
            self.state = waiting_room(name)
            self.send_state()
        elif kind == "C":
            self.say("credit %d" % p[0])
            if self.credit is not None:
                self.taken += (p[0] - self.credit) % 256
            else:
                self.taken += p[0]
            self.credit = p[0]
        elif kind == "P":
            self.say("ping")
            self.push("C", b"\0")
        elif kind == "R" and self.state:
            self.send_state()
        elif kind == "T":
            rec = b"blast4\0\0" + b"STAND-IN".ljust(12, b"\0") + bytes([1, 4, 0, 3])
            self.push("T", bytes([0, 1]) + rec)
            self.say("tables listed")
        elif kind == "A":
            self.say("action %d (seq %d)" % (p[1], p[0]))
            self.push("C", bytes([p[0]]))
        elif kind == "B":
            self.say("BYE")
            return False
        return True

    def run(self):
        buf = bytearray()
        self.say("connected")
        try:
            while True:
                self.flush()
                self.sock.settimeout(0.05)
                try:
                    data = self.sock.recv(4096)
                except socket.timeout:
                    continue
                if not data:
                    break
                buf += data
                while b"\0" in buf:
                    i = buf.index(0)
                    enc, buf = bytes(buf[:i]), buf[i + 1:]
                    if not enc:
                        continue
                    if enc.startswith(b"REGISTER"):
                        self.say("REGISTER")
                        enc = enc[8:]
                        if not enc:
                            continue
                    f = uncobs(enc)
                    if f is None:
                        self.say("a bad frame")
                    elif not self.got(f):
                        self.flush()
                        return
        except OSError:
            pass
        finally:
            self.say("closed")
            self.sock.close()


def main():
    port, log = int(sys.argv[1]), open(sys.argv[2], "a")
    srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind(("127.0.0.1", port))
    srv.listen(4)
    while True:
        s, _ = srv.accept()
        threading.Thread(target=Client(s, log).run, daemon=True).start()


if __name__ == "__main__":
    main()
