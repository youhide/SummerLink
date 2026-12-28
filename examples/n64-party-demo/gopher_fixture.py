#!/usr/bin/env python3
"""Four original N64 CPUs via Gopher64's official virtual SC64 TCP bridge.
No physical USB devices, commercial games, external service, or firmware START.
"""
import argparse
import concurrent.futures
import json
import os
from pathlib import Path
import secrets
import socket
import struct
import subprocess
import threading
import time

WIRE = 48
TICKS = 32
PORTS = (2, 0, 3, 1)
EXPECTED = "00000020026603fb000a03e50078000b00c300f5000b01a100d1000a"


def reserve(kind=socket.SOCK_DGRAM):
    s = socket.socket(socket.AF_INET, kind)
    s.bind(("127.0.0.1", 0))
    return s


def private(path, content):
    fd = os.open(path, os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o600)
    with os.fdopen(fd, "w") as f:
        f.write(content)


def exact(s, size):
    data = bytearray()
    while len(data) < size:
        chunk = s.recv(size - len(data))
        if not chunk:
            raise RuntimeError("virtual SC64 disconnected")
        data.extend(chunk)
    return bytes(data)


def packet(session, port, kind, tick, payload):
    if len(payload) > 28:
        raise ValueError("virtual packet too long")
    return (b"SLP4" + bytes([kind, port, 15, 0]) + struct.pack(">QI", session, tick)
            + payload.ljust(28, b"\0"))


def read_packet(s, session, port):
    while True:
        kind, size = struct.unpack(">II", exact(s, 8))
        if size > WIRE:
            raise RuntimeError("virtual USB oversized packet")
        data = exact(s, size)
        if kind == 5 and size == 4:  # documented libdragon heartbeat
            continue
        if kind != 2 or size != WIRE:
            raise RuntimeError("virtual USB wrong data type")
        if (data[:4] != b"SLP4" or data[5:8] != bytes([port, 15, 0])
                or int.from_bytes(data[8:16], "big") != session):
            raise RuntimeError("virtual USB wrong session or port")
        return data[4], int.from_bytes(data[16:20], "big"), data[20:]


def write_packet(s, data):
    s.sendall(struct.pack(">II", 2, len(data)) + data)


def proxy(link, hub, peer, role, stop):
    link.settimeout(.025)
    count = [0, 0]
    delay = [None, None]
    lost = duplicate = reordered = 0
    while not stop.is_set():
        try:
            data, source = link.recvfrom(512)
        except socket.timeout:
            continue
        if source == hub:
            direction, target = 0, peer
        elif source == peer:
            direction, target = 1, hub
        else:
            continue
        count[direction] += 1
        k = count[direction] + role
        if k % 11 == 1:
            lost += 1
            continue
        if k % 7 == 2 and delay[direction] is None:
            delay[direction] = data
            continue
        link.sendto(data, target)
        if delay[direction] is not None:
            link.sendto(delay[direction], target)
            delay[direction] = None
            reordered += 1
        if k % 5 == 3:
            link.sendto(data, target)
            duplicate += 1
    return lost, duplicate, reordered


def bridge(conn, initial, peer, session, port, portable):
    offer = initial
    for tick in range(1, TICKS + 1):
        # The immutable offer first comes from the real N64 CPU.
        kind, number, payload = offer
        if kind != 1 or number != tick or payload[4:] != bytes(24):
            raise RuntimeError("native offer ordering")
        local = payload[:4]
        peer.stdin.write(f"offer {tick} {local.hex()}\n")
        peer.stdin.flush()
        line = peer.stdout.readline().strip().split(" ")
        if len(line) != 3 or line[:2] != ["bundle", str(tick)]:
            raise RuntimeError("network bundle missing")
        vector = bytes.fromhex(line[2])
        if len(vector) != 16 or vector[4*port:4*port+4] != local:
            raise RuntimeError("own native input missing")
        write_packet(conn, packet(session, port, 2, tick, vector))
        while True:
            kind, number, payload = read_packet(conn, session, port)
            if kind == 1 and number == tick and payload == local.ljust(28, b"\0"):
                continue
            if kind != 3 or number != tick:
                raise RuntimeError("native state receipt missing")
            break
        peer.stdin.write(f"applied {tick} {payload.hex()}\n")
        peer.stdin.flush()
        if tick < TICKS:
            offer = read_packet(conn, session, port)
    final = payload
    if peer.stdout.readline() != "done\n":
        raise RuntimeError("authenticated network terminal missing")
    write_packet(conn, packet(session, port, 4, TICKS, b""))
    if read_packet(conn, session, port) != (5, TICKS, final):
        raise RuntimeError("native terminal missing")
    if portable:
        peer.stdin.write(f"terminal {TICKS} {final.hex()}\n");peer.stdin.flush()
    return final.hex()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("gopher", type=Path)
    parser.add_argument("peer", type=Path)
    parser.add_argument("rom_dir", type=Path)
    parser.add_argument("session", type=lambda s: int(s, 16))
    parser.add_argument("output", type=Path)
    parser.add_argument("--encrypted", action="store_true")
    parser.add_argument("--portable-peer",type=Path)
    args = parser.parse_args()
    gopher, peer_bin, rom_dir, out = (p.resolve() for p in
                                      (args.gopher, args.peer, args.rom_dir, args.output))
    if args.portable_peer and not args.encrypted:raise ValueError("portable peer requires explicit encrypted mode")
    if not 0 < args.session < 2**64:
        raise ValueError("nonzero session required")
    out.mkdir(mode=0o700)
    seed = out / "seed"
    seed.mkdir(mode=0o700)
    # Generate a fresh official default config, not a user profile.
    env0 = dict(os.environ, XDG_CONFIG_HOME=str(seed), XDG_CACHE_HOME=str(seed),
                XDG_DATA_HOME=str(seed))
    subprocess.run([gopher, "--clear-input-bindings"], env=env0, check=True)
    config = json.loads((seed / "gopher64/config.json").read_text())
    config["emulation"]["usb"] = True
    keys = [secrets.token_hex(32) for _ in PORTS]
    udp = [reserve() for _ in range(5)]
    addresses = [s.getsockname() for s in udp]
    links = [reserve() for _ in PORTS]
    proxy_addresses = [s.getsockname() for s in links]
    tcp = [reserve(socket.SOCK_STREAM) for _ in PORTS]
    tcp_addresses = [s.getsockname() for s in tcp]
    profile="SLP2" if args.encrypted else "SLP1"
    rows = [f"{profile} {args.session:016x} {TICKS}"]
    children, sockets, logs = [], [], []
    stop = threading.Event()

    def endpoint(a):
        return f"{a[0]}:{a[1]}"

    def spawn(cmd, **kw):
        p = subprocess.Popen([str(x) for x in cmd], **kw)
        children.append(p)
        return p

    def log(name):
        f = (out / name).open("w")
        logs.append(f)
        return f

    try:
        for role, port in enumerate(PORTS):
            rows.append(f"{endpoint(proxy_addresses[role])} {port} {keys[role]}")
            private(out / f"role{role}.local",
                    f"{profile} {args.session:016x} {TICKS} {role} {port} 0f {keys[role]}\n")
            r = out / f"emu{role}"
            (r / "config/gopher64").mkdir(parents=True, mode=0o700)
            private(r / "config/gopher64/config.json", json.dumps(config))
            env = dict(os.environ, XDG_CONFIG_HOME=str(r / "config"),
                       XDG_CACHE_HOME=str(r / "cache"), XDG_DATA_HOME=str(r / "data"),
                       SDL_AUDIODRIVER="dummy", SDL_VIDEODRIVER="offscreen",
                       LP_NUM_THREADS="1", GOPHER64_USB_BIND=endpoint(tcp_addresses[role]))
            tcp[role].close()
            f = log(f"emu{role}.log")
            spawn(["stdbuf", "-oL", gopher, rom_dir / f"usb{port}.z64"], env=env, stdout=f, stderr=f)
        private(out / "host.local", "\n".join(rows) + "\n")
        initial = []
        deadline = time.monotonic() + 20
        for role, port in enumerate(PORTS):
            while True:
                try:
                    conn = socket.create_connection(tcp_addresses[role], .25)
                    break
                except OSError:
                    if time.monotonic() > deadline or children[role].poll() is not None:
                        raise RuntimeError("virtual USB boot failed")
                    time.sleep(.05)
            sockets.append(conn)
            conn.settimeout(10)
            initial.append(read_packet(conn, args.session, port))
        # All actual ROMs have offered the first sample before opening the
        # UDP room. The official virtual USB endpoints remain loopback.
        for s in udp:
            s.close()
        with concurrent.futures.ThreadPoolExecutor(max_workers=8) as pool:
            faults = [pool.submit(proxy, link, addresses[0], addresses[r+1], r, stop)
                      for r, link in enumerate(links)]
            try:
                hlog = log("host.log")
                host = spawn([peer_bin, "host-encrypted" if args.encrypted else "host", endpoint(addresses[0]), out / "host.local"],
                             stdout=hlog, stderr=hlog)
                time.sleep(.1)
                peers = []
                for r in range(4):
                    if args.portable_peer:
                        argv=[args.portable_peer.resolve(),out/f"role{r}.local",addresses[r+1][1],proxy_addresses[r][1]]
                    else:
                        argv=[peer_bin,"native-peer-encrypted" if args.encrypted else "native-peer",endpoint(addresses[r+1]),endpoint(proxy_addresses[r]),out/f"role{r}.local"]
                    peers.append(spawn(argv,stdin=subprocess.PIPE,stdout=subprocess.PIPE,
                                       stderr=log(f"peer{r}.log"),text=True,bufsize=1))
                runs = [pool.submit(bridge, sockets[r], initial[r], peers[r], args.session, p,bool(args.portable_peer))
                        for r, p in enumerate(PORTS)]
                results = [f.result(timeout=60) for f in runs]
                if results != [EXPECTED]*4:
                    raise RuntimeError("native state mismatch")
                if host.wait(timeout=10) or any(p.wait(timeout=10) for p in peers):
                    raise RuntimeError("network terminal failed")
            finally:
                stop.set()
                for c in sockets:
                    c.close()
                for child in children[4:]:
                    if child.poll() is None:
                        child.kill()
            stats = [f.result(timeout=5) for f in faults]
        # Emulator-side ISViewer receipt confirms all four actual CPU outcomes.
        deadline = time.monotonic()+3
        for r,p in enumerate(PORTS):
            marker = f"SLP1 N64 USB PORT {p} TICKS 32 STATE {EXPECTED}"
            while marker not in (out / f"emu{r}.log").read_text(errors="replace"):
                if time.monotonic()>deadline:
                    raise RuntimeError("native terminal trace missing")
                time.sleep(.05)
        print(f"{profile}: Four actual independent N64 CPUs: 32 native receipts each; state {results[0]}")
        print("UDP drop/duplicate/reorder totals:", tuple(map(sum,zip(*stats))))
    finally:
        stop.set()
        for c in sockets:
            c.close()
        for s in udp + links + tcp:
            s.close()
        for p in children:
            if p.poll() is None:
                p.terminate()
            try:
                p.wait(timeout=2)
            except subprocess.TimeoutExpired:
                p.kill()
                p.wait()
        for f in logs:
            f.close()


if __name__ == "__main__":
    main()
