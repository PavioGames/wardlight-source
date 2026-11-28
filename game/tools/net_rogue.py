#!/usr/bin/env python3
"""A host that lies: takes one Wardlight client on 127.0.0.1:<port>, gives
it a small world, then states, events and chunks full of rubbish, as a
host out to crash whoever joins would. test.sh runs a game against it and
checks the game goes on to the end.

Usage: net_rogue.py <port> <state size in bytes>
"""
import os
import random
import socket
import struct
import sys
import time

HELLO, INPUT, WELCOME, REFUSED, CHUNK, EVENTS, STATE = range(1, 8)
SAID = 11  # after CHALLENGE, PROOF and SAY
SAID_SIZE = 4 + 4 + 12 + 24 + 121 + 3  # NetSaid, padded to fours
CHUNKS = 4
ODD_FLOATS = [float("nan"), float("inf"), float("-inf"), 1e30, -1e30, 3.4e38, -0.0, 1e-40, 123456.0, -5.0]
ODD_INTS = [-1, -(2**31), 2**31 - 1, 0x7FFF, 0x10000, -2, 255, 256, 2**30, 9]


def message(kind, payload):
    return struct.pack("<IB", 1 + len(payload), kind) + payload


def runs_of(cells):
    runs = bytearray()
    i = 0
    while i < len(cells):
        n = 1
        while i + n < len(cells) and n < 255 and cells[i + n] == cells[i]:
            n += 1
        runs += bytes((n, cells[i]))
        i += n
    return runs


def chunk(ci, cj, block_at, form_at=None):
    """A whole chunk, run-length encoded: block_at(y) for every cell (x, then y, then z),
    then, with form_at, a form for each the same way."""
    cells = [block_at(y) for _ in range(16) for y in range(48) for _ in range(16)]
    runs = runs_of(cells)
    if form_at:
        runs += runs_of([form_at(y) for _ in range(16) for y in range(48) for _ in range(16)])
    return message(CHUNK, struct.pack("<HH", ci, cj) + bytes(runs))


def whole_state(data):
    """A state message that rewrites every byte."""
    out = bytearray()
    for at in range(0, len(data), 65535):
        part = data[at:at + 65535]
        out += struct.pack("<HH", 0, len(part)) + part
    return message(STATE, bytes(out))


def rubbish(size, kind, rng):
    if kind == 0:
        return b"\xff" * size
    if kind == 1:
        return b"\x7f" * size
    if kind == 2:
        return b"\x80" * size
    if kind == 3:
        return rng.randbytes(size)
    pick = (lambda: struct.pack("<f", rng.choice(ODD_FLOATS))) if kind == 4 else (lambda: struct.pack("<i", rng.choice(ODD_INTS)))
    return b"".join(pick() for _ in range(size // 4)) + b"\0" * (size % 4)


def events(rng):
    out = bytearray()
    for _ in range(24):
        kind = rng.choice([1, 2, 3, 4, 5, 6, 0, 99, -1])
        numbers = [rng.choice(ODD_INTS + list(range(0, 70))) for _ in range(2)]
        floats = [rng.choice(ODD_FLOATS + [0.5, 1.0, 7.0]) for _ in range(6)]
        out += struct.pack("<iii6f", kind, *numbers, *floats)
    return message(EVENTS, bytes(out))


def main():
    port, size = int(sys.argv[1]), int(sys.argv[2])
    rng = random.Random(7)
    server = socket.socket()
    server.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    server.bind(("127.0.0.1", port))
    server.listen(1)
    server.settimeout(60)
    s, _ = server.accept()
    s.settimeout(10)
    hello = b""
    while len(hello) < 5 + 48:
        hello += s.recv(4096)
    s.sendall(message(WELCOME, struct.pack("<iiiiiii", 0, CHUNKS, 3, 0, size, 48, 15)))  # the last: the height and the sea (protocol 13)
    for ci in range(CHUNKS):
        for cj in range(CHUNKS):
            s.sendall(chunk(ci, cj, lambda y: 1 if y < 8 else 0))
    s.setblocking(False)

    def send(data):
        while data:
            try:
                data = data[s.send(data):]
            except BlockingIOError:
                time.sleep(0.005)
            try:  # what the client says piles up otherwise
                while s.recv(65536):
                    pass
            except BlockingIOError:
                pass

    for round_ in range(48):
        send(whole_state(rubbish(size, round_ % 6, rng)))
        send(events(rng))
        # What players 'said': rubbish names, words with no end, places that are no place.
        for _ in range(4):
            send(message(SAID, struct.pack("<ii", rng.choice([0, 3, 7, -1, 8, 99, -5]), rng.choice([0, 1, 2, 3, 4, -1])) +
                         rubbish(SAID_SIZE - 8, 3 + rng.randrange(3), rng)))
        # Every block number a chunk may carry, also those no block has.
        send(chunk(rng.randrange(CHUNKS), rng.randrange(CHUNKS), lambda y: rng.randrange(64) if y < 12 else 0))
        # And every form byte, also those no form has, on blocks and on air.
        send(chunk(rng.randrange(CHUNKS), rng.randrange(CHUNKS), lambda y: 1 if y < 8 else 0, lambda y: rng.randrange(256)))
        time.sleep(0.08)
    send(message(STATE, b"\xff" * 64))  # a state that does not fit: the client leaves, in words
    time.sleep(0.5)
    s.close()
    print("net_rogue.py: said it all")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (ConnectionError, socket.timeout) as e:
        print("net_rogue.py: the client went away early: %r" % e, file=sys.stderr)
        sys.exit(1)
