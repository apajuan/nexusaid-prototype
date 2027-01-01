#!/usr/bin/env python3
"""Wiring rule checks for the NexusAid kit (electrical rule check, ERC).

    python3 check_design.py                 run every check on design.toml
    python3 check_design.py --docs ../docs  also write PINMAP.md and WIRING.md

Reads hardware/design.toml and the firmware pin file
firmware/hal/board_waveshare_lcd7.h, so the wiring and the firmware cannot drift
apart. Exit code 0 only if every check passes.

Python 3.11+ (tomllib), standard library only.
"""
import argparse
import copy
import os
import re
import sys
import tomllib

HERE = os.path.dirname(os.path.abspath(__file__))
DESIGN = os.path.join(HERE, "design.toml")
BOARD_H = os.path.join(HERE, "..", "firmware", "hal", "board_waveshare_lcd7.h")


# ---------------------------------------------------------------- loading

def load(path=DESIGN):
    with open(path, "rb") as f:
        return tomllib.load(f)


def read_firmware_pins(path=BOARD_H):
    """constexpr values from the board header: name -> int/float/bool/str."""
    vals = {}
    with open(path, encoding="utf-8") as f:
        text = f.read()
    for m in re.finditer(r"constexpr\s+[\w:]+\s+(k\w+)\[\d*\]\s*=\s*\{([^}]*)\};", text):
        vals[m.group(1)] = [int(x, 0) for x in re.findall(r"0x[0-9A-Fa-f]+|-?\d+", m.group(2))]
    for m in re.finditer(r"constexpr\s+[\w:]+\s+(k\w+)\s*=\s*([^;]+);", text):
        name, raw = m.group(1), m.group(2).strip()
        raw = raw.split("//")[0].strip()
        if raw in ("true", "false"):
            vals[name] = raw == "true"
        elif re.fullmatch(r"0x[0-9A-Fa-f]+", raw):
            vals[name] = int(raw, 16)
        elif re.fullmatch(r"-?\d+", raw):
            vals[name] = int(raw)
        elif re.fullmatch(r"-?\d+\.\d*f?", raw):
            vals[name] = float(raw.rstrip("f"))
        else:
            vals[name] = raw
    # constexpr x = kOther; takes the other constant's value
    for _ in range(3):
        for k, v in vals.items():
            if isinstance(v, str) and v in vals:
                vals[k] = vals[v]
    return vals


class Nets:
    """Pins per net, and nets joined by cable wires into groups."""

    def __init__(self, d):
        self.d = d
        self.pins = {}  # net -> [(part, pin, attrs)]
        for pname, part in d["parts"].items():
            for pin, a in part.get("pins", {}).items():
                self.pins.setdefault(a["net"], []).append((pname, pin, a))
        self.parent = {}
        for cname, c in d.get("cables", {}).items():
            for w in c["wires"]:
                if w["a"] != "NC":
                    self.union(w["a"], w["b"])

    def find(self, n):
        self.parent.setdefault(n, n)
        while self.parent[n] != n:
            self.parent[n] = self.parent[self.parent[n]]
            n = self.parent[n]
        return n

    def union(self, a, b):
        ra, rb = self.find(a), self.find(b)
        if ra != rb:
            self.parent[rb] = ra

    def group(self, net):
        root = self.find(net)
        return sorted({n for n in list(self.pins) + list(self.parent) if self.find(n) == root})

    def group_pins(self, net):
        out = []
        for n in self.group(net):
            out += self.pins.get(n, [])
        return out

    def net_of(self, part, pin):
        return self.d["parts"][part]["pins"][pin]["net"]


# Parts that join two nets in series for DC purposes (voltage carries across).
SERIES = ("F1", "SHUNT", "SW1")


def net_voltages(d, nets):
    """Highest DC voltage on each net: from power_out pins, carried across
    cables, fuse, shunt and switch."""
    v = {}
    for net, plist in nets.pins.items():
        for part, pin, a in plist:
            if a.get("kind") == "power_out":
                v[net] = max(v.get(net, 0), a.get("v", 0))
    changed = True
    while changed:
        changed = False
        links = []
        for s in SERIES:
            if s in d["parts"]:
                p = d["parts"][s]["pins"]
                links.append((p["1"]["net"], p["2"]["net"]))
        if "PROT" in d["parts"]:  # B+ and OUT+ are one track on the blue board
            p = d["parts"]["PROT"]["pins"]
            links.append((p["B+"]["net"], p["OUT+"]["net"]))
        for c in d.get("cables", {}).values():
            for w in c["wires"]:
                if w["a"] != "NC":
                    links.append((w["a"], w["b"]))
        for a, b in links:
            for x, y in ((a, b), (b, a)):
                if x in v and v.get(y, -1) < v[x]:
                    v[y] = v[x]
                    changed = True
    # I2C and pulled-up lines sit at the voltage of whatever pulls them up.
    for pname, part in d["parts"].items():
        if "pullup_ohm" in part:
            vcc = next(a["net"] for pin, a in part["pins"].items() if a["kind"] == "power_in")
            for pin, a in part["pins"].items():
                if a["kind"].startswith("i2c"):
                    for n in nets.group(a["net"]):
                        v[n] = max(v.get(n, 0), v.get(vcc, 0))
        if part.get("value_ohm") and len(part.get("pins", {})) == 2 and pname.startswith("R_"):
            n1, n2 = part["pins"]["1"]["net"], part["pins"]["2"]["net"]
            if n1 in v and n2 not in v and n2 != "GND":
                v[n2] = v[n1]
    v["GND"] = 0.0
    return v


# ---------------------------------------------------------------- checks

class Report:
    def __init__(self):
        self.items = []

    def check(self, group, ok, text):
        self.items.append((group, bool(ok), text))
        return ok

    def failed(self):
        return [i for i in self.items if not i[1]]


def i2c_devices(d):
    return [p for p, part in d["parts"].items() if "i2c" in part]


def resistor_between(d, net_a, net_b):
    for p, part in d["parts"].items():
        if not p.startswith("R_"):
            continue
        n = {part["pins"]["1"]["net"], part["pins"]["2"]["net"]}
        if n == {net_a, net_b}:
            return part
    return None


def run_checks(d, fw=None):
    r = Report()
    nets = Nets(d)
    parts = d["parts"]
    hub = parts["HUB"]
    if fw is None:
        fw = read_firmware_pins()
    v = net_voltages(d, nets)

    # 1. Every pin is on a net; nothing dangles.
    for p, part in parts.items():
        r.check("pins", part.get("pins"), f"{p} has its pins listed")
    for net, plist in sorted(nets.pins.items()):
        if net == "NC":
            continue
        n = len(nets.group_pins(net))
        r.check("nets", n >= 2, f"net {net} connects {n} pins (needs 2 or more)")
    for net, plist in nets.pins.items():
        if net == "NC":
            for part, pin, a in plist:
                r.check("nets", a["kind"] in ("nc",), f"{part}.{pin} left unconnected on purpose")

    # 2. One source per supply.
    for net in ("+3V3", "+5V_SW_IN", "VBAT"):
        srcs = [(p, pin) for p, pin, a in nets.group_pins(net) if a["kind"] == "power_out"]
        r.check("power", len({p for p, _ in srcs}) == 1, f"{net} has exactly one source part ({', '.join(f'{p}.{q}' for p, q in srcs) or 'none'})")

    # 3. Voltage limits on every pin.
    for net, plist in nets.pins.items():
        nv = v.get(net)
        if nv is None:
            continue
        for p, pin, a in plist:
            if a["kind"] == "gpio":
                r.check("voltage", nv <= hub["gpio_max_v"], f"{p}.{pin} on {net} sees {nv:.1f} V (ESP32 limit {hub['gpio_max_v']} V)")
            elif "vmax" in a:
                r.check("voltage", nv <= a["vmax"], f"{p}.{pin} on {net} sees {nv:.1f} V (limit {a['vmax']} V)")
    for p, part in parts.items():
        if "vrange" in part:
            vin = next((a["net"] for a in part["pins"].values() if a["kind"] == "power_in"), None)
            nv = v.get(vin, 0)
            lo, hi = part["vrange"]
            r.check("voltage", lo <= nv <= hi, f"{p} supply {vin} = {nv:.1f} V, inside {lo} to {hi} V")
    # Sensor modules pull SDA/SCL up to their own supply: it must be 3.3 V.
    for p in i2c_devices(d):
        vin = next(a["net"] for a in parts[p]["pins"].values() if a["kind"] == "power_in")
        r.check("voltage", v.get(vin, 0) <= hub["gpio_max_v"],
                f"{p} runs from {v.get(vin, 0):.1f} V, so its pull-ups put that on the ESP32 pins")
    # No ESP32 pin on a 5 V or battery net.
    for pin, a in hub["pins"].items():
        if a["kind"] == "gpio":
            bad = [n for n in nets.group(a["net"]) if n.startswith(("+5V", "VBAT"))]
            r.check("voltage", not bad, f"HUB.{pin} is not on a 5 V or battery net")

    # 4. I2C bus.
    bus = d["buses"]["sensor_i2c"]
    sda_group = set(nets.group(bus["sda"][0]))
    scl_group = set(nets.group(bus["scl"][0]))
    r.check("i2c", not (sda_group & scl_group), "SDA and SCL are separate nets")
    addrs = {}
    for p in i2c_devices(d):
        pins = parts[p]["pins"]
        sda = next(a["net"] for a in pins.values() if a["kind"] == "i2c_sda")
        scl = next(a["net"] for a in pins.values() if a["kind"] == "i2c_scl")
        r.check("i2c", sda in sda_group, f"{p} SDA is on the sensor bus SDA ({sda})")
        r.check("i2c", scl in scl_group, f"{p} SCL is on the sensor bus SCL ({scl})")
        for ad in parts[p]["i2c"]:
            addrs.setdefault(ad, []).append(p)
    hub_on_bus = any(a["net"] in sda_group for a in hub["pins"].values())
    if hub.get("board_i2c") and set(hub.get("shared_gpio", [])) & {int(p[4:]) for p, a in hub["pins"].items()
                                                                     if a["kind"] == "gpio" and a["net"] in sda_group}:
        for ad in hub["board_i2c"]:
            addrs.setdefault(ad, []).append("HUB (on the board)")
    for ad, who in sorted(addrs.items()):
        r.check("i2c", len(who) == 1, f"address 0x{ad:02X} used once ({', '.join(who)})")
    hub_sda = [pin for pin, a in hub["pins"].items() if a["net"] in sda_group]
    hub_scl = [pin for pin, a in hub["pins"].items() if a["net"] in scl_group]
    r.check("i2c", len(hub_sda) == 1 and len(hub_scl) == 1, f"hub SDA on {hub_sda}, SCL on {hub_scl}")
    pull = [parts[p]["pullup_ohm"] for p in i2c_devices(d) if "pullup_ohm" in parts[p]]
    if "board_pullup_ohm" in hub and hub_on_bus:
        pull.append(hub["board_pullup_ohm"])
    rp = 1.0 / sum(1.0 / x for x in pull) if pull else float("inf")
    # A level shifter passes the low on to the pull-ups behind it. Minimum
    # pull-up per the I2C spec (UM10204): (VDD - 0.4 V) / 3 mA.
    far = [parts[p]["pullup_chip_ohm"] for p in i2c_devices(d) if "pullup_chip_ohm" in parts[p]]
    sink_ma = (3.3 - 0.4) * (1.0 / rp + sum(1.0 / x for x in far)) * 1000
    r.check("i2c", sink_ma <= 3.0, f"pull-ups in parallel {rp:.0f} ohm: {sink_ma:.2f} mA to pull low (I2C limit 3 mA)")
    c_pins = sum(bus["pin_pf"].values())
    c_cable = d["cables"]["HINGE"]["length_m"] * d["cables"]["HINGE"]["pf_per_m"]
    c_bus = c_pins + c_cable
    r.check("i2c", c_bus <= 400, f"bus capacitance about {c_bus:.0f} pF (I2C limit 400 pF)")
    tr = 0.8473 * rp * c_bus * 1e-12 * 1e9
    limit = 1000 if bus["hz"] <= 100000 else 300
    r.check("i2c", tr <= limit, f"rise time about {tr:.0f} ns at {bus['hz'] // 1000} kHz (limit {limit} ns); ngspice checks this too")

    # 5. Firmware pin file matches the wiring.
    roles = {"BUZ_DRV": "kBuzzerGpio", "SDA_S": "kSensorSda", "SCL_S": "kSensorScl"}
    used = []
    for pin, a in hub["pins"].items():
        if a["kind"] != "gpio":
            continue
        g = int(pin[4:])
        used.append(g)
        key = roles.get(a["net"])
        r.check("firmware", key is not None and fw.get(key) == g,
                f"HUB.{pin} ({a['net']}) matches firmware {key} = {fw.get(key)}")
        r.check("gpio", g in hub["free_gpio"], f"GPIO{g} reaches a plug on this board and is free for us")
        r.check("gpio", g not in hub["strapping_gpio"], f"GPIO{g} is not a strapping pin")
        board_used = set(fw.get("kLcdData", [])) | {fw.get(k) for k in (
            "kLcdHsync", "kLcdVsync", "kLcdDe", "kLcdPclk", "kBacklightGpio", "kTouchIntGpio",
            "kSdMosi", "kSdSck", "kSdMiso")}
        shared = g in hub.get("shared_gpio", [])
        if shared:
            r.check("gpio", fw.get("kSensorsOnTouchBus") is True and a["net"] in ("SDA_S", "SCL_S"),
                    f"GPIO{g} is the board's own I2C bus: only the sensor bus may share it")
        else:
            r.check("gpio", g not in board_used and g not in (fw.get("kTouchSda"), fw.get("kTouchScl")),
                    f"GPIO{g} is not used by the screen, touch or SD slot")
        if fw.get("kNativeUsb", True):
            r.check("gpio", g not in hub["native_usb_gpio"], f"GPIO{g} is not used by native USB")
    r.check("gpio", len(used) == len(set(used)), "no GPIO used twice")
    on_shared = any(int(p[4:]) in hub.get("shared_gpio", []) for p, a in hub["pins"].items()
                    if a["kind"] == "gpio" and a["net"] in ("SDA_S", "SCL_S"))
    r.check("firmware", fw.get("kSensorsOnTouchBus") is on_shared,
            f"firmware kSensorsOnTouchBus = {fw.get('kSensorsOnTouchBus')}, wiring {'shares' if on_shared else 'does not share'} the touch bus")
    if on_shared:
        r.check("firmware", fw.get("kTouchI2cHz") <= bus["hz"], f"shared bus runs at {fw.get('kTouchI2cHz')} Hz, no faster than the cable allows")
    r.check("firmware", fw.get("kSensorI2cHz") == bus["hz"], f"firmware bus speed {fw.get('kSensorI2cHz')} Hz = design {bus['hz']} Hz")
    for p, key in (("RTC", "kDs3231Addr"), ("INA219", "kIna219Addr")):
        r.check("firmware", fw.get(key) == parts[p]["i2c"][0], f"firmware {key} = 0x{fw.get(key, 0):02X}")
    r.check("firmware", parts["SHT4X"]["i2c"][0] in fw.get("kTempSensorAddrs", []),
            f"firmware looks for the temperature sensor at 0x{parts['SHT4X']['i2c'][0]:02X}")
    r.check("firmware", abs(fw.get("kIna219ShuntOhm", 0) - parts["INA219"]["shunt_ohm"]) < 1e-6,
            f"firmware shunt {fw.get('kIna219ShuntOhm')} ohm = module shunt")
    # 6. SD card: the board's own TF slot, so nothing to wire.
    ext_sd = [p for p, part in parts.items() if "microSD" in part.get("what", "")]
    if ext_sd:
        r.check("sd", fw.get("kSdMode") == "SdMode::Sdmmc1Bit", "firmware SD mode is 1-bit SD, as wired")
    else:
        r.check("sd", fw.get("kSdMode") == "SdMode::Spi", "firmware uses the board's own TF slot (SPI)")
        r.check("sd", fw.get("kSdCs") == -1, "TF chip select is on the expander, not a GPIO")

    # 7. Buzzer driver.
    buz_pin = next((pin for pin, a in hub["pins"].items() if a["net"] in ("BUZ_DRV", nets.net_of("Q1", "B"))), "GPIO?")
    rb = resistor_between(d, hub["pins"].get(buz_pin, {}).get("net"), nets.net_of("Q1", "B"))
    r.check("buzzer", rb is not None and 470 <= rb["value_ohm"] <= 4700,
            f"base resistor between {buz_pin} and Q1 base ({rb['value_ohm'] if rb else 'none'} ohm)")
    if rb:
        ib = (3.3 - 0.75) / rb["value_ohm"] * 1000
        r.check("buzzer", ib <= 12, f"{buz_pin} gives {ib:.1f} mA to the base (ESP32 pin good for 20 mA)")
    r.check("buzzer", resistor_between(d, nets.net_of("Q1", "B"), "GND") is not None,
            "base pull-down keeps the buzzer off while the ESP32 starts")
    r.check("buzzer", nets.net_of("Q1", "E") == "GND", "Q1 emitter to ground")
    caps = [part.get("value_uf", 0) for p, part in parts.items() if p.startswith("C_")
            and {part["pins"]["1"]["net"], part["pins"]["2"]["net"]} == {nets.net_of("BZ1", "+"), "GND"}]
    r.check("buzzer", any(c >= 10 for c in caps) and any(c <= 0.1 for c in caps),
            f"10 uF and 100 nF across the buzzer supply at the driver ({', '.join(f'{c:g} uF' for c in caps) or 'none'})")
    r.check("buzzer", nets.net_of("BZ1", "-") == nets.net_of("Q1", "C"), "buzzer black wire on the Q1 collector, red wire on the supply")
    r.check("buzzer", parts["BZ1"].get("type") == "active", "active buzzer, as the firmware expects (it only switches on and off)")
    r.check("buzzer", resistor_between(d, nets.net_of("BZ1", "+"), nets.net_of("BZ1", "-")) is not None,
            "1k across the buzzer takes the transistor's leak, so it is silent at power-up")

    # 8. Power path order.
    r.check("power", nets.net_of("F1", "1") == nets.net_of("BAT", "+"), "fuse is the first part after the battery")
    bat, prot = parts["BAT"], parts["PROT"]
    r.check("power", nets.net_of("PROT", "B+") == nets.net_of("F1", "2"), "the fuse feeds B+ on the blue protection board")
    r.check("power", {(p, q) for p, q, _ in nets.pins[nets.net_of("BAT", "-")]} == {("BAT", "-"), ("PROT", "B-")},
            "cell minus goes only to B- on the blue board, never to GND (that would bypass the protection)")
    r.check("power", nets.net_of("PROT", "OUT-") == "GND", "the kit's ground is OUT- on the blue board")
    r.check("power", nets.net_of("SHUNT", "1") == nets.net_of("PROT", "OUT+"), "INA219 shunt comes after the blue board")
    r.check("power", bat["cells"] == 1, "one cell, nothing in parallel or series")
    half_c = bat["cells"] * bat["cell_mah"] / 2000
    r.check("power", prot["charge_a"] <= half_c, f"the blue board charges at {prot['charge_a']:.1f} A, within half the cell's capacity ({half_c:.2f} A)")
    r.check("power", parts["PWR"].get("usb_covered", False), "the black board's USB-C port is covered, so the cell has one charger only")
    # Highest battery current: biggest 5 V load, black board about to stop at its lowest input voltage.
    pwr, sw = parts["PWR"], parts["SW1"]
    i5 = (hub["current_5v_ma"]["screen_on"] + 130) / 1000   # [est] plus SD write and buzzer
    i_bat = pwr["pins"]["VOUT"]["v"] * i5 / pwr["boost_eff"] / pwr["uvlo_v"]
    trip = prot["trip_v"] / prot["fet_ohm"]
    r.check("power", trip >= 2 * i_bat, f"the protection trips at about {trip:.1f} A, at least twice the {i_bat:.2f} A peak (estimates)")
    r.check("power", i_bat <= 0.75 * parts["F1"]["rating_a"], f"peak {i_bat:.2f} A is under 75% of the {parts['F1']['rating_a']} A fuse")
    r.check("power", 2 <= parts["F1"]["rating_a"] <= 4, "fuse is 2 A to 4 A")
    r.check("power", i5 <= sw["rating_a"] / 2, f"the switch carries {i5:.2f} A, under half its {sw['rating_a']} A rating")
    r.check("power", nets.net_of("SHUNT", "2") == nets.net_of("PWR", "BAT+"), "shunt feeds the IP5306 battery input")
    r.check("power", nets.net_of("INA219", "VIN+") == nets.net_of("SHUNT", "1"),
            "INA219 VIN+ on the battery side, so discharge reads positive (as the firmware expects)")
    r.check("power", nets.net_of("SW1", "1") == nets.net_of("PWR", "VOUT"),
            "switch on the 5 V side, so the cell charges while the kit is off")
    r.check("power", "+5V_HUB" in nets.group(nets.net_of("SW1", "2")), "hub 5 V comes only through the switch and USB-C lead")

    # 9. Hinge cable.
    h = d["cables"]["HINGE"]
    r.check("hinge", h["pinout"] == ["3V3", "GND", "SDA", "GND", "SCL", "spare"], "hinge pinout is 3V3, GND, SDA, GND, SCL, spare (decision 3)")
    for w in h["wires"]:
        exp = h["pinout"][w["pin"] - 1]
        if exp == "spare":
            r.check("hinge", w["a"] == "NC", f"hinge pin {w['pin']} spare is unconnected")
            continue
        want = {"3V3": "+3V3", "GND": "GND", "SDA": bus["sda"][0], "SCL": bus["scl"][0]}[exp]
        r.check("hinge", w["a"] == want and nets.find(w["b"]) == nets.find(want), f"hinge pin {w['pin']} carries {exp}")
        r.check("hinge", not any(n.startswith("+5V") for n in nets.group(w["a"])), f"hinge pin {w['pin']} has no 5 V on it")
    # Every lid-to-base connection goes through a cable.
    side = {p: ("lid" if part.get("where", "lid").startswith("lid") else "base") for p, part in parts.items()}
    for p in ("BAT", "F1", "PROT", "SHUNT", "PWR", "SW1", "INA219", "SHT4X"):
        side[p] = "base"
    for net, plist in nets.pins.items():
        if net in ("NC", "GND"):
            continue
        sides = {side[p] for p, _, _ in plist}
        r.check("hinge", len(sides) == 1, f"net {net} stays on one side ({', '.join(sorted(sides))}); crossings use a cable")

    # 10. 3.3 V budget and the coin cell.
    load_ma = sum(parts[p].get("current_ma", 0) for p in ("RTC", "SHT4X", "INA219", "SD") if p in parts)
    if "R_BZ" in parts:
        load_ma += 3.3 / parts["R_BZ"]["value_ohm"] * 1000  # buzzer on
    load_ma += parts["BZ1"].get("on_ma", 0)
    load_ma += sum(3.3 / parts[p]["value_ohm"] * 1000 for p in parts if p.startswith("R_SDD") or p == "R_SDCMD")
    spare = sum(a.get("max_ma", 0) for a in hub["pins"].values() if a["kind"] == "power_out")
    r.check("power", load_ma <= spare, f"3V3 load at most {load_ma:.0f} mA of the {spare} mA spare (estimate)")
    vcc = v.get(nets.net_of("RTC", "VCC"), 0)
    r.check("power", vcc <= 3.6, f"DS3231 module at {vcc:.1f} V (at 5 V its charge path pushes about 6 mA into the coin cell)")
    r.check("power", not parts["RTC"].get("coin_charge_path", True),
            "DS3231 module charge resistor removed (even at 3.3 V it charges a CR2032 that has dropped below 3 V; see spice)")
    return r


# ---------------------------------------------------------------- docs

def write_docs(d, fw, out_dir):
    parts = d["parts"]
    hub = parts["HUB"]
    nets = Nets(d)
    os.makedirs(out_dir, exist_ok=True)
    lines = [f"# Pin map, {fw.get('kName', 'hub board')}", "",
             "Written by `hardware/check_design.py` from `hardware/design.toml` and",
             "`firmware/hal/board_waveshare_lcd7.h`. Do not edit by hand; change those two files and run",
             "`python3 hardware/check_design.py --docs docs`.", "",
             "Source: **ws** = Waveshare's own board support files and the labels on the board. "
             "**ours** = our choice. Nothing is confirmed on the real board yet (bench day).", "",
             "The board has no bare GPIO header. Everything we add goes through its plugs.", "",
             "## Pins we wire", "", "| GPIO | Plug | Goes to | Firmware name | Source |", "| --- | --- | --- | --- | --- |"]
    roles = {"BUZ_DRV": ("Sensor AD plug, AD pin", "1k resistor to 2N5551 base (active buzzer)", "kBuzzerGpio"),
             "SDA_S": ("I2C plug, SDA", "SDA: DS3231, and through the hinge SHT4x + INA219 (shared with touch)", "kSensorSda"),
             "SCL_S": ("I2C plug, SCL", "SCL (shared with touch)", "kSensorScl")}
    used = []
    for pin, a in sorted(hub["pins"].items(), key=lambda x: (x[1]["kind"] != "gpio", x[0])):
        if a["kind"] != "gpio":
            continue
        plug, what, key = roles[a["net"]]
        used.append(int(pin[4:]))
        lines.append(f"| {pin[4:]} | {plug} | {what} | `{key}` | ws + ours |")
    lines += ["", "## Pins the board uses itself", "", "| GPIO | Use | Source |", "| --- | --- | --- |"]
    data = fw.get("kLcdData", "")
    lines.append(f"| {', '.join(str(x) for x in re.findall(r'-?\d+', str(data)))} | RGB data D0 to D15 | ds |")
    for key, what in (("kLcdHsync", "RGB HSYNC"), ("kLcdVsync", "RGB VSYNC"), ("kLcdDe", "RGB DE"),
                      ("kLcdPclk", "RGB pixel clock"), ("kTouchIntGpio", "GT911 touch INT (sets its address at reset)"),
                      ("kTouchSda", "I2C SDA: GT911, CH422G, and the I2C plug"), ("kTouchScl", "I2C SCL"),
                      ("kSdMosi", "TF slot MOSI"), ("kSdSck", "TF slot SCK"), ("kSdMiso", "TF slot MISO")):
        lines.append(f"| {fw.get(key)} | {what} | ws |")
    lines += ["| 15, 16 | RS-485 transceiver | ws |", "| 19, 20 | Native USB port, or CAN (switched by CH422G EXIO5) | ws |",
              "| 43, 44 | UART1 USB-serial chip, or the UART2 plug (slide switch) | ws |",
              "| (CH422G) | EXIO1 touch reset, EXIO2 backlight on/off, EXIO3 LCD reset, EXIO4 TF chip select, EXIO5 USB/CAN | ws |"]
    free = [g for g in hub["free_gpio"] if g not in used and g not in hub["native_usb_gpio"]]
    lines += ["", "## Pins left free", "", (", ".join(f"GPIO{g}" for g in free) or "None.") +
              " (GPIO43/44 only with the UART switch on UART2.)", "",
              "## I2C addresses (one bus, GPIO8/9)", "", "| Address | Part |", "| --- | --- |"]
    for p in i2c_devices(d):
        for ad in parts[p]["i2c"]:
            lines.append(f"| 0x{ad:02X} | {parts[p]['what']} |")
    lines += ["| 0x5D (or 0x14) | GT911 touch, on the board |",
              "| 0x23, 0x24, 0x26, 0x38 | CH422G expander, on the board (one address per command) |", ""]
    with open(os.path.join(out_dir, "PINMAP.md"), "w", encoding="utf-8") as f:
        f.write("\n".join(lines))

    w = ["# Wiring", "", "Written by `hardware/check_design.py` from `hardware/design.toml`. Do not edit by hand.", "",
         "Every sensor module runs from **3.3 V only**. Their pull-ups go to their own supply, so 5 V would put 5 V on the ESP32 pins (limit 3.6 V).", ""]
    w += ["## Parts and where they go", "", "| Part | What | Where |", "| --- | --- | --- |"]
    for p, part in parts.items():
        w.append(f"| {p} | {part['what']} | {part.get('where', 'lid protoboard' if p.startswith(('R_', 'Q', 'BZ')) else '')} |")
    w += ["", "## Every connection", "", "| Net | Pins on it |", "| --- | --- |"]
    for net in sorted(nets.pins):
        if net == "NC":
            continue
        w.append(f"| {net} | {', '.join(f'{p}.{pin}' for p, pin, _ in nets.pins[net])} |")
    for cname, c in d["cables"].items():
        w += ["", f"## {c['what']}", "", "| Pin | Signal | Lid side | Base side |", "| --- | --- | --- | --- |"]
        for i, wire in enumerate(c["wires"], 1):
            w.append(f"| {wire.get('pin', i)} | {wire['signal']} | {wire['a'] if c['from'] == 'lid' else wire['b']} | {wire['b'] if c['from'] == 'lid' else wire['a']} |")
    w += ["", "## Notes", "",
          "- Buzzer driver: GPIO6 (Sensor AD plug) -> 1k -> 2N5551 base, 10k base to ground, emitter to ground. Buzzer red wire to 3V3, black wire to the collector, 1k across the buzzer. "
          "The buzzer makes its own tone, so swapping red and black keeps it silent.",
          "- The DS3231 module (ZS-042) has a 200 ohm resistor and diode that try to charge the coin cell. At 3.3 V no current flows into the cell "
          "(see hardware/spice/RESULTS.md), but removing that resistor is still the safe choice with a non-rechargeable CR2032.",
          "- microSD: use the board's own TF slot. No SD breakout.",
          "- The I2C plug's VCC is chosen by the \"I2C 3V3 5V\" pads on the board. It must be on 3V3.",
          "- One cell only. Its minus tab goes only to B- on the blue board. The kit's ground starts at OUT-. Joining the two bypasses the protection.",
          "- Charge only through the Micro-USB port of the blue board, with the switch off. With the hub on, the cell barely charges and the charger never finishes.",
          "- The black board's USB-C port stays covered. It would charge at up to 2.1 A.",
          "- The steps for the technician are in docs/BATTERY_CHECKLIST.md.",
          "- USB-C lead: the lid end plugs into the port marked USB. The base end is cut, and only its 5 V and GND wires are used. "
          "It never goes into the black board's own USB-C port.",
          "- The switch is on the 5 V side, so the cell can charge while the kit is off.", ""]
    with open(os.path.join(out_dir, "WIRING.md"), "w", encoding="utf-8") as f:
        f.write("\n".join(w))


def main(argv=None):
    ap = argparse.ArgumentParser()
    ap.add_argument("--design", default=DESIGN)
    ap.add_argument("--docs", help="folder to write PINMAP.md and WIRING.md")
    ap.add_argument("-q", "--quiet", action="store_true", help="only print failures and the total")
    a = ap.parse_args(argv)
    d = load(a.design)
    fw = read_firmware_pins()
    rep = run_checks(d, fw)
    groups = {}
    for g, ok, text in rep.items:
        groups.setdefault(g, [0, 0])
        groups[g][0 if ok else 1] += 1
        if not ok or not a.quiet:
            print(("  ok    " if ok else "  FAIL  ") + f"[{g}] {text}")
    print()
    for g, (ok, bad) in groups.items():
        print(f"{g:10s} {ok:3d} pass {bad:3d} fail")
    total = len(rep.items)
    nbad = len(rep.failed())
    print(f"\n{total - nbad} of {total} checks pass")
    if a.docs:
        write_docs(d, fw, a.docs)
        print(f"wrote {a.docs}/PINMAP.md and {a.docs}/WIRING.md")
    return 0 if nbad == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
