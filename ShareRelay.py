#!/usr/bin/env python3
"""Opt-in ShareFS helper for a second computer on the Pi's trusted LAN.
SPDX-License-Identifier: GPL-2.0-or-later
"""
import argparse
import ipaddress
import select
import socket
import struct
import sys
import time
from contextlib import ExitStack

PORTS = (32770, 32771, 49171)
LINK = 49280
MESSAGE = struct.Struct("!4sIHH")
MAGIC = b"SFS1"
PING = MESSAGE.pack(MAGIC, 0, 0, 0)
BROADCAST = 0xffffffff
PRIVATE = tuple(map(ipaddress.ip_network, ("10.0.0.0/8", "172.16.0.0/12", "192.168.0.0/16")))


class Relay:
    def __init__(self, interface, pi):
        self.local, self.net = interface.ip, interface.network
        self.pi = pi
        if self.net.prefixlen > 30 or not self.neighbour(pi) or self.local in (
                self.net.network_address, self.net.broadcast_address):
            raise ValueError("Use two different addresses on the same LAN and the correct prefix length")
        self.alive = 0
        self.sockets = {}
        self.second = 0
        self.counts = [0] * 4

    def neighbour(self, ip):
        return ip in self.net and ip not in (
            self.net.network_address, self.net.broadcast_address, self.local)

    def allow(self, incoming, broadcast):
        second = int(time.monotonic())
        if second != self.second:
            self.second, self.counts = second, [0] * 4
        i = 2 * int(incoming) + int(broadcast)
        self.counts[i] += 1
        return self.counts[i] <= (100 if broadcast else 20000)

    def open(self, stack):
        # No address reuse. If any service is already running, unwind all four.
        for port in (LINK, *PORTS):
            sock = stack.enter_context(socket.socket(socket.AF_INET, socket.SOCK_DGRAM))
            if hasattr(socket, "SO_EXCLUSIVEADDRUSE"):
                sock.setsockopt(socket.SOL_SOCKET, socket.SO_EXCLUSIVEADDRUSE, 1)
            sock.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 262144)
            if port != LINK:
                sock.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
            sock.bind((str(self.local) if port == LINK else "", port))
            if port == LINK:
                # Let the IP stack accept packets only from this Pi and port.
                sock.connect((str(self.pi), LINK))
            sock.setblocking(False)
            self.sockets[port] = sock

    def from_pi(self, packet):
        if packet == PING:
            if time.monotonic() > self.alive:
                print("RPCEmu connected from", self.pi, flush=True)
            self.alive = time.monotonic() + 11
            self.sockets[LINK].send(PING)
            return
        if len(packet) <= MESSAGE.size or time.monotonic() > self.alive:
            return
        magic, addr, sport, dport = MESSAGE.unpack_from(packet)
        if magic != MAGIC or sport not in PORTS or dport not in PORTS:
            return
        broad = addr == BROADCAST
        target = self.net.broadcast_address if broad else ipaddress.IPv4Address(addr)
        if (not broad and not self.neighbour(target)) or not self.allow(False, broad):
            return
        self.sockets[sport].sendto(packet[MESSAGE.size:], (str(target), dport))

    def from_lan(self, data, sender, port):
        address, source = sender
        if time.monotonic() > self.alive or not data or len(data) > 65507 - MESSAGE.size:
            return
        src = ipaddress.IPv4Address(address)
        if source not in PORTS or not self.neighbour(src) or not self.allow(True, port == 32770):
            return
        self.sockets[LINK].send(MESSAGE.pack(MAGIC, int(src), source, port) + data)

    def step(self, timeout=0.5):
        ready = select.select(list(self.sockets.values()), [], [], timeout)[0]
        for port, sock in self.sockets.items():
            if sock not in ready:
                continue
            try:
                packet, sender = sock.recvfrom(65535)
                if port == LINK:
                    self.from_pi(packet)
                else:
                    self.from_lan(packet, sender, port)
            except (BlockingIOError, ConnectionResetError, ConnectionRefusedError):
                continue


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("lan", nargs="?", help="This computer's private IPv4 address/prefix, e.g. 192.168.1.50/24")
    p.add_argument("pi", nargs="?", help="Pi host IPv4 address, e.g. 192.168.1.40")
    args = p.parse_args()
    if not args.lan:
        args.lan = input("This computer's LAN IPv4 address/prefix (example 192.168.1.50/24) > ").strip()
    if not args.pi:
        args.pi = input("Pi host IPv4 address (example 192.168.1.40) > ").strip()
    interface = ipaddress.IPv4Interface(args.lan)
    if not any(interface.network.subnet_of(net) for net in PRIVATE):
        raise ValueError("Select a private IPv4 LAN. Do not expose the relay to the Internet.")
    relay = Relay(interface, ipaddress.IPv4Address(args.pi))
    with ExitStack() as stack:
        relay.open(stack)
        print("Use only on a trusted LAN. Access traffic is unencrypted.")
        print("Select NAT + ShareFS and set Relay IP to", relay.local)
        print("Waiting for", relay.pi, "on UDP", LINK, "  Ctrl+C stops the relay.", flush=True)
        while True:
            relay.step()


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        pass
    except (OSError, ValueError, EOFError) as exc:
        sys.exit("ShareFS relay stopped. " + str(exc))
