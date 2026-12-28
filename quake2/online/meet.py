#!/usr/bin/env python3
"""The meeting point for Quake II and Kingpin in the internet: which games are open, and hands their
routers a hint when somebody wants to join. Needs Python 3.8 or later and nothing else.

    python3 meet.py [--port 27900] [--http 8080]

It speaks what id Software's list of games spoke (heartbeat, query, servers), so servers and programs for
Quake II of other people can use it, too. More in README.md. GPL-2.0-or-later.
"""
import argparse
import html
import ipaddress
import json
import re
import selectors
import socket
import struct
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

MARK = b"\xff\xff\xff\xff"
GAMES = {"34": "Quake II", "1036": "Kingpin"}
FORGET = 330            # seconds; the original programs report every 300
QUICK = 70              # ours every 20
MOST = 500              # games
MOST_OF_ONE = 16        # from one address
PER_SECOND, BURST = 40, 120         # packets from one address


class Game:
    def __init__(self):
        self.seen = self.asked = self.first = 0.0
        self.shown = self.quick = False
        self.info, self.players = {}, []


class Meet:
    def __init__(self, send, clock=time.monotonic):
        self.send, self.clock = send, clock
        self.games, self.budget = {}, {}
        self.lock = threading.Lock()

    def allowed(self, ip):
        now = self.clock()
        left, last = self.budget.get(ip, (BURST, now))
        left = min(BURST, left + (now - last) * PER_SECOND) - 1
        self.budget[ip] = (max(left, 0), now)
        return left >= 0

    def tidy(self):
        now = self.clock()
        with self.lock:
            for a in [a for a, g in self.games.items() if now - g.seen > (QUICK if g.quick else FORGET)]:
                del self.games[a]
            for ip in [ip for ip, (_, last) in self.budget.items() if now - last > 60]:
                del self.budget[ip]

    @staticmethod
    def status(text):
        """(settings, players) of "\\\\key\\\\value...", one line for each player"""
        lines = text.split("\n")
        parts = lines[0].split("\\")[1:]
        info = {k.lower()[:32]: v[:64] for k, v in zip(parts[::2], parts[1::2])}
        players = [m.group(3)[:32] for line in lines[1:65] if (m := re.match(r'(-?\d+) (\d+) "(.*)"', line))]
        return info, players

    def listed(self, protocol):
        return [a for a, g in self.games.items() if g.shown and g.info.get("protocol") == protocol]

    def packet(self, data, who):
        if not self.allowed(who[0]):
            return
        body = data[4:] if data.startswith(MARK) else data
        text = body[:4000].decode("latin-1").replace("\0", "")
        line, _, rest = text.partition("\n")
        word, _, more = line.strip().partition(" ")
        with self.lock:
            self.handle(word, more.strip(), rest, who)

    def handle(self, word, more, rest, who):
        now = self.clock()
        game = self.games.get(who)
        if word == "heartbeat":
            if not game:
                if len(self.games) >= MOST or sum(a[0] == who[0] for a in self.games) >= MOST_OF_ONE:
                    return
                game = self.games[who] = Game()
                game.first = now
            game.quick = game.quick or 0 < now - game.seen < 60 and game.seen > 0
            game.seen = now
            if game.shown and rest.startswith("\\"):
                info, players = self.status(rest)
                if info.get("protocol") == game.info.get("protocol"):
                    game.info, game.players = info, players
            if not game.shown or now - game.asked > 240:        # it must answer under the address it says to have
                game.asked = now
                self.send(MARK + b"status\n", who)
            self.send(MARK + b"known\n", who)
        elif word == "print" and game and now - game.asked < 10:
            info, players = self.status(rest)
            if info.get("protocol", "").isdigit():
                game.info, game.players, game.shown, game.seen = info, players, True, now
        elif word == "shutdown" and game:
            del self.games[who]
        elif word == "ping":
            self.send(MARK + b"ack", who)
        elif word in ("query", "getservers"):
            protocol = (re.findall(r"\d+", more) or ["34"])[0]
            found = b"".join(ipaddress.IPv4Address(a[0]).packed + struct.pack(">H", a[1]) for a in self.listed(protocol))
            for at in range(0, max(len(found), 1), 1200):
                self.send(MARK + b"servers " + found[at:at + 1200], who)
        elif word == "punch":
            m = re.fullmatch(r"(\d+\.\d+\.\d+\.\d+):(\d+)", more)
            target = m and self.games.get((m.group(1), int(m.group(2))))
            if target and target.shown:             # only games that asked to be found
                self.send(MARK + f"punch {who[0]}:{who[1]}\n".encode(), (m.group(1), int(m.group(2))))

    def table(self):
        with self.lock:
            return [{"address": f"{a[0]}:{a[1]}", "game": GAMES.get(g.info.get("protocol"), "?"), "name": g.info.get("hostname", ""),
                     "map": g.info.get("mapname", ""), "players": g.players, "most": g.info.get("maxclients", "")}
                    for a, g in self.games.items() if g.shown]


def page(rows):
    lines = "".join("<tr>" + "".join(f"<td>{html.escape(str(c))}</td>" for c in
                    (r["game"], r["name"], r["map"], f"{len(r['players'])}/{r['most']}", ", ".join(r["players"]), r["address"])) + "</tr>"
                    for r in rows)
    return ("<!DOCTYPE html><html lang=en><meta charset=utf-8><meta name=viewport content='width=device-width'><meta http-equiv=refresh content=30>"
            "<title>Open games</title><style>body{font:16px sans-serif;margin:2em;background:#111;color:#ddd}td,th{padding:.4em .8em;"
            "text-align:left;border-bottom:1px solid #444}</style><h1>Open games</h1>"
            + (f"<table><tr><th>Game<th>Name<th>Level<th>Players<th>Who<th>Address</tr>{lines}</table>" if rows else "<p>Nobody plays at the moment.</p>"))


def web(meet, port):
    class Handler(BaseHTTPRequestHandler):
        def do_GET(self):
            as_json = self.path.split("?")[0] == "/games.json"
            data = (json.dumps(meet.table()) if as_json else page(meet.table())).encode()
            self.send_response(200)
            self.send_header("Content-Type", "application/json" if as_json else "text/html; charset=utf-8")
            self.send_header("Content-Length", str(len(data)))
            self.end_headers()
            self.wfile.write(data)

        def log_message(self, *args):
            pass
    server = ThreadingHTTPServer(("", port), Handler)
    threading.Thread(target=server.serve_forever, daemon=True).start()


def main():
    p = argparse.ArgumentParser(description="Meeting point for Quake II and Kingpin")
    p.add_argument("--port", type=int, default=27900, help="UDP (27900)")
    p.add_argument("--http", type=int, default=0, help="also a page with the open games at this TCP port")
    a = p.parse_args()
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.bind(("", a.port))
    sock.setblocking(False)

    def send(data, to):
        try:
            sock.sendto(data, to)
        except OSError:
            pass
    meet = Meet(send)
    if a.http:
        web(meet, a.http)
    print(f"meeting point at UDP port {a.port}" + (f", page at port {a.http}" if a.http else ""), flush=True)
    wait = selectors.DefaultSelector()
    wait.register(sock, selectors.EVENT_READ)
    tidied = 0.0
    while True:
        if wait.select(5):
            for _ in range(200):
                try:
                    data, who = sock.recvfrom(8192)
                except BlockingIOError:
                    break
                except OSError:
                    continue
                meet.packet(data, who)
        if time.monotonic() - tidied > 5:
            tidied = time.monotonic()
            meet.tidy()


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        pass
