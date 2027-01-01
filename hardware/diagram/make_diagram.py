#!/usr/bin/env python3
"""Draw the kit's wiring diagram from hardware/design.toml.

    python3 hardware/diagram/make_diagram.py            write docs/wiring/*
    python3 hardware/diagram/make_diagram.py --check    only check the drawing covers the netlist

Every wire in the drawing comes from the netlist, and the script checks that
every connected pin in design.toml is drawn on the right wire before it writes
anything. The pass counts in the title block are read from the result files
of the three test suites, so the drawing cannot claim more than was run.

Writes docs/wiring/wiring_diagram.svg, wiring_checklist.svg, and, if
rsvg-convert is installed, wiring_diagram.png and wiring_diagram.pdf (both pages).
"""
import html
import os
import re
import shutil
import subprocess
import sys
import tomllib

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
DESIGN = os.path.join(ROOT, "hardware", "design.toml")
OUT = os.path.join(ROOT, "docs", "wiring")

# ---------------------------------------------------------------- what to draw

# Wire colours. Red and black follow the usual power convention; I2C uses the
# common blue SDA / yellow SCL pairing.
COLOURS = {
    "+5V_HUB": "#e8590c", "+5V_BASE": "#e8590c", "+5V_SW_IN": "#f08c00",
    "+3V3": "#e03131", "+3V3_BASE": "#e03131",
    "GND": "#212529",
    "SDA_S": "#1c7ed6", "SDA_B": "#1c7ed6",
    "SCL_S": "#d4a106", "SCL_B": "#d4a106",
    "BUZ_DRV": "#2f9e44", "BUZ_B": "#66a80f", "BUZ_C": "#0ca678",
    "SD_CLK": "#ae3ec9", "SD_CMD": "#7048e8", "SD_D0": "#4263eb",
    "SD_D1": "#868e96", "SD_D2": "#868e96", "SD_D3": "#9c36b5",
    "VBAT": "#c92a2a", "VBAT_FUSED": "#a61e4d", "VBAT_PROT": "#d6336c", "CELL_NEG": "#5f3dc4", "VBAT_SENSED": "#862e9c",
}
NET_TEXT = {
    "+5V_HUB": "5 V into hub", "+5V_BASE": "5 V after switch", "+5V_SW_IN": "5 V from black board",
    "+3V3": "3V3", "+3V3_BASE": "3V3 (base)", "GND": "GND",
    "SDA_S": "SDA", "SDA_B": "SDA (base)", "SCL_S": "SCL", "SCL_B": "SCL (base)",
    "BUZ_DRV": "buzzer drive", "BUZ_B": "Q1 base", "BUZ_C": "Q1 collector",
    "SD_CLK": "SD CLK", "SD_CMD": "SD CMD", "SD_D0": "SD D0", "SD_D1": "SD D1", "SD_D2": "SD D2", "SD_D3": "SD D3",
    "VBAT": "cell +", "VBAT_FUSED": "after fuse", "VBAT_PROT": "after blue board", "CELL_NEG": "cell - (not GND)", "VBAT_SENSED": "after shunt",
}

# Short titles and pin labels for each part. Pins are listed in the order the
# usual module has them on its header, where that is known.
TITLES = {
    "HUB": ("HUB", "Waveshare ESP32-S3-Touch-LCD-7"),
    "RTC": ("RTC", "DS3231 module (ZS-042)"),
    "SD": ("SD", "microSD breakout"),
    "SHT4X": ("SHT4X", "SHT4x module"),
    "INA219": ("INA219", "GY-INA219 module"),
    "Q1": ("Q1", "2N5551 NPN"),
    "BZ1": ("BZ1", "active buzzer, screw ears"),
    "BAT": ("BAT", "1 genuine 18650 cell"),
    "F1": ("F1", "T3A slow fuse"),
    "PROT": ("PROT", "blue board (03962A)"),
    "PWR": ("PWR", "black 5V 2A board"),
    "SW1": ("SW1", "KCD11 rocker"),
}
PIN_ORDER = {
    "HUB": ["VBUS", "I2C_VCC", "I2C_GND", "GPIO8", "GPIO9", "AD_3V3", "AD_GND", "GPIO6"],
    "RTC": ["32K", "SQW", "SCL", "SDA", "VCC", "GND"],
    "SD": ["VCC", "GND", "CLK", "CMD", "D0", "D1", "D2", "D3"],
    "SHT4X": ["VCC", "GND", "SCL", "SDA"],
    "INA219": ["VCC", "GND", "SCL", "SDA", "VIN-", "VIN+"],
    "Q1": ["E", "B", "C"],
    "PROT": ["B+", "B-", "OUT-", "OUT+"],
    "PWR": ["BAT+", "BAT-", "VOUT", "GND", "K"],
}
PIN_TEXT = {
    ("HUB", "VBUS"): "USB-C port \"USB\" (5 V in)",
    ("HUB", "I2C_VCC"): "I2C plug VCC (pads on 3V3)",
    ("HUB", "I2C_GND"): "I2C plug GND",
    ("HUB", "GPIO8"): "I2C plug SDA (GPIO8)",
    ("HUB", "GPIO9"): "I2C plug SCL (GPIO9)",
    ("HUB", "AD_3V3"): "Sensor AD plug 3V3",
    ("HUB", "AD_GND"): "Sensor AD plug GND",
    ("HUB", "GPIO6"): "Sensor AD plug AD (GPIO6)",
    ("SD", "CLK"): "CLK (SCK)", ("SD", "CMD"): "CMD (DI)", ("SD", "D0"): "D0 (DO)", ("SD", "D3"): "D3 (CS)",
    ("Q1", "E"): "E (left leg)", ("Q1", "B"): "B (middle)", ("Q1", "C"): "C (right leg)",
    ("BAT", "+"): "+ tab", ("BAT", "-"): "- tab",
    ("BZ1", "+"): "red wire", ("BZ1", "-"): "black wire",
    ("PWR", "VOUT"): "5V OUT", ("PWR", "BAT+"): "battery +", ("PWR", "BAT-"): "battery -", ("PWR", "K"): "K (button pad)",
    ("C_BZ1", "1"): "+ (long leg)", ("C_BZ1", "2"): "- (stripe)",
}
INTERNAL = {"SHUNT"}  # on the INA219 module itself; nothing to wire

LID_LEFT = ["HUB", "RTC", "C_BZ1", "C_BZ2"]
LID_RIGHT = ["@HINGE", "@USBC_LEAD", "R_BASE", "R_BPD", "Q1", "BZ1", "R_BZ"]
BASE_LEFT = ["@HINGE", "@USBC_LEAD"]
BASE_RIGHT = ["SHT4X", "INA219", "PWR", "SW1", "PROT", "F1", "BAT"]

# ---------------------------------------------------------------- geometry
# Box heights and gaps are whole multiples of PIN_H, and the two columns of a
# region start half a pin apart, so a pin on the left never lines up with a pin
# on the right. That keeps two different wires from ever running along the
# same line (checked in overlaps()).
PIN_H = 21
HEAD_H = 36
GAP = 21
STUB = 26
TRACK_W = 21
BOX_W = {"left": 250, "right": 235}
FONT = "DejaVu Sans, Arial, Helvetica, sans-serif"


def esc(s):
    return html.escape(str(s), quote=True)


def short_value(p):
    if "value_ohm" in p:
        v = p["value_ohm"]
        return f"{v / 1000:g}k" if v >= 1000 else f"{v:g} ohm"
    if "value_uf" in p:
        v = p["value_uf"]
        return f"{v:g} uF" if v >= 1 else f"{v * 1000:g} nF"
    return ""


class Drawing:
    def __init__(self, d):
        self.d = d
        self.svg = []
        self.drawn = {}     # (owner, pin) -> net, for the coverage check
        self.region_pins = {}  # region -> net -> [(x, y, side)]
        self.segments = []     # (y, x0, x1, net, region) of every horizontal wire

    # -- items: a part, or a cable end ("@CABLE")
    def item_pins(self, region, key):
        if key.startswith("@"):
            c = self.d["cables"][key[1:]]
            lid_is_a = c["from"] == "lid"
            pins = []
            for i, w in enumerate(c["wires"], 1):
                net = (w["a"] if lid_is_a else w["b"]) if region == "lid" else (w["b"] if lid_is_a else w["a"])
                n = w.get("pin", i)
                pins.append((str(n), f"{n}  {w['signal']}", net))
            return pins
        p = self.d["parts"][key]
        order = PIN_ORDER.get(key, list(p["pins"].keys()))
        out = []
        for pin in order:
            a = p["pins"].get(pin)
            if a is None:
                continue
            label = PIN_TEXT.get((key, pin), pin if not re.fullmatch(r"\d", pin) else ("lead " + pin))
            out.append((pin, label, a["net"]))
        return out

    def item_title(self, region, key):
        if key.startswith("@"):
            c = self.d["cables"][key[1:]]
            if key == "@HINGE":
                return ("J1", "JST-XH 6-pin, 50 cm cable", "lid end" if region == "lid" else "base end")
            return ("J2", "USB-C lead, 60 cm to 1 m", "plugs into the hub port marked USB" if region == "lid"
                    else "cut end: use only its 5 V and GND wires")
        p = self.d["parts"][key]
        ref, name = TITLES.get(key, (key, ""))
        if not name:
            what = p["what"]
            name = short_value(p) + " " + ("pull-down" if "pull-down" in what else "pull-up" if "pull-up" in what
                                           else "base resistor" if "base resistor" in what
                                           else "across buzzer" if "across the buzzer" in what
                                           else "capacitor" if "value_uf" in p else "")
        sub = ""
        if key.startswith("R_SD"):
            sub = "to 3V3"
        elif key == "Q1":
            sub = "flat side facing you, legs down: E B C"
        elif key == "BZ1":
            sub = "red wire to 3V3, black to Q1 collector"
        elif key == "RTC":
            sub = "remove the 200 ohm charge resistor first"
        elif key == "SHT4X":
            sub = "3V3 only, never 5 V. VCC may be marked VIN"
        elif key == "BAT":
            sub = "- tab goes only to B-, never to GND"
        elif key == "PWR":
            sub = "cover its USB-C port: never charge here"
        elif key == "PROT":
            sub = "charge by its Micro-USB, switch off"
        elif key == "F1":
            sub = "right next to the cell's + tab"
        elif key == "SW1":
            sub = "off before charging"
        return (ref, name.strip(), sub)

    def item_height(self, region, key):
        return HEAD_H + PIN_H * len(self.item_pins(region, key)) + 6  # 36 + 6 = 2 pin rows

    def box(self, region, key, x, y, w, side):
        """Draw one item. side='left' means pins on the right edge."""
        ref, name, sub = self.item_title(region, key)
        pins = self.item_pins(region, key)
        h = self.item_height(region, key)
        cable = key.startswith("@")
        fill = "#fff9db" if cable else ("#e7f5ff" if key == "HUB" else "#f8f9fa")
        self.svg.append(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="6" fill="{fill}" stroke="#495057" stroke-width="1.4"/>')
        self.svg.append(f'<text x="{x + 8}" y="{y + 15}" font-size="13" font-weight="bold">{esc(ref)}'
                        f'<tspan dx="7" font-weight="normal" font-size="11.5">{esc(name)}</tspan></text>')
        if sub:
            self.svg.append(f'<text x="{x + 8}" y="{y + 28}" font-size="10" fill="#495057">{esc(sub)}</text>')
        out = []
        for i, (pin, label, net) in enumerate(pins):
            py = y + HEAD_H + PIN_H * i + PIN_H / 2 + 2
            ex = x + w if side == "left" else x
            tx = ex - 8 if side == "left" else ex + 8
            anchor = "end" if side == "left" else "start"
            self.svg.append(f'<text x="{tx}" y="{py + 4}" font-size="11.5" text-anchor="{anchor}">{esc(label)}</text>')
            self.svg.append(f'<circle cx="{ex}" cy="{py}" r="3" fill="#495057"/>')
            owner = key if not cable else f"{key}:{region}"
            self.drawn[(owner, pin)] = net
            if net == "NC":
                sx = ex + (14 if side == "left" else -14)
                self.svg.append(f'<line x1="{ex}" y1="{py}" x2="{sx}" y2="{py}" stroke="#adb5bd" stroke-width="1.5"/>')
                self.svg.append(f'<text x="{sx + (4 if side == "left" else -4)}" y="{py + 4}" font-size="10" fill="#868e96" '
                                f'text-anchor="{"start" if side == "left" else "end"}">not connected</text>')
                continue
            self.region_pins.setdefault(region, {}).setdefault(net, []).append((ex, py, side))
            out.append((net, ex, py))
        return h

    def column(self, region, keys, x, y, w, side):
        for k in keys:
            h = self.box(region, k, x, y, w, side)
            y += h + GAP
        return y

    def tracks(self, region, x0, x1):
        """Route every net in the region on its own vertical track between x0 and x1."""
        nets = self.region_pins.get(region, {})
        # Nets mostly used by the left column get the tracks nearest the left.
        order = sorted(nets, key=lambda n: (sum(1 for p in nets[n] if p[2] == "right") / len(nets[n]),
                                            min(p[1] for p in nets[n])))
        n = len(order)
        span = x1 - x0
        step = min(TRACK_W, span / max(1, n + 1))
        xs = {net: x0 + step * (i + 1) + (span - step * (n + 1)) / 2 for i, net in enumerate(order)}
        top = {}
        for net in order:
            col = COLOURS.get(net, "#495057")
            tx = xs[net]
            ys = [p[1] for p in nets[net]]
            width = 3.2 if net in ("GND",) or net.startswith(("+", "VBAT")) else 2.4
            # horizontal stubs first, then the track on top, then junction dots
            for (px, py, side) in nets[net]:
                self.segments.append((py, min(px, tx), max(px, tx), net, region))
                self.svg.append(f'<line x1="{px}" y1="{py}" x2="{tx}" y2="{py}" stroke="{col}" stroke-width="{width}" stroke-linecap="round"/>')
            if len(ys) > 1:
                self.svg.append(f'<line x1="{tx}" y1="{min(ys)}" x2="{tx}" y2="{max(ys)}" stroke="{col}" stroke-width="{width}" stroke-linecap="round"/>')
            for (px, py, side) in nets[net]:
                self.svg.append(f'<circle cx="{tx}" cy="{py}" r="3.6" fill="{col}"/>')
            top[net] = (tx, min(ys))
        # Net names at the top of each track
        for net, (tx, ty) in top.items():
            # The white edge keeps a name readable where it crosses another wire.
            self.svg.append(f'<text transform="translate({tx + 4},{ty - 8}) rotate(-60)" font-size="10.5" fill="{COLOURS.get(net, "#495057")}" '
                            f'stroke="#ffffff" stroke-width="3" stroke-linejoin="round" paint-order="stroke" '
                            f'font-weight="bold">{esc(NET_TEXT.get(net, net))}</text>')
        return xs


def read_count(path, pattern):
    try:
        with open(path, encoding="utf-8") as f:
            m = re.search(pattern, f.read())
        return (int(m.group(1)), int(m.group(2))) if m else None
    except OSError:
        return None


def verification_lines():
    rows = []
    erc = subprocess.run([sys.executable, os.path.join(ROOT, "hardware", "check_design.py"), "-q"], capture_output=True, text=True)
    m = re.search(r"(\d+) of (\d+) checks pass", erc.stdout)
    if m:
        rows.append(f"Wiring rule checks (check_design.py): {m.group(1)} of {m.group(2)} pass")
    s = read_count(os.path.join(ROOT, "hardware", "spice", "RESULTS.md"), r"\*\*(\d+) of (\d+) checks pass")
    if s:
        rows.append(f"Circuit simulation, ngspice (spice/RESULTS.md): {s[0]} of {s[1]} pass")
    b = read_count(os.path.join(ROOT, "hardware", "bench", "RESULTS.md"), r"(\d+) of (\d+) bench checks pass")
    if b:
        rows.append(f"Virtual bench, real drivers on this wiring (bench/RESULTS.md): {b[0]} of {b[1]} pass")
    p = read_count(os.path.join(ROOT, "hardware", "bench", "RESULTS.md"), r"\*\*(\d+) of (\d+) caught")
    if p:
        rows.append(f"Planted wiring mistakes caught by the bench: {p[0]} of {p[1]}")
    return rows


def coverage(d, drawing):
    """Every connected pin in design.toml must be drawn, on the same net."""
    problems = []
    for pname, p in d["parts"].items():
        if pname in INTERNAL:
            continue
        for pin, a in p["pins"].items():
            got = drawing.drawn.get((pname, pin))
            if got is None:
                problems.append(f"{pname}.{pin} is not drawn")
            elif got != a["net"]:
                problems.append(f"{pname}.{pin} drawn on {got}, netlist says {a['net']}")
    for cname, c in d["cables"].items():
        lid_is_a = c["from"] == "lid"
        for i, w in enumerate(c["wires"], 1):
            n = str(w.get("pin", i))
            lid = w["a"] if lid_is_a else w["b"]
            base = w["b"] if lid_is_a else w["a"]
            for region, net in (("lid", lid), ("base", base)):
                got = drawing.drawn.get((f"@{cname}:{region}", n))
                if got != net:
                    problems.append(f"{cname} pin {n} {region} end drawn on {got}, netlist says {net}")
    drawn_parts = {k[0] for k in drawing.drawn}
    for pname in d["parts"]:
        if pname not in INTERNAL and pname not in drawn_parts:
            problems.append(f"{pname} is missing from the drawing")
    return problems


def overlaps(drawing):
    """Two different wires running along the same line would be ambiguous."""
    bad = []
    segs = drawing.segments
    for i in range(len(segs)):
        for j in range(i + 1, len(segs)):
            a, b = segs[i], segs[j]
            if a[4] == b[4] and a[3] != b[3] and abs(a[0] - b[0]) < 4 and a[1] < b[2] and b[1] < a[2]:
                bad.append(f"{a[3]} and {b[3]} run along the same line at y={a[0]:.0f}")
    return bad


def diagram(d):
    dr = Drawing(d)
    margin = 30
    top = 172
    # lid
    lx = margin
    lid_channel = 330
    rx = lx + BOX_W["left"] + STUB + lid_channel + STUB
    half = PIN_H / 2
    yl = dr.column("lid", LID_LEFT, lx, top + 40, BOX_W["left"], "left")
    yr = dr.column("lid", LID_RIGHT, rx, top + 40 + half, BOX_W["right"], "right")
    lid_right_edge = rx + BOX_W["right"]
    dr.tracks("lid", lx + BOX_W["left"] + STUB / 2, rx - STUB / 2)
    # hinge band
    hinge_x0 = lid_right_edge + 30
    hinge_x1 = hinge_x0 + 150
    # base
    bx = hinge_x1 + 30
    base_channel = 240
    brx = bx + BOX_W["right"] + STUB + base_channel + STUB
    ybl = dr.column("base", BASE_LEFT, bx, top + 40 + half, BOX_W["right"], "left")
    ybr = dr.column("base", BASE_RIGHT, brx, top + 40, BOX_W["left"], "right")
    dr.tracks("base", bx + BOX_W["right"] + STUB / 2, brx - STUB / 2)
    width = brx + BOX_W["left"] + margin
    height = max(yl, yr, ybl, ybr) + 40

    # cable bundles across the hinge, J1 and J2 at the same height on both sides
    bundles = []
    y = top + 40 + half
    for key in ("@HINGE", "@USBC_LEAD"):
        h = dr.item_height("lid", key)
        cy0, cy1 = y + HEAD_H, y + h - 6
        bundles.append(f'<rect x="{lid_right_edge}" y="{cy0 + 2}" width="{bx - lid_right_edge}" height="{cy1 - cy0 - 4}" '
                       f'fill="#ffe8cc" stroke="#e8590c" stroke-width="1.2" rx="8"/>')
        c = d["cables"][key[1:]]
        for i, w in enumerate(c["wires"], 1):
            py = y + HEAD_H + PIN_H * (i - 1) + PIN_H / 2 + 2
            net = w["a"] if c["from"] == "lid" else w["b"]
            col = COLOURS.get(net, "#adb5bd") if net != "NC" else "#ced4da"
            dash = ' stroke-dasharray="5 4"' if net == "NC" else ""
            bundles.append(f'<line x1="{lid_right_edge}" y1="{py}" x2="{bx}" y2="{py}" stroke="{col}" stroke-width="2.6"{dash}/>')
        label = "6-core cable, 50 cm" if key == "@HINGE" else "USB-C, 60 cm to 1 m"
        bundles.append(f'<text x="{(lid_right_edge + bx) / 2}" y="{cy0 - 4}" font-size="11" text-anchor="middle" fill="#d9480f" font-weight="bold">{label}</text>')
        y += h + GAP

    s = []
    s.append(f'<svg xmlns="http://www.w3.org/2000/svg" width="{width}" height="{height}" viewBox="0 0 {width} {height}" font-family="{FONT}">')
    s.append(f'<rect width="{width}" height="{height}" fill="#ffffff"/>')
    # region backgrounds
    s.append(f'<rect x="{margin - 14}" y="{top}" width="{lid_right_edge - margin + 28}" height="{height - top - 14}" fill="#f1f8ff" stroke="#a5d8ff" rx="10"/>')
    s.append(f'<text x="{margin}" y="{top + 24}" font-size="16" font-weight="bold" fill="#1864ab">LID (screen side)</text>')
    s.append(f'<rect x="{bx - 14}" y="{top}" width="{width - bx}" height="{height - top - 14}" fill="#fff4e6" stroke="#ffd8a8" rx="10"/>')
    s.append(f'<text x="{bx}" y="{top + 24}" font-size="16" font-weight="bold" fill="#d9480f">BASE (battery side)</text>')
    s.append(f'<text x="{(hinge_x0 + hinge_x1) / 2}" y="{top + 24}" font-size="13" font-weight="bold" text-anchor="middle" fill="#868e96">HINGE</text>')
    s += bundles
    s += dr.svg

    # title block
    rev = d["meta"]["revision"]
    s.append(f'<text x="{margin}" y="38" font-size="24" font-weight="bold">NexusAid kit wiring diagram</text>')
    s.append(f'<text x="{margin}" y="60" font-size="13" fill="#495057">{esc(d["meta"]["title"])}, design revision {esc(rev)}. '
             f'Drawn by hardware/diagram/make_diagram.py from hardware/design.toml.</text>')
    notes = [
        "Each coloured line is one wire net. A dot on a line means a joint. Lines that cross without a dot are not joined.",
        "Pin order on your module may differ from this drawing. Match the pin names, not the positions.",
        "The board has no GPIO header. Everything goes through its I2C plug and Sensor AD plug, using the leads that came with it.",
        "The I2C plug's VCC is set by the \"I2C 3V3 5V\" pads next to it. It must be on 3V3, or 5 V reaches GPIO8/9 and the sensors.",
        "microSD: use the board's own TF slot. Nothing to wire. Battery part: a technician wires it, and the cell goes in last.",
    ]
    for i, t in enumerate(notes):
        s.append(f'<text x="{margin}" y="{84 + i * 17}" font-size="12" fill="#343a40">{esc(t)}</text>')
    vx = width - 560
    s.append(f'<rect x="{vx}" y="16" width="530" height="{30 + 17 * 4}" rx="8" fill="#ebfbee" stroke="#69db7c"/>')
    s.append(f'<text x="{vx + 12}" y="36" font-size="13" font-weight="bold" fill="#2b8a3e">Checked in simulation</text>')
    for i, t in enumerate(verification_lines()):
        s.append(f'<text x="{vx + 12}" y="{55 + i * 17}" font-size="11.5" fill="#2b8a3e">{esc(t)}</text>')
    s.append("</svg>")
    return dr, "\n".join(s)


def checklist(d):
    """Page 2: one row per joint to make, with a box to tick."""
    rows = []
    groups = {}

    def key(net, region):
        return f"{net}@{region}" if net == "GND" else net

    for pname, p in d["parts"].items():
        if pname in INTERNAL:
            continue
        region = "base" if p.get("where", "lid").startswith("base") else "lid"
        for pin, a in p["pins"].items():
            if a["net"] != "NC":
                label = PIN_TEXT.get((pname, pin), ("lead " + pin) if re.fullmatch(r"\d", pin) else pin)
                groups.setdefault(key(a["net"], region), []).append(f"{pname} {label}")
    for cname, c in d["cables"].items():
        ref = "J1" if cname == "HINGE" else "J2"
        lid_is_a = c["from"] == "lid"
        for i, w in enumerate(c["wires"], 1):
            n = w.get("pin", i)
            lid = w["a"] if lid_is_a else w["b"]
            base = w["b"] if lid_is_a else w["a"]
            if lid != "NC":
                groups.setdefault(key(lid, "lid"), []).append(f"{ref} pin {n} (lid end)")
            if base != "NC":
                groups.setdefault(key(base, "base"), []).append(f"{ref} pin {n} (base end)")
    lid_nets = ["+5V_HUB", "+3V3", "GND@lid", "SDA_S", "SCL_S", "BUZ_DRV", "BUZ_B", "BUZ_C"]
    base_nets = ["+3V3_BASE", "GND@base", "SDA_B", "SCL_B", "VBAT", "CELL_NEG", "VBAT_FUSED", "VBAT_PROT", "VBAT_SENSED", "+5V_SW_IN", "+5V_BASE"]
    order = lid_nets + base_nets + sorted(set(groups) - set(lid_nets) - set(base_nets))
    for net in order:
        if net in groups:
            rows.append((net, groups[net]))
    width, line_h = 1240, 20
    y = 90
    body = []
    for net, pins in rows:
        # wrap long rows
        chunks, cur = [], ""
        for piece in pins:
            nxt = (cur + "   \u00b7   " + piece) if cur else piece
            if len(nxt) > 112:
                chunks.append(cur)
                cur = piece
            else:
                cur = nxt
        chunks.append(cur)
        base_net, _, region = net.partition("@")
        title = NET_TEXT.get(base_net, base_net) + (f" ({region})" if region else "")
        col = COLOURS.get(base_net, "#495057")
        body.append(f'<rect x="30" y="{y - 13}" width="14" height="14" fill="none" stroke="#495057" stroke-width="1.3"/>')
        body.append(f'<rect x="54" y="{y - 12}" width="22" height="12" fill="{col}"/>')
        body.append(f'<text x="86" y="{y}" font-size="12.5" font-weight="bold">{esc(title)}</text>')
        for i, ch in enumerate(chunks):
            body.append(f'<text x="250" y="{y + i * line_h}" font-size="12">{esc(ch)}</text>')
        y += line_h * len(chunks) + 8
        body.append(f'<line x1="30" y1="{y - 12}" x2="{width - 30}" y2="{y - 12}" stroke="#e9ecef"/>')
    tips = [
        "Before power: with a meter on beep mode, check that 3V3 and GND are not joined, and that 5 V and GND are not joined.",
        "Desolder the 200 ohm resistor (marked 201) next to the diode on the DS3231 module before fitting a CR2032.",
        "Battery part: done by a technician, with docs/BATTERY_CHECKLIST.md. The cell goes in last. Its minus tab goes only to B- on the blue board, never to GND.",
        "USB-C lead, base end: cut it and use only the 5 V and GND wires (check with a meter, colours differ). Tape off the data and CC wires.",
        "Charge only through the blue board's Micro-USB port, with the switch off. Keep the black board's USB-C port covered.",
        "Before plugging anything into the I2C plug, check the \"I2C 3V3 5V\" pads are set to 3V3 (meter: plug VCC to GND reads 3.3 V).",
        "First power-up: run the self-test from Settings. The I2C scan must show 0x40, 0x44 (0x45 or 0x46 is also fine), 0x57 and 0x68 (plus the board's own 0x23, 0x24, 0x26, 0x38 and 0x5D).",
        "The 1k and 10k resistors, Q1, BZ1, C_BZ1 and C_BZ2 sit together on the lid protoboard, close to the buzzer.",
    ]
    height = y + 20 + 20 * len(tips) + 20
    s = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{width}" height="{height}" viewBox="0 0 {width} {height}" font-family="{FONT}">',
         f'<rect width="{width}" height="{height}" fill="#ffffff"/>',
         '<text x="30" y="40" font-size="22" font-weight="bold">Wiring checklist</text>',
         '<text x="30" y="62" font-size="12.5" fill="#495057">Join everything on one row together, and nothing else. The lid GND and base GND rows meet through the cables. Tick the box when the row is done and checked with a meter.</text>']
    s += body
    for i, t in enumerate(tips):
        s.append(f'<text x="30" y="{y + 20 + i * 20}" font-size="12" fill="#343a40">- {esc(t)}</text>')
    s.append("</svg>")
    return "\n".join(s)


def main():
    with open(DESIGN, "rb") as f:
        d = tomllib.load(f)
    dr, svg = diagram(d)
    problems = coverage(d, dr) + overlaps(dr)
    if problems:
        for p in problems:
            print("FAIL:", p)
        return 1
    n_pins = sum(1 for (k, p), net in dr.drawn.items() if net != "NC")
    print(f"drawing covers the netlist: {n_pins} connected pins, all on the right net, no two wires on one line")
    if "--check" in sys.argv:
        return 0
    os.makedirs(OUT, exist_ok=True)
    p1 = os.path.join(OUT, "wiring_diagram.svg")
    p2 = os.path.join(OUT, "wiring_checklist.svg")
    with open(p1, "w", encoding="utf-8") as f:
        f.write(svg)
    with open(p2, "w", encoding="utf-8") as f:
        f.write(checklist(d))
    if shutil.which("rsvg-convert"):
        subprocess.run(["rsvg-convert", "-z", "1.5", "-o", os.path.join(OUT, "wiring_diagram.png"), p1], check=True)
        subprocess.run(["rsvg-convert", "-f", "pdf", "-o", os.path.join(OUT, "wiring_diagram.pdf"), p1, p2], check=True)
        print(f"wrote {OUT}/wiring_diagram.svg, .png, .pdf and wiring_checklist.svg")
    else:
        print(f"wrote {OUT}/wiring_diagram.svg and wiring_checklist.svg (install rsvg-convert for PNG and PDF)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
