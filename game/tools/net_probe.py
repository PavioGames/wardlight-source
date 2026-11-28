#!/usr/bin/env python3
"""Says things no client of ours says to a Wardlight host on 127.0.0.1:<port>
and checks it lets each connection go (and keeps running): test.sh uses it.

Usage: net_probe.py <port>
"""
import os
import socket
import struct
import sys
import time


def let_go(port, data, wait=3.0):
    """1 if the host closes the connection after data (or refuses it in words, then closes)."""
    s = socket.create_connection(("127.0.0.1", port), timeout=5)
    s.sendall(data)
    s.settimeout(wait)
    try:
        while True:
            if s.recv(4096) == b"":
                return True
    except (socket.timeout, ConnectionError) as e:
        return isinstance(e, ConnectionError)
    finally:
        s.close()


def main():
    port = int(sys.argv[1])
    hello = struct.pack("<IIIiQ", 0x544E4C57, 1, 12345, 0, 7) + b"x" * 24
    cases = {
        "a length no message has": b"\xff" * 64,
        "an empty message": struct.pack("<I", 0),
        "input before any hello": struct.pack("<IB", 1, 2),
        "a hello cut short": struct.pack("<IB", 5, 1) + b"abcd",
        "a hello from another build": struct.pack("<IB", 1 + len(hello), 1) + hello,
        "a message of a kind only hosts send": struct.pack("<IB", 1, 7),
    }
    failed = [name for name, data in cases.items() if not let_go(port, data)]
    for _ in range(40):  # and plain noise, cut off mid-way
        s = socket.create_connection(("127.0.0.1", port), timeout=5)
        s.sendall(os.urandom(300))
        s.close()
    time.sleep(0.3)
    if not let_go(port, b"\xff" * 8):  # still there, still answering
        failed.append("after the noise")
    for name in failed:
        print("net_probe.py: the host kept the connection after " + name, file=sys.stderr)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
