#!/usr/bin/env python3
"""Generate docs/circuit.svg: breadboard wiring for the WALKASSIST box.

Usage:
    python3 tools/gen_circuit.py docs/circuit.svg

The layout matches the build: Nano 33 IoT across a mini breadboard (pins in the
4th and 9th holes of each row, USB at the top), rows 1-15 = Nano pins; the top row
(row 0) and the bottom row (row 16) are free.
Top row right half = 3V3 strip; row 16 left half = FSR junction (A0).
"""
import sys

P = 26                      # hole pitch in px (2.54 mm)
X0, Y0 = 520, 230           # hole (a, row 1)
COL = {c: X0 + i * P for c, i in zip("abcdefghij", [0, 1, 2, 3, 4, 7, 8, 9, 10, 11])}
def X(c): return COL[c]
def Y(r): return Y0 + (r - 1) * P

LEFT = ["D13", "3V3", "AREF", "A0", "A1", "A2", "A3", "A4", "A5", "A6", "A7", "+5V", "RST", "GND", "VIN"]
RIGHT = ["D12", "D11", "D10", "D9", "D8", "D7", "D6", "D5", "D4", "D3", "D2", "GND", "RST", "RX0", "TX1"]
USED = {"3V3", "A0", "A4", "A5", "GND", "VIN", "D9", "D6", "D5", "D4"}

C3V3, C9V, CGND = "#d93025", "#e8710a", "#1f2937"
CSDA, CSCL, CSIG, COUT = "#2563eb", "#16a34a", "#ca8a04", "#7c3aed"

out = []
def add(s): out.append(s)
def wire(pts, color, w=3, dash=None):
    d = " ".join(f"{x},{y}" for x, y in pts)
    extra = f' stroke-dasharray="{dash}"' if dash else ""
    add(f'<polyline points="{d}" fill="none" stroke="{color}" stroke-width="{w}" '
        f'stroke-linejoin="round" stroke-linecap="round"{extra}/>')
def end(c, r, color):       # wire end plugged into a hole
    add(f'<circle cx="{X(c)}" cy="{Y(r)}" r="5.5" fill="{color}" stroke="#ffffff" stroke-width="1.5"/>')
def text(x, y, s, size=13, anchor="start", weight="normal", color="#1f2937"):
    add(f'<text x="{x}" y="{y}" font-size="{size}" text-anchor="{anchor}" font-weight="{weight}" fill="{color}">{s}</text>')
def resistor_h(x1, x2, y, color):
    add(f'<rect x="{x1}" y="{y - 7}" width="{x2 - x1}" height="14" rx="3" fill="#f5e6c8" stroke="{color}" stroke-width="2"/>')
def resistor_v(x, y1, y2, color):
    add(f'<rect x="{x - 7}" y="{y1}" width="14" height="{y2 - y1}" rx="3" fill="#f5e6c8" stroke="{color}" stroke-width="2"/>')

W, H = 1300, 930
add(f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {W} {H}" width="{W}" height="{H}" '
    f'font-family="Helvetica, Arial, sans-serif">')
add(f'<rect width="{W}" height="{H}" fill="#ffffff"/>')
text(40, 44, "WALKASSIST wiring: Nano 33 IoT on a mini breadboard", 24, weight="bold", color="#0f172a")
text(40, 68, "Each Nano pin's row: 3 free holes on the left, 2 on the right. Free rows: top row (right half = 3V3 strip) "
     "and bottom row 16 (left half = FSR junction).", 14, color="#475569")
text(40, 88, "Check the pin names printed on your Nano match. Everything runs at 3.3 V; the 9 V battery goes only to VIN. "
     "Dashed = soldered off the breadboard.", 14, color="#475569")

# ---------------------------------------------------------------- breadboard
add(f'<rect x="{X("a") - 24}" y="{Y(0) - 24}" width="{X("j") - X("a") + 48}" height="{Y(16) - Y(0) + 48}" '
    f'rx="8" fill="#f4f4f2" stroke="#9ca3af" stroke-width="2"/>')
mid = (X("e") + X("f")) / 2
add(f'<rect x="{mid - 10}" y="{Y(0) - 24}" width="20" height="{Y(16) - Y(0) + 48}" fill="#e5e7eb"/>')
for r in range(0, 17):
    for c in "abcdefghij":
        add(f'<rect x="{X(c) - 4}" y="{Y(r) - 4}" width="8" height="8" rx="1.5" fill="#cbd5e1"/>')
add(f'<rect x="{X("a") - 14}" y="{Y(16) - 12}" width="{X("e") - X("a") + 28}" height="24" rx="5" '
    f'fill="none" stroke="{CSIG}" stroke-width="1.5" stroke-dasharray="4 3"/>')
for row, half, col in [(16, "fj", "#9ca3af"), (0, "ae", "#9ca3af"), (0, "fj", C3V3)]:
    a, b = half
    add(f'<rect x="{X(a) - 14}" y="{Y(row) - 12}" width="{X(b) - X(a) + 28}" height="24" rx="5" '
        f'fill="none" stroke="{col}" stroke-width="1.5" stroke-dasharray="4 3"/>')

# ---------------------------------------------------------------- Nano
nx1, nx2 = X("d") - 14, X("h") + 14
ny1, ny2 = Y(1) - 14, Y(15) + 14
add(f'<rect x="{nx1}" y="{ny1}" width="{nx2 - nx1}" height="{ny2 - ny1}" rx="6" fill="#1e3a8a" stroke="#0f172a" stroke-width="2"/>')
ux = (nx1 + nx2) / 2
add(f'<rect x="{ux - 20}" y="{ny1 - 12}" width="40" height="22" rx="3" fill="#cbd5e1" stroke="#475569" stroke-width="1.5"/>')
text(ux, ny1 - 18, "USB", 11, "middle", color="#475569")
text(ux, Y(9) - 4, "Arduino", 13, "middle", "bold", "#e0e7ff")
text(ux, Y(9) + 13, "Nano 33 IoT", 13, "middle", "bold", "#e0e7ff")
for i, name in enumerate(LEFT, start=1):
    add(f'<circle cx="{X("d")}" cy="{Y(i)}" r="5" fill="#fbbf24" stroke="#78350f" stroke-width="1"/>')
    used = name in USED
    text(X("d") + 12, Y(i) + 4, name, 11, "start", "bold" if used else "normal", "#ffffff" if used else "#93a3c7")
for i, name in enumerate(RIGHT, start=1):
    add(f'<circle cx="{X("h")}" cy="{Y(i)}" r="5" fill="#fbbf24" stroke="#78350f" stroke-width="1"/>')
    used = name in USED
    text(X("h") - 12, Y(i) + 4, name, 11, "end", "bold" if used else "normal", "#ffffff" if used else "#93a3c7")

# ---------------------------------------------------------------- MPU-6050 (left)
mx1, mx2 = 150, 330
add(f'<rect x="{mx1}" y="{Y(1) - 6}" width="{mx2 - mx1}" height="{Y(15) - Y(1) + 12}" rx="8" fill="#f8fafc" stroke="#334155" stroke-width="2"/>')
text(mx1 + 12, Y(4) + 2, "MPU-6050", 15, weight="bold")
text(mx1 + 12, Y(4) + 20, "tip IMU (GY-521)", 12, color="#475569")
text(mx1 + 12, Y(5) + 22, "4-wire cable down the", 12, color="#475569")
text(mx1 + 12, Y(5) + 38, "shaft, in through the", 12, color="#475569")
text(mx1 + 12, Y(5) + 54, "bottom-left hole", 12, color="#475569")
text(mx1 + 12, Y(11) + 4, "AD0, INT, XDA, XCL:", 11, color="#64748b")
text(mx1 + 12, Y(11) + 19, "leave unconnected", 11, color="#64748b")
for name, r, col in [("VCC", 2, C3V3), ("SDA", 8, CSDA), ("SCL", 9, CSCL), ("GND", 14, CGND)]:
    text(mx2 - 10, Y(r) + 4, name, 12, "end", "bold")
    wire([(mx2, Y(r)), (X("a"), Y(r))], col)
    end("a", r, col)

# ---------------------------------------------------------------- round FSR (top left)
fx, fy = 205, 150
add(f'<circle cx="{fx}" cy="{fy}" r="30" fill="#334155" stroke="#0f172a" stroke-width="2"/>')
add(f'<circle cx="{fx}" cy="{fy}" r="20" fill="none" stroke="#94a3b8" stroke-width="1.5"/>')
add(f'<rect x="{fx - 6}" y="{fy + 28}" width="12" height="18" fill="#334155"/>')
text(fx + 42, fy - 14, "Round FSR (grip)", 14, weight="bold")
text(fx + 42, fy + 3, "on top of the handle; wires in", 12, color="#475569")
text(fx + 42, fy + 18, "through the top-right hole", 12, color="#475569")
wire([(fx + 3, fy + 46), (fx + 3, 186), (X("b"), 186), (X("b"), Y(2))], C3V3)       # leg 1 -> 3V3
end("b", 2, C3V3)
text(fx + 12, 182, "leg 1", 11, color=C3V3)
lane = Y(16) + 64
wire([(fx - 3, fy + 46), (fx - 3, 196), (120, 196), (120, lane), (X("d"), lane), (X("d"), Y(16))], CSIG)  # leg 2
end("d", 16, CSIG)
text(126, lane - 6, "FSR leg 2", 11, color=CSIG)
resistor_v(X("b"), Y(14) + 6, Y(16) - 6, CGND)                                       # 10 kOhm GND -> row 16
end("b", 14, CGND); end("b", 16, CSIG)
text(X("d") + 12, Y(16) + 34, "← 10 kΩ resistor", 12, "start", "bold", "#78350f")
wire([(X("a"), Y(16)), (470, Y(16)), (470, Y(4)), (X("a"), Y(4))], CSIG)            # jumper row 16 -> A0
end("a", 16, CSIG); end("a", 4, CSIG)
text(462, Y(10) - 4, "jumper", 11, "end", color=CSIG)
text(462, Y(10) + 10, "row 16 → A0", 11, "end", color=CSIG)

# ---------------------------------------------------------------- 3V3 strip: jumper 3V3 -> top row right
wire([(X("c"), Y(2)), (X("c"), 160), (X("g"), 160), (X("g"), Y(0))], C3V3, 2.5, "7 4")
end("c", 2, C3V3); end("g", 0, C3V3)
text(X("c") + 8, 152, "jumper 3V3 → top row right (3V3 strip)", 11, color=C3V3)

# ---------------------------------------------------------------- battery (bottom left)
bx1, bx2, by1, by2 = 230, 410, 760, 830
add(f'<rect x="{bx1}" y="{by1}" width="{bx2 - bx1}" height="{by2 - by1}" rx="8" fill="#fef3c7" stroke="#a16207" stroke-width="2"/>')
text((bx1 + bx2) / 2, by1 + 32, "9 V battery", 15, "middle", "bold", "#713f12")
text((bx1 + bx2) / 2, by1 + 52, "(battery bay)", 12, "middle", color="#713f12")
text(bx2 - 8, by1 + 19, "+", 16, "end", "bold", C9V)
text(bx2 - 8, by2 - 6, "−", 18, "end", "bold", CGND)
wire([(bx2, by1 + 14), (440, by1 + 14), (440, Y(15)), (X("a"), Y(15))], C9V, 3.5)
end("a", 15, C9V)
text(446, by1 - 6, "red → VIN only", 11, color=C9V)
wire([(bx2, by2 - 12), (X("c"), by2 - 12), (X("c"), Y(14))], CGND)
end("c", 14, CGND)
text(X("c") - 8, by2 - 18, "black → GND", 11, "end", color=CGND)

# ---------------------------------------------------------------- RGB LED, common anode (top right)
lx, ly = 1010, 350
add(f'<circle cx="{lx}" cy="{ly}" r="30" fill="#f8fafc" stroke="#334155" stroke-width="2"/>')
text(lx, ly + 5, "RGB", 13, "middle", "bold")
text(lx + 40, ly - 12, "RGB LED", 14, weight="bold")
text(lx + 40, ly + 5, "in the top-left hole", 12, color="#475569")
text(lx + 40, ly + 21, "common ANODE:", 12, "start", "bold", C3V3)
text(lx + 40, ly + 37, "longest leg → 3V3", 12, color=C3V3)
legs = [("B", 4, (986, 334)), ("G", 7, (981, 362)), ("R", 8, (990, 374))]
for name, r, (sx, sy) in legs:
    wire([(sx, sy), (950, Y(r)), (X("j"), Y(r))], COUT)
    resistor_h(870, 920, Y(r), COUT)
    end("j", r, COUT)
    text(940, Y(r) - 8, name, 11, "middle", "bold", COUT)
text(900, Y(4) - 46, "220 Ω each, soldered", 11, "middle", color="#475569")
text(900, Y(4) - 32, "in line on the legs", 11, "middle", color="#475569")
add(f'<rect x="845" y="{Y(4) - 22}" width="110" height="{Y(8) - Y(4) + 34}" rx="6" fill="none" stroke="#94a3b8" stroke-dasharray="5 4"/>')
# common anode -> 3V3 strip (j, top row)
wire([(lx, ly - 30), (lx, 188), (X("j"), 188), (X("j"), Y(0))], C3V3)
end("j", 0, C3V3)
text(lx + 8, 262, "longest leg → 3V3 strip", 11, color=C3V3)

# ---------------------------------------------------------------- buzzer driver (bottom right)
tx, ty = 1000, 580
add(f'<rect x="850" y="{ty - 50}" width="370" height="110" rx="8" fill="none" stroke="#94a3b8" stroke-dasharray="5 4"/>')
add(f'<circle cx="{tx}" cy="{ty}" r="22" fill="#ffffff" stroke="#1f2937" stroke-width="2"/>')
add(f'<line x1="{tx - 12}" y1="{ty - 13}" x2="{tx - 12}" y2="{ty + 13}" stroke="#1f2937" stroke-width="3"/>')
add(f'<line x1="{tx - 12}" y1="{ty - 6}" x2="{tx + 12}" y2="{ty - 20}" stroke="#1f2937" stroke-width="2"/>')
add(f'<line x1="{tx - 12}" y1="{ty + 6}" x2="{tx + 12}" y2="{ty + 20}" stroke="#1f2937" stroke-width="2"/>')
add(f'<polygon points="{tx + 12},{ty + 20} {tx + 3},{ty + 18} {tx + 7},{ty + 11}" fill="#1f2937"/>')
text(tx, ty - 30, "S8050", 12, "middle", "bold")
text(878, ty + 48, "S8050 (NPN), flat side facing you: legs E-B-C", 11, color="#475569")
wire([(X("j"), Y(9)), (868, Y(9)), (868, ty), (tx - 12, ty)], COUT)                  # D4 -> 1k -> base
resistor_h(880, 940, ty, COUT)
end("j", 9, COUT)
text(910, ty - 12, "1 kΩ", 11, "middle", "bold", COUT)
bzx1, bzx2, bzy1, bzy2 = 1060, 1120, ty - 40, ty - 4                                 # collector -> buzzer -
wire([(tx + 12, ty - 20), (tx + 12, ty - 22), (bzx1, ty - 22)], CGND, 2)
add(f'<rect x="{bzx1}" y="{bzy1}" width="{bzx2 - bzx1}" height="{bzy2 - bzy1}" rx="5" fill="#fff7ed" stroke="#1f2937" stroke-width="2"/>')
text((bzx1 + bzx2) / 2, bzy1 + 23, "BZ", 12, "middle", "bold")
text(bzx1 - 4, ty - 26, "−", 13, "end", "bold")
text(bzx1 + 12, bzy1 - 4, "+", 13, "middle", "bold", C3V3)
text(bzx2 + 8, ty - 26, "Active buzzer", 12, weight="bold")
text(bzx2 + 8, ty - 11, "under the lid grille", 11, color="#475569")
# buzzer + -> 3V3 strip (i, top row), routed up the right side
wire([(bzx1 + 12, bzy1), (bzx1 + 12, ty - 46), (1250, ty - 46), (1250, 174), (X("i"), 174), (X("i"), Y(0))], C3V3)
end("i", 0, C3V3)
text(1100, 168, "buzzer + → 3V3 strip", 11, color=C3V3)
# emitter -> right GND (j, row 12)
wire([(tx + 12, ty + 20), (tx + 12, 650), (850, 650), (850, Y(12)), (X("j"), Y(12))], CGND)
end("j", 12, CGND)
text(856, 644, "emitter → GND", 11, color=CGND)

# ---------------------------------------------------------------- legend / pin table
gx, gy = 640, 745
add(f'<rect x="{gx}" y="{gy}" width="570" height="170" rx="8" fill="#f1f5f9" stroke="#94a3b8" stroke-width="1.5"/>')
text(gx + 16, gy + 24, "Pins used (D2 is free: the FSR replaced the touch board)", 13, weight="bold")
rows = [
    ("3V3", "MPU VCC · FSR leg 1 · jumper to the top-row 3V3 strip"),
    ("Top row right (3V3)", "LED common anode · buzzer +"),
    ("GND (left)", "MPU GND · 10 kΩ · battery −"),
    ("GND (right)", "S8050 emitter"),
    ("A4 / A5", "MPU SDA / SCL"),
    ("A0", "FSR (via row 16 left + jumper)  ·  VIN: battery +"),
    ("D4 / D5 / D6 / D9", "buzzer (1 kΩ) / LED R / G / B (220 Ω)"),
]
for i, (k, v) in enumerate(rows):
    text(gx + 16, gy + 48 + i * 17, k, 12, weight="bold")
    text(gx + 160, gy + 48 + i * 17, v, 12, color="#334155")
kx = 40
for i, (name, col) in enumerate([("3.3 V", C3V3), ("9 V", C9V), ("GND", CGND), ("SDA", CSDA),
                                  ("SCL", CSCL), ("FSR / A0", CSIG), ("outputs", COUT)]):
    yy = 870 + (i // 4) * 22
    xx = kx + (i % 4) * 140
    add(f'<line x1="{xx}" y1="{yy - 4}" x2="{xx + 26}" y2="{yy - 4}" stroke="{col}" stroke-width="4" stroke-linecap="round"/>')
    text(xx + 34, yy, name, 12)

add("</svg>")
open(sys.argv[1], "w").write("\n".join(out) + "\n")
print("wrote", sys.argv[1])
