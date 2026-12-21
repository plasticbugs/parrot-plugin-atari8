"""test/wifi/tnfsserv.py DIR PORTFILE -- a read-only TNFS server for the
kit's tests, on 127.0.0.1 at a free UDP port, which it writes to PORTFILE
once it is listening. test/run.sh's fujinet test serves DIR with it to the
adapter's model (test/wifi), for cvnet_stat() and tnfs:// fetches.

The TNFSServer class is Parrot Wi-Fi's (the parrot-wifi repository,
tests/fujiserv.py, v020 ea65737; MIT, model/LICENSE), as it is there:
written from the TNFS protocol document (spectranet's tnfs-protocol.md),
MOUNT, UMOUNT, STAT, OPEN, READ and CLOSE.
"""
import os
import socket
import struct
import sys
import threading


class TNFSServer:
    """Read-only, one directory. lose_every: drop every Nth datagram in."""

    def __init__(self, root, port=0, lose_every=0):
        self.root = os.path.abspath(root)
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.sock.bind(("127.0.0.1", port))
        self.port = self.sock.getsockname()[1]
        self.lose_every = lose_every
        self.count = 0
        self.sessions = {}          # sid -> {"files": {fd: file}, "last": (seq, reply)}
        self.next_sid = 0x1234
        self.reads = self.dups = self.mounts = self.umounts = 0

    def start(self):
        threading.Thread(target=self.run, daemon=True).start()
        return self

    def path(self, p):
        full = os.path.abspath(os.path.join(self.root, p.lstrip("/")))
        return full if full.startswith(self.root) else None

    def run(self):
        while True:
            d, addr = self.sock.recvfrom(2048)
            self.count += 1
            if self.lose_every and self.count % self.lose_every == 0:
                continue
            if len(d) < 4:
                continue
            sid, seq, cmd = struct.unpack("<HBB", d[:4])
            s = self.sessions.get(sid)
            if s and s["last"] and s["last"][0] == seq and s["last"][1] == cmd:
                self.dups += 1
                self.sock.sendto(s["last"][2], addr)
                continue
            reply = self.answer(sid, seq, cmd, d[4:])
            if reply is None:
                continue
            s = self.sessions.get(struct.unpack("<H", reply[:2])[0])
            if s is not None:
                s["last"] = (seq, cmd, reply)
            self.sock.sendto(reply, addr)

    def answer(self, sid, seq, cmd, b):
        def r(status, data=b"", to=sid):
            return struct.pack("<HBBB", to, seq, cmd, status) + data
        if cmd == 0x00:                                     # MOUNT
            self.mounts += 1
            sid = self.next_sid
            self.next_sid += 1
            self.sessions[sid] = {"files": {}, "last": None}
            return r(0, struct.pack("<BBH", 2, 1, 1000), to=sid)
        s = self.sessions.get(sid)
        if s is None:
            return r(0x1F)                                  # EBADSESSION
        if cmd == 0x01:                                     # UMOUNT
            self.umounts += 1
            for f in s["files"].values():
                f.close()
            out = r(0)
            del self.sessions[sid]
            return out
        if cmd == 0x24:                                     # STAT
            p = self.path(b.split(b"\0")[0].decode("latin-1"))
            if not p or not os.path.exists(p):
                return r(0x02)
            st = os.stat(p)
            mode = 0x41ED if os.path.isdir(p) else 0x81A4
            return r(0, struct.pack("<HHHIIII", mode, 0, 0, st.st_size, int(st.st_atime),
                                    int(st.st_mtime), int(st.st_ctime)) + b"\0\0")
        if cmd == 0x29:                                     # OPEN
            flags, mode = struct.unpack("<HH", b[:4])
            p = self.path(b[4:].split(b"\0")[0].decode("latin-1"))
            if not p or not os.path.isfile(p):
                return r(0x02)
            if flags & 0x0002:
                return r(0x0D)                              # read-only here
            fd = 1
            while fd in s["files"]:
                fd += 1
            s["files"][fd] = open(p, "rb")
            return r(0, bytes([fd]))
        if cmd == 0x21:                                     # READ
            fd, n = struct.unpack("<BH", b[:3])
            f = s["files"].get(fd)
            if not f:
                return r(0x09)                              # EBADF
            data = f.read(min(n, 512))
            if not data:
                return r(0x21)                              # EOF
            self.reads += 1
            return r(0, struct.pack("<H", len(data)) + data)
        if cmd == 0x23:                                     # CLOSE
            f = s["files"].pop(b[0], None)
            if f:
                f.close()
            return r(0 if f else 0x09)
        return r(0x16)                                      # ENOSYS


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    t = TNFSServer(sys.argv[1])
    with open(sys.argv[2] + ".new", "w") as f:
        f.write(str(t.port))
    os.replace(sys.argv[2] + ".new", sys.argv[2])
    t.run()
