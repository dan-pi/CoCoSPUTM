#!/usr/bin/env python3
"""Probe a paused XRoar GDB target on localhost."""

import argparse
import socket

PHYSICAL_RAM = 0x10000
FRAME_CONTROL = 0x300000


def receive(sock, count):
    result = bytearray()
    while len(result) < count:
        chunk = sock.recv(count - len(result))
        if not chunk:
            raise EOFError("XRoar closed the debugger connection")
        result.extend(chunk)
    return bytes(result)


def request(sock, command):
    payload = command.encode("ascii")
    sock.sendall(b"$" + payload + b"#" + f"{sum(payload) & 255:02x}".encode())
    if receive(sock, 1) != b"+":
        raise RuntimeError("XRoar rejected the debugger packet")
    if receive(sock, 1) != b"$":
        raise RuntimeError("Invalid debugger reply")
    reply = bytearray()
    while (byte := receive(sock, 1)) != b"#":
        reply.extend(byte)
    if int(receive(sock, 2), 16) != sum(reply) & 255:
        sock.sendall(b"-")
        raise RuntimeError("Invalid debugger reply checksum")
    sock.sendall(b"+")
    return reply.decode("ascii")


def read_memory(sock, address, size, *, limit=0xFFFF):
    if not 0 <= address <= limit or not 0 < size <= limit + 1 - address:
        raise ValueError("Memory read is outside the selected address space")
    data = bytes.fromhex(request(sock, f"m{address:x},{size:x}"))
    if len(data) != size:
        raise RuntimeError(f"Incomplete memory read at {address:04x}")
    return data


def write_memory(sock, address, data, *, limit=0xFFFF):
    if not 0 <= address <= limit or not 0 < len(data) <= limit + 1 - address:
        raise ValueError("Memory write is outside the selected address space")
    reply = request(sock, f"M{address:x},{len(data):x}:{data.hex()}")
    if reply != "OK":
        raise RuntimeError(f"XRoar rejected memory write at {address:04x}: {reply}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", type=int, default=65520)
    parser.add_argument("--check-step", action="store_true")
    parser.add_argument("--scratch", type=lambda value: int(value, 0),
                        help="CPU RAM address to write and restore while paused")
    parser.add_argument("--physical", type=lambda value: int(value, 0),
                        help="read a byte from physical RAM (patched XRoar)")
    parser.add_argument("--frames", type=int, choices=range(1, 256),
                        metavar="1-255", help="run to a GIME frame boundary (patched XRoar)")
    args = parser.parse_args()
    with socket.create_connection(("127.0.0.1", args.port), timeout=5) as sock:
        for command in ("qSupported", "?", "g"):
            print(f"{command}: {request(sock, command)}")
        print(f"reset vector: {read_memory(sock, 0xFFFE, 2).hex()}")
        if args.scratch is not None:
            original = read_memory(sock, args.scratch, 1)
            changed = bytes([original[0] ^ 0xFF])
            try:
                write_memory(sock, args.scratch, changed)
                if read_memory(sock, args.scratch, 1) != changed:
                    raise RuntimeError("Scratch RAM write did not read back")
            finally:
                write_memory(sock, args.scratch, original)
            print("Scratch RAM write verified and restored")
        if args.check_step:
            stop = request(sock, "s")
            if not stop.startswith(("S", "T")):
                raise RuntimeError(f"Unexpected single-step reply: {stop}")
            print(f"single-step stop: {stop}")
        if args.physical is not None:
            address = PHYSICAL_RAM + args.physical
            print(f"physical {args.physical:05x}: "
                  f"{read_memory(sock, address, 1, limit=FRAME_CONTROL - 1).hex()}")
        if args.frames:
            write_memory(sock, FRAME_CONTROL, bytes([args.frames]), limit=FRAME_CONTROL)
            stop = request(sock, "c")
            if stop != "S05":
                raise RuntimeError(f"Unexpected frame stop: {stop}")
            print(f"frame stop after {args.frames} vertical syncs: {stop}")


if __name__ == "__main__":
    main()

