#!/usr/bin/env python3
# test/udpstall.py PORT PORTFILE AFTER STALL: a UDP relay on 127.0.0.1 in
# front of the TNFS server on 127.0.0.1:PORT, for test/run.sh's FujiNet
# tests: it passes datagrams both ways, then, after the server's AFTER-th
# answer of more than 64 bytes (a read's data, part-way through a disk),
# passes nothing more for STALL seconds (0: never again), as a server that
# stops answering. Its own port goes into PORTFILE.
import select
import socket
import sys
import time

port, portfile, after, stall = int(sys.argv[1]), sys.argv[2], int(sys.argv[3]), float(sys.argv[4])
front = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
front.bind(('127.0.0.1', 0))
back = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
back.bind(('127.0.0.1', 0))
open(portfile, 'w').write(str(front.getsockname()[1]))
client = None
answers = 0
until = None            # stalled until then (inf: for good)
while True:
    ready, _, _ = select.select([front, back], [], [])
    now = time.monotonic()
    stalled = until is not None and now < until
    for s in ready:
        d, a = s.recvfrom(65536)
        if stalled:
            continue
        if s is front:
            client = a
            back.sendto(d, ('127.0.0.1', port))
        elif client:
            front.sendto(d, client)
            if len(d) > 64:
                answers += 1
                if answers == after:
                    until = now + stall if stall > 0 else float('inf')
                    print(f'udpstall: stalled after {answers} answers', flush=True)
