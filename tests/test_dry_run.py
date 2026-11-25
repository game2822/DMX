#!/usr/bin/env python3
"""Smoke-test ArtPoll discovery and ArtDMX reception without USB hardware."""

import socket
import struct
import subprocess
import time


def main():
    server = subprocess.Popen(
        ["./siudi-artnet", "--dry-run", "--bind", "127.0.0.2"],
        stdout=subprocess.DEVNULL,
        stderr=subprocess.PIPE,
        text=True,
    )
    client = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    client.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    client.bind(("127.0.0.1", 6454))
    client.settimeout(2)

    try:
        time.sleep(0.1)
        art_poll = (
            b"Art-Net\0"
            + struct.pack("<H", 0x2000)
            + bytes((0, 14, 0, 0))
        )
        client.sendto(art_poll, ("127.0.0.2", 6454))
        reply, _ = client.recvfrom(512)
        assert reply[:8] == b"Art-Net\0"
        assert reply[8:10] == struct.pack("<H", 0x2100)
        assert len(reply) == 239

        dmx = bytes((0x55,)) * 512
        art_dmx = (
            b"Art-Net\0"
            + struct.pack("<H", 0x5000)
            + bytes((0, 14, 1, 0, 0, 0))
            + struct.pack(">H", len(dmx))
            + dmx
        )
        client.sendto(art_dmx, ("127.0.0.2", 6454))
        time.sleep(0.1)
        server.terminate()
        output = server.communicate(timeout=2)[1]
        assert "Replied to ArtPoll" in output
        assert "Receiving ArtDMX for Net=0 SubUni=0" in output
        print("ArtPoll discovery and ArtDMX reception: OK")
    finally:
        client.close()
        if server.poll() is None:
            server.kill()
            server.wait()


if __name__ == "__main__":
    main()
