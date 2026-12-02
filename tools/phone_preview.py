#!/usr/bin/env python3
"""Preview the cane's phone page on a laptop, with fake data.

Serves the exact page from firmware/walkassist/phone_page.h and a fake /s status
that walks through the demo: waiting -> calibrating -> steady -> careful ->
stop and rest -> dropped -> fall countdown -> alarm, about 100 s in all.
Buttons work: "I'm OK" cancels the countdown / alarm, Reset starts over.

    python3 tools/phone_preview.py          then open http://localhost:8119
"""

import json
import re
import sys
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlparse

PAGE_H = Path(__file__).resolve().parent.parent / "firmware" / "walkassist" / "phone_page.h"
PORT = int(sys.argv[1]) if len(sys.argv) > 1 else 8119

# (seconds, state, level, score, description)
SCRIPT = [
    (6, 0, 0, 0, "waiting"),
    (14, 1, 0, 0, "calibrating"),
    (4, 2, 0, 0, "baseline ready"),
    (14, 3, 0, 8, "steady"),
    (12, 3, 1, 45, "careful"),
    (12, 3, 2, 75, "stop and rest"),
    (8, 5, 0, 20, "dropped"),
    (15, 7, 0, 20, "fall countdown"),
    (10, 8, 0, 20, "alarm"),
]
EVENTS = {1: "calibrating: keep walking normally", 2: "baseline learned: double tap to accept",
          3: "level: green", 4: "level: amber", 5: "level: red", 6: "let go, then impact: dropped cane -> locator",
          7: "flat and still while gripped: possible fall -> countdown", 8: "not cancelled: FALL ALARM"}

start = time.time()
events = []          # [id, t, text]
last_phase = -1
strike_g, impact_g = 1.8, 2.5


def page():
    src = PAGE_H.read_text()
    m = re.search(r'R"HTML\((.*)\)HTML"', src, re.S)
    return m.group(1).encode()


def status(after):
    global last_phase
    t = time.time() - start
    total = sum(s[0] for s in SCRIPT)
    tt, i = t % total, 0
    while tt >= SCRIPT[i][0]:
        tt -= SCRIPT[i][0]
        i += 1
    dur, st, lv, sc, _ = SCRIPT[i]
    if i != last_phase:
        last_phase = i
        if i in EVENTS:
            events.append([len(events) + 1, round(t, 1), EVENTS[i]])
    wobble = 6 * ((t * 7) % 3 - 1)
    walking = st in (1, 3) and i != 3
    return {
        "st": st, "ss": round(tt, 1), "lv": lv, "sc": max(0, sc + wobble) if st == 3 else 0,
        "wk": int(walking), "n": int(t * 0.9), "sm": 1010 + (lv * 140) if walking else 0,
        "cv": [0.03, 0.09, 0.16][lv], "base": int(st >= 2), "bm": 1000, "bcv": 0.03,
        "cal": int(tt * 0.9) if st == 1 else 0, "tilt": 85 if st in (5, 7, 8) else 4,
        "grip": 420 if st in (1, 3, 7, 8) else 0, "held": int(st in (1, 3, 7, 8)),
        "fat": 0, "stb": 0, "tip": 1, "sg": strike_g, "ig": impact_g, "up": round(t, 1),
        "ev": [e for e in events if e[0] > after],
    }


class Handler(BaseHTTPRequestHandler):
    def do_GET(self):
        global start, strike_g, impact_g, last_phase
        u = urlparse(self.path)
        q = parse_qs(u.query)
        if u.path == "/":
            self.send(200, "text/html; charset=utf-8", page())
        elif u.path == "/s":
            self.send(200, "application/json", json.dumps(status(int(q.get("e", ["0"])[0]))).encode())
        elif u.path == "/c":
            k = q.get("k", [""])[0]
            t = round(time.time() - start, 1)
            if k == "o":
                events.append([len(events) + 1, t, "phone: I'm OK"])
                # jump to "steady"
                start = time.time() - sum(s[0] for s in SCRIPT[:3]) - 1
                last_phase = 3
            elif k in ("x", "r"):
                events.append([len(events) + 1, t, "phone: reset" if k == "x" else "phone: re-calibrate"])
                start, last_phase = time.time(), -1
            elif k in "+-":
                strike_g = round(strike_g + (0.1 if k == "+" else -0.1), 2)
            elif k in "[]":
                impact_g = round(impact_g + (0.25 if k == "]" else -0.25), 2)
            print("command:", k)
            self.send(200, "application/json", b'{"ok":1}')
        else:
            self.send(404, "text/plain", b"not found")

    def send(self, code, ctype, body):
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, *args):
        pass


if __name__ == "__main__":
    print(f"phone page preview: http://localhost:{PORT}  (Ctrl-C to stop)")
    ThreadingHTTPServer(("127.0.0.1", PORT), Handler).serve_forever()
